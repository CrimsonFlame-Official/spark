#pragma once
// Spark unified event loop: single-threaded, sequential.
// Per the Spark spec each turn runs:
//   1. due macrotasks (setTimeout callbacks)
//   2. the microtask queue (queueMicrotask), drained fully
//   3. (the runtime then reflows/repaints if the DOM is dirty)
// Time is virtual: the clock jumps to the next timer when idle, so tests and
// demos are deterministic.

#include <cstdint>
#include <functional>
#include <vector>

namespace spark {

class EventLoop {
public:
    using Callback = std::function<void()>;

    // Schedules cb after delay_ms of virtual time. Returns a timer id.
    uint64_t set_timeout(double delay_ms, Callback cb);
    void queue_microtask(Callback cb);

    bool has_work() const;

    // Runs one turn: all due macrotasks, then the full microtask queue.
    // If nothing was due but timers remain, advances the virtual clock to the
    // next timer. Returns true when any work ran or the clock advanced.
    bool pump_once();

    uint64_t now_ms() const { return now_ms_; }

private:
    struct Timer {
        uint64_t id;
        uint64_t run_at;
        Callback cb;
    };

    std::vector<Timer> timers_;
    std::vector<Callback> microtasks_;
    uint64_t now_ms_ = 0;
    uint64_t next_id_ = 1;
};

} // namespace spark
