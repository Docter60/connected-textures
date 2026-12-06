/**
 * @file Parallel.h
 *
 * A minimal parallel loop
 */
#pragma once

#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace ct {

/**
 * Calls fn(i) for every i in [0, count), spread over the available hardware threads. The first
 * exception thrown by any call is rethrown once all threads have stopped.
 */
template <typename F>
void parallelFor(int count, F&& fn) {
    if (count <= 0)
        return;
    std::atomic<int> next{0};
    std::exception_ptr failure;
    std::mutex failureMutex;

    auto worker = [&]() {
        for (int i = next++; i < count; i = next++) {
            try {
                fn(i);
            } catch (...) {
                std::lock_guard<std::mutex> lock(failureMutex);
                if (!failure)
                    failure = std::current_exception();
                next = count; // stop handing out work
            }
        }
    };

#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
    const unsigned threadCount = 1; // WebAssembly without threads: everything on this thread
#else
    const unsigned threadCount = std::clamp(std::thread::hardware_concurrency(), 1u, (unsigned)count);
#endif
    std::vector<std::thread> threads;
    for (unsigned i = 1; i < threadCount; ++i)
        threads.emplace_back(worker);
    worker();
    for (std::thread& t : threads)
        t.join();

    if (failure)
        std::rethrow_exception(failure);
}

} // namespace ct
