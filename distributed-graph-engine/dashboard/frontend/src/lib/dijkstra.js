// A real, standard Dijkstra (binary-heap-free -- 20 nodes doesn't need one)
// mirroring distributed-graph-engine/src/dijkstra.cpp's C++ baseline. This
// is what "true Dijkstra computed once at load" in ui-ux-brief.md means:
// the console's superstep reveal is driven by genuinely-computed distance
// levels, not scripted numbers.
export function dijkstra(nodes, edges, source) {
  const distance = new Map(nodes.map((n) => [n.id, Infinity]));
  const parent = new Map(nodes.map((n) => [n.id, null]));
  distance.set(source, 0);

  const adjacency = new Map(nodes.map((n) => [n.id, []]));
  edges.forEach((e) => adjacency.get(e.from).push(e));

  const unsettled = new Set(nodes.map((n) => n.id));
  while (unsettled.size > 0) {
    let u = null;
    let best = Infinity;
    for (const id of unsettled) {
      if (distance.get(id) < best) {
        best = distance.get(id);
        u = id;
      }
    }
    if (u === null) break; // remaining nodes are unreachable
    unsettled.delete(u);

    for (const edge of adjacency.get(u)) {
      const candidate = distance.get(u) + edge.weight;
      if (candidate < distance.get(edge.to)) {
        distance.set(edge.to, candidate);
        parent.set(edge.to, u);
      }
    }
  }

  return { distance, parent };
}

// Groups nodes by their Dijkstra distance into ascending "levels" -- the
// BSP-style reveal unit: one level settles per superstep, exactly like a
// non-negative-weight relaxation frontier would in the real engine
// (distributed-graph-engine's bsp_master.cpp) when message latency is
// negligible relative to hop count.
export function distanceLevels(distance) {
  const byDistance = new Map();
  for (const [id, d] of distance.entries()) {
    if (d === Infinity) continue;
    if (!byDistance.has(d)) byDistance.set(d, []);
    byDistance.get(d).push(id);
  }
  return [...byDistance.entries()]
    .sort((a, b) => a[0] - b[0])
    .map(([dist, ids]) => ({ distance: dist, nodeIds: ids }));
}
