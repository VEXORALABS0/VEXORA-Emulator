// VEXORA Emulator — minimal fire-and-forget background task helper.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace vexora {

struct TaskState {
    std::atomic<bool> done{false};
    std::atomic<bool> ok{false};
    std::mutex mtx;
    std::string message;

    std::string takeMessage() {
        std::lock_guard<std::mutex> lk(mtx);
        return message;
    }
};

using TaskPtr = std::shared_ptr<TaskState>;

// Runs fn(message&) -> bool on a detached thread. Poll state->done from the UI thread.
inline TaskPtr runAsync(std::function<bool(std::string&)> fn) {
    auto st = std::make_shared<TaskState>();
    std::thread([st, fn = std::move(fn)]() {
        std::string msg;
        bool ok = false;
        try {
            ok = fn(msg);
        } catch (const std::exception& e) {
            ok = false;
            msg = std::string("exception: ") + e.what();
        } catch (...) {
            ok = false;
            msg = "unknown exception";
        }
        {
            std::lock_guard<std::mutex> lk(st->mtx);
            st->message = msg;
        }
        st->ok = ok;
        st->done = true;
    }).detach();
    return st;
}

}  // namespace vexora
