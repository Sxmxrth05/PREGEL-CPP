# PREGEL-CPP: Distributed Graph Processing Engine & Adaptive Network Routing Simulator

A high-performance, from-scratch distributed graph-processing engine implementing the Pregel/Giraph Bulk Synchronous Parallel (BSP) model in modern C++20 with custom network protocols and an autonomous AI control-plane agent for dynamic failure mitigation and straggler rebalancing. Includes a full-stack MERN telemetry and chaos engineering dashboard.

---

## Architecture Overview

```
                          ┌───────────────────────────┐
                          │   BSP Coordinator Master  │
                          │   (Epoll Loop / TCP+UDP)  │
                          └─────────────┬─────────────┘
                                        │
           ┌────────────────────────────┼────────────────────────────┐
           │ (TCP Wire Protocol)        │ (Shared Memory ShmView)    │ (UDP Telemetry)
           ▼                            ▼                            ▼
┌──────────────────────┐     ┌──────────────────────┐     ┌──────────────────────┐
│     BSP Worker 1     │     │     BSP Worker 2     │     │   AI Control Agent   │
│ (Lock-free Ring Pool)│ ... │ (Lock-free Ring Pool)│     │  (EWMA / Decision)   │
└──────────────────────┘     └──────────────────────┘     └──────────────────────┘
                                        │
                                        ▼ (Live Telemetry & Chaos)
                          ┌───────────────────────────┐
                          │   MERN Dashboard Console  │
                          │  (React 19 + Node.js API) │
                          └───────────────────────────┘
```

---

## Key Subsystems

1. **Algorithmic Core (Phase 1)**: Flat CSR adjacency graphs, custom DSU (path halving + union by rank), indexed binary min-heap, sequential Dijkstra, Bellman-Ford, A*, and Erdős–Rényi / spatial graph generators.
2. **OS Concurrency & IPC (Phase 2)**: Lock-free MPMC ring-buffer `ThreadPool` with cache-line padding, monotonic `MessageArena` (`std::pmr`), POSIX shared memory (`shm_open`/`mmap`) with zero-copy `ShmGraphView`, and multi-process worker clustering.
3. **Network Transport & Wire Protocol (Phase 3)**: Big-endian length-prefixed framing, incremental `FrameReader`, raw POSIX `TcpSocket`/`UdpSocket`, level-triggered `EpollEventLoop`, and application-level `ChaosNetwork` fault injector.
4. **Distributed BSP Engine (Phase 4)**: Hash/range graph partitioning, star-topology superstep synchronization barrier, distributed relaxation engine, and disk checkpointing with automated crash failover.
5. **AI Control-Plane Agent (Phase 5)**: Master-measured EWMA latency telemetry ($\alpha = 0.3$), automated straggler mitigation (`MIGRATE_BOUNDARY_NODES`), buffer congestion backpressure (`REDUCE_BATCH_SIZE`), adaptive checkpoint triggering (`TRIGGER_CHECKPOINT`), and structured JSON audit logging.
6. **MERN Telemetry Dashboard (Phase 6)**: Real-time React 19 + Vite + Tailwind CSS v4 split-horizon console with interactive Cytoscape.js worker graphs, streaming Recharts EWMA charts, and client-side simulation engine.
7. **Benchmarks & Containerization (Phase 7)**: Multi-stage Dockerfiles, `docker-compose.yml`, and benchmark suite demonstrating **2.87x parallel speedup** on 1M-edge graphs.

---

## Directory Structure

```
├── distributed-graph-engine/   # Core C++ Engine & Dashboard
│   ├── include/                # C++20 Header declarations
│   ├── src/                    # Engine implementations
│   ├── tests/                  # Catch2 test suite (80,392 assertions)
│   ├── benchmarks/             # Timing harness & Python benchmark runner
│   ├── dashboard/              # Full-stack telemetry console
│   │   ├── frontend/           # React 19 + Vite + Tailwind v4 UI
│   │   └── backend/            # Express + Socket.IO + MongoDB API
│   ├── Dockerfile              # Engine multi-stage Docker build
│   └── docker-compose.yml      # Local one-command full stack
├── doc_file/                   # Detailed specifications & design architecture
│   ├── prd.md
│   ├── technicalrequirment.md
│   ├── implementation.md
│   ├── backendschema.md
│   └── ui-ux-brief.md
└── PROGRESS.md                 # Implementation history and verification gates
```

---

## Quickstart

### 1. Run the Dashboard (Simulation Mode)
```bash
cd distributed-graph-engine/dashboard/frontend
npm install
npm run dev
```
Open [http://localhost:5173](http://localhost:5173) to explore the interactive Cytoscape graph, live telemetry stream, and chaos injection controls.

### 2. Run with Docker Compose
```bash
cd distributed-graph-engine
docker compose up --build
```
- Dashboard UI: `http://localhost:8080`
- Backend Health: `http://localhost:5000/health`
- MongoDB: `localhost:27017`

### 3. Build & Test C++ Engine (Linux / WSL2)
```bash
cd distributed-graph-engine
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DPREGEL_SANITIZER=address
cmake --build build -j$(nproc)
./build/pregel_tests
```

---

## Verification & Sanitizers

- **ASan + UBSan**: Clean across all 80,392 assertions (50 test cases).
- **ThreadSanitizer (TSan)**: Clean pass on `pregel_tests` and 1,000,000-task `thread_pool_stress` with zero race conditions.
