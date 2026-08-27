import { OctagonX, ShieldAlert, Zap } from 'lucide-react';

const WORKER_HEX = { 1: '#5B8DEF', 2: '#4FB87A', 3: '#E0A94F', 4: '#9B7FE0' };

export default function ChaosConsole({ chaos, setChaos, onKillWorker, workerStats }) {
  return (
    <div className="flex flex-1 flex-col gap-2.5 px-3 py-2.5 text-[10px]">
      <div className="flex items-center gap-2 text-text-muted">
        <ShieldAlert size={12} className="text-warning" />
        <span className="tracking-wide">LIVE CHAOS INJECTION</span>
      </div>

      <div className="flex items-center gap-2">
        <span className="w-20 text-text-muted">TARGET</span>
        <select
          value={chaos.targetWorker}
          onChange={(e) => setChaos({ targetWorker: Number(e.target.value) })}
          className="rounded border border-border bg-surface-raised px-1.5 py-1 text-text-primary outline-none focus:border-accent"
          style={{ color: WORKER_HEX[chaos.targetWorker] }}
        >
          {[1, 2, 3, 4].map((w) => (
            <option key={w} value={w} style={{ color: WORKER_HEX[w] }}>
              Worker {w}
            </option>
          ))}
        </select>
        {workerStats[chaos.targetWorker]?.crashed && <span className="text-critical">CRASHED</span>}
      </div>

      <label className="flex items-center gap-2">
        <span className="w-20 shrink-0 text-text-muted">LATENCY</span>
        <input
          type="range"
          min="50"
          max="600"
          step="10"
          value={chaos.latencyMs}
          onChange={(e) => setChaos({ latencyMs: Number(e.target.value) })}
          className="h-1 flex-1 accent-warning"
        />
        <span className="w-12 text-right text-text-primary">{chaos.latencyMs}ms</span>
      </label>

      <label className="flex items-center gap-2">
        <span className="w-20 shrink-0 text-text-muted">PKT LOSS</span>
        <input
          type="range"
          min="0"
          max="30"
          step="1"
          value={Math.round(chaos.packetLoss * 100)}
          onChange={(e) => setChaos({ packetLoss: Number(e.target.value) / 100 })}
          className="h-1 flex-1 accent-critical"
        />
        <span className="w-12 text-right text-text-primary">{Math.round(chaos.packetLoss * 100)}%</span>
      </label>

      <div className="mt-1 flex gap-2">
        <button
          onClick={() => setChaos((prev) => ({ ...prev, injecting: !prev.injecting }))}
          className={`flex flex-1 items-center justify-center gap-1.5 rounded border px-2 py-1.5 font-semibold transition-colors ${
            chaos.injecting
              ? 'border-warning bg-warning/15 text-warning'
              : 'border-border bg-surface-raised text-text-muted hover:border-warning hover:text-warning'
          }`}
        >
          <Zap size={11} /> {chaos.injecting ? 'INJECTING' : 'INJECT CONGESTION'}
        </button>
        <button
          onClick={() => onKillWorker(chaos.targetWorker)}
          className="flex items-center justify-center gap-1.5 rounded border border-critical/40 bg-critical/10 px-2.5 py-1.5 font-semibold text-critical transition-colors hover:bg-critical/20"
        >
          <OctagonX size={11} /> SIGKILL
        </button>
      </div>
    </div>
  );
}
