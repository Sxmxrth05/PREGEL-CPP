# Implementation Plan — Pregel-CPP

## Distributed Graph Processing Engine & Adaptive Network Routing Simulator

An incremental, 7-phase implementation plan structured to ensure every layer is tested and verified before moving to the next.

> **Status note:** this supersedes the phase breakdown in `prd.md` (Section 6) as the canonical technical implementation plan going forward — it's more granular (step-level, with explicit verification gates) and restructures the ordering slightly: fault tolerance is folded into Phase 4 (Step 4.4) rather than standing alone, and the AI control-plane (PRD Phase 6) is split into its own Phase 5 with the MERN/frontend work moved to Phase 6. Functionally equivalent scope, better sequencing. Worth updating `prd.md`'s Section 6/12 to point here rather than maintaining two competing phase lists. See Section 8 below for how the current codebase actually measures up against this plan's Phase 1–2 bar — there are real gaps worth knowing about before starting Phase 3.

---

### Phase 1: Algorithmic Core & Single-Node Baseline

**Goal:** Establish clean C++ data structures and ground-truth sequential algorithms for verification.

* **Step 1.1 — Workspace & Build Setup:**
  * Configure CMake targeting C++20 with LLVM sanitizers (`-fsanitize=address,undefined`).
  * Set up GoogleTest or Catch2 under `tests/`.
* **Step 1.2 — Core DSA Implementations:**
  * Build memory-compact Adjacency List (`include/dsa/adjacency_list.hpp`) using contiguous vectors.
  * Implement Min-Heap / Priority Queue and Disjoint Set Union (DSU with path compression and rank optimization).
* **Step 1.3 — Baseline Sequential Algorithms:**
  * Implement standard single-node Dijkstra, Bellman-Ford, and A* Search.
* **Verification Gate:**
  * Run unit tests on synthetic Erdős–Rényi graphs (10⁴ vertices); verify distance outputs and halting correctness.

---

### Phase 2: OS Concurrency & Low-Level Memory Engine

**Goal:** Build the worker threading architecture and eliminate heap allocations.

* **Step 2.1 — Thread Pool Executor:**
  * Implement a thread pool (`include/worker/thread_pool.hpp`) using `std::jthread` and atomic ring-buffer task queues padded to 64 bytes.
  * Add core pinning via `pthread_setaffinity_np` for predictable latency.
* **Step 2.2 — PMR Arena Allocator:**
  * Wrap `std::pmr::monotonic_buffer_resource` for message queue batching.
  * Implement an O(1) release mechanism triggered after every compute pass.
* **Step 2.3 — Process Management & Signal Handling:**
  * Implement clean POSIX signal handlers (`SIGINT`, `SIGTERM`, `SIGCHLD`) to prevent zombie worker processes.
* **Verification Gate:**
  * Stress-test thread pool with 10⁶ tasks under AddressSanitizer (`ASan`) and ThreadSanitizer (`TSan`) to ensure zero memory leaks and data races.

---

### Phase 3: Networking Transport & Wire Protocol

**Goal:** Build raw TCP/UDP socket communication without external networking libraries.

* **Step 3.1 — Binary Protocol Packing:**
  * Implement `include/common/protocol.hpp` with explicit big-endian serialization (`htons`, `htonl`, `htonll`).
* **Step 3.2 — Non-Blocking TCP Event Loop:**
  * Implement `include/net/tcp_socket.hpp` and `epoll_event_loop.hpp` for the Master coordinator.
  * Build message framing logic (length-prefixed message reader).
* **Step 3.3 — Out-of-Band UDP Telemetry & Chaos Interceptor:**
  * Build UDP heartbeat socket emitting telemetry packets every 20ms.
  * Implement `include/net/chaos_network.hpp` to inject configurable drops (0–30%) and latency jitter (10–500ms).
* **Verification Gate:**
  * Spawn 1 Master and 4 Worker processes over local loopback; verify TCP packet delivery and UDP loss counters under injected chaos.

---

### Phase 4: Distributed BSP Engine & Partitioning

**Goal:** Execute parallel Pregel-style supersteps across worker processes.

* **Step 4.1 — Graph Sharding:**
  * Implement 1D Hash Partitioning (hash(v) mod N) and contiguous Range Partitioning in `include/master/partitioner.hpp`.
* **Step 4.2 — Superstep Synchronization Barrier:**
  * Implement the state machine: `COMPUTE_LOCAL` → `BULK_MESSAGE_EMIT` → `BARRIER_WAIT` → `HALT_CHECK`.
* **Step 4.3 — Distributed Shortest-Path Adaptations:**
  * Port Dijkstra (Delta-Stepping), Bellman-Ford, and A* to vertex-centric message-passing routines.
* **Step 4.4 — State Checkpointing & Crash Recovery:**
  * Implement disk-backed vertex distance serialization every M supersteps.
  * Add failover logic: if a worker drops off the UDP heartbeat, roll back to checkpoint K×M and resume.
* **Verification Gate:**
  * Run distributed Dijkstra across 4 workers on a 10⁵-node graph; verify output matches Phase 1 baseline with 100% numerical parity.

---

### Phase 5: Deterministic AI Control-Plane Engine

**Goal:** Implement real-time telemetry tracking and deterministic partition rebalancing.

* **Step 5.1 — EWMA Telemetry Collector:**
  * Implement moving average smoothing (α = 0.3) inside Master for per-worker P95 latency and queue depths.
* **Step 5.2 — Decision Policy Engine:**
  * Code the deterministic decision matrix (`REDUCE_BATCH_SIZE`, `MIGRATE_BOUNDARY_NODES`, `TRIGGER_CHECKPOINT`, `FAILOVER_WORKER`).
* **Step 5.3 — Dynamic Boundary Shifter:**
  * Implement frontier vertex boundary migration: dynamically reassign border adjacency lists between workers before barrier release.
* **Step 5.4 — Structured JSON Audit Logger:**
  * Add structured logging to output timestamped justifications for every action taken.
* **Verification Gate:**
  * Inject 250ms latency into Worker 2; verify the AI agent logs `MIGRATE_BOUNDARY_NODES` and shifts border nodes to Worker 3, showing runtime improvement over unmanaged BSP.

---

### Phase 6: MERN Backend Bridge & Frontend Console

**Goal:** Provide an interactive dual-pane dashboard and API orchestrator.

* **Step 6.1 — Node.js IPC Bridge & API:**
  * Build Express API routes for job submissions and chaos triggers.
  * Connect Node.js to C++ Master via local TCP socket (Port 9001) and broadcast telemetry over `Socket.IO`.
* **Step 6.2 — MongoDB Persistence Layer:**
  * Implement schemas for `GraphMesh`, `JobRun`, `AgentDecisionLog`, and `SuperstepTelemetry` — see `backendschema.md`.
* **Step 6.3 — React Split-Horizon Frontend:**
  * Left pane: SVG/Cytoscape.js interactive graph canvas with node colors tied to Worker IDs.
  * Right pane: Real-time Recharts latency curves and terminal-style JSON audit stream.
  * A working Signal Cyan version of this pane layout is already built as a self-contained, backend-free simulation — see `pregel-cpp-console.jsx`. This step is about wiring that same visual layer to the real C++ Master over the Node bridge instead of its internal mock simulation loop.
* **Step 6.4 — Dual-Mode Implementation:**
  * Add fallback simulation/replay mode for the public web demo on Vercel when no local C++ backend is detected.
* **Verification Gate:**
  * Verify real-time slider adjustments on the frontend instantly reflect on the telemetry charts and trigger visible node border recoloring.

---

### Phase 7: Benchmarking, Containerization & Portfolio Polish

**Goal:** Package the repository for one-command local execution and complete the project write-up.

* **Step 7.1 — Docker Orchestration:**
  * Author multi-stage `Dockerfile` (compiling C++ binaries in builder stage) and `docker-compose.yml` (Master, 4 Workers, Node.js, MongoDB).
* **Step 7.2 — Automated Benchmark Suite:**
  * Write Python benchmarking harness to test 1, 2, 4, 8 workers across 10k, 100k, and 1M edge graphs; generate speedup charts.
* **Step 7.3 — Deployment & Documentation:**
  * Deploy static React app to Vercel (free demo link for resume).
  * Write comprehensive README with architecture diagrams, wire protocol specs, and one-line setup instructions (`docker compose up --build`).

---

## 8. Gap Analysis — Current Build vs. This Plan (Phase 1–2)

`prd.md` currently marks Phase 1 and Phase 2 as complete, based on the simpler spec they were originally built against. This document sets a meaningfully higher bar for those same two phases (C++20, sanitizer-instrumented CI, lock-free structures, PMR, core affinity, signal handling). Checked against the actual code in `distributed-graph-engine/`, here's where it stands — worth knowing before treating Phase 1–2 as "done" against *this* spec and moving straight to Phase 3:

| Step | This plan calls for | What's actually built | Status |
|---|---|---|---|
| 1.1 | C++20, ASan/UBSan build flags, GoogleTest/Catch2 | `CMAKE_CXX_STANDARD 17`; no sanitizer flags in `CMakeLists.txt`; custom hand-rolled `tests/test_framework.hpp` (no external test framework) | ⚠️ Partial — works, but not to this spec |
| 1.2 | Memory-compact adjacency list using contiguous vectors | `AdjacencyListGraph` is `vector<vector<pair<int,double>>>` — not a flattened/contiguous CSR structure. (A true flat CSR layout *does* exist, but only in Phase 2's `shm_graph_view.hpp`, built for shared-memory serialization, not as the primary in-process graph representation) | ⚠️ Partial |
| 1.2 | Min-heap, DSU | Both implemented (`min_heap.hpp`, `dsu.hpp`), path compression + union by rank present | ✅ Done |
| 1.3 | Sequential Dijkstra/Bellman-Ford/A* | All three implemented and tested (26 assertions passing at Phase 1 close) | ✅ Done |
| 1 verification gate | 10⁴-vertex correctness test | Benchmarked up to 20,000 vertices; correctness verified via unit tests, not specifically against a 10⁴-vertex Erdős–Rényi generator | ⚠️ Partial — spirit satisfied, not the exact test |
| 2.1 | `std::jthread`, atomic ring-buffer queue, 64-byte padding | `ThreadPool` uses `std::thread` + `std::mutex`/`std::condition_variable` + `std::queue` — a standard blocking thread pool, not lock-free, no cache-line padding, no `jthread` | ❌ Not done |
| 2.1 | Core pinning (`pthread_setaffinity_np`) | Not implemented — no core affinity anywhere in `master_main.cpp`/`worker_main.hpp` | ❌ Not done |
| 2.2 | PMR monotonic arena for message batching | `shared_memory.hpp` is a raw `shm_open`/`mmap` RAII wrapper — real, working zero-copy shared memory, but not a PMR allocator, and no arena-based O(1) release cycle | ❌ Not done |
| 2.3 | `SIGINT`/`SIGTERM`/`SIGCHLD` handlers | No signal handlers registered. Current shutdown path is a clean one (explicit `kShutdown` IPC message + `waitpid`), which works for the demo's own control flow, but doesn't handle the master itself being interrupted (Ctrl+C) or reap children outside that flow | ❌ Not done |
| 2 verification gate | 10⁶-task ASan/TSan stress test | Never run under a sanitizer at all (build doesn't compile with sanitizer flags yet); tested functionally to ~200 concurrent Dijkstra tasks across 4 workers, not stress-tested to 10⁶ | ❌ Not done |

**Read on this:** Phase 1 is close — the two gaps (test framework choice, CSR-vs-nested-vector representation) are stylistic/structural, not correctness gaps, and would be a fairly small refactor if you want to hit this exact spec. Phase 2 is the bigger gap — the current implementation is a **correct, working, but conventional** thread pool + shared memory design, not the lock-free/PMR/core-pinned version this plan describes. That's a real engineering step up, not a polish pass, and it's worth deciding deliberately: either (a) treat what's built as "Phase 2, v1" and layer the jthread/PMR/affinity/signal-handling work in as a dedicated pass before Phase 3, or (b) accept the current implementation as sufficient for the resume/portfolio bar and note the more advanced techniques as a documented stretch goal rather than a blocker. Either is defensible — just don't let `prd.md`'s "✅ Complete" quietly imply this stricter spec was met when it wasn't.
