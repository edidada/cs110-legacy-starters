#include "subprocess.h"
#include <cerrno>
#include <cstring>
#include <string>
#include <fcntl.h>
#include <sys/wait.h>
#include <signal.h>

namespace {
void closeChannels(int input[2], int output[2], int errors[2]) {
  int *channels[] = {input, output, errors};
  for (int *channel: channels) {
    for (int i = 0; i < 2; i++) {
      if (channel[i] >= 0) { close(channel[i]); channel[i] = -1; }
    }
  }
}
void makeChannel(int channel[2]) {
  if (pipe2(channel, O_CLOEXEC) < 0)
    throw SubprocessException(std::string("pipe: ") + strerror(errno));
}
void reap(pid_t pid) {
  while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}
}

subprocess_t subprocess(char *argv[], bool supplyChildInput, bool ingestChildOutput) throw (SubprocessException) {
  int input[2] = {-1, -1}, output[2] = {-1, -1}, errors[2] = {-1, -1};
  try {
    if (!argv || !argv[0]) throw SubprocessException("subprocess requires a nonempty argument vector");
    if (supplyChildInput) makeChannel(input);
    if (ingestChildOutput) makeChannel(output);
    makeChannel(errors);
    pid_t pid = fork();
    if (pid < 0) throw SubprocessException(std::string("fork: ") + strerror(errno));
    if (pid == 0) {
      close(errors[0]);
      bool failed = (supplyChildInput && dup2(input[0], STDIN_FILENO) < 0) ||
                    (ingestChildOutput && dup2(output[1], STDOUT_FILENO) < 0);
      if (!failed) {
        if (supplyChildInput) { close(input[0]); close(input[1]); }
        if (ingestChildOutput) { close(output[0]); close(output[1]); }
        execvp(argv[0], argv);
      }
      int error = errno;
      ssize_t count;
      do { count = write(errors[1], &error, sizeof(error)); } while (count < 0 && errno == EINTR);
      _exit(127);
    }
    if (supplyChildInput) { close(input[0]); input[0] = -1; }
    if (ingestChildOutput) { close(output[1]); output[1] = -1; }
    close(errors[1]); errors[1] = -1;
    int error = 0;
    ssize_t count;
    do { count = read(errors[0], &error, sizeof(error)); } while (count < 0 && errno == EINTR);
    if (count != 0) {
      if (count < 0) { error = errno; kill(pid, SIGKILL); }
      reap(pid);
      throw SubprocessException(std::string("child setup/exec ") + argv[0] + ": " + strerror(error));
    }
    close(errors[0]); errors[0] = -1;
    subprocess_t child = {pid, input[1], output[0]};
    input[1] = output[0] = -1;
    closeChannels(input, output, errors);
    return child;
  } catch (...) {
    closeChannels(input, output, errors);
    throw;
  }
}
