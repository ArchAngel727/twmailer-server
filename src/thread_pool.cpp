#include "../headers/thread_pool.hpp"
#include "../headers/types.hpp"
#include <exception>
#include <functional>
#include <iostream>
#include <mutex>
#include <stop_token>
#include <utility>

ThreadPool::ThreadPool(u32 thread_count) {
  threads.reserve(thread_count);

  for (u32 i = 0; i < thread_count; i++) {
    threads.emplace_back(
        [this](std::stop_token stop_token) { thread_loop(stop_token); });
  }
}

ThreadPool::~ThreadPool() {}

void ThreadPool::thread_loop(std::stop_token stop_token) {
  while (1) {
    std::move_only_function<void()> task;

    { // NOTE: Get a task out of the queue
      std::unique_lock lock(mutex);

      // NOTE: Sleep until theres something to do or quit
      if (!con_var.wait(lock, stop_token, [this] { return !tasks.empty(); })) {
        return;
      }

      task = std::move(tasks.front());
      tasks.pop();
    }

    try {
      task();
    } catch (const std::exception &e) {
      std::println(std::cerr, "task failed: {}", e.what());
    } catch (...) {
      std::println(std::cerr,
                   "task failed and i cannot tell you why ( idk either )");
    }
  }
}

void ThreadPool::submit(std::move_only_function<void()> task) {
  {
    std::lock_guard lock(mutex);
    tasks.push(std::move(task));
  }

  con_var.notify_one();
}
