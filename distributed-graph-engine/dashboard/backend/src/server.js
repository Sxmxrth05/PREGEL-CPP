import 'dotenv/config';
import express from 'express';
import cors from 'cors';
import { createServer } from 'node:http';
import mongoose from 'mongoose';
import { Server as SocketIOServer } from 'socket.io';

import jobsRouter from './routes/jobs.js';
import chaosRouter from './routes/chaos.js';
import benchmarksRouter from './routes/benchmarks.js';
import { attachSocket } from './socket.js';

const PORT = process.env.PORT || 5000;
const MONGODB_URI = process.env.MONGODB_URI || '';

const app = express();
app.use(cors());
app.use(express.json());

const httpServer = createServer(app);
const io = new SocketIOServer(httpServer, { cors: { origin: '*' } });
app.set('io', io);
attachSocket(io);

app.get('/health', (_req, res) => {
  res.json({
    status: 'ok',
    mongoConnected: mongoose.connection.readyState === 1,
    mode: 'simulation-bridge', // this backend persists/relays; it does not itself run the C++ engine (see README)
  });
});

app.use('/api/jobs', jobsRouter);
app.use('/api/chaos', chaosRouter);
app.use('/api/benchmarks', benchmarksRouter);

app.use((err, _req, res, _next) => {
  // eslint-disable-next-line no-console
  console.error(err);
  res.status(500).json({ error: 'internal_error', message: err.message });
});

async function main() {
  if (MONGODB_URI) {
    try {
      await mongoose.connect(MONGODB_URI);
      // eslint-disable-next-line no-console
      console.log(`Mongo connected: ${MONGODB_URI}`);
    } catch (err) {
      // eslint-disable-next-line no-console
      console.warn(`Mongo connection failed (${err.message}) -- API stays up, persistence endpoints will 503.`);
    }
  } else {
    // eslint-disable-next-line no-console
    console.warn('MONGODB_URI not set -- running without persistence (dashboard simulation mode still works).');
  }

  httpServer.listen(PORT, () => {
    // eslint-disable-next-line no-console
    console.log(`Pregel-CPP backend listening on :${PORT}`);
  });
}

main();
