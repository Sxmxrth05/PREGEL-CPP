// AI control-plane decision audit log. See ../../../doc_file/backendschema.md
// Section 2.3. timestampNs is stored as a String (not Number) since a
// nanosecond epoch timestamp exceeds Number.MAX_SAFE_INTEGER.
import mongoose from 'mongoose';

const TelemetrySnapshotSubSchema = new mongoose.Schema(
  {
    ewmaLatencyMs: { type: Number, required: true },
    rawLatencyMs: { type: Number, required: true },
    clusterMeanMs: { type: Number, required: true },
    clusterStdDevMs: { type: Number, required: true },
    queueDepth: { type: Number, required: true },
    packetLossRatio: { type: Number, default: 0.0 },
    activeThreads: { type: Number, default: 0 },
  },
  { _id: false },
);

const DecisionParametersSubSchema = new mongoose.Schema(
  {
    migratedVertexCount: { type: Number, default: 0 },
    sourceWorker: { type: Number, default: null },
    targetWorker: { type: Number, default: null },
    batchSizeAdjustmentFactor: { type: Number, default: null },
    forcedCheckpointStep: { type: Number, default: null },
    failedWorkerId: { type: Number, default: null },
  },
  { _id: false },
);

const AgentDecisionLogSchema = new mongoose.Schema(
  {
    jobId: { type: mongoose.Schema.Types.ObjectId, ref: 'JobRun', required: true, index: true },
    superstep: { type: Number, required: true, index: true },
    timestampNs: { type: String, required: true },
    workerId: { type: Number, required: true },
    action: {
      type: String,
      enum: ['NO_ACTION', 'REDUCE_BATCH_SIZE', 'MIGRATE_BOUNDARY_NODES', 'TRIGGER_CHECKPOINT', 'FAILOVER_WORKER'],
      required: true,
    },
    severityScore: { type: Number, min: 0.0, max: 1.0, required: true },
    telemetrySnapshot: { type: TelemetrySnapshotSubSchema, required: true },
    justification: { type: String, required: true },
    parameters: { type: DecisionParametersSubSchema, default: () => ({}) },
  },
  {
    timestamps: { createdAt: true, updatedAt: false },
  },
);

AgentDecisionLogSchema.index({ jobId: 1, superstep: 1, createdAt: 1 });

export default mongoose.model('AgentDecisionLog', AgentDecisionLogSchema);
