#include "stsh-parser/stsh-parse.h"
#include "stsh-parser/stsh-readline.h"
#include "stsh-job-list.h"
#include "stsh-exception.h"
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
using namespace std;
static STSHJobList joblist;

class SignalGuard {
  sigset_t previous;
public:
  SignalGuard() {
    sigset_t mask; sigemptyset(&mask);
    sigaddset(&mask, SIGCHLD); sigaddset(&mask, SIGINT); sigaddset(&mask, SIGTSTP);
    sigprocmask(SIG_BLOCK, &mask, &previous);
  }
  ~SignalGuard() { sigprocmask(SIG_SETMASK, &previous, NULL); }
  const sigset_t *oldMask() const { return &previous; }
};
static void childChanges(int) {
  int saved = errno, status;
  pid_t pid;
  while ((pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED)) > 0) {
    if (!joblist.containsProcess(pid)) continue;
    STSHJob& job = joblist.getJobWithProcess(pid);
    STSHProcess& process = job.getProcess(pid);
    if (WIFEXITED(status) || WIFSIGNALED(status)) process.setState(kTerminated);
    else if (WIFSTOPPED(status)) process.setState(kStopped);
    else if (WIFCONTINUED(status)) process.setState(kRunning);
    joblist.synchronize(job);
  }
  errno = saved;
}
static void forwardSignal(int sig) {
  int saved = errno;
  if (joblist.hasForegroundJob()) kill(-joblist.getForegroundJob().getGroupID(), sig);
  errno = saved;
}
static void setHandler(int sig, void (*handler)(int)) {
  struct sigaction action = {};
  action.sa_handler = handler; action.sa_flags = SA_RESTART;
  sigemptyset(&action.sa_mask);
  sigaddset(&action.sa_mask, SIGCHLD); sigaddset(&action.sa_mask, SIGINT); sigaddset(&action.sa_mask, SIGTSTP);
  sigaction(sig, &action, NULL);
}
static void terminal(pid_t pgid) {
  if (tcsetpgrp(STDIN_FILENO, pgid) < 0 && errno != ENOTTY)
    throw STSHException(string("tcsetpgrp: ") + strerror(errno));
}
static void awaitForeground(const SignalGuard& guard) {
  while (joblist.hasForegroundJob()) sigsuspend(guard.oldMask());
  terminal(getpgrp());
}
static unsigned long number(const char *text, const string& usage) {
  if (!text || !*text || *text == '-') throw STSHException(usage);
  char *end; errno = 0;
  unsigned long value = strtoul(text, &end, 10);
  if (errno || *end || value > INT_MAX) throw STSHException(usage);
  return value;
}
static void sendSignal(pid_t target, int sig) {
  if (kill(target, sig) < 0) throw STSHException(string("signal: ") + strerror(errno));
}
static bool handleBuiltin(const pipeline& p, const SignalGuard& guard) {
  const command& c = p.commands[0];
  string name = c.command;
  size_t argc = 0; while (c.tokens[argc]) ++argc;
  if (name == "quit" || name == "exit") exit(0);
  if (name == "jobs") { cout << joblist; return true; }
  if (name == "fg" || name == "bg") {
    string usage = name + ": expected one existing job number";
    if (argc != 1) throw STSHException(usage);
    size_t id = number(c.tokens[0], usage);
    if (!joblist.containsJob(id)) throw STSHException(usage);
    STSHJob& job = joblist.getJob(id);
    job.setState(name == "fg" ? kForeground : kBackground);
    if (name == "fg") terminal(job.getGroupID());
    sendSignal(-job.getGroupID(), SIGCONT);
    for (STSHProcess& process: job.getProcesses())
      if (process.getState() != kTerminated) process.setState(kRunning);
    if (name == "fg") awaitForeground(guard);
    return true;
  }
  if (name != "slay" && name != "halt" && name != "cont") return false;
  string usage = name + ": expected a live pid, or job number and process index";
  if (argc != 1 && argc != 2) throw STSHException(usage);
  unsigned long first = number(c.tokens[0], usage);
  pid_t pid;
  if (argc == 1) {
    if (!first || !joblist.containsProcess(first)) throw STSHException(usage);
    pid = first;
  } else {
    if (!joblist.containsJob(first)) throw STSHException(usage);
    size_t index = number(c.tokens[1], usage);
    auto& processes = joblist.getJob(first).getProcesses();
    if (index >= processes.size()) throw STSHException(usage);
    pid = processes[index].getID();
  }
  STSHJob& job = joblist.getJobWithProcess(pid);
  STSHProcess& process = job.getProcess(pid);
  if (process.getState() == kTerminated) throw STSHException(usage);
  if (name == "halt" && process.getState() == kStopped) return true;
  if (name == "cont" && process.getState() == kRunning) return true;
  sendSignal(pid, name == "slay" ? SIGKILL : name == "halt" ? SIGTSTP : SIGCONT);
  if (name == "cont") { process.setState(kRunning); job.setState(kBackground); }
  return true;
}
static int openFile(const string& path, int flags) {
  int fd = open(path.c_str(), flags | O_CLOEXEC, 0644);
  if (fd < 0) throw STSHException(path + ": " + strerror(errno));
  return fd;
}
static void createJob(const pipeline& p, const SignalGuard& guard) {
  vector<int> descriptors;
  vector<pid_t> children;
  STSHJob& job = joblist.addJob(p.background ? kBackground : kForeground);
  pid_t group = 0;
  try {
    int input = p.input.empty() ? -1 : openFile(p.input, O_RDONLY);
    if (input >= 0) descriptors.push_back(input);
    int output = p.output.empty() ? -1 : openFile(p.output, O_WRONLY | O_CREAT | O_TRUNC);
    if (output >= 0) descriptors.push_back(output);
    vector<int> pipes;
    for (size_t i = 1; i < p.commands.size(); ++i) {
      int channel[2];
      if (pipe2(channel, O_CLOEXEC) < 0) throw STSHException("pipe failed");
      pipes.push_back(channel[0]); pipes.push_back(channel[1]);
      descriptors.push_back(channel[0]); descriptors.push_back(channel[1]);
    }
    // Keep every child alive and away from terminal I/O until the entire group exists.
    int gate[2];
    if (pipe2(gate, O_CLOEXEC) < 0) throw STSHException("startup pipe failed");
    descriptors.push_back(gate[0]); descriptors.push_back(gate[1]);
    for (size_t i = 0; i < p.commands.size(); ++i) {
      pid_t pid = fork();
      if (pid < 0) throw STSHException("fork failed");
      if (!pid) {
        setpgid(0, group);
        for (int sig: {SIGCHLD, SIGINT, SIGTSTP, SIGQUIT, SIGTTIN, SIGTTOU, SIGPIPE}) signal(sig, SIG_DFL);
        close(gate[1]);
        char byte; while (read(gate[0], &byte, 1) < 0 && errno == EINTR) {}
        int in = i ? pipes[2 * (i - 1)] : input;
        int out = i + 1 < p.commands.size() ? pipes[2 * i + 1] : output;
        bool valid = (in < 0 || dup2(in, STDIN_FILENO) >= 0) && (out < 0 || dup2(out, STDOUT_FILENO) >= 0);
        for (int fd: descriptors) if (fd != gate[1]) close(fd);
        sigprocmask(SIG_SETMASK, guard.oldMask(), NULL);
        char *arguments[kMaxArguments + 2];
        string values[kMaxArguments + 1];
        arguments[0] = const_cast<char *>(p.commands[i].command);
        size_t arg = 0;
        for (; p.commands[i].tokens[arg]; ++arg) {
          values[arg] = p.commands[i].tokens[arg];
          // The supplied scanner groups quoted text but retains its delimiters.
          if (values[arg].size() >= 2 && values[arg].front() == '"' && values[arg].back() == '"')
            values[arg] = values[arg].substr(1, values[arg].size() - 2);
          arguments[arg + 1] = const_cast<char *>(values[arg].c_str());
        }
        arguments[arg + 1] = NULL;
        if (valid) execvp(p.commands[i].command, arguments);
        int error = errno;
        dprintf(STDERR_FILENO, "%s: %s\n", p.commands[i].command, strerror(error));
        _exit(127);
      }
      if (!group) group = pid;
      setpgid(pid, group);
      children.push_back(pid);
      job.addProcess(STSHProcess(pid, p.commands[i]));
    }
    if (!p.background) terminal(group);
    for (int fd: descriptors) close(fd);
    descriptors.clear();
    if (p.background) {
      cout << '[' << job.getNum() << ']';
      for (pid_t pid: children) cout << ' ' << pid;
      cout << endl;
    } else awaitForeground(guard);
  } catch (...) {
    if (group > 0) kill(-group, SIGKILL);
    for (int fd: descriptors) close(fd);
    if (children.empty()) joblist.synchronize(job);
    terminal(getpgrp());
    throw;
  }
}
int main(int argc, char *argv[]) {
  setHandler(SIGCHLD, childChanges);
  setHandler(SIGINT, forwardSignal); setHandler(SIGTSTP, forwardSignal);
  setHandler(SIGQUIT, [](int) { _exit(0); });
  setHandler(SIGTTIN, SIG_IGN); setHandler(SIGTTOU, SIG_IGN);
  rlinit(argc, argv);
  string line;
  while (readline(line)) {
    if (line.empty()) continue;
    SignalGuard guard;
    try {
      pipeline p(line);
      if (!p.commands.empty() && !handleBuiltin(p, guard)) createJob(p, guard);
    } catch (const STSHException& error) { cerr << error.what() << endl; }
  }
  return 0;
}
