import express from 'express';
import mongoose from 'mongoose';

import JobRun from '../models/JobRun.js';

const router = express.Router();

// POST /api/chaos/inject -- technicalrequirment.md Section 7.1.
// Body: { jobId, targetWorkerId, latencyMs, packetLoss }
router.post('/inject', async (req, res, next) => {
  try {
    const { jobId, targetWorkerId, latencyMs, packetLoss } = req.body;
    if (targetWorkerId === undefined) {
      return res.status(400).json({ error: 'bad_request', message: 'targetWorkerId required' });
    }

    if (jobId && mongoose.connection.readyState === 1) {
      await JobRun.findByIdAndUpdate(jobId, {
        chaosProfile: {
          targetWorkerId,
          injectedLatencyMs: latencyMs || 0,
          packetLossRatio: packetLoss || 0,
        },
      });
    }

    req.app.get('io').emit('chaos_injected', { targetWorkerId, latencyMs, packetLoss });
    res.json({ acknowledged: true, targetWorkerId, latencyMs, packetLoss });
  } catch (err) {
    next(err);
  }
});

// POST /api/chaos/kill-worker -- technicalrequirment.md Section 7.1.
// Body: { jobId, workerId }
// In Mode 2 (live engine) this would dispatch SIGKILL to the real worker
// process; the simulation-mode dashboard this backend currently serves
// simulates the crash/recovery client-side, so this just records it.
router.post('/kill-worker', async (req, res, next) => {
  try {
    const { jobId, workerId } = req.body;
    if (workerId === undefined) {
      return res.status(400).json({ error: 'bad_request', message: 'workerId required' });
    }

    if (jobId && mongoose.connection.readyState === 1) {
      await JobRun.findOneAndUpdate(
        { _id: jobId, 'workerStates.workerId': workerId },
        { $set: { 'workerStates.$.status': 'KILLED' } },
      );
    }

    req.app.get('io').emit('worker_killed', { workerId });
    res.json({ acknowledged: true, workerId });
  } catch (err) {
    next(err);
  }
});

export default router;
