import { CartesianGrid, Line, LineChart, ResponsiveContainer, Tooltip, XAxis, YAxis } from 'recharts';

const SERIES = [
  { key: 'w1', color: '#5B8DEF' },
  { key: 'w2', color: '#4FB87A' },
  { key: 'w3', color: '#E0A94F' },
  { key: 'w4', color: '#9B7FE0' },
];

function TooltipContent({ active, payload, label }) {
  if (!active || !payload?.length) return null;
  return (
    <div className="rounded border border-border bg-surface-raised px-2 py-1.5 text-[9px] text-text-primary">
      <div className="mb-1 text-text-muted">superstep {label}</div>
      {payload.map((p) => (
        <div key={p.dataKey} style={{ color: p.color }}>
          {p.dataKey.toUpperCase()}: {p.value ?? '--'}ms
        </div>
      ))}
    </div>
  );
}

export default function TelemetryChart({ data }) {
  if (data.length === 0) {
    return (
      <div className="flex h-full items-center justify-center text-[10px] text-text-muted">
        RUN BSP to stream EWMA latency telemetry
      </div>
    );
  }

  return (
    <ResponsiveContainer width="100%" height="100%">
      <LineChart data={data} margin={{ top: 6, right: 10, bottom: 0, left: -18 }}>
        <CartesianGrid stroke="#232328" strokeDasharray="2 3" vertical={false} />
        <XAxis dataKey="superstep" tick={{ fill: '#8e8e93', fontSize: 9 }} axisLine={{ stroke: '#232328' }} tickLine={false} />
        <YAxis tick={{ fill: '#8e8e93', fontSize: 9 }} axisLine={{ stroke: '#232328' }} tickLine={false} width={34} />
        <Tooltip content={<TooltipContent />} />
        <Line
          type="monotone"
          dataKey="threshold"
          stroke="#E0503F"
          strokeWidth={1}
          strokeDasharray="4 3"
          dot={false}
          isAnimationActive={false}
          name="mu + 2*sigma"
        />
        {SERIES.map((s) => (
          <Line
            key={s.key}
            type="monotone"
            dataKey={s.key}
            stroke={s.color}
            strokeWidth={1.5}
            dot={false}
            isAnimationActive={false}
            connectNulls
          />
        ))}
      </LineChart>
    </ResponsiveContainer>
  );
}
