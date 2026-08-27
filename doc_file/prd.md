# Distributed Graph Processing Engine & Network Routing Simulator
### A Pregel/Giraph-inspired system for parallel graph computation with adaptive AI routing

---

## 1. Project Summary

A from-scratch distributed system that partitions large graphs (social networks, road networks) across multiple worker processes, computes shortest-path and traversal algorithms in parallel using a Bulk Synchronous Parallel (BSP) model, and dynamically re-routes work when the network degrades — decided by a lightweight AI control-plane agent. The project is built to demonstrate depth across four CS pillars at once: **Operating Systems, Computer Networks, DSA, and Design & Analysis of Algorithms**, glued together with a modern **agentic AI** layer.

**One-line pitch (for resume/interviews):**
> "Built a fault-tolerant distributed graph-processing engine (Pregel-style BSP model) in C++, with custom TCP/UDP messaging, process-pool workers, and an AI agent that dynamically reroutes tasks under simulated network congestion — benchmarked Dijkstra, Bellman-Ford, and A* across partitioned graphs of 1M+ edges."

---

## 2. Objectives

1. **Correctness** — implement a working BSP-style distributed graph engine that produces identical results to a single-machine baseline.
2. **Performance** — demonstrate measurable speedup from parallelization and quantify the overhead of coordination/messaging.
3. **Resilience** — survive worker crashes and packet loss without corrupting results (fault tolerance, checkpointing).
4. **Algorithmic rigor** — implement and benchmark 3 shortest-path algorithms under identical conditions, with a written analysis of time/space complexity vs. observed performance.
5. **Systems depth** — show real OS and networking mechanics (not just library calls): manual process/thread management, raw sockets, custom wire protocol, heartbeats.
6. **Agentic extension** — show applied AI: a policy-driven agent that observes system telemetry and takes real control actions (not just a chatbot bolted on).
7. **Portfolio-readiness** — ship a documented, testable, benchmarked repo with graphs/plots suitable for a resume link, blog post, and interview walkthrough.

---

## 3. System Architecture

### 3.1 High-level components
- **Client / CLI** — submits a graph + algorithm + config, and displays results/metrics.
- **Master / Coordinator Node** — owns graph partitioning, superstep synchronization (BSP barrier), global task scheduling, and failure detection.
- **Worker Nodes (N processes)** — each owns a shard of the graph in memory (adjacency list), runs a local thread pool to process vertices in parallel, and exchanges messages with other workers each superstep.
- **Message Bus** — TCP for reliable control-plane traffic (task assignment, barrier sync, checkpoints); UDP for high-frequency, loss-tolerant telemetry (heartbeats, latency pings) — mirroring real systems like Kafka (control) vs. gRPC health checks vs. custom UDP gossip.
- **AI Control-Plane Agent** — subscribes to live latency/loss telemetry, detects congestion or partition risk, and issues re-routing/re-partitioning decisions back to the master.
- **Fault Detector** — heartbeat-based liveness checks, timeout-based suspicion, and partition-tolerant recovery (checkpoint/replay from last superstep).

### 3.2 Execution model — Bulk Synchronous Parallel (Pregel-style)
Each computation proceeds in **supersteps**:
1. Every worker processes its local vertices in parallel (thread pool).
2. Vertices emit messages to neighbors (possibly on other workers).
3. All workers synchronize at a **barrier** — no one proceeds to superstep N+1 until all messages from N are delivered.
4. Master checks a global "all vertices voted to halt" condition to terminate.

This is the same model Google Pregel and Apache Giraph use for things like PageRank and shortest paths at web scale.

### 3.3 Data flow
Client → Master (submits job) → Master partitions graph & assigns shards → Workers execute BSP supersteps, exchanging messages over the bus → Workers stream latency telemetry → AI agent detects congestion → AI agent issues rerouting policy back to Master → Master rebalances partitions/tasks for the next superstep.

### 3.4 Fault tolerance design
- Heartbeats every N ms over UDP; missed K heartbeats → worker marked "suspect" → master reassigns its partition from the last checkpoint.
- Periodic checkpointing of vertex state to disk (or in-memory replica) every M supersteps.
- Simulated packet loss / partition injection for testing (a "chaos" mode).

---

## 4. Feature Set

### A. Operating Systems layer
- Multi-process worker architecture using OS-level `fork` (process spawning).
- Inter-process communication via sockets (primary) and shared memory (for handing workers a graph shard without copying it).
- Custom thread pool executor per worker for parallel vertex processing (bounded queue, work-stealing optional).
- Graceful shutdown, signal handling, and zombie-process cleanup.

### B. Computer Networks layer
- Custom lightweight wire protocol over TCP (length-prefixed framing + message type + payload) for control messages.
- UDP-based heartbeat/telemetry channel with sequence numbers to detect loss.
- Simulated network conditions: configurable packet loss %, latency jitter, and partition events (for testing fault tolerance realistically without needing real distributed hardware).
- Basic reliability layer on top of UDP where needed (ACK + retransmit for critical control messages, "best-effort" for telemetry).

### C. DSA layer
- Adjacency list (primary) and adjacency matrix (comparison/benchmark) graph representations.
- Min-heap-based priority queue for Dijkstra.
- Disjoint Set Union (Union-Find with path compression + union by rank) for connectivity/MST-adjacent features and partition merge detection.
- Graph partitioning structures (hash-based and range-based partitioning of vertices across workers).

### D. DAA layer
- **Dijkstra's algorithm** (single-source shortest path, non-negative weights) — binary heap implementation, O((V+E) log V).
- **Bellman-Ford** — handles negative weights, detects negative cycles, O(VE); used as the correctness baseline and for comparison under dynamic edge-weight changes.
- **A\* Search** — heuristic-guided shortest path for spatial graphs (e.g., road networks) with an admissible heuristic (Euclidean/Haversine distance).
- Distributed adaptations of each (e.g., a Pregel-style "distributed Dijkstra"/delta-stepping variant) since naive Dijkstra doesn't parallelize cleanly across machines.
- Benchmark harness: same graph, same source/destination, across all three algorithms — measure wall-clock time, messages exchanged, memory footprint, and superstep count.

### E. Agentic AI extension
- Telemetry collector feeding a lightweight decision agent (rule-based policy first, RL-based policy as a stretch goal).
- Policy decisions: "reroute task batch from Worker X to Worker Y", "reduce partition size for congested worker", "trigger early checkpoint before suspected failure".
- Explainable decisions: agent logs *why* it acted (e.g., "Worker 2 p95 latency exceeded 300ms threshold for 3 consecutive windows").
- Optional: expose the agent's decisions via a small dashboard so you can visually demo "inject congestion → watch the agent reroute live" — this is a great interview demo moment.

---

## 5. Tools & Technology Choices

| Layer | Choice | Why |
|---|---|---|
| Core language | **C++17** | Best OS/networking depth (raw sockets, POSIX threads, `fork`, `mmap`), and the language the author already solves DSA problems in — fastest path to a working system. |
| Build system | CMake | Standard, cross-platform, works cleanly with a static `graphlib` + multiple executables. |
| Messaging | Raw TCP/UDP sockets (POSIX `<sys/socket.h>`) | Avoid pulling in gRPC/Kafka — building the protocol yourself is the whole point of the OS/Networks learning objective. |
| IPC (single-host) | Unix domain sockets (`socketpair`) + POSIX shared memory (`shm_open`/`mmap`) | Real OS-level IPC and zero-copy graph sharing between master and workers. |
| Graph storage | In-memory adjacency list; CSR (Compressed Sparse Row) format for shared-memory transfer | CSR is what makes a graph a flat, pointer-free blob that can be `mmap`'d into another process's address space. |
| Benchmarking | Custom C++ timing harness + CSV output | You'll want latency, throughput, and speedup-vs-worker-count charts for your writeup. |
| AI agent | Rule-based policy engine → optional learned policy as a stretch goal | Start deterministic and explainable; add ML only once the core system is debuggable. |
| Testing | Custom lightweight test framework (no external deps) + chaos-injection test suite | Proves both correctness and the "fault tolerance" claim with evidence, not just words. |
| Visualization | A small web dashboard (later phase) | Lets you visually demo partitioning, message flow, and agent decisions live — huge for interviews. |
| Version control / CI | Git + GitHub Actions | Automated test runs on every push; put a green build badge on the README. |
| Containerization | Docker Compose (spin up N worker containers + 1 master) | Makes "distributed" actually distributed rather than simulated in one process, once networking (Phase 3) exists. |

---

## 6. Timeline (12 Weeks, ~8–10 hrs/week)

### Phase 1 — Foundations (Weeks 1–2) ✅ Complete
- Set up repo, project structure.
- Implement graph data structures: adjacency list/matrix, DSU, min-heap.
- Implement single-machine (non-distributed) Dijkstra, Bellman-Ford, A* with unit tests.
- **Deliverable:** working single-node graph algorithm library with test coverage and complexity benchmarks.

### Phase 2 — OS & Concurrency Core (Weeks 3–4) ✅ Complete
- Build the worker process model: spawn N worker processes (`fork`), set up shared memory / IPC channel to master.
- Implement a thread pool executor inside each worker for parallel vertex processing.
- **Deliverable:** master can spawn and shut down N workers cleanly; workers process a graph shard using a thread pool.

### Phase 3 — Networking Layer (Weeks 5–6)
- Design and implement the custom TCP wire protocol (framing, message types, serialization) — replacing the Phase 2 Unix-domain-socket IPC.
- Implement UDP heartbeat/telemetry channel with sequence-number-based loss detection.
- Build the network simulator (inject latency/loss/partitions).
- **Deliverable:** workers and master communicate over real sockets; you can demo packet loss and see it detected.

### Phase 4 — Distributed BSP Engine (Weeks 7–8)
- Implement graph partitioning (hash-based first, range-based as an option).
- Implement the superstep/barrier synchronization model (Pregel-style).
- Port Dijkstra/Bellman-Ford/A* to the distributed BSP model (message-passing versions).
- **Deliverable:** end-to-end distributed shortest-path computation across N worker processes producing correct results.

### Phase 5 — Fault Tolerance (Week 9)
- Implement heartbeat-based failure detection and checkpointing.
- Test recovery under simulated worker crash and network partition (chaos test suite).
- **Deliverable:** system survives a killed worker mid-computation and still returns correct results.

### Phase 6 — Agentic AI Control Plane (Weeks 10–11)
- Build the telemetry pipeline (latency/loss metrics streamed to the agent).
- Implement the rule-based policy agent (congestion detection → rerouting decisions).
- (Stretch) Swap in a learned/adaptive policy.
- Build the live dashboard to visualize partitioning, message flow, and agent decisions.
- **Deliverable:** demo where injected congestion visibly triggers a rerouting decision and measurably improves completion time vs. no-agent baseline.

### Phase 7 — Benchmarking, Polish & Writeup (Week 12)
- Run full benchmark suite: Dijkstra vs. Bellman-Ford vs. A*, single-node vs. distributed, with-agent vs. without-agent, across varying worker counts and graph sizes (10K, 100K, 1M+ edges).
- Produce charts: speedup vs. worker count, latency distribution, algorithm comparison, agent impact.
- Write README, architecture doc, and a short technical blog post.
- **Deliverable:** polished GitHub repo + written report + resume bullet points, ready to link and discuss in interviews.

---

## 7. Evaluation Plan (how you'll prove it works)

| Claim | How you prove it |
|---|---|
| "Distributed engine gives real speedup" | Benchmark wall-clock time vs. worker count (1, 2, 4, 8 workers) on the same graph; plot speedup curve. |
| "Fault-tolerant" | Kill a worker mid-run in a scripted test; show correct final result + recovery time. |
| "Handles network degradation" | Inject X% packet loss / latency spikes; show completion time with vs. without the AI agent's rerouting. |
| "Algorithmic rigor" | Table comparing Dijkstra/Bellman-Ford/A* on time complexity, messages exchanged, and actual runtime across graph sizes/densities. |
| "Correctness" | Property-based tests comparing distributed output to a trusted single-machine baseline on randomized graphs. |

---

## 8. Stretch Goals (if time allows)
- Replace the rule-based agent with a small reinforcement-learning policy trained in simulation.
- Add a real-world dataset demo (e.g., OpenStreetMap road network for a city, or a Twitter/social-graph snapshot) instead of only synthetic graphs.
- Add dynamic graph support — edges/weights change mid-computation (live traffic simulation).
- Deploy across actual separate machines/VMs (not just Docker containers on one host) to show true network-partition behavior.

---

## 9. Resume Bullet Points (draft — tune once fully built)
- Designed and implemented a fault-tolerant distributed graph-processing engine in C++ using a Pregel-style BSP execution model across N worker processes, achieving [X]x speedup over a single-node baseline on graphs with 1M+ edges.
- Built a custom TCP/UDP messaging layer (framed wire protocol, heartbeat-based failure detection, checkpoint/recovery) to handle simulated packet loss and network partitions without data loss.
- Implemented and benchmarked Dijkstra, Bellman-Ford, and A* shortest-path algorithms in both single-node and distributed settings, analyzing time/space complexity vs. measured performance.
- Developed an AI control-plane agent that monitors live worker telemetry and dynamically re-routes task batches under simulated congestion, reducing completion time by [X]% versus static scheduling.

---

## 10. Repo Structure (current, C++/CMake)
```
distributed-graph-engine/
├── CMakeLists.txt
├── README.md
├── include/
│   ├── graph.hpp             # IGraph interface, AdjacencyListGraph, AdjacencyMatrixGraph
│   ├── dsu.hpp                # Union-Find (path compression + union by rank)
│   ├── min_heap.hpp           # indexed binary min-heap, O(log n) decrease-key
│   ├── graph_generator.hpp    # random spatial graph generator (A* heuristic + benchmarks)
│   ├── dijkstra.hpp / bellman_ford.hpp / astar.hpp
│   ├── thread_pool.hpp        # fixed-size thread pool (Phase 2)
│   ├── shared_memory.hpp      # RAII POSIX shared memory wrapper (Phase 2)
│   ├── shm_graph_view.hpp     # CSR serialization + zero-copy IGraph view (Phase 2)
│   ├── ipc_protocol.hpp       # framed master<->worker control protocol (Phase 2, carries into Phase 3 TCP)
│   └── worker_main.hpp        # worker process logic (Phase 2)
├── src/
│   ├── dijkstra.cpp / bellman_ford.cpp / astar.cpp
│   └── master_main.cpp        # master process: partitioning, fork, IPC, result collection (Phase 2)
├── tests/
│   ├── test_framework.hpp
│   └── test_main.cpp
├── benchmarks/
│   ├── benchmark_main.cpp
│   └── results.csv
├── net/                        # (Phase 3) TCP/UDP protocol, framing, heartbeat, chaos simulator
├── agent/                       # (Phase 6) telemetry collector, policy engine, decision logger
├── dashboard/                    # (Phase 6) web UI for live visualization
└── docker-compose.yml            # (Phase 3+) N worker containers + 1 master
```

---

## 11. Key Risks & Mitigations
- **Scope creep** — the AI agent and dashboard can balloon; timebox them to Weeks 10–11 and keep v1 rule-based, not ML-based.
- **Distributed debugging is hard** — build strong structured logging (superstep number, worker id, message counts) from Week 3 onward, not as an afterthought.
- **"Distributed" on one laptop isn't convincing** — use Docker Compose with separate containers per worker from Phase 3 onward (once real networking exists) so the system is genuinely process-isolated, not just multi-threaded.
- **Single-core dev/test environments hide the payoff** — parallel speedup claims must be validated on real multi-core hardware; a 1-core sandbox will show correct results but no speedup, and that distinction should be called out explicitly in any benchmark writeup rather than glossed over.

---

## 12. Status Log
- **Phase 1 (Foundations):** Complete. 14 test cases / 26 assertions passing. Benchmarks show expected complexity behavior — Bellman-Ford's O(V·E) cost diverges sharply from Dijkstra's O((V+E) log V) as graph size grows, and A* consistently beats both by 20–50x on point-to-point queries thanks to its admissible Euclidean heuristic.
- **Phase 2 (OS & Concurrency Core):** Complete. 32 test cases passing (Phase 1 + thread pool + shared memory + CSR round-trip). Master successfully forks N real worker processes, hands each a task batch over Unix domain sockets, workers execute in parallel via a thread pool using zero-copy shared-memory graph access, and results are verified against a direct in-process baseline. No fd/shared-memory leaks after clean shutdown.
- **Phase 3 (Networking Layer):** Not started.
