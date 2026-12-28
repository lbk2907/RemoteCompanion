#pragma once
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>

// Runs tasks one after another on a thread of its own, for work that the keyboard hook must not wait for.
class BackgroundWorker {
public:
    ~BackgroundWorker() { Stop(); }

    void Post(std::function<void()> task) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stopping) return;
        m_tasks.push(std::move(task));
        if (!m_thread.joinable()) m_thread = std::thread([this] { Run(); });
        m_wake.notify_one();
    }

    // Waits for the task that is running and drops the ones after it.
    void Stop() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stopping = true;
        }
        m_wake.notify_one();
        if (m_thread.joinable()) m_thread.join();
    }

private:
    void Run() {
        std::unique_lock<std::mutex> lock(m_mutex);
        while (true) {
            m_wake.wait(lock, [this] { return m_stopping || !m_tasks.empty(); });
            if (m_stopping) return;
            auto task = std::move(m_tasks.front());
            m_tasks.pop();
            lock.unlock();
            task();
            lock.lock();
        }
    }

    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::queue<std::function<void()>> m_tasks;
    bool m_stopping = false;
};
