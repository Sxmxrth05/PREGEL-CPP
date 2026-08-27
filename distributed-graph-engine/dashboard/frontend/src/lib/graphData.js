// Fixed demo graph per doc_file/ui-ux-brief.md's locked console spec:
// 20 nodes across 4 worker shards (5 each), 46 directed weighted edges
// (40 intra-shard solid + 6 cross-shard dashed). Hand-authored, not
// generated, so the layout and worker coloring are stable across reloads.

export const WORKER_COLORS = {
  1: 'var(--color-w1)',
  2: 'var(--color-w2)',
  3: 'var(--color-w3)',
  4: 'var(--color-w4)',
};

const CLUSTER_CENTERS = {
  1: [190, 140],
  2: [630, 140],
  3: [190, 380],
  4: [630, 380],
};

function pentagon(center, radius) {
  const [cx, cy] = center;
  return Array.from({ length: 5 }, (_, i) => {
    const angle = -Math.PI / 2 + (i * 2 * Math.PI) / 5;
    return [cx + radius * Math.cos(angle), cy + radius * Math.sin(angle)];
  });
}

function buildNodes() {
  const nodes = [];
  for (let w = 1; w <= 4; w += 1) {
    const positions = pentagon(CLUSTER_CENTERS[w], 75);
    for (let i = 0; i < 5; i += 1) {
      const id = (w - 1) * 5 + i;
      nodes.push({ id, worker: w, x: positions[i][0], y: positions[i][1] });
    }
  }
  return nodes;
}

function intraShardEdges() {
  const edges = [];
  for (let w = 1; w <= 4; w += 1) {
    const base = (w - 1) * 5;
    const ring = [
      [0, 1],
      [1, 2],
      [2, 3],
      [3, 4],
      [4, 0],
    ];
    const chords = [
      [0, 2],
      [1, 3],
      [2, 4],
      [3, 0],
      [4, 1],
    ];
    [...ring, ...chords].forEach(([a, b], i) => {
      edges.push({ from: base + a, to: base + b, cross: false, weightSeed: base * 10 + i });
    });
  }
  return edges;
}

function crossShardEdges() {
  return [
    { from: 4, to: 5, cross: true, weightSeed: 101 }, // W1 -> W2
    { from: 9, to: 10, cross: true, weightSeed: 102 }, // W2 -> W3
    { from: 14, to: 15, cross: true, weightSeed: 103 }, // W3 -> W4
    { from: 19, to: 0, cross: true, weightSeed: 104 }, // W4 -> W1 (ring closure)
    { from: 2, to: 12, cross: true, weightSeed: 105 }, // W1 -> W3 (shortcut)
    { from: 7, to: 17, cross: true, weightSeed: 106 }, // W2 -> W4 (shortcut)
  ];
}

function weightFor(seed) {
  return ((seed * 7 + 3) % 9) + 1; // deterministic 1..9 spread, no RNG needed
}

export function buildDemoGraph() {
  const nodes = buildNodes();
  const edges = [...intraShardEdges(), ...crossShardEdges()].map((e) => ({
    from: e.from,
    to: e.to,
    cross: e.cross,
    weight: weightFor(e.weightSeed),
  }));
  return { nodes, edges };
}

export function nodeLabel(id) {
  return `N${String(id).padStart(2, '0')}`;
}
