#include "pipeline.h"
#include <unistd.h>

void pipeline(char *argv1[], char *argv2[], pid_t pids[]) {
  int channel[2];
  if (pipe(channel) < 0) { pids[0] = pids[1] = -1; return; }
  pids[0] = fork();
  if (pids[0] == 0) {
    dup2(channel[1], STDOUT_FILENO);
    close(channel[0]);
    close(channel[1]);
    execvp(argv1[0], argv1);
    _exit(127);
  }
  pids[1] = fork();
  if (pids[1] == 0) {
    dup2(channel[0], STDIN_FILENO);
    close(channel[0]);
    close(channel[1]);
    execvp(argv2[0], argv2);
    _exit(127);
  }
  close(channel[0]);
  close(channel[1]);
}
