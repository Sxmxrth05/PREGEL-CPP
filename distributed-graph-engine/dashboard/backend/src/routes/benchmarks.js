import express from 'express';
import mongoose from 'mongoose';

import JobRun from '../models/JobRun.js';

const router = express.Router();

// GET /api/benchmarks/history -- technicalrequirment.md Section 7.1.
// Returns historical runs, most recent first (backendschema.md's
// { createdAt: -1 } index exists specifically for this query).
router.get('/history', async (req, res, next) => {
  try {
    if (mongoose.connection.readyState !== 1) {
      return res.status(503).json({ error: 'db_unavailable', message: 'MongoDB is not connected.' });
    }
    const limit = Math.min(parseInt(req.query.limit, 10) || 20, 100);
    const runs = await JobRun.find().sort({ createdAt: -1 }).limit(limit).populate('graphId', 'name graphType vertexCount');
    res.json(runs);
  } catch (err) {
    next(err);
  }
});

export default router;
