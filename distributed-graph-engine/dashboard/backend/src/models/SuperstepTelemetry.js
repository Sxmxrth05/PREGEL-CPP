// Aggregated per-superstep telemetry archive. See
// ../../../doc_file/backendschema.md Section 2.4.
import mongoose from 'mongoose';

const WorkerTickMetricSubSchema = new mongoose.Schema(
  {
    workerId: { type: Number, required: true },
    latencyMs: { type: Number, required: true },
    ewmaLatencyMs: { type: Number, required: true },
    queueDepth: { type: Number, required: true },
    memoryAllocatedBytes: { type: Number, required: true },
    messagesProcessed: { type: Number, required: true },
    activeFrontierNodes: { type: Number, required: true },
  },
  { _id: false },
);

const SuperstepTelemetrySchema = new mongoose.Schema(
  {
    jobId: { type: mongoose.Schema.Types.ObjectId, ref: 'JobRun', required: true, index: true },
    superstep: { type: Number, required: true },
    wallClockDurationMs: { type: Number, required: true },
    barrierSyncDurationMs: { type: Number, required: true },
    totalMessagesInFlight: { type: Number, required: true },
    globalActiveVertices: { type: Number, required: true },
    workerMetrics: [WorkerTickMetricSubSchema],
  },
  {
    timestamps: { createdAt: true, updatedAt: false },
  },
);

// Compound unique index: enforces step integrity and accelerates timeseries rendering.
SuperstepTelemetrySchema.index({ jobId: 1, superstep: 1 }, { unique: true });

export default mongoose.model('SuperstepTelemetry', SuperstepTelemetrySchema);
