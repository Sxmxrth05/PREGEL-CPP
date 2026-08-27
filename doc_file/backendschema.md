# Backend Schema & Data Architecture Specification

## Distributed Graph Processing Engine & Adaptive Network Routing Simulator (`Pregel-CPP`)

> **Status:** this is the persistence layer for the Node.js/Express/MongoDB orchestration tier described in `technicalrequirment.md` (Section 2 & 7) — it belongs to Phase 3+ of the PRD timeline, not the current build. As of now only the C++ core exists (Phase 1: algorithm library; Phase 2: process/IPC/shared-memory engine, forking real workers and running Dijkstra/Bellman-Ford/A* against shared-memory graphs). Nothing in this document is wired up yet — these are the schemas the Express API layer will write to once the master engine has a TCP/WebSocket bridge to talk to (Phase 3 and Phase 6 respectively). Treat this as a design spec to build against, not a description of what's running today.

---

## 1. Relational Entity Overview

```
+-------------------+           1 : N           +--------------------------+
|     GraphMesh     | <-----------------------+ |          JobRun          |
|  (Topology Data)  |                           |  (Execution Benchmarks)  |
+-------------------+                           +------------+-------------+
                                                             |
                                           +-----------------+-----------------+
                                     1 : N |                                   | 1 : N
                                           v                                   v
                            +--------------------------+        +--------------------------+
                            |     AgentDecisionLog     |        |   SuperstepTelemetry     |
                            |   (Audit Trail Records)  |        |   (Aggregated Step Data) |
                            +--------------------------+        +--------------------------+

```

---

## 2. Comprehensive Mongoose Schema Definitions

### 2.1 Graph Topology Model (`models/GraphMesh.js`)

Persists graph representations, spatial coordinates (for $A^*$), initial worker distribution shards, and density metrics.

```javascript
const mongoose = require('mongoose');

const NodeSubSchema = new mongoose.Schema({
  id: { 
    type: Number, 
    required: true 
  },
  x: { 
    type: Number, 
    default: 0.0 // Spatial coordinate for Euclidean heuristic in A*
  },
  y: { 
    type: Number, 
    default: 0.0 
  },
  initialWorkerId: { 
    type: Number, 
    required: true,
    min: 1,
    max: 16 
  }
}, { _id: false });

const EdgeSubSchema = new mongoose.Schema({
  from: { 
    type: Number, 
    required: true,
    index: true 
  },
  to: { 
    type: Number, 
    required: true,
    index: true 
  },
  weight: { 
    type: Number, 
    required: true, 
    default: 1.0 
  }
}, { _id: false });

const GraphMeshSchema = new mongoose.Schema({
  name: { 
    type: String, 
    required: [true, 'Graph dataset name is required'], 
    trim: true,
    unique: true 
  },
  description: { 
    type: String, 
    default: '' 
  },
  graphType: { 
    type: String, 
    enum: {
      values: ['ROAD_NETWORK', 'SOCIAL_MESH', 'ERDOS_RENYI', 'GRID_2D', 'SYNTHETIC_SCALE_FREE'],
      message: '{VALUE} is not a supported graph topology'
    }, 
    required: true 
  },
  isDirected: { 
    type: Boolean, 
    default: true 
  },
  vertexCount: { 
    type: Number, 
    required: true,
    min: [2, 'Graph must contain at least 2 vertices'] 
  },
  edgeCount: { 
    type: Number, 
    required: true,
    min: [1, 'Graph must contain at least 1 edge'] 
  },
  partitionScheme: {
    type: String,
    enum: ['HASH', 'RANGE', 'METIS_KWAY'],
    default: 'HASH'
  },
  nodes: [NodeSubSchema],
  edges: [EdgeSubSchema],
  metadata: {
    avgDegree: { type: Number, default: 0.0 },
    maxDegree: { type: Number, default: 0 },
    diameter: { type: Number, default: null },
    density: { type: Number, default: 0.0 }
  },
  createdAt: { 
    type: Date, 
    default: Date.now 
  }
}, {
  timestamps: true,
  toJSON: { virtuals: true },
  toObject: { virtuals: true }
});

// Compound Index for fast dataset filtering by size and topology
GraphMeshSchema.index({ graphType: 1, vertexCount: 1 });

module.exports = mongoose.model('GraphMesh', GraphMeshSchema);

```

---

### 2.2 Execution Benchmark Model (`models/JobRun.js`)

Tracks the entire lifecycle of a distributed BSP computation run, recording algorithmic parameters, runtime overhead, message passing volumes, baseline speedups, and injected failure parameters.

```javascript
const mongoose = require('mongoose');

const WorkerStateSubSchema = new mongoose.Schema({
  workerId: { type: Number, required: true },
  coreAffinityMask: { type: Number, default: null },
  finalAssignedVertices: { type: Number, required: true },
  totalMessagesSent: { type: Number, default: 0 },
  totalMessagesReceived: { type: Number, default: 0 },
  peakMemoryBytes: { type: Number, default: 0 },
  status: { 
    type: String, 
    enum: ['ONLINE', 'DEGRADED', 'RECOVERED', 'KILLED', 'UNREACHABLE'],
    default: 'ONLINE'
  }
}, { _id: false });

const ChaosProfileSubSchema = new mongoose.Schema({
  targetWorkerId: { type: Number, default: null },
  injectedLatencyMs: { type: Number, default: 0, min: 0, max: 2000 },
  packetLossRatio: { type: Number, default: 0.0, min: 0.0, max: 1.0 },
  jitterVarianceMs: { type: Number, default: 0 },
  crashInjected: { type: Boolean, default: false },
  crashSuperstep: { type: Number, default: null }
}, { _id: false });

const ConvergenceSummarySubSchema = new mongoose.Schema({
  nodesRelaxed: { type: Number, default: 0 },
  targetReached: { type: Boolean, default: false },
  shortestPathDistance: { type: Number, default: null },
  pathTrajectory: [{ type: Number }], // Array of node IDs representing the optimal path
  baselineComparison: {
    singleNodeExecutionMs: { type: Number, default: null },
    speedupRatio: { type: Number, default: 1.0 }, // (Single Node Time / Distributed Time)
    efficiency: { type: Number, default: 0.0 }     // (Speedup / Worker Count)
  }
}, { _id: false });

const JobRunSchema = new mongoose.Schema({
  graphId: { 
    type: mongoose.Schema.Types.ObjectId, 
    ref: 'GraphMesh', 
    required: true,
    index: true 
  },
  algorithm: { 
    type: String, 
    enum: ['DIJKSTRA', 'BELLMAN_FORD', 'ASTAR'], 
    required: true 
  },
  sourceNodeId: { 
    type: Number, 
    required: true 
  },
  targetNodeId: { 
    type: Number, 
    default: null // Optional for single-source all-nodes shortest path
  },
  workerCount: { 
    type: Number, 
    required: true, 
    min: 1, 
    max: 16 
  },
  threadPoolSizePerWorker: { 
    type: Number, 
    default: 4 
  },

  // Engine Execution Lifecycle
  status: { 
    type: String, 
    enum: ['INITIALIZING', 'PARTITIONING', 'RUNNING', 'CONVERGED', 'FAILED', 'TERMINATED'], 
    default: 'INITIALIZING',
    index: true 
  },
  totalSupersteps: { 
    type: Number, 
    default: 0 
  },
  executionTimeMs: { 
    type: Number, 
    default: 0.0 
  },
  barrierWaitTimeMs: {
    type: Number,
    default: 0.0 // Quantifies synchronization overhead
  },
  totalMessagesExchanged: { 
    type: Number, 
    default: 0 
  },

  // Checkpointing and Fault Recovery Metrics
  checkpointInterval: { 
    type: Number, 
    default: 5 
  },
  checkpointsSaved: [{
    superstep: Number,
    diskSizeBytes: Number,
    savedAtTimestamp: Date
  }],
  recoveryOccurred: { 
    type: Boolean, 
    default: false 
  },
  recoveryRollbackStep: { 
    type: Number, 
    default: null 
  },

  // Sub-configurations
  chaosProfile: ChaosProfileSubSchema,
  workerStates: [WorkerStateSubSchema],
  convergenceSummary: ConvergenceSummarySubSchema,

  errorMessage: { 
    type: String, 
    default: null 
  }
}, {
  timestamps: true
});

// Indexes for analytical benchmarking queries and speedup charts
JobRunSchema.index({ algorithm: 1, workerCount: 1, status: 1 });
JobRunSchema.index({ createdAt: -1 });

module.exports = mongoose.model('JobRun', JobRunSchema);

```

---

### 2.3 AI Control-Plane Decision Log Model (`models/AgentDecisionLog.js`)

Maintains an immutable, structured audit log of all decisions evaluated and executed by the C++ EWMA AI control agent.

```javascript
const mongoose = require('mongoose');

const TelemetrySnapshotSubSchema = new mongoose.Schema({
  ewmaLatencyMs: { type: Number, required: true },
  rawLatencyMs: { type: Number, required: true },
  clusterMeanMs: { type: Number, required: true },
  clusterStdDevMs: { type: Number, required: true },
  queueDepth: { type: Number, required: true },
  packetLossRatio: { type: Number, default: 0.0 },
  activeThreads: { type: Number, default: 0 }
}, { _id: false });

const DecisionParametersSubSchema = new mongoose.Schema({
  migratedVertexCount: { type: Number, default: 0 },
  sourceWorker: { type: Number, default: null },
  targetWorker: { type: Number, default: null },
  batchSizeAdjustmentFactor: { type: Number, default: null },
  forcedCheckpointStep: { type: Number, default: null },
  failedWorkerId: { type: Number, default: null }
}, { _id: false });

const AgentDecisionLogSchema = new mongoose.Schema({
  jobId: { 
    type: mongoose.Schema.Types.ObjectId, 
    ref: 'JobRun', 
    required: true, 
    index: true 
  },
  superstep: { 
    type: Number, 
    required: true,
    index: true 
  },
  timestampNs: { 
    type: String, 
    required: true // High-precision 64-bit int stringified
  },
  workerId: { 
    type: Number, 
    required: true 
  },
  action: { 
    type: String, 
    enum: [
      'NO_ACTION',
      'REDUCE_BATCH_SIZE',
      'MIGRATE_BOUNDARY_NODES', 
      'TRIGGER_CHECKPOINT', 
      'FAILOVER_WORKER'
    ], 
    required: true 
  },
  severityScore: {
    type: Number,
    min: 0.0,
    max: 1.0,
    required: true // Degree of variance from healthy cluster baseline
  },
  telemetrySnapshot: {
    type: TelemetrySnapshotSubSchema,
    required: true
  },
  justification: { 
    type: String, 
    required: true 
  },
  parameters: {
    type: DecisionParametersSubSchema,
    default: () => ({})
  }
}, {
  timestamps: { createdAt: true, updatedAt: false } // Immutable audit log
});

// Compound Index for fast job timeline and decision reconstruction
AgentDecisionLogSchema.index({ jobId: 1, superstep: 1, createdAt: 1 });

module.exports = mongoose.model('AgentDecisionLog', AgentDecisionLogSchema);

```

---

### 2.4 Superstep Telemetry Archive Model (`models/SuperstepTelemetry.js`)

Aggregated metrics persisted at the conclusion of each superstep barrier. Allows replaying historical runs or analyzing per-step worker stragglers.

```javascript
const mongoose = require('mongoose');

const WorkerTickMetricSubSchema = new mongoose.Schema({
  workerId: { type: Number, required: true },
  latencyMs: { type: Number, required: true },
  ewmaLatencyMs: { type: Number, required: true },
  queueDepth: { type: Number, required: true },
  memoryAllocatedBytes: { type: Number, required: true },
  messagesProcessed: { type: Number, required: true },
  activeFrontierNodes: { type: Number, required: true }
}, { _id: false });

const SuperstepTelemetrySchema = new mongoose.Schema({
  jobId: { 
    type: mongoose.Schema.Types.ObjectId, 
    ref: 'JobRun', 
    required: true,
    index: true 
  },
  superstep: { 
    type: Number, 
    required: true 
  },
  wallClockDurationMs: { 
    type: Number, 
    required: true 
  },
  barrierSyncDurationMs: { 
    type: Number, 
    required: true 
  },
  totalMessagesInFlight: { 
    type: Number, 
    required: true 
  },
  globalActiveVertices: { 
    type: Number, 
    required: true 
  },
  workerMetrics: [WorkerTickMetricSubSchema]
}, {
  timestamps: { createdAt: true, updatedAt: false }
});

// Compound unique index to prevent duplicate step metrics per job
SuperstepTelemetrySchema.index({ jobId: 1, superstep: 1 }, { unique: true });

module.exports = mongoose.model('SuperstepTelemetry', SuperstepTelemetrySchema);

```

---

## 3. Indexing Strategy & Performance Guarantees

| Collection | Target Query / Use Case | Compound Index Keys | Purpose |
| --- | --- | --- | --- |
| `GraphMesh` | Dataset lookup by category and node size | `{ graphType: 1, vertexCount: 1 }` | Prevents full collection scans during graph selection. |
| `JobRun` | Benchmark comparison charts & speedup queries | `{ algorithm: 1, workerCount: 1, status: 1 }` | Fast aggregation of algorithm runtimes across varying worker counts. |
| `JobRun` | Recent history feed on dashboard | `{ createdAt: -1 }` | Optimizes `ORDER BY createdAt DESC LIMIT 10` queries. |
| `AgentDecisionLog` | Step-by-step decision replay for a specific job | `{ jobId: 1, superstep: 1, createdAt: 1 }` | Enables sequential timeline reconstruction of AI routing actions. |
| `SuperstepTelemetry` | Step telemetry chart plotting | `{ jobId: 1, superstep: 1 }` (Unique) | Enforces step integrity and accelerates timeseries line rendering. |

---

## 4. Consistency Review (against the rest of the project)

I checked this against `prd.md`, `technicalrequirment.md`, and the shipped console (`pregel-cpp-console.jsx`) rather than just filing it as-is. No functional bugs in the Mongoose schemas themselves — the field types, subdocument shapes, index definitions, and the `timestampNs` design (stringified rather than `Number`, which is the *correct* call since a nanosecond epoch timestamp exceeds `Number.MAX_SAFE_INTEGER` and would silently lose precision as a JS number) are all sound. A few notes worth flagging rather than silently changing:

1. **Worker count ceiling (16) vs. current demo scope (4).** `NodeSubSchema.initialWorkerId` and `JobRunSchema.workerCount` both cap at 16, but the actual Phase 2 C++ engine and the shipped console both hard-code `WORKER_IDS = [1,2,3,4]` and a 4-color worker palette. This isn't a bug — 16 is a reasonable future ceiling — but it means the frontend's worker-color system (Section 3 of `ui-ux-brief.md`, currently 4 fixed hex values) will need to become a generated ramp rather than 4 hardcoded colors before this schema's full range is usable end-to-end. Worth remembering when Phase 6's dashboard is built, not something to fix now.
2. **Algorithm enum naming vs. UI labels.** The schema's `algorithm` enum (`DIJKSTRA` / `BELLMAN_FORD` / `ASTAR`) matches the TRD's `POST /api/jobs/submit` example exactly, but the console's dropdown shows friendlier labels (`Dijkstra Delta-Stepping`, `Distributed Bellman-Ford`, `Distributed A*`). That's an expected UI-label-to-enum-value mapping, not a conflict — just flagging so whoever wires up the API route layer knows to map one to the other rather than sending the display string straight to Mongoose.
3. **Minor optional polish:** `checkpointsSaved` in `JobRunSchema` is the one embedded array without `{ _id: false }`, unlike every other subdocument array in this file — Mongoose will auto-generate an `_id` for each checkpoint entry. Harmless, but inconsistent with the immutable-log style of the rest of the schema. Add `{ _id: false }` there if strict consistency matters more than having a stable per-checkpoint identifier to reference later.

No changes were made to the schema code itself — it's correct as written. The notes above are things to keep in mind when this actually gets built, not corrections.
