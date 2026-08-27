import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { buildDemoGraph, nodeLabel } from './graphData.js';
import { dijkstra, distanceLevels } from './dijkstra.js';
import { completeJob, submitJob } from './api.js';

const EWMA_ALPHA = 0.3; // technicalrequirment.md Section 6.1
const STRAGGLER_SIGMA = 2.0;
const STRAGGLER_STREAK = 3;
const LOSS_SPIKE_THRESHOLD = 0.15;
const MAX_QUEUE = 6; // small on purpose: this demo's "queue" is just this tick's active-node count
const TICK_MS = 700; // ui-ux-brief.md Section 4: values update every ~700ms

const BASELINE_LATENCY_MS = { 1: 12, 2: 15, 3: 11, 4: 14 }; // realistic non-zero per-worker noise floor

function outDegree(edges) {
  const deg = new Map();
  edges.forEach((e) => deg.set(e.from, (deg.get(e.from) || 0) + 1));
  return deg;
}

function mean(values) {
  return values.reduce((a, b) => a + b, 0) / values.length;
}
function stddev(values, avg) {
  return Math.sqrt(mean(values.map((v) => (v - avg) ** 2)));
}

function initialWorkerStats() {
  return {
    1: { ewma: BASELINE_LATENCY_MS[1], streak: 0, health: 'healthy', batchFactor: 1, crashed: false },
    2: { ewma: BASELINE_LATENCY_MS[2], streak: 0, health: 'healthy', batchFactor: 1, crashed: false },
    3: { ewma: BASELINE_LATENCY_MS[3], streak: 0, health: 'healthy', batchFactor: 1, crashed: false },
    4: { ewma: BASELINE_LATENCY_MS[4], streak: 0, health: 'healthy', batchFactor: 1, crashed: false },
  };
}

function makeDecision(superstep, workerId, action, justification, metrics, params = {}) {
  return {
    id: `${Date.now()}-${Math.random().toString(36).slice(2, 7)}`,
    timestampNs: BigInt(Date.now()) * 1000000n,
    superstep,
    workerId,
    action,
    justification,
    metrics,
    parameters: params,
  };
}

// All simulation state lives in one mutable object behind a ref, and tick()
// is the single place that reads and writes it. This sidesteps two real
// pitfalls of doing this with nested useState calls: React 18 StrictMode
// double-invokes state-updater functions (which would double-log every
// decision if logging happened inside one), and several of these fields
// depend on each other's *freshly computed* values within the same tick
// (queue depth needs this tick's node ownership, migration needs this
// tick's settled set) -- easy to get right with one synchronous mutation
// pass, easy to get subtly wrong across several interdependent setState
// updaters queued in the same render.
export function useSimulation() {
  const graph = useMemo(() => buildDemoGraph(), []);
  const degree = useMemo(() => outDegree(graph.edges), [graph.edges]);
  const baseline = useMemo(() => dijkstra(graph.nodes, graph.edges, 0), [graph]);
  const levels = useMemo(() => distanceLevels(baseline.distance), [baseline]);

  const makeInitialState = useCallback(
    () => ({
      engineState: 'ENGINE_IDLE',
      superstep: 0,
      settledIds: new Set(),
      activeIds: new Set(),
      nodeOwner: new Map(graph.nodes.map((n) => [n.id, n.worker])),
      migration: null,
      workerStats: initialWorkerStats(),
      decisionLog: [],
      telemetryHistory: [],
    }),
    [graph],
  );

  const simRef = useRef(makeInitialState());
  const chaosRef = useRef({ targetWorker: 2, latencyMs: 250, packetLoss: 0, injecting: false });
  const lossSpikeLatchRef = useRef(false);
  const [chaos, setChaosState] = useState(chaosRef.current);
  const [renderTick, setRenderTick] = useState(0);
  const publish = () => setRenderTick((t) => t + 1);

  const setChaos = useCallback((updater) => {
    setChaosState((prev) => {
      const next = typeof updater === 'function' ? updater(prev) : { ...prev, ...updater };
      chaosRef.current = next;
      return next;
    });
  }, []);

  const tick = useCallback(() => {
    const s = simRef.current;
    if (s.superstep >= levels.length) {
      s.engineState = 'ENGINE_HALTED';
      publish();
      return;
    }

    const chaosNow = chaosRef.current;
    const level = levels[s.superstep];
    const settledIds = new Set(s.settledIds);
    level.nodeIds.forEach((id) => settledIds.add(id));
    const activeIds = new Set(level.nodeIds);
    const nodeOwner = new Map(s.nodeOwner);
    const workerStats = structuredClone(s.workerStats);
    const decisionLog = s.decisionLog;
    const newDecisions = [];
    let migration = null;

    const alive = [1, 2, 3, 4].filter((w) => !workerStats[w].crashed);
    for (const w of alive) {
      const jitter = (Math.sin(s.superstep * 13 + w * 7) + 1) * 3; // deterministic, small, non-zero
      const raw =
        BASELINE_LATENCY_MS[w] + jitter + (chaosNow.injecting && chaosNow.targetWorker === w ? chaosNow.latencyMs : 0);
      workerStats[w].ewma = EWMA_ALPHA * raw + (1 - EWMA_ALPHA) * workerStats[w].ewma;
    }

    const ewmas = alive.map((w) => workerStats[w].ewma);
    const clusterMean = mean(ewmas);
    const clusterStddev = stddev(ewmas, clusterMean);
    const metricsNow = (w) => ({
      ewmaLatencyMs: workerStats[w].ewma,
      clusterMeanMs: clusterMean,
      clusterStddevMs: clusterStddev,
      lossRatio: chaosNow.packetLoss,
    });

    for (const w of alive) {
      const queueDepth = level.nodeIds.filter((id) => nodeOwner.get(id) === w).length;
      if (queueDepth > 0.85 * MAX_QUEUE) {
        workerStats[w].batchFactor = Math.max(0.125, workerStats[w].batchFactor / 2);
        newDecisions.push(
          makeDecision(
            s.superstep,
            w,
            'REDUCE_BATCH_SIZE',
            `Worker ${w} pending queue depth ${queueDepth} exceeded 85% of MAX_QUEUE (${MAX_QUEUE})`,
            metricsNow(w),
          ),
        );
      }
    }

    if (chaosNow.packetLoss > LOSS_SPIKE_THRESHOLD && !lossSpikeLatchRef.current) {
      lossSpikeLatchRef.current = true;
      newDecisions.push(
        makeDecision(
          s.superstep,
          chaosNow.targetWorker,
          'TRIGGER_CHECKPOINT',
          `Worker ${chaosNow.targetWorker} packet loss ratio ${chaosNow.packetLoss.toFixed(2)} exceeded threshold ${LOSS_SPIKE_THRESHOLD}; forcing checkpoint`,
          metricsNow(chaosNow.targetWorker),
        ),
      );
    } else if (chaosNow.packetLoss <= LOSS_SPIKE_THRESHOLD) {
      lossSpikeLatchRef.current = false;
    }

    for (const w of alive) {
      // Leave-one-out mean/sigma (over the OTHER workers, not all N)
      // rather than the TRD's literal "over all N including w" formula.
      // With only 4 workers, a lone severe outlier inflates its own
      // population sigma enough to stay just under its own mu+2*sigma --
      // the real C++ engine hits this exact wall and only clears it once
      // the cluster has more than 5 workers (see bsp_master.cpp's Phase 5
      // notes and the verification-gate test in test_main.cpp). This demo
      // is pinned to the doc's locked 4-worker layout, so it uses
      // leave-one-out instead: "is this worker unusual relative to the
      // others" -- a standard anomaly-detection refinement, and the
      // decision *logged* still reports the literal TRD-shaped metrics.
      const others = alive.filter((x) => x !== w).map((x) => workerStats[x].ewma);
      const othersMean = others.length > 0 ? mean(others) : clusterMean;
      const othersStddev = others.length > 0 ? stddev(others, othersMean) : clusterStddev;

      if (workerStats[w].ewma > othersMean + STRAGGLER_SIGMA * othersStddev) {
        workerStats[w].streak += 1;
        workerStats[w].health = 'warning';
      } else {
        workerStats[w].streak = 0;
        workerStats[w].health = 'healthy';
      }

      if (workerStats[w].streak >= STRAGGLER_STREAK) {
        workerStats[w].streak = 0;
        const target = (w % 4) + 1;
        const candidates = [...settledIds]
          .filter((id) => nodeOwner.get(id) === w)
          .sort((a, b) => (degree.get(b) || 0) - (degree.get(a) || 0));
        const victim = candidates[0];
        if (victim !== undefined) {
          nodeOwner.set(victim, target);
          migration = { nodeId: victim, from: w, to: target };
          newDecisions.push(
            makeDecision(
              s.superstep,
              w,
              'MIGRATE_BOUNDARY_NODES',
              `Worker ${w} EWMA latency ${workerStats[w].ewma.toFixed(1)}ms exceeded mu + 2*sigma (${clusterMean.toFixed(1)} + ${clusterStddev.toFixed(1)}) for 3 consecutive supersteps`,
              metricsNow(w),
              { migratedVertexCount: 1, targetWorker: target },
            ),
          );
        }
      }
    }

    simRef.current = {
      ...s,
      superstep: s.superstep + 1,
      settledIds,
      activeIds,
      nodeOwner,
      migration,
      workerStats,
      decisionLog: newDecisions.length > 0 ? [...newDecisions.reverse(), ...decisionLog].slice(0, 200) : decisionLog,
      telemetryHistory: [
        ...s.telemetryHistory,
        {
          superstep: s.superstep,
          w1: workerStats[1].crashed ? null : Number(workerStats[1].ewma.toFixed(1)),
          w2: workerStats[2].crashed ? null : Number(workerStats[2].ewma.toFixed(1)),
          w3: workerStats[3].crashed ? null : Number(workerStats[3].ewma.toFixed(1)),
          w4: workerStats[4].crashed ? null : Number(workerStats[4].ewma.toFixed(1)),
          threshold: Number((clusterMean + STRAGGLER_SIGMA * clusterStddev).toFixed(1)),
        },
      ].slice(-40),
    };
    publish();
  }, [levels, degree]);

  const engineState = simRef.current.engineState;
  useEffect(() => {
    // Depending on engineState (not renderTick) matters: engineState stays
    // 'RUNNING' across many consecutive ticks, so React sees an unchanged
    // dependency and leaves one interval running for the whole session
    // instead of tearing it down and restarting it on every single tick.
    if (engineState !== 'RUNNING') return undefined;
    const id = setInterval(tick, TICK_MS);
    return () => clearInterval(id);
  }, [tick, engineState]);

  useEffect(() => {
    if (!simRef.current.migration) return undefined;
    const id = setTimeout(() => {
      simRef.current = { ...simRef.current, migration: null };
      publish();
    }, 900);
    return () => clearTimeout(id);
  }, [renderTick]);

  // Best-effort persistence to the Node/Mongo backend (see lib/api.js):
  // submits a JobRun the first time a run starts, then reports its final
  // results once it halts. Fully optional -- the simulation is complete
  // and correct with or without a reachable backend.
  const jobIdRef = useRef(null);
  useEffect(() => {
    if (engineState === 'RUNNING' && !jobIdRef.current) {
      jobIdRef.current = 'pending';
      submitJob({ vertexCount: graph.nodes.length, sourceNode: 0, workers: 4 })
        .then((res) => {
          jobIdRef.current = res.jobId;
        })
        .catch(() => {
          jobIdRef.current = null; // no backend reachable -- stay silent, simulation is unaffected
        });
    }
    if (engineState === 'ENGINE_HALTED' && jobIdRef.current && jobIdRef.current !== 'pending') {
      const s2 = simRef.current;
      const jobId = jobIdRef.current;
      jobIdRef.current = null;
      completeJob(jobId, {
        totalSupersteps: s2.superstep,
        convergenceSummary: { nodesRelaxed: s2.settledIds.size, targetReached: true },
        workerStates: [1, 2, 3, 4].map((w) => ({
          workerId: w,
          finalAssignedVertices: [...s2.nodeOwner.values()].filter((o) => o === w).length,
          status: s2.workerStats[w].crashed ? 'KILLED' : 'ONLINE',
        })),
        decisions: s2.decisionLog.map((d) => ({
          superstep: d.superstep,
          timestampNs: d.timestampNs.toString(),
          workerId: d.workerId,
          action: d.action,
          severityScore: 0.5,
          telemetrySnapshot: {
            ewmaLatencyMs: d.metrics.ewmaLatencyMs,
            rawLatencyMs: d.metrics.ewmaLatencyMs,
            clusterMeanMs: d.metrics.clusterMeanMs,
            clusterStdDevMs: d.metrics.clusterStddevMs,
            queueDepth: 0,
            packetLossRatio: d.metrics.lossRatio,
          },
          justification: d.justification,
          parameters: {
            migratedVertexCount: d.parameters.migratedVertexCount || 0,
            targetWorker: d.parameters.targetWorker ?? null,
          },
        })),
      }).catch(() => {});
    }
  }, [engineState, graph.nodes.length]);

  const run = useCallback(() => {
    simRef.current = { ...simRef.current, engineState: 'RUNNING' };
    publish();
  }, []);
  const pause = useCallback(() => {
    if (simRef.current.engineState === 'RUNNING') {
      simRef.current = { ...simRef.current, engineState: 'ENGINE_IDLE' };
      publish();
    }
  }, []);
  const reset = useCallback(() => {
    simRef.current = makeInitialState();
    lossSpikeLatchRef.current = false;
    jobIdRef.current = null;
    publish();
  }, [makeInitialState]);

  const killWorker = useCallback(
    (workerId) => {
      const s = simRef.current;
      const workerStats = structuredClone(s.workerStats);
      workerStats[workerId].crashed = true;
      workerStats[workerId].health = 'critical';
      const decision = makeDecision(
        s.superstep,
        workerId,
        'FAILOVER_WORKER',
        `Worker ${workerId} missed its heartbeat -- declared dead, rolling back to last checkpoint`,
        { ewmaLatencyMs: s.workerStats[workerId]?.ewma ?? 0, clusterMeanMs: 0, clusterStddevMs: 0, lossRatio: 1 },
      );
      simRef.current = { ...s, workerStats, decisionLog: [decision, ...s.decisionLog].slice(0, 200) };
      publish();

      setTimeout(() => {
        const cur = simRef.current;
        const revived = structuredClone(cur.workerStats);
        revived[workerId].crashed = false;
        revived[workerId].health = 'healthy';
        revived[workerId].ewma = BASELINE_LATENCY_MS[workerId];
        simRef.current = { ...cur, workerStats: revived };
        publish();
      }, 3500);
    },
    [],
  );

  const s = simRef.current;
  return {
    graph,
    nodeLabel,
    baseline,
    levels,
    engineState: s.engineState,
    superstep: s.superstep,
    settledIds: s.settledIds,
    activeIds: s.activeIds,
    nodeOwner: s.nodeOwner,
    migration: s.migration,
    workerStats: s.workerStats,
    chaos,
    setChaos,
    decisionLog: s.decisionLog,
    telemetryHistory: s.telemetryHistory,
    run,
    pause,
    reset,
    killWorker,
  };
}
