/**
 * File: event-barrier.cc
 * ----------------------
 * Implements the EventBarrier class.
 */

#include "event-barrier.h"
#include <stdexcept>
using namespace std;

EventBarrier::EventBarrier() {}
void EventBarrier::wait() {
  unique_lock<mutex> lock(stateLock);
  ++participants;
  changed.wait(lock, [this] { return open; });
}

void EventBarrier::lift() {
  // Multiple producers serialize complete events, not just the opening action.
  unique_lock<mutex> producer(producerLock);
  unique_lock<mutex> lock(stateLock);
  const uint64_t event = generation;
  open = true;
  changed.notify_all();
  if (participants == 0) {
    open = false;
    ++generation;
    changed.notify_all();
    return;
  }
  changed.wait(lock, [this, event] { return generation != event; });
}

void EventBarrier::past() {
  unique_lock<mutex> lock(stateLock);
  if (!open || participants == 0)
    throw logic_error("past requires participation in an active event");
  const uint64_t event = generation;
  if (--participants == 0) {
    // Close before admitting consumers to the following event. Old past/lift
    // callers observe the generation change even if another event opens first.
    open = false;
    ++generation;
    changed.notify_all();
  } else {
    changed.wait(lock, [this, event] { return generation != event; });
  }
}
