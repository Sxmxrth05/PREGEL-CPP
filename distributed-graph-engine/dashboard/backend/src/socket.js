// Socket.IO event surface per technicalrequirment.md Section 7.2:
// telemetry_tick / agent_decision / job_completed, server -> client.
// In simulation mode the frontend computes its own ticks locally and
// doesn't need this round trip to render itself; this wiring exists so a
// second viewer (or a future live C++ bridge) can watch the same run.
export function attachSocket(io) {
  io.on('connection', (socket) => {
    // eslint-disable-next-line no-console
    console.log(`socket connected: ${socket.id}`);
    socket.on('disconnect', () => {
      // eslint-disable-next-line no-console
      console.log(`socket disconnected: ${socket.id}`);
    });
  });
}

export function broadcastTelemetryTick(io, payload) {
  io.emit('telemetry_tick', payload);
}

export function broadcastAgentDecision(io, payload) {
  io.emit('agent_decision', payload);
}

export function broadcastJobCompleted(io, payload) {
  io.emit('job_completed', payload);
}
