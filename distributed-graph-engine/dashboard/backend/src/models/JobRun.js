// Execution benchmark model. See ../../../doc_file/backendschema.md Section 2.2.
import mongoose from 'mongoose';

const WorkerStateSubSchema = new mongoose.Schema(
  {
    workerId: { type: Number, required: true },
    coreAffinityMask: { type: Number, default: null },
    finalAssignedVertices: { type: Number, required: true },
    totalMessagesSent: { type: Number, default: 0 },
    totalMessagesReceived: { type: Number, default: 0 },
    peakMemoryBytes: { type: Number, default: 0 },
    status: {
      type: String,
      enum: ['ONLINE', 'DEGRADED', 'RECOVERED', 'KILLED', 'UNREACHABLE'],
      default: 'ONLINE',
    },
  },
  { _id: false },
);

const ChaosProfileSubSchema = new mongoose.Schema(
  {
    targetWorkerId: { type: Number, default: null },
    injectedLatencyMs: { type: Number, default: 0, min: 0, max: 2000 },
    packetLossRatio: { type: Number, default: 0.0, min: 0.0, max: 1.0 },
    jitterVarianceMs: { type: Number, default: 0 },
    crashInjected: { type: Boolean, default: false },
    crashSuperstep: { type: Number, default: null },
  },
  { _id: false },
);

// backendschema.md Section 4 flags this as the one embedded array in the
// original spec without { _id: false }, inconsistent with the rest of the
// file's immutable-log style -- applied here since strict consistency was
// judged to matter more than a stable per-checkpoint id.
const CheckpointSavedSubSchema = new mongoose.Schema(
  {
    superstep: Number,
    diskSizeBytes: Number,
    savedAtTimestamp: Date,
  },
  { _id: false },
);

const ConvergenceSummarySubSchema = new mongoose.Schema(
  {
    nodesRelaxed: { type: Number, default: 0 },
    targetReached: { type: Boolean, default: false },
    shortestPathDistance: { type: Number, default: null },
    pathTrajectory: [{ type: Number }],
    baselineComparison: {
      singleNodeExecutionMs: { type: Number, default: null },
      speedupRatio: { type: Number, default: 1.0 },
      efficiency: { type: Number, default: 0.0 },
    },
  },
  { _id: false },
);

const JobRunSchema = new mongoose.Schema(
  {
    graphId: { type: mongoose.Schema.Types.ObjectId, ref: 'GraphMesh', required: true, index: true },
    algorithm: { type: String, enum: ['DIJKSTRA', 'BELLMAN_FORD', 'ASTAR'], required: true },
    sourceNodeId: { type: Number, required: true },
    targetNodeId: { type: Number, default: null },
    workerCount: { type: Number, required: true, min: 1, max: 16 },
    threadPoolSizePerWorker: { type: Number, default: 4 },

    status: {
      type: String,
      enum: ['INITIALIZING', 'PARTITIONING', 'RUNNING', 'CONVERGED', 'FAILED', 'TERMINATED'],
      default: 'INITIALIZING',
      index: true,
    },
    totalSupersteps: { type: Number, default: 0 },
    executionTimeMs: { type: Number, default: 0.0 },
    barrierWaitTimeMs: { type: Number, default: 0.0 },
    totalMessagesExchanged: { type: Number, default: 0 },

    checkpointInterval: { type: Number, default: 5 },
    checkpointsSaved: [CheckpointSavedSubSchema],
    recoveryOccurred: { type: Boolean, default: false },
    recoveryRollbackStep: { type: Number, default: null },

    chaosProfile: ChaosProfileSubSchema,
    workerStates: [WorkerStateSubSchema],
    convergenceSummary: ConvergenceSummarySubSchema,

    errorMessage: { type: String, default: null },
  },
  {
    timestamps: true,
  },
);

JobRunSchema.index({ algorithm: 1, workerCount: 1, status: 1 });
JobRunSchema.index({ createdAt: -1 });

export default mongoose.model('JobRun', JobRunSchema);
