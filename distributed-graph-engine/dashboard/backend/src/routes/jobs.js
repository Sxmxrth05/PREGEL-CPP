import express from 'express';
import mongoose from 'mongoose';

import GraphMesh from '../models/GraphMesh.js';
import JobRun from '../models/JobRun.js';
import SuperstepTelemetry from '../models/SuperstepTelemetry.js';
import AgentDecisionLog from '../models/AgentDecisionLog.js';
import { broadcastJobCompleted } from '../socket.js';

const router = express.Router();

function requireDb(_req, res, next) {
  if (mongoose.connection.readyState !== 1) {
    return res.status(503).json({ error: 'db_unavailable', message: 'MongoDB is not connected.' });
  }
  next();
}

// POST /api/jobs/submit -- technicalrequirment.md Section 7.1.
// Body: { algorithm, graphType, vertexCount, sourceNode, workers, nodes?, edges? }
router.post('/submit', requireDb, async (req, res, next) => {
  try {
    const { algorithm, graphType, vertexCount, sourceNode, workers, nodes, edges, name } = req.body;
    if (!algorithm || !graphType || !vertexCount || sourceNode === undefined || !workers) {
      return res.status(400).json({ error: 'bad_request', message: 'missing required fields' });
    }

    const graph = await GraphMesh.create({
      name: name || `${graphType}-${vertexCount}v-${Date.now()}`,
      graphType,
      vertexCount,
      edgeCount: Array.isArray(edges) ? edges.length : Math.max(1, vertexCount),
      nodes: Array.isArray(nodes) ? nodes : [],
      edges: Array.isArray(edges) ? edges : [],
    });

    const job = await JobRun.create({
      graphId: graph._id,
      algorithm,
      sourceNodeId: sourceNode,
      workerCount: workers,
      status: 'INITIALIZING',
    });

    res.json({ jobId: job._id, status: job.status });
  } catch (err) {
    next(err);
  }
});

// POST /api/jobs/:id/complete -- extension beyond the TRD's literal endpoint
// list: the frontend's client-side simulation drives its own render loop
// (per Phase 6's simulation-first scope), then reports its final results
// here so JobRun/SuperstepTelemetry/AgentDecisionLog persistence -- the
// whole point of Section 6.2's schemas -- actually gets exercised.
router.post('/:id/complete', requireDb, async (req, res, next) => {
  try {
    const { totalSupersteps, executionTimeMs, convergenceSummary, workerStates, telemetryTicks, decisions } =
      req.body;

    const job = await JobRun.findByIdAndUpdate(
      req.params.id,
      {
        status: 'CONVERGED',
        totalSupersteps: totalSupersteps || 0,
        executionTimeMs: executionTimeMs || 0,
        convergenceSummary: convergenceSummary || {},
        workerStates: workerStates || [],
      },
      { new: true },
    );
    if (!job) return res.status(404).json({ error: 'not_found' });

    if (Array.isArray(telemetryTicks) && telemetryTicks.length > 0) {
      await SuperstepTelemetry.insertMany(
        telemetryTicks.map((t) => ({ ...t, jobId: job._id })),
        { ordered: false },
      ).catch(() => {}); // duplicate (jobId, superstep) on a re-post is fine to ignore
    }
    if (Array.isArray(decisions) && decisions.length > 0) {
      await AgentDecisionLog.insertMany(decisions.map((d) => ({ ...d, jobId: job._id })));
    }

    const io = req.app.get('io');
    broadcastJobCompleted(io, { jobId: job._id, executionTimeMs, totalSupersteps });

    res.json({ jobId: job._id, status: job.status });
  } catch (err) {
    next(err);
  }
});

router.get('/:id', requireDb, async (req, res, next) => {
  try {
    const job = await JobRun.findById(req.params.id).populate('graphId');
    if (!job) return res.status(404).json({ error: 'not_found' });
    res.json(job);
  } catch (err) {
    next(err);
  }
});

export default router;
