// Splits work over the processor's cores.
#pragma once
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

// Set in threads that already share the cores with others, because splitting their work again would only slow it down.
inline bool& sharing_cores() {
    static thread_local bool sharing = false;
    return sharing;
}

// Work in numbered parts. Whoever is free takes the next one.
struct Job {
    std::function<void(int)> work;
    int parts, next = 0, done = 0;
    std::exception_ptr problem = nullptr;
    std::mutex lock = {};
    std::condition_variable finished = {};

    void help() {
        std::unique_lock<std::mutex> hold(lock);
        while (next < parts) {
            const int part = next++;
            hold.unlock();
            std::exception_ptr thrown;
            try {
                work(part);
            } catch (...) {
                thrown = std::current_exception();
            }
            hold.lock();
            if (thrown) problem = thrown;
            if (++done == parts) finished.notify_all();
        }
    }
};

// Threads that wait for jobs, because starting new ones every time is slow. They run until the program ends.
class Helpers {
public:
    static Helpers& all() {
        static Helpers& helpers = *new Helpers;  // never deleted, so the threads can use it until the very end
        return helpers;
    }
    void call(const std::shared_ptr<Job>& job, int helpers) {
        {
            const std::lock_guard<std::mutex> hold(lock);
            jobs.insert(jobs.end(), helpers, job);
        }
        for (int i = 0; i < helpers; ++i) wake.notify_one();
    }

private:
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::shared_ptr<Job>> jobs;

    Helpers() {
        for (int i = std::thread::hardware_concurrency(); i > 1; --i) std::thread([this] {
            sharing_cores() = true;
            for (std::unique_lock<std::mutex> hold(lock);;) {
                wake.wait(hold, [&] { return !jobs.empty(); });
                const std::shared_ptr<Job> job = std::move(jobs.front());
                jobs.pop_front();
                hold.unlock();
                job->help();
                hold.lock();
            }
        }).detach();
    }
};

// Calls work(from, to) for parts of 0 to rows, several at a time. The parts must not write to the same places.
template <class Work>
void in_parallel(int rows, const Work& work) {
    if (sharing_cores()) {
        work(0, rows);
        return;
    }
    if (rows <= 0) return;
    const int parts = std::min(rows, 32);  // more parts than cores, because some rows take longer than others
    // Shared, because a helper can arrive after everything is done. It won't touch work then.
    const std::shared_ptr<Job> job(new Job{[&](int i) { work(int((long long)i * rows / parts), int((i + 1LL) * rows / parts)); }, parts});
    Helpers::all().call(job, std::max(0, std::min(parts, int(std::thread::hardware_concurrency())) - 1));  // 0 cores means unknown
    job->help();
    std::unique_lock<std::mutex> hold(job->lock);
    job->finished.wait(hold, [&] { return job->done == parts; });
    if (job->problem) std::rethrow_exception(job->problem);
}
