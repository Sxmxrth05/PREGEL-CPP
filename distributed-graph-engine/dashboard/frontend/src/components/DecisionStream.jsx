const ACTION_COLOR = {
  REDUCE_BATCH_SIZE: 'text-warning',
  MIGRATE_BOUNDARY_NODES: 'text-warning',
  TRIGGER_CHECKPOINT: 'text-accent',
  FAILOVER_WORKER: 'text-critical',
};

function formatClock(ms) {
  const d = new Date(ms);
  return `${d.toLocaleTimeString('en-GB', { hour12: false })}.${String(ms % 1000).padStart(3, '0')}`;
}

export default function DecisionStream({ decisions }) {
  if (decisions.length === 0) {
    return (
      <div className="flex h-full items-center justify-center text-[10px] text-text-muted">
        No agent decisions yet -- inject congestion or kill a worker to see the decision matrix react
      </div>
    );
  }

  return (
    <div className="h-full space-y-1.5 overflow-y-auto p-2.5 text-[9.5px] leading-relaxed">
      {decisions.map((d) => (
        <div key={d.id} className="border-l-2 pl-2" style={{ borderColor: 'var(--color-border)' }}>
          <div className="flex flex-wrap items-baseline gap-x-1.5 text-text-muted">
            <span>{formatClock(Number(d.timestampNs / 1000000n))}</span>
            <span>superstep {d.superstep}</span>
            <span>worker {d.workerId}</span>
            <span className={`font-semibold ${ACTION_COLOR[d.action] ?? 'text-text-primary'}`}>{d.action}</span>
          </div>
          <div className="text-text-primary/90">{d.justification}</div>
          {(d.parameters?.migratedVertexCount > 0 || d.parameters?.targetWorker) && (
            <div className="text-text-muted">
              {d.parameters.migratedVertexCount > 0 && <>migrated={d.parameters.migratedVertexCount} </>}
              {d.parameters.targetWorker && <>target_worker={d.parameters.targetWorker}</>}
            </div>
          )}
        </div>
      ))}
    </div>
  );
}
