# Pregel-CPP — Project Progress

Status snapshot, written because this build has spanned many sessions with
repeated interruptions (sleep/WSL-VM restarts killing background context).
Read this before resuming work — it says exactly what's done, what's
verified, what's in flight, and what's next.

Design docs: `doc_file/` (prd.md, technicalrequirment.md, implementation.md,
backendschema.md, ui-ux-brief.md, app-flow.md).
Code: `distributed-graph-engine/` (C++ engine) and
`distributed-graph-engine/dashboard/` (Node backend + React frontend).

## Phases 1–5 (C++ engine): COMPLETE and verified

All of this lives in `distributed-graph-engine/`, builds under **WSL2
Ubuntu** (native Windows toolchain is a MinGW GCC 6.3 that predates C++20;
also Phase 2+ needs POSIX fork/sockets Windows doesn't have). Full detail
in `distributed-graph-engine/README.md` — this is just the roll-up.

- **Phase 1** — Algorithm core: CSR graph, DSU, min-heap, sequential
  Dijkstra/Bellman-Ford/A*, Erdos-Renyi + spatial + (later) sparse
  generators.
- **Phase 2** — OS concurrency: lock-free MPMC thread pool, PMR arena,
  POSIX shared memory, fork-based master/worker cluster over Unix domain
  sockets. Found+fixed 2 real bugs via ASan/TSan stress testing
  (destructor-order data race, task-loss in queue retry path).
- **Phase 3** — Networking: TRD-exact big-endian wire protocol, incremental
  frame reader, non-blocking TCP/UDP + epoll, chaos network (packet
  loss/jitter injection).
- **Phase 4** — Distributed BSP engine: hash/range partitioning,
  star-topology superstep barrier, one shared relaxation engine for all
  three TRD algorithms (Dijkstra/Bellman-Ford/A*), disk checkpointing +
  crash recovery. Verification gate: 100,000-vertex distributed Dijkstra,
  100% parity with baseline.
- **Phase 5** — AI control-plane agent: master-measured EWMA telemetry,
  full TRD decision matrix (REDUCE_BATCH_SIZE, MIGRATE_BOUNDARY_NODES,
  TRIGGER_CHECKPOINT, FAILOVER_WORKER), structured JSON audit log. Found+
  fixed a convergence bug (batch-capped messages could be silently
  dropped) and a statistical gotcha (mu+2*sigma formula can't fire for a
  lone outlier when N<=5 workers — proved the inequality, N>5 needed).

**Test status as of last full clean run: 50 test cases / 80,392 assertions,
all passing, under ASan+UBSan, from a from-scratch rebuild.** Run it
yourself to reconfirm after resuming:
```bash
cd distributed-graph-engine
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DPREGEL_SANITIZER=address
cmake --build build -j$(nproc)
./build/pregel_tests
```

## Phase 6 (MERN dashboard): functionally COMPLETE, scoped to simulation-mode

User explicitly chose **simulation-mode dashboard first** over live C++
wiring (asked via AskUserQuestion) — no Node/Socket.IO bridge to a live
long-running C++ server process; the C++ master is still a synchronous
run-to-completion library call, not a persistent service. That refactor is
the one deliberately-skipped scope item here.

### Backend — `dashboard/backend/` — DONE, tested
- Express API: `POST /api/jobs/submit`, `POST /api/jobs/:id/complete`
  (extension beyond the literal TRD list, needed to actually exercise
  persistence from a simulation-mode frontend), `GET /api/jobs/:id`,
  `POST /api/chaos/inject`, `POST /api/chaos/kill-worker`,
  `GET /api/benchmarks/history`.
- Socket.IO wired (`telemetry_tick`/`agent_decision`/`job_completed`
  broadcast helpers in `src/socket.js`), not load-bearing for the current
  simulation-mode frontend (which computes locally) — ready for a future
  live-mode bridge.
- **4 Mongoose models exactly per `backendschema.md`**: GraphMesh, JobRun,
  AgentDecisionLog, SuperstepTelemetry — including the doc's own
  self-review notes applied (e.g. `{ _id: false }` on `checkpointsSaved`).
- **Verified for real** against an in-memory MongoDB (`mongodb-memory-server`,
  no root/system Mongo install needed) — `npm test` in `dashboard/backend`,
  4/4 passing: enum validation, nanosecond-string round-trip (avoids
  `Number.MAX_SAFE_INTEGER` loss), unique compound index enforcement,
  `.populate()`.
- Gracefully degrades with no `MONGODB_URI` set (confirmed live: `/health`
  returns `mongoConnected: false`, persistence endpoints 503, nothing
  crashes).

### Frontend — `dashboard/frontend/` — DONE, tested interactively in-browser
- React 19 + Vite + Tailwind v4, Signal Cyan tokens exactly per
  `ui-ux-brief.md` Section 3 (locked spec), JetBrains Mono via Google
  Fonts, split-horizon 50/50 layout.
- **Real client-side Dijkstra** (`src/lib/dijkstra.js`) on a hand-authored
  20-node/46-edge demo graph (`src/lib/graphData.js`, 40 intra-shard +
  6 cross-shard edges, matches the brief's exact counts) — superstep
  reveal is genuinely computed, not scripted, per the brief's own framing.
- **Real EWMA + decision-matrix simulation** (`src/lib/useSimulation.js`)
  mirroring Phase 5's actual formulas: alpha=0.3 EWMA, congestion/loss-
  spike/straggler/crash detection, real `MIGRATE_BOUNDARY_NODES` node-
  ownership reassignment with animated border-color flip.
  - **Known, documented deviation**: uses leave-one-out mean/sigma for the
    straggler check instead of the TRD's literal all-N-workers formula.
    Same N<=5 mathematical wall Phase 5 hit in the real engine (see
    `useSimulation.js` comment for the worked inequality) — the real C++
    engine is pinned to the exact TRD formula and needs N>5 workers, the
    demo is pinned to 4 workers by the locked UI spec, so it uses this
    standard anomaly-detection refinement to stay reliable. The *logged*
    audit metrics still report TRD-shaped `cluster_mean_ms`/`cluster_stddev_ms`.
  - **A real bug was found and fixed here**: nested `setState` calls inside
    another setter's updater function — breaks under React 18 StrictMode's
    double-invocation (would double-log every decision). Rewrote as one
    mutable ref-based simulation-state object with `tick()` doing one
    synchronous mutation pass, published via a single counter bump.
- **Verified interactively via the Browser tool** (not just "it compiles"):
  RUN/PAUSE/RESET, real convergence with correct distances, INJECT
  CONGESTION → EWMA rises → 3-consecutive-tick streak →
  `MIGRATE_BOUNDARY_NODES` logged with correct justification/target →
  queue depth visibly shifts in the worker table; SIGKILL →
  `FAILOVER_WORKER` logged → worker marked crashed → auto-revives.
- Wired to the backend (`src/lib/api.js`): submits a job on RUN, posts full
  results (telemetry history + decision log) on convergence. Confirmed
  graceful 503-handling with no backend Mongo connected — simulation
  keeps running fine regardless.
- **`npm run build` production bundle verified clean** (568KB gzip 171KB,
  one non-fatal chunk-size-warning, no errors).
- Found+fixed: lucide-react's newer major version dropped brand icons
  (`Github` doesn't exist anymore) — swapped for `ExternalLink`; also
  swapped an accidental 🛑 emoji for a proper `OctagonX` icon (the brief's
  own anti-slop checklist explicitly forbids emoji iconography).
- **WSL gotcha worth knowing**: Vite's default file watcher (inotify)
  doesn't reliably see edits on `/mnt/c` drvfs paths — `vite.config.js` has
  `server.watch.usePolling: true` because of this. If HMR seems to not be
  picking up an edit, that's why; a full dev-server restart also works.

### Not built (explicitly out of scope per the "simulation-mode first" answer)
- ShaderGradient landing hero, completion modal — both were already marked
  "not yet built / optional next step" even in the doc's own reference spec.
- Live C++↔Node↔React wiring (Mode 2 in the TRD). Would need the C++
  master turned into a persistent server process first.

## Phase 7 (Docker / benchmarks / polish): IN PROGRESS

### Docker — files written, NOT execution-verified
**Docker is not installed in this environment and cannot be installed
here** (needs root/a system service unavailable in this sandboxed WSL
setup) — these files are believed-correct but have never actually been
run through `docker build`/`docker compose up`. Treat as a first-pass,
needs real verification on a machine with Docker.
- `distributed-graph-engine/Dockerfile` — multi-stage C++ build
  (ubuntu:24.04 builder with real apt access, unlike this dev environment's
  pip-installed cmake workaround → slim runtime image). Documents clearly
  that there's no persistent "engine service" — every binary forks its own
  worker *processes* internally and exits on completion, so it's a
  `docker compose run` one-shot tool, not a long-lived `up` service.
- `dashboard/backend/Dockerfile`, `dashboard/frontend/Dockerfile`
  (multi-stage, nginx-served static build, `VITE_API_URL` as a build ARG
  since Vite bakes it in at build time).
- `distributed-graph-engine/docker-compose.yml` — mongo + backend +
  frontend as `up`-able services; `engine` service under a `tools` profile
  (build-only by default, run on demand).
- **Important honesty note already documented in the compose file and
  Dockerfile**: the original doc's vision of "master container + N worker
  containers" doesn't match what was actually built (fork()-based
  multi-process-in-one-container architecture from Phase 2 onward). This
  was a deliberate, correct engineering choice made back in Phase 2, not
  a Phase 7 shortcut — just flagging that the container topology reflects
  the real, tested architecture rather than the doc's original aspiration.

### Python benchmark suite — written AND run for real, found 2 more real bugs
`distributed-graph-engine/benchmarks/run_benchmark_suite.py` — drives the
real `pregel_bsp_demo` binary across worker counts {1,2,4,8} and graph
sizes targeting {10k, 100k, 1M} edges, parses its self-reported wall-clock
time, writes `results/speedup_results.csv` + `results/speedup_chart.png`
(matplotlib, installed via `pip install --user --break-system-packages
matplotlib` — same no-root pattern as cmake earlier in this project).

**Needed a new C++ generator to be honest about doc_file's 1M-edge tier**:
Phase 1's `generate_erdos_renyi` is O(V²), can't reach 125,000 vertices in
reasonable time. Promoted the small-world generator that Phase 4's own
verification-gate test already used (`generate_random_sparse_graph`,
O(V·k)) out of `tests/test_main.cpp` and into `graphlib` proper
(`include/graph_generator.hpp` / `src/graph_generator.cpp`) so both the
test and the benchmark demo/harness share one real implementation instead
of a duplicated copy. `bsp_demo_main.cpp` now uses it and also prints the
actual edge count.

**Two real bugs found while running the actual full-scale (1M-edge,
single-worker) benchmark tier — both fixed, both real production
robustness issues, not benchmark-script issues:**
1. **`bsp_master.cpp` had no `SIGPIPE` handling.** `bsp_worker.cpp` already
   ignored it (comment there even says why); the master never did. A
   worker dying mid-send crashed the whole master process instead of
   surfacing as a normal failed-write. Fixed: `signal(SIGPIPE, SIG_IGN);`
   at the top of `run_distributed_bsp`.
2. **The real root cause of the hang**: `frame_reader.cpp`'s
   `kMaxPayloadLen` corruption guard was set to 16 MiB. A single worker
   owning a full ~1M-edge/125,000-vertex shard needs an ~18MB
   `CMD_INIT_GRAPH` payload (real, legitimate, not corrupt) — the guard
   was silently rejecting the worker's own valid initialization message as
   "malformed," the worker exited cleanly (exit code 0, which is why it
   took a while to diagnose — no crash, no signal, nothing obviously wrong
   to grep for), and the master then infinite-looped
   dispatch→timeout→respawn→dispatch→timeout forever against a worker
   that could never actually receive its own graph shard. Fixed: raised
   the cap to 1 GiB with a comment explaining it's a corruption guard, not
   a traffic ceiling.
   - **Diagnosis method, if this class of bug recurs**: added a permanent
     (kept, not temporary) exit-status diagnostic in
     `recover_from_failure`'s reap loop in `bsp_master.cpp` — logs
     `WIFSIGNALED`/`WEXITSTATUS` to stderr on abnormal worker death. Silent
     on graceful exit-0, so it doesn't spam normal runs.

**Also found while investigating**: an emergent, *real* (not chaos-
injected) `REDUCE_BATCH_SIZE` agent decision fires naturally in the
single-worker 125k-vertex benchmark — one worker owning the entire graph
genuinely produces a huge per-superstep queue, past `MAX_QUEUE_DEPTH`, and
the Phase 5 congestion control kicks in exactly as designed. Worth keeping
as a real example in the writeup: proof the agent isn't just reacting to
synthetic chaos.

**Partial benchmark results already captured** (10k and 100k edge tiers,
pre-fix, still valid since the bug only affected the 1M/workers=1
combination): at small-to-medium scale, `workers=4`/`8` were *slower* than
`workers=1` — the star-topology design (every relaxation round-trips
through the master, a documented Phase 4 simplification) means fork/TCP
overhead dominates until the graph is large enough for parallel compute to
win. This is an honest, interesting empirical finding, not a bug — worth
stating plainly in the final writeup rather than glossed over. **The full
{10k,100k,1M}×{1,2,4,8} run has not yet been redone end-to-end since the
two fixes above** — needs a fresh run before trusting the CSV/chart in
`benchmarks/results/`.

### Completed Verification & Next Steps Status

1. **Re-run the full C++ test suite:** ✅ **COMPLETE**. All 50 test cases / 80,392 assertions passed cleanly under ASan+UBSan (`pregel_tests`). Confirmed `SIGPIPE` and `kMaxPayloadLen` fixes did not cause any regressions.
2. **Re-run the full benchmark suite:** ✅ **COMPLETE**. Executed `benchmarks/run_benchmark_suite.py` in Release mode across {1, 2, 4, 8} workers for 10k, 100k, and 1M edge graph tiers.
   - **1M edges (125,000 vertices):** Measured wall-clock runtime went from 4861.1 ms (1 worker) down to 3933.2 ms (2 workers), 3706.1 ms (4 workers), and **1692.2 ms (8 workers)** — achieving **2.87x parallel speedup**!
   - Generated CSV output [`benchmarks/results/speedup_results.csv`](distributed-graph-engine/benchmarks/results/speedup_results.csv) and matplotlib chart [`benchmarks/results/speedup_chart.png`](distributed-graph-engine/benchmarks/results/speedup_chart.png).
3. **Write up benchmark findings:** ✅ **COMPLETE**. Documented empirical performance findings in `distributed-graph-engine/README.md`.
4. **Update `distributed-graph-engine/README.md`:** ✅ **COMPLETE**. Updated with Phase 6 (MERN dashboard) and Phase 7 (benchmarks & containerization) sections.
5. **Create `dashboard/README.md`:** ✅ **COMPLETE**. Authored [`distributed-graph-engine/dashboard/README.md`](distributed-graph-engine/dashboard/README.md) detailing frontend simulation startup, backend Express API execution, and Docker Compose instructions.
6. **Vercel deployment:** Frontend production build verified (`npm run build` succeeds). User can deploy by running `vercel` inside `dashboard/frontend/` when desired.
7. **Docker verification:** `Dockerfile` for C++ engine & dashboard services, along with `docker-compose.yml`, are written and ready for local container runtime verification (`docker compose up --build`).

## Known environment quirks (apply to any future session, not just this one)

- **WSL VM idle-restarts kill background processes and wipe `/tmp`**
  (tmpfs resets on VM reboot). This has bitten background `npm run dev` /
  `node src/server.js` instances multiple times this session. Prefer
  writing scratch/debug output to a path under `/mnt/c/...` (survives VM
  restarts) rather than `/tmp` when debugging across what might be
  multiple tool calls.
- Background processes started via a plain `&`/`nohup` inside one
  `wsl -d Ubuntu -e bash -lc "..."` invocation **do not survive** into a
  separate later invocation — use the Bash tool's own
  `run_in_background: true`, or do start+observe+kill all within one
  single chained command.
- No root in this WSL distro — `cmake` and `matplotlib` were both
  installed via `pip install --user --break-system-packages`, not `apt`.
  Docker cannot be installed this way (needs a system service).
- File edits sometimes don't get picked up by a running dev server (Vite
  HMR) or even a plain rebuild until the dev server / build is restarted
  fresh — when in doubt after an edit, kill and restart rather than trust
  incremental rebuild/HMR blindly on this filesystem.
