#include <cerrno>
#include <cstring>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/reg.h>
#include <sys/wait.h>
#include <unistd.h>
#include "trace-options.h"
#include "trace-error-constants.h"
#include "trace-system-calls.h"
using namespace std;

static long inspect(enum __ptrace_request request, pid_t pid, unsigned long address) {
  errno = 0;
  long value = ptrace(request, pid, reinterpret_cast<void *>(address), NULL);
  if (value == -1 && errno) throw runtime_error(string("ptrace: ") + strerror(errno));
  return value;
}
static void control(enum __ptrace_request request, pid_t pid, long data = 0) {
  if (ptrace(request, pid, NULL, reinterpret_cast<void *>(data)) < 0)
    throw runtime_error(string("ptrace: ") + strerror(errno));
}
static int waitFor(pid_t pid) {
  int status;
  pid_t result;
  do { result = waitpid(pid, &status, 0); } while (result < 0 && errno == EINTR);
  if (result != pid) throw runtime_error(string("waitpid: ") + strerror(errno));
  return status;
}
static string pointerText(unsigned long value) {
  if (!value) return "NULL";
  ostringstream out; out << "0x" << hex << value; return out.str();
}
static string stringText(pid_t pid, unsigned long address) {
  if (!address) return "NULL";
  string result = "\"";
  // Read aligned words so that a string ending at a page boundary remains readable.
  for (size_t i = 0; i < 65536;) {
    unsigned long current = address + i;
    unsigned long aligned = current & ~(sizeof(long) - 1UL);
    errno = 0;
    long word = ptrace(PTRACE_PEEKDATA, pid, reinterpret_cast<void *>(aligned), NULL);
    if (word == -1 && errno) return pointerText(address);
    const char *bytes = reinterpret_cast<const char *>(&word);
    for (size_t offset = current - aligned; offset < sizeof(long); ++offset, ++i) {
      if (!bytes[offset]) return result + "\"";
      result += bytes[offset];
    }
  }
  return result + "...\"";
}
int main(int argc, char *argv[]) {
  pid_t pid = -1;
  try {
    bool simple = false, rebuild = false;
    size_t flags = processCommandLineFlags(simple, rebuild, argv);
    if (argc - flags == 1) { cout << "Nothing to trace... exiting." << endl; return 0; }
    map<int, string> numbers, errors;
    map<string, int> names;
    map<string, systemCallSignature> signatures;
    if (!simple) {
      compileSystemCallData(numbers, names, signatures, rebuild);
      compileSystemCallErrorStrings(errors);
    }
    pid = fork();
    if (pid < 0) throw runtime_error("fork failed");
    if (!pid) {
      if (ptrace(PTRACE_TRACEME, 0, NULL, NULL) < 0) _exit(126);
      raise(SIGSTOP);
      execvp(argv[flags + 1], argv + flags + 1);
      _exit(127);
    }
    int status = waitFor(pid);
    if (!WIFSTOPPED(status)) throw runtime_error("tracee failed to stop");
    control(PTRACE_SETOPTIONS, pid, PTRACE_O_TRACESYSGOOD | PTRACE_O_TRACEEXEC | PTRACE_O_EXITKILL);
    bool entering = true;
    int delivery = 0;
    string name;
    for (;;) {
      control(PTRACE_SYSCALL, pid, delivery); delivery = 0;
      status = waitFor(pid);
      if (WIFEXITED(status) || WIFSIGNALED(status)) {
        if (!entering) cout << "<no return>" << endl;
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        if (WIFEXITED(status)) cout << "Program exited normally with status " << code << endl;
        else cout << "Program terminated by signal " << WTERMSIG(status) << endl;
        pid = -1;
        return code;
      }
      if (!WIFSTOPPED(status)) continue;
      if (static_cast<unsigned>(status) >> 16) continue; // exec event is not syscall exit.
      int sig = WSTOPSIG(status);
      if (sig != (SIGTRAP | 0x80)) { delivery = sig; continue; }
      if (entering) {
        long number = inspect(PTRACE_PEEKUSER, pid, ORIG_RAX * sizeof(long));
        name = numbers.count(number) ? numbers[number] : "syscall_" + to_string(number);
        if (simple) cout << "syscall(" << number << ")";
        else {
          cout << name << '(';
          static const int registers[] = {RDI, RSI, RDX, R10, R8, R9};
          auto found = signatures.find(name);
          // Unknown signatures expose all raw registers instead of inventing an arity.
          size_t count = found == signatures.end() ? 6 : found->second.size();
          for (size_t i = 0; i < count; ++i) {
            if (i) cout << ", ";
            unsigned long value = inspect(PTRACE_PEEKUSER, pid, registers[i] * sizeof(long));
            scParamType type = found == signatures.end() ? SYSCALL_UNKNOWN_TYPE : found->second[i];
            if (type == SYSCALL_INTEGER) cout << static_cast<int>(value);
            else if (type == SYSCALL_STRING) cout << stringText(pid, value);
            else cout << pointerText(value);
          }
          cout << ')';
        }
        cout << " = " << flush;
      } else {
        long result = inspect(PTRACE_PEEKUSER, pid, RAX * sizeof(long));
        if (!simple && result < 0 && result >= -4095) {
          int error = -result;
          cout << "-1 " << (errors.count(error) ? errors[error] : "ERRNO_" + to_string(error))
               << " (" << strerror(error) << ')';
        } else if (!simple && (name == "brk" || name == "mmap")) cout << pointerText(result);
        else cout << result;
        cout << endl;
      }
      entering = !entering;
    }
  } catch (const exception& error) {
    cerr << error.what() << endl;
    if (pid > 0) { kill(pid, SIGKILL); try { waitFor(pid); } catch (...) {} }
    return 1;
  }
}
