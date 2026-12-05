#pragma once

#include "./types.hpp"
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <stop_token>
#include <thread>
#include <vector>

class ThreadPool {
private:
  // NOTE: ORDER MATTERS
  std::mutex mutex;
  std::condition_variable_any con_var;
  std::queue<std::move_only_function<void()>> tasks;
  std::vector<std::jthread> threads;

  void thread_loop(std::stop_token);

public:
  explicit ThreadPool(u32);
  ~ThreadPool();

  void submit(std::move_only_function<void()>);
};
