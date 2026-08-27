# Technical Requirement Document (TRD) & System Blueprint

## Distributed Graph Processing Engine & Adaptive Network Routing Simulator (`Pregel-CPP`)

* **Core Compute Engine:** Modern C++ (C++20 / C++23) running on POSIX / Linux (via WSL2 or Docker on Windows)
* **Orchestration & Presentation:** MERN Stack (Node.js, Express, MongoDB/SQLite, React + Vite + Tailwind CSS)
* **Deployment Model:** Dual-Mode Architecture (100% Free Cloud Interactive Demo on Vercel + Local Bare-Metal Engine via Docker Compose)
* **Target Version:** 1.0.0 (Production Blueprint)

---

## 1. System Architecture & Component Interactions

```
+---------------------------------------------------------------------------------------+
|                       FRONTEND: REACT + VITE + TAILWIND CSS                           |
|  - Real-Time Graph Partition Canvas (Cytoscape.js)                                    |
|  - Streaming Telemetry Gauges (P95 Latency, Queue Depth, EWMA Drift)                 |
|  - Interactive Chaos Controls (Latency Sliders, Packet Loss %, Worker Kill Switch)    |
|  - Decision Feed: Live JSON audit stream explaining AI rebalancing actions            |
+------------------------------------------+--------------------------------------------+
                                           | HTTP REST / WebSockets (Port 5000)
                                           v
+---------------------------------------------------------------------------------------+
|                       BACKEND: NODE.JS + EXPRESS ORCHESTRATOR                         |
|  - Process Lifecycle Manager (Spawns, monitors, and sends signals to C++ processes)   |
|  - Socket.IO Bridge (Translates binary C++ telemetry into JSON client streams)        |
|  - Mongoose Persistence (Stores graph topologies, benchmark runs, and AI audit logs)  |
+---------------------+-----------------------------------+-----------------------------+
                      |                                   |
                      | Mongoose ODM                      | TCP Control Socket (Port 9001)
                      v                                   v
        +---------------------------+       +-------------------------------------------+
        |   PERSISTENCE (MongoDB)   |       |          C++ MASTER ENGINE (WSL2)         |
        | - Graph Topologies        |       | - Partition Manager (Hash & Range Shards) |
        | - Benchmark Histories     |       | - BSP Superstep Barrier Coordinator       |
        | - Agent Decision Logs     |       | - Embedded AI Control-Plane (EWMA Engine) |
        +---------------------------+       +---------------------+---------------------+
                                                                  |
                                       +--------------------------+--------------------------+
                                       | (TCP Bulk Data / UDP Heartbeats)                    |
                                       v                                                     v
                         +---------------------------+                         +---------------------------+
                         |     C++ WORKER NODE 1     |                         |     C++ WORKER NODE N     |
                         | - Core-Pinned Thread Pool |                         | - Core-Pinned Thread Pool |
                         | - PMR Monotonic Arena     |                         | - PMR Monotonic Arena     |
                         | - Local Adjacency Shard   |                         | - Local Adjacency Shard   |
                         +---------------------------+                         +---------------------------+

```

---

## 2. Technology Stack & Technical Rationale

| Domain | Technology / Library | Selection Justification & Invariants |
| --- | --- | --- |
| **Core Compute Engine** | C++20 / C++23 | Zero-overhead abstractions, `std::jthread`, `std::atomic`, `std::pmr::monotonic_buffer_resource` to guarantee zero heap allocations during supersteps. |
| **Development OS** | Windows 11 via **WSL2 (Ubuntu 22.04 LTS)** | Enables native Linux POSIX socket APIs (`epoll`, `pthread_setaffinity_np`, `fork`) without Windows Win32 API rewrites. |
| **Networking & I/O** | POSIX Raw Sockets + `epoll` | High-throughput non-blocking I/O multiplexing without external framework dependencies (`libuv` / `boost::asio` omitted). |
| **Backend API Bridge** | Node.js (v20 LTS) + Express | Bridges the raw binary C++ engine with browser-friendly JSON WebSockets. Spawns and manages worker processes. |
| **Real-time Protocol** | Socket.IO | Bi-directional, low-latency streaming of telemetry frames and AI decisions to the React dashboard. |
| **Persistence** | MongoDB (or SQLite) | High-throughput document storage for irregular graph structures, historical benchmark runs, and JSON decision logs. |
| **Frontend UI** | React 18 + Vite + Tailwind CSS | Sub-millisecond UI rendering and modular state management. |
| **Graph Visualizer** | Cytoscape.js | Canvas/WebGL-accelerated graph rendering with dynamic vertex color-coding based on worker shard assignments. |
| **Telemetry Charts** | Recharts | Canvas-based streaming area and line charts for latency and queue depth metrics. |

---

## 3. Dual-Mode Deployment Strategy (100% Free Hosting)

To allow recruiters to evaluate the project directly from a resume link without incurring server hosting costs:

* **Mode 1: Cloud Interactive Demo (Vercel / Netlify — $0 Cost):**
  * The production React app is hosted statically on Vercel.
  * When no local C++ backend is detected, the frontend runs in **Interactive Simulation / Replay Mode**, allowing recruiters to select algorithms (Dijkstra, Bellman-Ford, A*), adjust chaos sliders, and observe pre-computed / simulated graph partitions and AI decisions.

* **Mode 2: Local Production Engine (Docker Compose):**
  * A single command (`docker compose up --build`) runs the full stack locally (C++ Engine + Node.js Bridge + MongoDB + React).
  * The frontend auto-detects the active WebSocket connection at `localhost:5000` and switches from simulation mode to the live C++ compute engine.

---

## 4. Binary Wire Protocol & Serialization

All numerical data exchanged between C++ nodes is packed in **Big-Endian (Network Byte Order)** using `htons`, `htonl`, `htonll`.

```
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|          Magic (0x5047)       |          Message Type         |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                         Payload Length                        |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                        Sequence Number                        |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                                                               |
+                     Payload Data (Variable)                   +
|                                                               |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+

```

```cpp
#pragma once
#include <cstdint>
#include <arpa/inet.h>
#include <cstring>

namespace pregel::net {

constexpr uint16_t PROTOCOL_MAGIC = 0x5047; // "PG"

enum class MsgType : uint16_t {
    // Control Plane (TCP)
    CMD_INIT_GRAPH        = 0x0001,
    CMD_START_SUPERSTEP   = 0x0002,
    NOTIFY_BARRIER_REACH  = 0x0003,
    MSG_VERTEX_DATA_BULK  = 0x0004,
    CMD_CHECKPOINT_SAVE   = 0x0005,
    NOTIFY_CHECKPOINT_ACK = 0x0006,
    CMD_REBALANCE_SHARDS  = 0x0007,
    CMD_TERMINATE         = 0x0008,

    // Telemetry Plane (UDP)
    TELEMETRY_HEARTBEAT   = 0x0101
};

#pragma pack(push, 1)
struct WireHeader {
    uint16_t magic{PROTOCOL_MAGIC};
    uint16_t msg_type{0};
    uint32_t payload_len{0};
    uint32_t seq_num{0};

    void encode() {
        magic = htons(magic);
        msg_type = htons(msg_type);
        payload_len = htonl(payload_len);
        seq_num = htonl(seq_num);
    }

    void decode() {
        magic = ntohs(magic);
        msg_type = ntohs(msg_type);
        payload_len = ntohl(payload_len);
        seq_num = ntohl(seq_num);
    }
};

struct VertexWireMessage {
    uint64_t target_vertex_id;
    double distance;
    uint64_t sender_vertex_id;

    void encode() {
        target_vertex_id = htobe64(target_vertex_id);
        sender_vertex_id = htobe64(sender_vertex_id);
        uint64_t dist_bits;
        std::memcpy(&dist_bits, &distance, sizeof(double));
        dist_bits = htobe64(dist_bits);
        std::memcpy(&distance, &dist_bits, sizeof(double));
    }

    void decode() {
        target_vertex_id = be64toh(target_vertex_id);
        sender_vertex_id = be64toh(sender_vertex_id);
        uint64_t dist_bits;
        std::memcpy(&dist_bits, &distance, sizeof(double));
        dist_bits = be64toh(dist_bits);
        std::memcpy(&distance, &dist_bits, sizeof(double));
    }
};

struct UDPTelemetryPacket {
    uint32_t worker_id;
    uint32_t superstep_id;
    uint64_t timestamp_ns;
    uint32_t active_threads;
    uint32_t message_queue_depth;
    float p95_latency_ms;
    float packet_loss_ratio;
};
#pragma pack(pop)

} // namespace pregel::net

```

---

## 5. Algorithmic Implementations (DSA & DAA)

Every shortest-path algorithm is implemented in two distinct versions:

1. **Single-Node Reference Baseline:** Traditional STL priority queue / sequential traversal used as the ground-truth reference for correctness verification.
2. **Distributed Bulk Synchronous Parallel (BSP) Model:** Vertex-centric computation with message-passing across supersteps.

| Algorithm | Single-Node Complexity | Distributed BSP Formulation | Halting Invariant |
| --- | --- | --- | --- |
| **Dijkstra (Delta-Stepping)** | $\mathcal{O}((V + E) \log V)$ | Vertices update their distance: $\text{dist}(v) = \min(\text{dist}(v), \text{msg\_dist})$. If relaxed, distance updates are sent to neighbors. | All vertices vote to halt and no messages remain in flight. |
| **Bellman-Ford** | $\mathcal{O}(V \cdot E)$ | Distance updates are propagated across $\vert{}V\vert{} - 1$ synchronous supersteps. | Terminated at step $\vert{}V\vert{}-1$. Messages emitted in step $\vert{}V\vert{}$ trigger negative cycle detection. |
| **A* Search** | $\mathcal{O}((V + E) \log V)$ | Emits messages carrying $g(v) + w(v, u)$ and evaluates $f(u) = g(u) + h(u, \text{dst})$ using Euclidean distance. | Vertices drop incoming updates when $f(u) \ge \text{known\_upper\_bound}$. |

---

## 6. AI Control-Plane Decision Blueprint (Zero Guessing)

The AI agent executes a deterministic policy model inside the C++ Master node based on rolling Exponentially Weighted Moving Averages (EWMA), eliminating heuristic drift or indeterminate control actions.

```
       Incoming UDP Telemetry Stream (P95 Latency, Drop Rate, Queue Depth)
                                      |
                                      v
           +-----------------------------------------------------+
           | Update EWMA State:                                  |
           | S_t = alpha * X_t + (1 - alpha) * S_{t-1}           |
           +-----------------------------------------------------+
                                      |
                                      v
                     +---------------------------------+
                     | Is S_t > 2.0 * Cluster_Sigma?   |
                     | Or Packet_Loss > 15%?           |
                     +---------------------------------+
                                     / \
                              YES   /   \   NO
                                   /     \
                                  v       v
         +----------------------------------+   +-------------------+
         | Determine Severity Level (1-4)   |   | Maintain State    |
         +----------------------------------+   | (No Action)       |
                          |                     +-------------------+
                          v
         Master Executes Synchronous Action & Logs Structured JSON

```

### 6.1 State Equations

$$\bar{L}_{t}(w) = 0.3 \cdot L_{t}(w) + 0.7 \cdot \bar{L}_{t-1}(w)$$

$$\mu_{\text{cluster}} = \frac{1}{N} \sum_{w=1}^{N} \bar{L}_{t}(w), \quad \sigma_{\text{cluster}} = \sqrt{\frac{1}{N} \sum_{w=1}^{N} (\bar{L}_{t}(w) - \mu_{\text{cluster}})^2}$$

### 6.2 Deterministic Decision Matrix

| Condition | Mathematical Trigger | Control Action | Execution Behavior |
| --- | --- | --- | --- |
| **Buffer Congestion** | $\text{queue\_depth} > 0.85 \times \text{MAX\_QUEUE}$ | `REDUCE_BATCH_SIZE` | Reduces worker message batching chunk size by 50%. |
| **Straggler Worker** | $\bar{L}_t(w) > \mu_{\text{cluster}} + 2.0 \cdot \sigma_{\text{cluster}}$ for 3 consecutive steps | `MIGRATE_BOUNDARY_NODES` | Migrates top 10% highest-degree frontier vertices from worker $w$ to worker $(w+1) \pmod N$. |
| **Network Loss Spike** | $\text{packet\_loss\_ratio} > 0.15$ | `TRIGGER_CHECKPOINT` | Forces a synchronous checkpoint to disk at the end of the current superstep. |
| **Worker Crash** | $\text{CurrentTime} - \text{LastSeen}(w) > 3 \times \text{HEARTBEAT\_INTERVAL}$ | `FAILOVER_WORKER` | Marks node dead, rolls cluster back to last valid checkpoint, and redistributes shards. |

### 6.3 Structured JSON Audit Schema

Every action taken by the AI engine writes an audit log emitted to the Node.js bridge and persisted in MongoDB:

```json
{
  "timestamp_ns": 1724345678123456789,
  "superstep": 8,
  "worker_id": 2,
  "action": "MIGRATE_BOUNDARY_NODES",
  "metrics": {
    "ewma_latency_ms": 312.4,
    "cluster_mean_ms": 94.2,
    "cluster_stddev_ms": 41.0,
    "loss_ratio": 0.02
  },
  "justification": "Worker 2 EWMA latency exceeded mu + 2*sigma threshold for 3 consecutive supersteps.",
  "parameters": {
    "migrated_vertex_count": 1250,
    "target_worker": 3
  }
}

```

---

## 7. Backend & REST / WebSocket API Specifications

### 7.1 Express HTTP Endpoints

* **`POST /api/jobs/submit`**
  * Submits a computation run.
  * Request Body: `{ algorithm: "DIJKSTRA", graphType: "ROAD_NETWORK", vertexCount: 100000, sourceNode: 0, workers: 4 }`
  * Response: `{ jobId: "66c7a...", status: "INITIALIZED" }`

* **`POST /api/chaos/inject`**
  * Modifies simulated network degradation parameters during an active run.
  * Request Body: `{ targetWorkerId: 2, latencyMs: 250, packetLoss: 0.20 }`

* **`POST /api/chaos/kill-worker`**
  * Simulates sudden hardware failure by dispatching a `SIGKILL` signal to the specified worker process.
  * Request Body: `{ workerId: 3 }`

* **`GET /api/benchmarks/history`**
  * Returns historical runs, speedup curves, and algorithm comparison metrics.

### 7.2 Socket.IO Streaming Events

* **`telemetry_tick` (Server → Client):** Emitted after every superstep barrier with worker latencies, message counts, and active vertex counts.
* **`agent_decision` (Server → Client):** Emitted when the AI agent executes a rebalancing action, sending the structured JSON audit payload.
* **`job_completed` (Server → Client):** Emitted upon global termination with execution time, memory footprint, and shortest-path distance vectors.

---

## 8. Verification, Testing, & Benchmark Suite

| Benchmark Suite | Workload Scenario | Target Acceptance Criteria |
| --- | --- | --- |
| **Algorithmic Parity** | $10^5$ vertex Erdős–Rényi graph compared against single-node baseline. | 100% numerical match with zero epsilon deviation ($0.00\%$). |
| **Worker Scalability** | Execution time across 1, 2, 4, and 8 worker processes on $10^6$ edges. | Demonstrates speedup scaling curve with message passing overhead profiled. |
| **Chaos Fault Recovery** | Inject `SIGKILL` to Worker 2 at Superstep 4. | Automatic failure detection, recovery from Superstep 3 checkpoint, and valid termination. |
| **AI Dynamic Optimization** | Introduce 200ms artificial latency jitter on Worker 2. | AI agent triggers boundary migration, achieving a 15–30% runtime improvement over static scheduling. |
| **Sanitizer Validation** | Run full test suite under Clang AddressSanitizer (`ASan`), LeakSanitizer (`LSan`), and ThreadSanitizer (`TSan`). | Zero memory leaks, zero data races, and clean process exits. |
