import { Pause, Play, RotateCcw } from 'lucide-react';
import { useState } from 'react';

const ALGORITHMS = [
  { value: 'dijkstra', label: 'Dijkstra Delta-Stepping' },
  { value: 'bellman_ford', label: 'Distributed Bellman-Ford' },
  { value: 'astar', label: 'Distributed A*' },
];

export default function ControlPanel({ engineState, onRun, onPause, onReset }) {
  const [algorithm, setAlgorithm] = useState('dijkstra');

  return (
    <div className="flex items-center gap-3 border-b border-border px-3 py-2.5 text-[10px]">
      <label className="flex items-center gap-1.5 text-text-muted">
        ALGORITHM
        <select
          value={algorithm}
          onChange={(e) => setAlgorithm(e.target.value)}
          className="rounded border border-border bg-surface-raised px-1.5 py-1 text-text-primary outline-none focus:border-accent"
        >
          {ALGORITHMS.map((a) => (
            <option key={a.value} value={a.value}>
              {a.label}
            </option>
          ))}
        </select>
      </label>

      <span className="ml-1 text-text-muted">
        (this graph's non-negative weights mean all three converge to the same distances)
      </span>

      <div className="ml-auto flex items-center gap-1.5">
        {engineState === 'RUNNING' ? (
          <button
            onClick={onPause}
            className="flex items-center gap-1 rounded border border-border bg-surface-raised px-2.5 py-1.5 text-text-primary transition-colors hover:border-accent"
          >
            <Pause size={11} /> PAUSE
          </button>
        ) : (
          <button
            onClick={onRun}
            disabled={engineState === 'ENGINE_HALTED'}
            className="flex items-center gap-1 rounded border border-accent bg-accent/10 px-2.5 py-1.5 font-semibold text-accent transition-colors hover:bg-accent/20 disabled:cursor-not-allowed disabled:opacity-40"
          >
            <Play size={11} /> RUN BSP
          </button>
        )}
        <button
          onClick={onReset}
          className="flex items-center gap-1 rounded border border-border bg-surface-raised px-2.5 py-1.5 text-text-muted transition-colors hover:border-critical hover:text-critical"
        >
          <RotateCcw size={11} /> RESET
        </button>
      </div>
    </div>
  );
}
