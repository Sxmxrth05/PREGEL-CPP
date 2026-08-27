// Thin client for the Node/Express bridge (technicalrequirment.md Section
// 7.1). Every call is best-effort: if the backend or its MongoDB aren't
// reachable, callers swallow the rejection -- the simulation console is
// fully functional without a backend (ui-ux-brief.md: "no backend required
// for the demo to be legitimate"), persistence is a bonus when one's up.
const API_URL = import.meta.env.VITE_API_URL || 'http://localhost:5000';

async function postJson(path, body) {
  const res = await fetch(`${API_URL}${path}`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body),
  });
  if (!res.ok) throw new Error(`${path} -> ${res.status}`);
  return res.json();
}

export async function submitJob({ vertexCount, sourceNode, workers }) {
  return postJson('/api/jobs/submit', {
    algorithm: 'DIJKSTRA',
    graphType: 'SYNTHETIC_SCALE_FREE',
    vertexCount,
    sourceNode,
    workers,
    name: `sim-console-${Date.now()}`,
  });
}

export async function completeJob(jobId, payload) {
  return postJson(`/api/jobs/${jobId}/complete`, payload);
}

export { API_URL };
