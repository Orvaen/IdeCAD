#pragma once

#include <algorithm>
#include <cstddef>
#include <thread>
#include <vector>

// Sharing long work between the cores of the processor.

// How many cores the user lets the application use for long work
// ("threads" in config.ini); 0: all of them.
inline int& WorkerSetting() {
    static int setting = 0;
    return setting;
}

// The number of threads long work is shared between: at least one.
inline int WorkerCount() {
    const int cores = std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
    const int asked = WorkerSetting();
    return asked > 0 ? std::min(asked, cores) : cores;
}

// Calls work(first, last, worker) on consecutive parts of 0..count, each on
// its own thread, and returns when all are done. "worker" numbers the parts
// from 0, in order: what each produces can be put back together in the
// order one thread would have made it. Fewer than "least" items per thread
// are not worth a thread: the work is then done by fewer, or by the caller.
template <typename Work>
void ParallelFor(std::size_t count, std::size_t least, int& workersUsed, Work work) {
    const std::size_t most = std::max<std::size_t>(1, count / std::max<std::size_t>(least, 1));
    const std::size_t workers = std::min<std::size_t>(static_cast<std::size_t>(WorkerCount()), most);
    workersUsed = static_cast<int>(workers);
    if (workers <= 1) {
        work(std::size_t{0}, count, 0);
        return;
    }
    std::vector<std::thread> threads;
    threads.reserve(workers - 1);
    for (std::size_t w = 1; w < workers; ++w) {
        threads.emplace_back(work, count * w / workers, count * (w + 1) / workers,
                             static_cast<int>(w));
    }
    work(std::size_t{0}, count / workers, 0);
    for (std::thread& thread : threads) {
        thread.join();
    }
}

// How many parts ParallelFor would make of that work, to prepare a place
// for the result of each.
inline int WorkersFor(std::size_t count, std::size_t least) {
    const std::size_t most = std::max<std::size_t>(1, count / std::max<std::size_t>(least, 1));
    return static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(WorkerCount()), most));
}
