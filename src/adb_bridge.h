// VEXORA Emulator - ADB command bridge with a background worker queue.
#pragma once
#include "common.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace vx {

class AdbBridge {
 public:
  using LogFn = std::function<void(const std::string&)>;

  AdbBridge() = default;
  ~AdbBridge();
  AdbBridge(const AdbBridge&) = delete;
  AdbBridge& operator=(const AdbBridge&) = delete;

  void Start(const std::string& adbPath, const std::string& serial, LogFn log);
  void Stop();
  void SetSerial(const std::string& serial);

  const std::string& Serial() const { return serial_; }
  const std::string& AdbPath() const { return adbPath_; }
  bool Configured() const;  // thread-safe: locks the bridge mutex

  // "adb -s <serial> <args...>" as a quoted wide command line.
  std::wstring BuildCmdLine(const std::vector<std::string>& args) const;

  // Blocking; safe from worker threads (never call on the UI thread without a timeout).
  int Run(const std::vector<std::string>& args, std::string* out = nullptr, DWORD timeoutMs = 15000);
  int RunBinary(const std::vector<std::string>& args, std::string* outBytes, DWORD timeoutMs = 20000);

  // Queued on the adb worker thread. cb(exitCode, output) runs on that worker thread.
  void Enqueue(std::vector<std::string> args, std::function<void(int, const std::string&)> cb = nullptr);
  // Arbitrary job on the worker thread. Any UI feedback must go through thread-safe App::Log / App::PostToast.
  void EnqueueJob(std::function<void()> job);

  bool Busy() const;
  size_t PendingCount() const;

 private:
  void WorkerLoop();

  std::string adbPath_;
  std::string serial_;
  LogFn log_;
  std::thread worker_;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::function<void()>> jobs_;
  bool stop_ = false;
  // True while the worker is inside a job (which may be a blocking adb call up
  // to its timeout). Stop() uses it to avoid hanging app shutdown.
  std::atomic<bool> workerBusy_{false};
};

}  // namespace vx
