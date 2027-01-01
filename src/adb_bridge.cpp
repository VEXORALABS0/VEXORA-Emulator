// VEXORA Emulator - ADB command bridge with a background worker queue.
#include "adb_bridge.h"
#include "proc.h"

#include <utility>

namespace vx {

AdbBridge::~AdbBridge() {
  Stop();
}

void AdbBridge::Start(const std::string& adbPath, const std::string& serial, LogFn log) {
  Stop();
  {
    std::lock_guard<std::mutex> lock(mu_);
    adbPath_ = adbPath;
    serial_ = serial;
    log_ = std::move(log);
    stop_ = false;
    jobs_.clear();
  }
  worker_ = std::thread(&AdbBridge::WorkerLoop, this);
}

void AdbBridge::Stop() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    stop_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) {
    if (worker_.get_id() == std::this_thread::get_id()) {
      // Stop() called from inside a queued job: detach and let WorkerLoop exit.
      worker_.detach();
    } else {
      // A queued job may be blocked in an adb call (up to 15s while a device is
      // booting or going offline). Never hang shutdown on it: give it a short
      // grace window, then detach so the process can exit promptly.
      for (int i = 0; i < 40 && workerBusy_.load(); ++i) SleepMs(50);
      if (workerBusy_.load()) {
        worker_.detach();
      } else {
        worker_.join();
      }
    }
  }
  std::lock_guard<std::mutex> lock(mu_);
  jobs_.clear();
}

void AdbBridge::SetSerial(const std::string& serial) {
  std::lock_guard<std::mutex> lock(mu_);
  serial_ = serial;
}

bool AdbBridge::Configured() const {
  std::lock_guard<std::mutex> lock(mu_);
  return !adbPath_.empty();
}

std::wstring AdbBridge::BuildCmdLine(const std::vector<std::string>& args) const {
  std::string adbPath;
  std::string serial;
  {
    std::lock_guard<std::mutex> lock(mu_);
    adbPath = adbPath_;
    serial = serial_;
  }
  std::wstring cmd = QuoteArg(Widen(adbPath));
  if (!serial.empty()) {
    cmd += L" -s ";
    cmd += QuoteArg(Widen(serial));
  }
  for (const std::string& arg : args) {
    cmd.push_back(L' ');
    cmd += QuoteArg(Widen(arg));
  }
  return cmd;
}

int AdbBridge::Run(const std::vector<std::string>& args, std::string* out, DWORD timeoutMs) {
  const ProcResult r = RunProcess(BuildCmdLine(args), std::string(), timeoutMs);
  std::string combined = r.out;
  if (!r.err.empty()) {
    if (!combined.empty() && combined.back() != '\n') combined.push_back('\n');
    combined += r.err;
  }
  if (out) *out = combined;
  return r.launched ? r.exitCode : -1;
}

int AdbBridge::RunBinary(const std::vector<std::string>& args, std::string* outBytes,
                         DWORD timeoutMs) {
  const ProcResult r = RunProcess(BuildCmdLine(args), std::string(), timeoutMs);
  std::string combined = r.out;
  if (!r.err.empty()) {
    if (!combined.empty() && combined.back() != '\n') combined.push_back('\n');
    combined += r.err;
  }
  if (outBytes) *outBytes = combined;
  return r.launched ? r.exitCode : -1;
}

void AdbBridge::Enqueue(std::vector<std::string> args,
                        std::function<void(int, const std::string&)> cb) {
  EnqueueJob([this, args = std::move(args), cb = std::move(cb)]() {
    std::string out;
    const int code = Run(args, &out);
    if (cb) cb(code, out);
  });
}

void AdbBridge::EnqueueJob(std::function<void()> job) {
  if (!job) return;
  {
    std::lock_guard<std::mutex> lock(mu_);
    jobs_.push_back(std::move(job));
  }
  cv_.notify_one();
}

bool AdbBridge::Busy() const {
  std::lock_guard<std::mutex> lock(mu_);
  return !jobs_.empty();
}

size_t AdbBridge::PendingCount() const {
  std::lock_guard<std::mutex> lock(mu_);
  return jobs_.size();
}

void AdbBridge::WorkerLoop() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock<std::mutex> lock(mu_);
      cv_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
      if (stop_) break;
      job = std::move(jobs_.front());
      jobs_.pop_front();
      workerBusy_.store(true);
    }
    try {
      job();
    } catch (...) {
      // A failing callback must not take down the worker thread.
    }
    workerBusy_.store(false);
  }
}

}  // namespace vx
