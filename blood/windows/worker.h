// One thread that does what it is given in order. It starts with the first task and never ends.
#pragma once
#include "common.h"
#include <winrt/Windows.Foundation.h>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>

namespace yasb {
// What Windows refuses must not end the bar.
inline void attempt(const std::function<void()>& task) {
    try { task(); } catch (const winrt::hresult_error&) {} catch (const std::exception&) {}
}
// For what may take long, so nothing else waits for it.
inline void aside(std::function<void()> task) {
    std::thread([task = std::move(task)] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        attempt(task);
    }).detach();
}
class Worker {
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::function<void()>> tasks;
    bool started = false;
    void run() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock guard(lock);
                wake.wait(guard, [&] { return !tasks.empty(); });
                task = std::move(tasks.front());
                tasks.pop_front();
            }
            attempt(task);
        }
    }
public:
    void submit(std::function<void()> task) {
        {
            const std::lock_guard guard(lock);
            tasks.push_back(std::move(task));
            if (!started) { started = true; std::thread([this] { run(); }).detach(); }
        }
        wake.notify_one();
    }
};
} // namespace yasb
