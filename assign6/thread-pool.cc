/**
 * File: thread-pool.cc
 * --------------------
 * Presents the implementation of the ThreadPool class.
 */

#include "thread-pool.h"
#include <algorithm>
#include <stdexcept>
using namespace std;

ThreadPool::ThreadPool(size_t numThreads): wts(numThreads), slots(numThreads), busy(numThreads, false) {
  if (!numThreads) throw invalid_argument("ThreadPool requires at least one worker");
  try {
    for (size_t i = 0; i < numThreads; ++i) wts[i] = thread(&ThreadPool::worker, this, i);
    dt = thread(&ThreadPool::dispatcher, this);
  } catch (...) {
    { lock_guard<mutex> guard(lock); stopping = true; }
    assigned.notify_all();
    for (thread& t: wts) if (t.joinable()) t.join();
    throw;
  }
}
void ThreadPool::schedule(const function<void(void)>& thunk) {
  if (!thunk) throw invalid_argument("Cannot schedule an empty function");
  {
    lock_guard<mutex> guard(lock);
    if (stopping) throw runtime_error("ThreadPool is shutting down");
    queue.push_back(thunk);
    ++pending;
  }
  changed.notify_one();
}
void ThreadPool::dispatcher() {
  unique_lock<mutex> guard(lock);
  for (;;) {
    changed.wait(guard, [this] {
      return stopping || (!queue.empty() && find(busy.begin(), busy.end(), false) != busy.end());
    });
    if (stopping) return;
    size_t id = find(busy.begin(), busy.end(), false) - busy.begin();
    busy[id] = true;
    slots[id] = std::move(queue.front()); queue.pop_front();
    assigned.notify_all();
  }
}
void ThreadPool::worker(size_t id) {
  unique_lock<mutex> guard(lock);
  for (;;) {
    assigned.wait(guard, [this, id] { return stopping || bool(slots[id]); });
    if (stopping) return;
    function<void()> task = std::move(slots[id]);
    slots[id] = nullptr;
    guard.unlock();
    exception_ptr error;
    try { task(); } catch (...) { error = current_exception(); }
    task = nullptr;
    guard.lock();
    if (error && !failure) failure = error;
    busy[id] = false;
    --pending;
    changed.notify_one();
    if (!pending) completed.notify_all();
  }
}
void ThreadPool::wait() {
  unique_lock<mutex> guard(lock);
  completed.wait(guard, [this] { return pending == 0; });
  exception_ptr error = failure; failure = nullptr;
  guard.unlock();
  if (error) rethrow_exception(error);
}
ThreadPool::~ThreadPool() {
  {
    unique_lock<mutex> guard(lock);
    completed.wait(guard, [this] { return pending == 0; });
    stopping = true;
  }
  changed.notify_all(); assigned.notify_all();
  dt.join();
  for (thread& t: wts) t.join();
}
