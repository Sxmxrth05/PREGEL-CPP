#pragma once

#include <cstddef>

namespace pregel::worker {

// Runs on the worker side of a connected IPC fd (from socketpair, post-fork).
// Handles kInitShard (map the shared-memory graph shard), kTaskBatch (run
// each source vertex's Dijkstra query on the thread pool, reply with
// checksummed results), and kShutdown (ack and return). Installs
// SIGINT/SIGTERM handlers so a direct signal, not just the IPC kShutdown
// message, also unblocks a pending read and produces a clean exit.
int worker_main(int fd, std::size_t thread_count);

} // namespace pregel::worker
