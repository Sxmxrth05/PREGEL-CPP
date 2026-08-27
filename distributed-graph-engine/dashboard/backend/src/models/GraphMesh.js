// Graph topology persistence model. See ../../../doc_file/backendschema.md
// Section 2.1 for the design spec this implements verbatim.
import mongoose from 'mongoose';

const NodeSubSchema = new mongoose.Schema(
  {
    id: { type: Number, required: true },
    x: { type: Number, default: 0.0 }, // spatial coordinate for the A* Euclidean heuristic
    y: { type: Number, default: 0.0 },
    initialWorkerId: { type: Number, required: true, min: 1, max: 16 },
  },
  { _id: false },
);

const EdgeSubSchema = new mongoose.Schema(
  {
    from: { type: Number, required: true, index: true },
    to: { type: Number, required: true, index: true },
    weight: { type: Number, required: true, default: 1.0 },
  },
  { _id: false },
);

const GraphMeshSchema = new mongoose.Schema(
  {
    name: { type: String, required: [true, 'Graph dataset name is required'], trim: true, unique: true },
    description: { type: String, default: '' },
    graphType: {
      type: String,
      enum: {
        values: ['ROAD_NETWORK', 'SOCIAL_MESH', 'ERDOS_RENYI', 'GRID_2D', 'SYNTHETIC_SCALE_FREE'],
        message: '{VALUE} is not a supported graph topology',
      },
      required: true,
    },
    isDirected: { type: Boolean, default: true },
    vertexCount: { type: Number, required: true, min: [2, 'Graph must contain at least 2 vertices'] },
    edgeCount: { type: Number, required: true, min: [1, 'Graph must contain at least 1 edge'] },
    partitionScheme: { type: String, enum: ['HASH', 'RANGE', 'METIS_KWAY'], default: 'HASH' },
    nodes: [NodeSubSchema],
    edges: [EdgeSubSchema],
    metadata: {
      avgDegree: { type: Number, default: 0.0 },
      maxDegree: { type: Number, default: 0 },
      diameter: { type: Number, default: null },
      density: { type: Number, default: 0.0 },
    },
    createdAt: { type: Date, default: Date.now },
  },
  {
    timestamps: true,
    toJSON: { virtuals: true },
    toObject: { virtuals: true },
  },
);

// Compound index for fast dataset filtering by size and topology.
GraphMeshSchema.index({ graphType: 1, vertexCount: 1 });

export default mongoose.model('GraphMesh', GraphMeshSchema);
