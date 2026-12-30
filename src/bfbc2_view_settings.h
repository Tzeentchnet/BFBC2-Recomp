#pragma once

#include <condition_variable>
#include <mutex>
#include <thread>

namespace rex {
class Runtime;
}

namespace bfbc2 {

// Applies the field of view and shadow distance settings to the running game.
// They can change at any time.
class ViewSettings {
 public:
  ~ViewSettings() { Shutdown(); }

  // Waits in the background until Game.xex is loaded.
  void Start(rex::Runtime* runtime);
  void Shutdown();

 private:
  std::mutex mutex_;
  std::condition_variable stop_condition_;
  bool stop_ = false;
  std::thread thread_;
};

}  // namespace bfbc2
