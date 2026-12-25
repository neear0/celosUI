#include "loading.h"
#include <algorithm>
#include <chrono>
#include <deque>
#include <future>
#include <mutex>
#include <thread>

using namespace celosia::loading;

static std::mutex guard; // of what's below
static std::deque<std::shared_ptr<t_job>> queue;
static int working = 0; // of the threads. they end once nothing's left, so an app that's running has none
namespace {
    struct t_threads {
        std::vector<std::future<void>> list;
        ~t_threads() { end(); } // the app may leave without platform::destroy()
    };
}
static t_threads threads;

static bool make(t_job& job) {
    int state = t_job::waiting;
    if (!job.state.compare_exchange_strong(state, t_job::begun))
        return false;
    job.work();
    job.work = nullptr; // and what it took along
    job.state = t_job::done;
    job.state.notify_all();
    return true;
}

static void work() {
    for (;;) {
        std::shared_ptr<t_job> job;
        {
            const std::lock_guard lock(guard);
            if (queue.empty()) {
                working--;
                return;
            }
            job = std::move(queue.front());
            queue.pop_front();
        }
        if (make(*job) && job->then)
            job->then();
    }
}

void celosia::loading::start(const std::shared_ptr<t_job>& job, bool first) {
    static const int most = std::clamp((int)std::thread::hardware_concurrency() - 1, 1, 4); // the app needs one too
    const std::lock_guard lock(guard);
    queue.insert(first ? queue.begin() : queue.end(), job);
    if (working == most)
        return;
    std::erase_if(threads.list, [](const std::future<void>& thread) { return thread.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    try {
        threads.list.push_back(std::async(std::launch::async, work));
        working++;
    }
    catch (const std::system_error&) {} // there can't be more of them, finish() makes what's left
}

void celosia::loading::finish(t_job& job) {
    make(job);
    job.state.wait(t_job::begun);
}

void celosia::loading::stop(t_job& job) {
    int state = t_job::waiting;
    job.state.compare_exchange_strong(state, t_job::done);
}

void celosia::loading::end() {
    {
        const std::lock_guard lock(guard);
        queue.clear();
    }
    threads.list.clear(); // waits for them
}
