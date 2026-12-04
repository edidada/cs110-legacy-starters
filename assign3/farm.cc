#include <cerrno>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <sched.h>
#include "subprocess.h"
using namespace std;

struct worker {
  subprocess_t sp;
  bool available;
  worker(): sp{-1, -1, -1}, available(false) {}
};
static vector<worker> workers;
static size_t numWorkersAvailable = 0;
static sigset_t originalMask, waitingMask;
static volatile sig_atomic_t changed = 0;
static void markWorkersAsAvailable(int) { changed = 1; }
static void check(bool ok, const char *operation) {
  if (!ok) throw runtime_error(string(operation) + ": " + strerror(errno));
}

// SIGCHLD stays blocked while shared scheduler state is inspected or updated.
// The handler only touches sig_atomic_t; waitpid and bookkeeping happen here.
static void collectStops() {
  changed = 0;
  int status;
  pid_t pid;
  while ((pid = waitpid(-1, &status, WNOHANG | WUNTRACED)) > 0) {
    for (worker& w: workers) if (w.sp.pid == pid) {
      if (WIFSTOPPED(status)) {
        if (!w.available) { w.available = true; ++numWorkersAvailable; }
      } else if (WIFEXITED(status) || WIFSIGNALED(status)) {
        w.sp.pid = -1;
        throw runtime_error("factor worker exited before shutdown");
      }
      break;
    }
  }
  if (pid < 0 && errno != ECHILD && errno != EINTR) check(false, "waitpid");
}
static void awaitAvailable(size_t count) {
  for (;;) {
    collectStops();
    if (numWorkersAvailable >= count) return;
    // Atomically release SIGCHLD and sleep, preventing lost wakeups.
    sigsuspend(&waitingMask);
  }
}
static void spawnAllWorkers() {
  cpu_set_t allowed;
  check(sched_getaffinity(0, sizeof(allowed), &allowed) == 0, "sched_getaffinity");
  size_t count = CPU_COUNT(&allowed);
  if (!count) throw runtime_error("No allowed CPUs");
  workers.reserve(count);
  cout << "There are this many CPUs: " << count << "." << endl;
  for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) if (CPU_ISSET(cpu, &allowed)) {
    char python[] = "python3", script[] = "./factor.py", flag[] = "--self-halting";
    char *args[] = {python, script, flag, NULL};
    workers.emplace_back();
    worker& w = workers.back();
    w.sp = subprocess(args, true, false);
    cpu_set_t single;
    CPU_ZERO(&single); CPU_SET(cpu, &single);
    check(sched_setaffinity(w.sp.pid, sizeof(single), &single) == 0, "sched_setaffinity");
    cout << "Worker " << w.sp.pid << " is set to run on CPU " << cpu << "." << endl;
  }
}
static size_t getAvailableWorker() {
  awaitAvailable(1);
  for (size_t i = 0; i < workers.size(); ++i) if (workers[i].available) return i;
  throw runtime_error("Inconsistent worker availability");
}
static void broadcastNumbersToWorkers() {
  string line;
  while (getline(cin, line)) {
    size_t end;
    try { stoll(line, &end); } catch (const exception&) { break; }
    if (end != line.size()) break;
    worker& w = workers[getAvailableWorker()];
    line += '\n';
    size_t offset = 0;
    while (offset < line.size()) {
      ssize_t n = write(w.sp.supplyfd, line.data() + offset, line.size() - offset);
      if (n < 0 && errno == EINTR) continue;
      check(n > 0, "write worker input"); offset += n;
    }
    w.available = false; --numWorkersAvailable;
    check(kill(w.sp.pid, SIGCONT) == 0, "SIGCONT");
  }
}
static void waitForAllWorkers() { awaitAvailable(workers.size()); }
static void closeAllWorkers(bool failed = false) {
  signal(SIGCHLD, SIG_DFL);
  for (worker& w: workers) {
    if (w.sp.supplyfd >= 0) { close(w.sp.supplyfd); w.sp.supplyfd = -1; }
    if (w.sp.pid > 0) kill(w.sp.pid, failed ? SIGKILL : SIGCONT);
  }
  for (worker& w: workers) if (w.sp.pid > 0) {
    int status = 0;
    pid_t result;
    do { result = waitpid(w.sp.pid, &status, 0); } while (result < 0 && errno == EINTR);
    w.sp.pid = -1;
    if (!failed && (result < 0 || !WIFEXITED(status) || WEXITSTATUS(status)))
      failed = true;
  }
  sigprocmask(SIG_SETMASK, &originalMask, NULL);
  if (failed) throw runtime_error("farm worker failure");
}
int main() {
  sigset_t blocked;
  sigemptyset(&blocked); sigaddset(&blocked, SIGCHLD);
  if (sigprocmask(SIG_BLOCK, &blocked, &originalMask) < 0) return 1;
  waitingMask = originalMask; sigdelset(&waitingMask, SIGCHLD);
  struct sigaction action = {};
  action.sa_handler = markWorkersAsAvailable; sigemptyset(&action.sa_mask);
  sigaction(SIGCHLD, &action, NULL);
  signal(SIGPIPE, SIG_IGN);
  try {
    spawnAllWorkers(); broadcastNumbersToWorkers(); waitForAllWorkers(); closeAllWorkers();
    return 0;
  } catch (const exception& error) {
    cerr << error.what() << endl;
    try { closeAllWorkers(true); } catch (...) {}
    return 1;
  }
}
