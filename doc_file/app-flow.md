**Application Screen Layout**

```
+-------------------------------------------------------------------------------------------------------+
|  PREGEL-CPP: Distributed Graph Engine & Adaptive AI Routing          [Mode: Cloud Demo / Live WSL2]   |
+------------------------------------+------------------------------------------------------------------+
|  LEFT PANEL: Controls & Config     |  MAIN STAGE: Real-Time Interactive Canvas                        |
|                                    |                                                                  |
|  1. Graph & Algorithm Config       |  +------------------------------------------------------------+  |
|     - Topology: [Road / Social v]  |  |                 Cytoscape.js Graph Canvas                   |  |
|     - Size: [100k / 1M Edges v]    |  |  (Nodes color-coded by Worker: W1=Blue, W2=Green, etc.)    |  |
|     - Algorithm: [Dijkstra v]      |  |  (Active frontier nodes pulse; edges animate data flow)    |  |
|     - Workers: [ 4 ]               |  +------------------------------------------------------------+  |
|     [ ▶ START EXECUTION ]          |                                                                  |
|                                    |  BOTTOM: Live Telemetry & Decision Stream                        |
|  2. Live Chaos Injection           |  +-----------------------------+ +----------------------------+  |
|     - Target: [ Worker 2 v ]       |  | P95 Latency & EWMA (Recharts)| | AI Decision Audit Stream   |  |
|     - Latency Slider: [250 ms]     |  | [W1: 14ms | W2: 320ms (⚠)]   | | > Step 6: Worker 2 stalled |  |
|     - Packet Loss: [ 20% ]         |  | Cluster μ: 85ms  σ: 32ms     | | > ACTION: Migrated 1.2k    |  |
|     [ ⚡ INJECT CONGESTION ]       |  |                              | |   frontier nodes -> W3     |  |
|     [ 🛑 KILL WORKER (SIGKILL) ]   |  +-----------------------------+ +----------------------------+  |
+------------------------------------+------------------------------------------------------------------+

```

---

**Step-by-Step User Journey & System Event Flow**

**Step 1: Landing & Initialization**

* **User Action:** The recruiter opens your portfolio link.
* **Frontend:** Loads the dashboard; auto-probes `localhost:5000`. If offline, it activates **Interactive Demo Mode** with pre-seeded datasets; if running locally via Docker/WSL2, it locks onto the **Live C++ Engine**.
* **Display:** A sample graph layout renders on the canvas, with nodes color-coded by their initial shard partitions.

**Step 2: Configuring & Launching a Job**

* **User Action:** Selects an algorithm (e.g., *Dijkstra Delta-Stepping*), picks a graph topology, sets worker count to `4`, and clicks **`▶ START EXECUTION`**.
* **Frontend → Node.js:** Emits `POST /api/jobs/submit` with configuration parameters.
* **Node.js → C++ Master:** Sends binary initialization packet over TCP socket (Port 9001).
* **C++ Engine Execution:**
  1. Master loads adjacency list and partitions vertices across 4 worker processes.
  2. Workers allocate memory via monotonic arenas and start Superstep 0.
  3. Master emits a `telemetry_tick` to Node.js, which forwards it via Socket.IO.
* **UI Update:** The graph canvas begins pulsing active frontier vertices. Superstep counter increments (`Step 1`, `Step 2`...) in real time.

**Step 3: Triggering Chaos (The Interview Demo Moment)**

* **User Action:** While the engine is traversing at Superstep 5, the user selects `Worker 2`, moves the Latency slider to `300 ms`, and clicks **`⚡ INJECT CONGESTION`**.
* **Frontend → Node.js → C++ Master:** Emits `POST /api/chaos/inject`. Master flags the transport layer to artificially delay packets to/from Worker 2.
* **AI Agent Reaction:**
  1. Worker 2's UDP heartbeat telemetry shows P95 latency spiking from 12 ms → 310 ms.
  2. The embedded EWMA engine detects L̄ₜ(w₂) > μ + 2σ across consecutive steps.
  3. The agent triggers `MIGRATE_BOUNDARY_NODES` before the next barrier, moving 15% of Worker 2's frontier vertices to Worker 3.
* **UI Feedback:**
  * The latency gauge for Worker 2 turns **Red/Amber**.
  * The AI Decision panel prints a new structured JSON log explaining *why* it acted.
  * The graph canvas visually morphs: the border color of migrated vertices flips from Worker 2's color to Worker 3's color.

**Step 4: Simulating Worker Failure**

* **User Action:** The user clicks **`🛑 KILL WORKER (SIGKILL)`** on `Worker 3`.
* **System Reaction:**
  1. Node.js executes a POSIX `kill -9` on Worker 3's process ID.
  2. Master misses 3 consecutive UDP heartbeats and declares Worker 3 `DEAD`.
  3. Master triggers cluster rollback to the last valid checkpoint (K × M), reallocates shards to surviving workers, and resumes computation.
* **UI Feedback:** Worker 3 shows a "CRASHED" state, the superstep counter steps back to the checkpoint index, and computation resumes to completion without corrupting data.

**Step 5: Completion & Metrics Review**

* **System Event:** All vertices vote to halt; Master terminates the BSP loop.
* **Persistence:** Node.js writes the completed run summary (wall-clock time, speedup curve, total messages passed) to MongoDB/SQLite.
* **UI Feedback:**
  * The shortest path highlights in **Gold** across the canvas.
  * A comparison modal pops up showing: *Runtime with AI dynamic rerouting* vs. *Unmanaged static run* (highlighting the 15–30% time saved).
