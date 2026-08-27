import { Activity, ExternalLink } from 'lucide-react';

const STATE_LABEL = {
  ENGINE_IDLE: 'ENGINE_IDLE',
  RUNNING: 'ENGINE_RUNNING',
  ENGINE_HALTED: 'ENGINE_HALTED',
};

const STATE_COLOR = {
  ENGINE_IDLE: 'bg-text-muted',
  RUNNING: 'bg-accent',
  ENGINE_HALTED: 'bg-healthy',
};

export default function TopNav({ superstep, levelsCount, activeCount, engineState }) {
  return (
    <header className="flex h-12 shrink-0 items-center justify-between border-b border-border bg-surface px-4 text-[11px]">
      <div className="flex items-center gap-3">
        <span className="font-semibold tracking-wide text-text-primary">PREGEL-CPP</span>
        <span className="text-text-muted">// BSP DISTRIBUTED GRAPH ENGINE</span>
        <span className="rounded border border-border px-1.5 py-0.5 text-[9px] tracking-wider text-text-muted">
          C++20 POSIX CORE
        </span>
      </div>

      <div className="flex items-center gap-4 tracking-wide text-text-muted">
        <span>
          SUPERSTEP <span className="text-text-primary">{superstep}</span>/{levelsCount}
        </span>
        <span>
          FRONTIER <span className="text-text-primary">{activeCount}</span>
        </span>
        <span className="flex items-center gap-1.5">
          <Activity size={12} className="text-accent" />
          <span className={`h-1.5 w-1.5 rounded-full ${STATE_COLOR[engineState] ?? 'bg-text-muted'}`} />
          {STATE_LABEL[engineState] ?? engineState}
        </span>
      </div>

      <div className="flex items-center gap-3">
        <span className="rounded border border-border px-1.5 py-0.5 text-[9px] tracking-wider text-warning">
          MODE: INTERACTIVE DEMO
        </span>
        <a
          href="https://github.com"
          target="_blank"
          rel="noreferrer"
          className="flex items-center gap-1 text-text-muted transition-colors hover:text-text-primary"
        >
          <ExternalLink size={13} />
        </a>
      </div>
    </header>
  );
}
