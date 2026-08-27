const WORKER_HEX = { 1: '#5B8DEF', 2: '#4FB87A', 3: '#E0A94F', 4: '#9B7FE0' };

function edgeKey(e) {
  return `${e.from}-${e.to}`;
}

export default function GraphCanvas({ graph, nodeLabel, baseline, settledIds, activeIds, nodeOwner, migration }) {
  const migratingNodeId = migration?.nodeId;

  return (
    <svg viewBox="0 0 820 500" className="h-full w-full" role="img" aria-label="BSP graph partition canvas">
      <defs>
        <marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
          <path d="M0,0 L10,5 L0,10 z" fill="#3a3a40" />
        </marker>
      </defs>

      {graph.edges.map((e) => {
        const a = graph.nodes[e.from];
        const b = graph.nodes[e.to];
        const bothSettled = settledIds.has(e.from) && settledIds.has(e.to);
        return (
          <line
            key={edgeKey(e)}
            x1={a.x}
            y1={a.y}
            x2={b.x}
            y2={b.y}
            stroke={bothSettled ? '#3a3a40' : '#232328'}
            strokeWidth={e.cross ? 1.1 : 1}
            strokeDasharray={e.cross ? '4 3' : undefined}
            markerEnd="url(#arrow)"
          />
        );
      })}

      {graph.nodes.map((node) => {
        const owner = nodeOwner.get(node.id) ?? node.worker;
        const settled = settledIds.has(node.id);
        const active = activeIds.has(node.id);
        const dist = baseline.distance.get(node.id);
        const color = WORKER_HEX[owner];
        const isMigrating = node.id === migratingNodeId;

        return (
          <g key={node.id} transform={`translate(${node.x},${node.y})`}>
            {active && (
              <circle r="11" fill="none" stroke={color} strokeWidth="1.5" opacity="0.8">
                <animate attributeName="r" values="11;20;11" dur="1.4s" repeatCount="indefinite" />
                <animate attributeName="opacity" values="0.8;0;0.8" dur="1.4s" repeatCount="indefinite" />
              </circle>
            )}
            <circle
              r="11"
              fill={settled ? '#131316' : '#0a0a0b'}
              stroke={settled ? color : '#3a3a40'}
              strokeWidth={isMigrating ? 2.5 : 1.5}
              style={{ transition: 'stroke 0.6s ease' }}
            />
            <text textAnchor="middle" dy="-1" fontSize="8.5" fill={settled ? '#ededef' : '#8e8e93'} fontFamily="var(--font-mono)">
              {nodeLabel(node.id)}
            </text>
            <text textAnchor="middle" dy="9" fontSize="7" fill="#3fd0e0" fontFamily="var(--font-mono)">
              {settled ? dist : '∞'}
            </text>
          </g>
        );
      })}
    </svg>
  );
}
