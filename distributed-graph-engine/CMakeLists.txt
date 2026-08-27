cmake_minimum_required(VERSION 3.20)
project(pregel_cpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

find_package(Threads REQUIRED)

# "address"  -> ASan + UBSan (default; correctness/leak testing)
# "thread"   -> TSan (data-race testing for thread_pool's ring buffer;
#               mutually exclusive with ASan in one binary, hence separate)
# "none"     -> no sanitizers (benchmark/timing runs)
set(PREGEL_SANITIZER "address" CACHE STRING "Sanitizer to build with: address, thread, or none")

function(pregel_apply_sanitizers target)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        if(PREGEL_SANITIZER STREQUAL "address")
            target_compile_options(${target} PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target} PUBLIC -fsanitize=address,undefined)
        elseif(PREGEL_SANITIZER STREQUAL "thread")
            target_compile_options(${target} PUBLIC -fsanitize=thread -fno-omit-frame-pointer)
            target_link_options(${target} PUBLIC -fsanitize=thread)
        endif()
    endif()
endfunction()

add_library(graphlib STATIC
    src/graph.cpp
    src/graph_generator.cpp
    src/dijkstra.cpp
    src/bellman_ford.cpp
    src/astar.cpp
)
target_include_directories(graphlib PUBLIC include)
target_compile_options(graphlib PUBLIC -Wall -Wextra)
pregel_apply_sanitizers(graphlib)

# Phase 2: OS concurrency / IPC / shared-memory layer, built on graphlib.
add_library(enginelib STATIC
    src/thread_pool.cpp
    src/pmr_arena.cpp
    src/shared_memory.cpp
    src/shm_graph_view.cpp
    src/ipc_protocol.cpp
    src/worker_main.cpp
    src/cluster.cpp
)
target_include_directories(enginelib PUBLIC include)
target_compile_options(enginelib PUBLIC -Wall -Wextra)
target_link_libraries(enginelib PUBLIC graphlib Threads::Threads)
pregel_apply_sanitizers(enginelib)

# Phase 3: raw TCP/UDP networking, wire protocol, chaos injection.
add_library(netlib STATIC
    src/frame_reader.cpp
    src/tcp_socket.cpp
    src/udp_socket.cpp
    src/epoll_event_loop.cpp
    src/chaos_network.cpp
    src/net_cluster.cpp
)
target_include_directories(netlib PUBLIC include)
target_compile_options(netlib PUBLIC -Wall -Wextra)
target_link_libraries(netlib PUBLIC Threads::Threads)
pregel_apply_sanitizers(netlib)

# Phase 4: distributed BSP engine (partitioning, superstep barrier, checkpoint/recovery).
add_library(bsplib STATIC
    src/partitioner.cpp
    src/agent_protocol.cpp
    src/bsp_worker.cpp
    src/bsp_master.cpp
)
target_include_directories(bsplib PUBLIC include)
target_compile_options(bsplib PUBLIC -Wall -Wextra)
target_link_libraries(bsplib PUBLIC graphlib enginelib netlib)
pregel_apply_sanitizers(bsplib)

include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
)
FetchContent_MakeAvailable(Catch2)

add_executable(pregel_tests tests/test_main.cpp)
target_link_libraries(pregel_tests PRIVATE graphlib enginelib netlib bsplib Catch2::Catch2WithMain)

add_executable(pregel_benchmarks benchmarks/benchmark_main.cpp)
target_link_libraries(pregel_benchmarks PRIVATE graphlib)

add_executable(pregel_master src/master_main.cpp)
target_link_libraries(pregel_master PRIVATE graphlib enginelib)

add_executable(thread_pool_stress benchmarks/thread_pool_stress.cpp)
target_link_libraries(thread_pool_stress PRIVATE enginelib)

add_executable(pregel_net_demo src/net_demo_main.cpp)
target_link_libraries(pregel_net_demo PRIVATE netlib)

add_executable(pregel_bsp_demo src/bsp_demo_main.cpp)
target_link_libraries(pregel_bsp_demo PRIVATE bsplib)
