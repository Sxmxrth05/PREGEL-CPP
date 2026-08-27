# Multi-stage build for the C++ engine (Phases 1-5). Root inside the
# builder stage means apt just works here, unlike the sandboxed WSL
# environment this project was developed in (which had no sudo -- see
# README.md's build-environment notes for why cmake was pip-installed
# there instead).
FROM ubuntu:24.04 AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ca-certificates git \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt ./
COPY include ./include
COPY src ./src
COPY benchmarks ./benchmarks
COPY tests ./tests

# Release, no sanitizers -- this is the runtime image, not the dev/test one.
# (Sanitizer/TSan verification runs in CI/local dev against build/ and
# build-tsan/, per README.md; it doesn't belong in the shipped container.)
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPREGEL_SANITIZER=none \
    && cmake --build build -j"$(nproc)" --target \
        pregel_master pregel_net_demo pregel_bsp_demo pregel_benchmarks

FROM ubuntu:24.04 AS runtime
RUN apt-get update && apt-get install -y --no-install-recommends libstdc++6 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY --from=builder /src/build/pregel_master ./
COPY --from=builder /src/build/pregel_net_demo ./
COPY --from=builder /src/build/pregel_bsp_demo ./
COPY --from=builder /src/build/pregel_benchmarks ./

# There is no long-running "engine service" here on purpose: every one of
# these binaries forks its own workers as child *processes* (via fork(),
# tested extensively across Phases 2-5) within THIS ONE container and
# terminates when the run completes -- there's no multi-container "1
# master + N worker" topology to start, because that isn't how the code
# is architected (see README.md's Phase 2-4 notes). Use `docker compose
# run engine <binary> <args>` for a one-shot run, e.g.:
#   docker compose run --rm engine ./pregel_bsp_demo 20000 4 5
ENTRYPOINT ["./pregel_bsp_demo"]
CMD ["20000", "4", "5"]
