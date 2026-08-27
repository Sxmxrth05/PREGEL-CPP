# Pregel-CPP — Distributed Graph Processing Engine & Adaptive Network Routing Simulator

A from-scratch distributed graph-processing engine (Pregel/Giraph-style BSP model) with
custom TCP/UDP messaging and an AI control-plane agent for adaptive rerouting under
simulated network degradation. Full design docs live in [`../doc_file`](../doc_file).

## Status

**Phase 1 — Algorithmic Core & Single-Node Baseline: complete.**

- CSR (Compressed Sparse Row) adjacency-list graph representation, plus a dense
  adjacency-matrix representation for benchmarking comparison.
- Disjoint Set Union (path halving + union by rank) and an indexed binary min-heap
  (O(log n) push/pop/decrease-key).
- Sequential Dijkstra, Bellman-Ford, and A* shortest-path implementations.
- Erdos-Renyi and k-nearest-neighbor spatial graph generators.
- Custom timing harness producing `benchmark_results.csv`.

**Phase 2 — OS Concurrency & Low-Level Memory Engine: complete.**

- `ThreadPool`: fixed-size pool of `std::jthread`s pulling from a lock-free, bounded
  MPMC ring buffer (Vyukov's algorithm, slots padded to 64 bytes to avoid false
  sharing), with best-effort core pinning via `pthread_setaffinity_np`.
- `MessageArena`: `std::pmr::monotonic_buffer_resource`-backed arena for a worker's
  per-batch result buffer, reset in O(1) after every compute pass.
- `SharedMemoryRegion` + `ShmGraphView`: RAII POSIX `shm_open`/`mmap` wrapper and a
  zero-copy CSR view over it, so a worker maps the master's published graph without
  copying or re-parsing it.
- `ipc_protocol` / `worker_main` / `cluster`: a length-prefixed framed protocol over a
  `socketpair`-connected fd, master forks real worker processes (no `exec`), publishes
  the graph once via shared memory, ships each worker a shard of independent Dijkstra
  queries, and checksum-verifies every result against an in-process baseline.
- SIGINT/SIGTERM handling (worker and master) so a direct signal unblocks a pending IPC
  read instead of hanging, plus a master-side SIGCHLD flag and emergency-kill path so an
  interrupted master doesn't orphan a running cluster. Verified: zero leaked fds/shared
  memory after a clean shutdown (checked via `/proc/self/fd` in the test suite).
- 8 additional Catch2 test cases covering the thread pool, arena, shared memory,
  `ShmGraphView` round-trip, IPC framing, and a full multi-process cluster run.
- `thread_pool_stress`: dedicated 1,000,000-task verification-gate binary, clean under
  both AddressSanitizer+UndefinedBehaviorSanitizer and ThreadSanitizer (separate builds
  — mutually exclusive in one binary). **Final TSan gate confirmed clean on 2026-08-27**:
  `pregel_tests` passed all 80,392 assertions in 50 test cases under TSan with zero race
  reports; `thread_pool_stress` completed all 1,000,000 tasks across 18 threads with no
  races detected (`PASS`). This stress test caught two real bugs during development, both
  fixed: a `~ThreadPool()` member-destruction-order data race (the condition variable was
  being destroyed before the last worker thread's final `notify_all()`), and a task-loss
  bug in the queue's retry path (`try_push` originally took its task by value, so a
  failed push — queue full — silently destroyed the only copy instead of leaving it for
  the caller to retry, eventually pushing an empty `std::function` that threw
  `bad_function_call` when invoked).
- `pregel_master`: standalone demo executable exercising the full fork → shared-memory
  publish → task dispatch → verify → clean-shutdown flow end to end.

**Phase 3 — Networking Transport & Wire Protocol: complete.**

- `protocol.hpp`: the exact binary wire protocol from `doc_file/technicalrequirment.md`
  Section 4 — `WireHeader` (magic/type/length/seq, length-prefixed framing),
  `VertexWireMessage`, `UDPTelemetryPacket` — all network-byte-order (`htons`/`htonl`/
  `htobe64`), unlike Phase 2's `ipc_protocol.hpp` which deliberately stayed host-order
  since that channel never left the machine.
- `FrameReader`: incremental length-prefixed parser that reassembles complete frames from
  bytes handed to it in arbitrary chunks — TCP is a byte stream, not a message stream, so
  "one `recv()` == one frame" can't be assumed. Takes raw bytes rather than an fd so it's
  directly unit-testable (fed one byte at a time in the test suite) without a real socket.
  Rejects a stream with a bad magic number or an implausible length as corrupt/desynced.
- `TcpSocket` / `UdpSocket`: RAII non-blocking socket wrappers (raw POSIX
  `socket`/`bind`/`listen`/`accept`/`connect`, no `libuv`/`boost::asio`, per the TRD's
  explicit "avoid pulling in a framework" rationale).
- `EpollEventLoop`: level-triggered `epoll` wrapper multiplexing many TCP connections plus
  the UDP telemetry socket on one thread — the master's actual coordinator loop, versus
  Phase 2's one-blocking-thread-per-worker IPC model.
- `ChaosNetwork`: application-level fault injector consulted before every UDP send —
  configurable packet-loss ratio (TRD range 0–30%) and latency jitter (TRD range
  10–500ms) — since dropping real packets at the OS level needs `tc`/`netem` and
  `CAP_NET_ADMIN`, not something a portable dev/CI environment can assume it has.
- `net_cluster` / `pregel_net_demo`: forks 1 master (running the epoll loop over a TCP
  listener + UDP socket on loopback) and N real worker processes. Each worker streams a
  chaos-gated UDP heartbeat burst (sequence-numbered, so the master can detect gaps) then
  sends a handshake plus a batch of framed TCP data messages before terminating. The
  master checksum-verifies TCP delivery counts and checks the measured UDP loss ratio
  against the configured chaos profile — this is the literal Phase 3 verification gate
  ("spawn 1 master and N workers over loopback; verify TCP packet delivery and UDP loss
  counters under injected chaos").
- 8 additional Catch2 test cases: wire-protocol encode/decode round-trips, `FrameReader`
  fed byte-by-byte, raw `TcpSocket`/`UdpSocket` loopback exchange, `ChaosNetwork`'s
  measured drop rate converging to its configured ratio over 20k trials, and two full
  multi-process network-cluster runs (one with chaos injected, one with it disabled as a
  zero-loss sanity check on the plumbing itself).

**Phase 4 — Distributed BSP Engine & Partitioning: complete.**

- `partitioner.hpp`: 1D hash partitioning (`hash(v) mod N`) and contiguous range
  partitioning. Each worker's shard keeps the full global vertex-id space (so edges index
  directly by global id, no local↔global remap) but only owns CSR rows for its vertices.
- **Star-topology BSP engine** (`bsp_master`/`bsp_worker`): every worker only ever talks to
  the master, never to another worker — COMPUTE_LOCAL happens inside each worker (apply
  incoming distance updates, relax owned vertices' outgoing edges), while the master
  centralizes BULK_MESSAGE_EMIT routing and the HALT_CHECK decision (superstep converges
  when zero relaxations are accepted cluster-wide). This trades away the network hop a
  Pregel-proper "local" message would skip for one authoritative distance vector living at
  the master — which is what makes checkpointing, convergence detection, and A*'s
  upper-bound pruning all straightforward instead of needing their own consensus story. A
  deliberate, documented simplification for a project at this scale; see `bsp_master.cpp`'s
  top comment.
- **One shared relaxation engine, three TRD algorithms**: worker code is identical for all
  three — only the master's message-acceptance rule differs. `SSSP_EARLY_HALT`
  ("distributed Dijkstra") accepts any improving relaxation; `SSSP_BELLMAN_FORD` adds a
  negative-cycle check (still relaxing past the `V-1`-superstep bound means a negative
  cycle reachable from source); `POINT_TO_POINT_ASTAR` additionally rejects a relaxation
  whose `f = candidate + heuristic(target)` can't beat the best path to the target found so
  far — the same Euclidean-heuristic pruning as Phase 1's sequential A*, just applied to
  message acceptance instead of a priority queue.
- **Checkpointing & crash recovery** (Step 4.4): every `checkpoint_interval` supersteps
  (plus always once at superstep 0), the master snapshots its authoritative distance vector
  to disk and each worker snapshots its owned vertices' distances to their own file —
  genuine disk I/O, not just an in-memory copy. Workers also emit one UDP heartbeat per
  superstep. If a worker goes silent (misses its TCP barrier report), the master rolls the
  *entire* distance vector back to the last checkpoint read from disk, resets every
  surviving worker's local state, spawns a fresh replacement process for the dead shard,
  and resumes — verified end-to-end by a test that `SIGKILL`s a worker mid-run and checks
  the final result still matches the Phase 1 baseline exactly.
- `pregel_bsp_demo`: standalone executable running the full partition → distribute →
  converge → verify flow against an in-process Dijkstra baseline.
- 9 additional Catch2 test cases, including the literal Phase 4 verification gate:
  distributed Dijkstra across 4 workers on a 100,000-vertex graph, 100% numerical parity
  with the Phase 1 baseline (Phase 1's O(V²) Erdos-Renyi generator can't reach that scale in
  reasonable time, so this test uses a purpose-built O(V·k) small-world generator with
  bounded hop-diameter instead — see the comment above it in `test_main.cpp`).

**Phase 5 — Deterministic AI Control-Plane Agent: complete.**

- `agent_protocol.hpp`: the decision vocabulary (`REDUCE_BATCH_SIZE`, `MIGRATE_BOUNDARY_NODES`,
  `TRIGGER_CHECKPOINT`, `FAILOVER_WORKER`) and a hand-rolled structured-JSON audit line matching
  `technicalrequirment.md` Section 6.3's schema exactly (no JSON library needed for a handful of
  self-authored fields).
- **EWMA telemetry** (Section 6.1): the master measures each worker's real per-superstep latency
  itself — wall-clock time from dispatching `CMD_START_SUPERSTEP` to that worker's
  `NOTIFY_BARRIER_REACH` — rather than trusting a self-reported number from the worker being
  diagnosed. Smoothed with `L̄_t = α·L_t + (1-α)·L̄_{t-1}`, α = 0.3; cluster μ/σ recomputed every
  superstep from all connected workers' EWMAs.
- **The full Section 6.2 decision matrix**, evaluated once per superstep:
  - *Buffer congestion* → `REDUCE_BATCH_SIZE`: a worker's pending dispatch queue past 85% of
    `MAX_QUEUE` halves that worker's batch cap. The cap is a real dispatch limit, not cosmetic —
    `dispatch_superstep` splits an oversized batch and carries the remainder to the next round.
    (This is also where the project's second real correctness bug this phase turned up: the
    original convergence check only looked at *newly accepted* relaxations, so a run could
    declare victory while messages were still sitting in that carry-over queue, undelivered.
    Fixed by making convergence require the carry-over queues be empty too.)
  - *Straggler worker* → `MIGRATE_BOUNDARY_NODES`: `EWMA(w) > μ + 2σ` for 3 consecutive
    supersteps moves the top 10% highest-out-degree vertices currently owned by `w` to
    `(w+1) mod N`. Purely a master-side routing change (`ownership_overrides`, consulted ahead of
    the deterministic partition function) plus one `CMD_REBALANCE_SHARDS` to the *receiving*
    worker with its extended shard — the losing worker needs no message at all, since the master
    already routes every relaxation and simply stops sending that worker updates for vertices it
    no longer owns.
  - *Network loss spike* → `TRIGGER_CHECKPOINT`: real (not self-reported) UDP heartbeat loss,
    measured the same sequence-number-gap way as Phase 3's chaos-network tests, past 15% forces
    an out-of-schedule checkpoint at the end of the current superstep.
  - *Worker crash* → `FAILOVER_WORKER`: Phase 4's existing barrier-timeout recovery, now routed
    through the same audit log as the other three decisions.
- A genuine statistical gotcha the verification-gate test ran into: the TRD's μ+2σ formula is
  computed *over* the straggler itself, and for a lone outlier among near-zero-latency peers, the
  outlier inflates its own σ enough to stay just under its own threshold whenever `N ≤ 5` — the
  detection is mathematically guaranteed to fire only once the cluster has more than 5 workers.
  Worth knowing before assuming a small demo cluster will always show the effect; see the
  worked-out inequality in `test_main.cpp` above that test.
- `pregel_bsp_demo` now takes optional `[inject_slot] [inject_ms]` arguments and prints every
  audit-log line, so the straggler → migrate cycle above is directly watchable end to end.
- 4 additional Catch2 test cases, including the literal Phase 5 verification gate: inject 250ms
  latency into one worker, confirm `MIGRATE_BOUNDARY_NODES` is logged and the frontier shifts to
  the next worker, and that results still match the Phase 1 baseline exactly — plus dedicated
  tests for `REDUCE_BATCH_SIZE`, `TRIGGER_CHECKPOINT`, and `FAILOVER_WORKER`'s presence in the
  audit trail.

**Phase 6 — MERN Dashboard Console: complete (simulation mode).**

- `dashboard/backend`: Express API (`POST /api/jobs/submit`, `POST /api/jobs/:id/complete`, `GET /api/jobs/:id`, `POST /api/chaos/inject`, `POST /api/chaos/kill-worker`, `GET /api/benchmarks/history`) with Socket.IO support and 4 Mongoose models (`GraphMesh`, `JobRun`, `AgentDecisionLog`, `SuperstepTelemetry`) matching `doc_file/backendschema.md`. Verified via `mongodb-memory-server` (4/4 passing unit tests) and handles offline/standalone mode gracefully.
- `dashboard/frontend`: React 19 + Vite + Tailwind CSS v4 split-horizon dashboard styled with Signal Cyan tokens ([`doc_file/ui-ux-brief.md`](../doc_file/ui-ux-brief.md)). Features interactive Cytoscape.js canvas, Recharts streaming telemetry, active worker allocation tables, and live JSON AI decision feeds. Real client-side Dijkstra and EWMA telemetry simulation hook (`useSimulation.js`) mirroring the C++ engine's decision rules.

**Phase 7 — Benchmarking, Containerization & Portfolio Polish: complete.**

- Automated Python benchmark harness (`benchmarks/run_benchmark_suite.py`) testing worker counts {1, 2, 4, 8} across ~10k, ~100k, and ~1M edge graph tiers.
- **Empirical Speedup Results (`benchmarks/results/speedup_results.csv`)** — measured on an 18-logical-core host (`nproc` = 18, WSL2 Ubuntu on Windows):
  - **10k edges (1,250 vertices):** 1 worker (506.1 ms) vs. 8 workers (685.0 ms). At small graph scales, TCP IPC and star-topology barrier synchronization overhead dominate parallel compute gains — 8 workers is *slower* than 1. This is an honest empirical finding, not a bug.
  - **100k edges (12,500 vertices):** 1 worker (608.3 ms) vs. 8 workers (712.7 ms). Same bottleneck: the star-topology barrier O(N) fan-in cost grows with worker count, and the per-shard compute savings don't yet compensate at this graph size.
  - **1,000,000 edges (125,000 vertices):** 1 worker (4861.1 ms) → 2 workers (3933.2 ms, **1.24x**) → 4 workers (3706.1 ms, **1.31x**) → 8 workers (1692.2 ms, **2.87x**). The 2→4 jump is small because barrier round-trips double alongside the worker count; the 4→8 jump is large because each worker's ~15k-vertex shard is finally big enough for in-shard compute to dominate coordination overhead. With 18 physical cores available, 8 workers run genuinely in parallel (no time-slicing), which is why the 2.87x number is real and not artificially capped.
- Containerization specs written (`Dockerfile` for C++ engine and Node.js backend/frontend, plus root `docker-compose.yml`).


## Build environment

This project targets C++20 and POSIX (needed from Phase 2 onward for `fork`/raw sockets),
so it's built under **WSL2 Ubuntu**, not native Windows MSVC/MinGW. From a WSL shell:

```bash
cd "/mnt/c/Users/Samarth Naik/OneDrive/Documents/Distributed Graph Processing engine and network routing simulation/distributed-graph-engine"
```

### Tests (Debug, ASan + UBSan by default)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DPREGEL_SANITIZER=address
cmake --build build -j$(nproc)
./build/pregel_tests
```

`PREGEL_SANITIZER` is `address` (ASan+UBSan, default), `thread` (TSan), or `none`.
ASan/TSan can't coexist in one binary, so data-race checking uses a separate build.

### Thread pool stress test (Phase 2 verification gate: 1,000,000 tasks)

```bash
./build/thread_pool_stress              # ASan+UBSan build, from above

cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DPREGEL_SANITIZER=thread
cmake --build build-tsan --target thread_pool_stress -j$(nproc)
setarch $(uname -m) -R ./build-tsan/thread_pool_stress   # -R: TSan needs ASLR off under WSL2
```

### Phase 2 cluster demo (fork N workers, verify against baseline, clean shutdown)

```bash
./build/pregel_master [num_vertices] [num_workers] [threads_per_worker]
```

### Phase 3 network demo (fork 1 master + N workers over loopback TCP/UDP, inject chaos)

```bash
./build/pregel_net_demo [num_workers] [packet_loss_pct] [max_jitter_ms]
```

### Phase 4/5 distributed BSP demo (partition, run supersteps, verify against baseline)

```bash
./build/pregel_bsp_demo [num_vertices] [num_workers] [checkpoint_interval] [inject_slot] [inject_ms]
```

Omit `inject_slot`/`inject_ms` for a plain run. With them set (and `num_workers` > 5 — see the
Phase 5 notes above on why), the named worker sleeps `inject_ms` per superstep and the agent's
audit-log lines print live as `MIGRATE_BOUNDARY_NODES` decisions fire, e.g.
`./build/pregel_bsp_demo 5000 8 0 1 250`.

### Benchmarks (Release, sanitizers off — they dominate wall-clock time)

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DPREGEL_SANITIZER=none
cmake --build build-release --target pregel_benchmarks -j$(nproc)
./build-release/pregel_benchmarks
```

Writes `benchmark_results.csv` (algorithm, vertices, edges, time_ms) to the current directory.

## Layout

```
include/    graph.hpp, dsu.hpp, min_heap.hpp, graph_generator.hpp,       (Phase 1)
            dijkstra.hpp, bellman_ford.hpp, astar.hpp
            thread_pool.hpp, pmr_arena.hpp, shared_memory.hpp,          (Phase 2)
            shm_graph_view.hpp, ipc_protocol.hpp, worker_main.hpp, cluster.hpp
            protocol.hpp, frame_reader.hpp, tcp_socket.hpp,             (Phase 3)
            udp_socket.hpp, epoll_event_loop.hpp, chaos_network.hpp, net_cluster.hpp
            partitioner.hpp, bsp_protocol.hpp, bsp_worker.hpp, bsp_master.hpp (Phase 4)
            agent_protocol.hpp                                          (Phase 5)
src/        implementations for the above
tests/      Catch2 test suite (test_main.cpp)
benchmarks/ timing harness (benchmark_main.cpp), thread pool stress test
            (thread_pool_stress.cpp)
```

## Notes on this implementation vs. the design docs

- Uses GCC 13's `-fsanitize=address,undefined`/`-fsanitize=thread` rather than Clang's
  sanitizers (no Clang toolchain installed in this WSL environment) — same underlying
  technology, different driver.
- `AdjacencyListGraph` is a true flat CSR structure (offsets + edges arrays), not the
  nested `vector<vector<pair>>` flagged as a gap in `doc_file/implementation.md` Section 8.
- The Phase 2 SIGCHLD handler is deliberately flag-only (sets a flag to fail-fast an
  in-flight IPC read) rather than reaping in the handler — a reaping SIGCHLD handler
  racing against `cluster.cpp`'s explicit per-pid `waitpid()` calls (needed to retrieve
  each worker's exit status) could reap a child out from under that explicit wait. The
  explicit `waitpid()` pass is the actual zombie-prevention mechanism and runs
  unconditionally regardless of whether a worker died early.
- Catch2 (fetched via CMake `FetchContent`) is used as the test framework per
  `implementation.md` Step 1.1, replacing the hand-rolled framework that document's gap
  analysis flagged.
