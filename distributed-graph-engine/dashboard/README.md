# Pregel-CPP Dashboard (MERN Stack Tier)

This directory contains the Node.js Express backend and React 19 Vite frontend dashboard for the `Pregel-CPP` Distributed Graph Processing Engine.

## Architecture

- **`frontend/`**: React 19 + Vite + Tailwind CSS v4 split-horizon dashboard.
  - Interactive Cytoscape.js graph canvas with worker-color-coded partitioning.
  - Streaming Recharts EWMA P95 latency and queue depth telemetry charts.
  - Real-time JSON AI decision audit feed.
  - Controls for execution (`RUN`, `PAUSE`, `RESET`) and chaos injection (`INJECT CONGESTION`, `SIGKILL WORKER`).
  - Standalone in-browser simulation engine (`useSimulation.js`) with client-side Dijkstra algorithm and Phase 5 EWMA decision matrix for instant deployment (e.g. Vercel).
- **`backend/`**: Node.js v20 + Express + Socket.IO API orchestrator.
  - Persists jobs, graphs, agent decisions, and superstep telemetry using Mongoose schemas ([`doc_file/backendschema.md`](../../doc_file/backendschema.md)).
  - Tested with `mongodb-memory-server` and supports running with or without MongoDB connected (`mongoConnected: false` fallback).

## Running Locally

### 1. Running the Frontend (Simulation Mode)

```bash
cd dashboard/frontend
npm install
npm run dev
```

Open `http://localhost:5173` in your browser. The dashboard runs in full interactive simulation mode out of the box.

### 2. Running the Backend API Server

```bash
cd dashboard/backend
npm install
npm run dev
```

The Express API server starts on `http://localhost:5000`. You can run backend tests using `npm test`.

### 3. Docker Compose (Full Stack)

From the project root:

```bash
docker compose up --build
```
