// Spark event loop implementation.
#include "event_loop.h"

namespace spark {

uint64_t EventLoop::set_timeout(double delay_ms, Callback cb) {
    uint64_t id = next_id_++;
    uint64_t run_at = now_ms_ + static_cast<uint64_t>(delay_ms < 0 ? 0 : delay_ms);
    timers_.push_back(Timer{id, run_at, std::move(cb)});
    return id;
}

void EventLoop::queue_microtask(Callback cb) {
    microtasks_.push_back(std::move(cb));
}

bool EventLoop::has_work() const {
    return !timers_.empty() || !microtasks_.empty();
}

bool EventLoop::pump_once() {
    bool did_work = false;

    // 1. Macrotasks due at the current virtual time.
    std::vector<Timer> due;
    std::vector<Timer> pending;
    for (auto& t : timers_) {
        if (t.run_at <= now_ms_) due.push_back(t);
        else pending.push_back(t);
    }
    timers_.swap(pending);
    for (auto& t : due) {
        t.cb();
        did_work = true;
    }

    // 2. Drain the microtask queue fully (microtasks may queue microtasks).
    while (!microtasks_.empty()) {
        std::vector<Callback> batch;
        batch.swap(microtasks_);
        for (auto& cb : batch) {
            cb();
            did_work = true;
        }
    }

    if (did_work) return true;

    // 3. Nothing due: jump the clock to the next timer so it becomes due.
    if (!timers_.empty()) {
        uint64_t next = timers_[0].run_at;
        for (auto& t : timers_)
            if (t.run_at < next) next = t.run_at;
        now_ms_ = next;
        return true;
    }
    return false;
}

} // namespace spark
