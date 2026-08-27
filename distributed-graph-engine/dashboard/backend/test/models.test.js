// Real end-to-end verification of the four Mongoose schemas against an
// actual (in-memory, no root/system install needed) MongoDB instance --
// not just "the file compiles". Run with `npm test`.
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import mongoose from 'mongoose';
import { MongoMemoryServer } from 'mongodb-memory-server';

import GraphMesh from '../src/models/GraphMesh.js';
import JobRun from '../src/models/JobRun.js';
import AgentDecisionLog from '../src/models/AgentDecisionLog.js';
import SuperstepTelemetry from '../src/models/SuperstepTelemetry.js';

let mongod;

before(async () => {
  mongod = await MongoMemoryServer.create();
  await mongoose.connect(mongod.getUri());
});

after(async () => {
  await mongoose.disconnect();
  await mongod.stop();
});

test('GraphMesh persists nodes/edges and enforces the graphType enum', async () => {
  const graph = await GraphMesh.create({
    name: 'test-road-network',
    graphType: 'ROAD_NETWORK',
    vertexCount: 3,
    edgeCount: 2,
    nodes: [
      { id: 0, x: 0, y: 0, initialWorkerId: 1 },
      { id: 1, x: 10, y: 0, initialWorkerId: 1 },
      { id: 2, x: 5, y: 5, initialWorkerId: 2 },
    ],
    edges: [
      { from: 0, to: 1, weight: 4.0 },
      { from: 1, to: 2, weight: 2.5 },
    ],
  });

  const found = await GraphMesh.findById(graph._id);
  assert.equal(found.nodes.length, 3);
  assert.equal(found.edges[1].weight, 2.5);

  await assert.rejects(GraphMesh.create({ name: 'bad', graphType: 'NOT_REAL', vertexCount: 2, edgeCount: 1 }));
});

test('JobRun tracks lifecycle, chaos profile, and checkpoints', async () => {
  const graph = await GraphMesh.create({ name: 'jr-graph', graphType: 'ERDOS_RENYI', vertexCount: 5, edgeCount: 5 });
  const job = await JobRun.create({
    graphId: graph._id,
    algorithm: 'DIJKSTRA',
    sourceNodeId: 0,
    workerCount: 4,
    chaosProfile: { targetWorkerId: 2, injectedLatencyMs: 250, packetLossRatio: 0.15 },
    checkpointsSaved: [{ superstep: 2, diskSizeBytes: 4096, savedAtTimestamp: new Date() }],
  });

  job.status = 'CONVERGED';
  job.totalSupersteps = 14;
  await job.save();

  const found = await JobRun.findById(job._id).populate('graphId');
  assert.equal(found.status, 'CONVERGED');
  assert.equal(found.chaosProfile.targetWorkerId, 2);
  assert.equal(found.checkpointsSaved[0].superstep, 2);
  assert.equal(found.graphId.name, 'jr-graph');
});

test('AgentDecisionLog stores a nanosecond timestamp without precision loss', async () => {
  const graph = await GraphMesh.create({ name: 'adl-graph', graphType: 'GRID_2D', vertexCount: 4, edgeCount: 4 });
  const job = await JobRun.create({ graphId: graph._id, algorithm: 'DIJKSTRA', sourceNodeId: 0, workerCount: 4 });

  const bigNs = '1724345678123456789'; // exceeds Number.MAX_SAFE_INTEGER
  const entry = await AgentDecisionLog.create({
    jobId: job._id,
    superstep: 8,
    timestampNs: bigNs,
    workerId: 2,
    action: 'MIGRATE_BOUNDARY_NODES',
    severityScore: 0.82,
    telemetrySnapshot: {
      ewmaLatencyMs: 312.4,
      rawLatencyMs: 320.1,
      clusterMeanMs: 94.2,
      clusterStdDevMs: 41.0,
      queueDepth: 12,
    },
    justification: 'Worker 2 EWMA latency exceeded mu + 2*sigma threshold for 3 consecutive supersteps.',
    parameters: { migratedVertexCount: 1250, targetWorker: 3 },
  });

  const found = await AgentDecisionLog.findById(entry._id);
  assert.equal(found.timestampNs, bigNs); // string round-trip -- no float rounding
  assert.equal(found.parameters.targetWorker, 3);

  await assert.rejects(
    AgentDecisionLog.create({
      jobId: job._id,
      superstep: 9,
      timestampNs: '1',
      workerId: 1,
      action: 'NOT_A_REAL_ACTION',
      severityScore: 0.1,
      telemetrySnapshot: { ewmaLatencyMs: 1, rawLatencyMs: 1, clusterMeanMs: 1, clusterStdDevMs: 0, queueDepth: 0 },
      justification: 'x',
    }),
  );
});

test('SuperstepTelemetry enforces one document per (jobId, superstep)', async () => {
  const graph = await GraphMesh.create({ name: 'sst-graph', graphType: 'SOCIAL_MESH', vertexCount: 6, edgeCount: 8 });
  const job = await JobRun.create({ graphId: graph._id, algorithm: 'BELLMAN_FORD', sourceNodeId: 0, workerCount: 2 });

  await SuperstepTelemetry.create({
    jobId: job._id,
    superstep: 1,
    wallClockDurationMs: 12.3,
    barrierSyncDurationMs: 2.1,
    totalMessagesInFlight: 40,
    globalActiveVertices: 6,
    workerMetrics: [
      {
        workerId: 0,
        latencyMs: 5.2,
        ewmaLatencyMs: 5.2,
        queueDepth: 3,
        memoryAllocatedBytes: 2048,
        messagesProcessed: 20,
        activeFrontierNodes: 3,
      },
    ],
  });

  await assert.rejects(
    SuperstepTelemetry.create({
      jobId: job._id,
      superstep: 1, // duplicate (jobId, superstep) -- the unique index must reject this
      wallClockDurationMs: 1,
      barrierSyncDurationMs: 1,
      totalMessagesInFlight: 1,
      globalActiveVertices: 1,
      workerMetrics: [],
    }),
  );
});
