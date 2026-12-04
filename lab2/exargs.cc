/**
 * File: exargs.cc
 * ---------------
 * Provides a full version of the exargs executable, which simulates
 * a very constrained version of the xargs builtin.  Our exargs
 * tokens standard input around blanks and newlines, extends
 * the initial argument vector of its command to include
 * all of these extra tokens, executes the full command, waits
 * for the command to finish, and then returns 0 if everything
 * went smoothly and the command exited with code 0, and returns
 * 1 otherwise.
 *
 * There is nothing to be written here.  This is just included in the
 * lab2 folder so you have a working version of exargs.
 */

#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cerrno>
#include "unistd.h"
#include <sys/wait.h>
using namespace std;

static void pullAllTokens(istream& in, vector<string>& tokens) {
  while (true) {
    string line;
    getline(in, line);
    if (in.fail()) break;
    istringstream iss(line);
    while (true) {      
      string token;
      getline(iss, token, ' ');
      if (iss.fail()) break;
      tokens.push_back(token);
    }
  }
}

int main(int argc, char *argv[]) {
  if (argc < 2) return 1;
  vector<string> tokens;
  pullAllTokens(cin, tokens);
  vector<char *> exargsv;
  for (int i = 1; i < argc; ++i) exargsv.push_back(argv[i]);
  for (const string& token: tokens)
    exargsv.push_back(const_cast<char *>(token.c_str()));
  exargsv.push_back(nullptr);
  pid_t pid = fork();
  if (pid < 0) return 1;
  if (pid == 0) {
    execvp(exargsv[0], exargsv.data());
    cerr << exargsv[0] << ": command not found" << endl;
    _exit(127);
  }
  
  int status;
  pid_t waited;
  do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
  return waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : 1;
}
