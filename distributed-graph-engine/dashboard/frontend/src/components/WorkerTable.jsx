const WORKER_HEX = { 1: '#5B8DEF', 2: '#4FB87A', 3: '#E0A94F', 4: '#9B7FE0' };
const HEALTH_COLOR = { healthy: 'var(--color-healthy)', warning: 'var(--color-warning)', critical: 'var(--color-critical)' };

export default function WorkerTable({ workerStats, nodeOwner }) {
  const ownedCount = (w) => [...nodeOwner.values()].filter((owner) => owner === w).length;

  return (
    <table className="w-full border-collapse text-[9.5px]">
      <thead>
        <tr className="text-text-muted">
          <th className="border-b border-border px-2 py-1 text-left font-normal">WORKER</th>
          <th className="border-b border-border px-2 py-1 text-right font-normal">EWMA</th>
          <th className="border-b border-border px-2 py-1 text-right font-normal">QUEUE</th>
          <th className="border-b border-border px-2 py-1 text-right font-normal">PMR MEM</th>
          <th className="border-b border-border px-2 py-1 text-right font-normal">HEALTH</th>
        </tr>
      </thead>
      <tbody>
        {[1, 2, 3, 4].map((w) => {
          const stat = workerStats[w];
          return (
            <tr key={w} className={stat.crashed ? 'opacity-40' : undefined}>
              <td className="border-b border-border/60 px-2 py-1">
                <span className="inline-flex items-center gap-1.5">
                  <span className="h-2 w-2 rounded-sm" style={{ background: WORKER_HEX[w] }} />
                  W{w}
                </span>
              </td>
              <td className="border-b border-border/60 px-2 py-1 text-right text-text-primary">
                {stat.crashed ? '--' : `${stat.ewma.toFixed(1)}ms`}
              </td>
              <td className="border-b border-border/60 px-2 py-1 text-right text-text-primary">{ownedCount(w)}</td>
              <td className="border-b border-border/60 px-2 py-1 text-right text-text-primary">
                {(ownedCount(w) * 4.2).toFixed(1)}KB
              </td>
              <td className="border-b border-border/60 px-2 py-1 text-right">
                <span style={{ color: stat.crashed ? 'var(--color-critical)' : HEALTH_COLOR[stat.health] }}>
                  {stat.crashed ? 'CRASHED' : stat.health.toUpperCase()}
                </span>
              </td>
            </tr>
          );
        })}
      </tbody>
    </table>
  );
}
