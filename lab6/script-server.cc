// Historical Lab6 Problem4. Script stdin starts immediately after request line.
#include "../assign6/thread-pool.h"
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <netinet/in.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <stdexcept>

class Descriptor {
 public:
  explicit Descriptor(int value): value(value) {}
  ~Descriptor() { if (value >= 0) close(value); }
  int get() const { return value; }
 private:
  int value;
  Descriptor(const Descriptor&) = delete;
  Descriptor& operator=(const Descriptor&) = delete;
};

static void handleRequest(int client) {
  Descriptor owned(client);
  std::string line;
  char byte;
  // Do not buffer past CRLF: the child must receive every header/body byte.
  while (line.size() < 8192) {
    ssize_t count = recv(client, &byte, 1, 0);
    if (count < 0 && errno == EINTR) continue;
    if (count != 1) return;
    line += byte;
    if (byte == '\n') break;
  }
  if (line.size() < 2 || line.substr(line.size()-2) != "\r\n") return;
  std::string method, url, protocol, extra;
  std::istringstream first(line);
  if (!(first >> method >> url >> protocol) || (first >> extra)) return;
  std::string path = url.substr(0, url.find('?'));
  if (path.empty() || path[0] != '/' || path.find("..") != std::string::npos ||
      path.size() < 3 || path.substr(path.size()-3) != ".py" ||
      path.find('\0') != std::string::npos) return;
  std::string script = "./scripts" + path;
  struct stat info;
  if (stat(script.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) return;
  // Prepare all C++ allocations before fork; only syscall/exec work in child.
  char* args[] = {const_cast<char*>("python3"), const_cast<char*>(script.c_str()),
                 const_cast<char*>(method.c_str()), const_cast<char*>(url.c_str()),
                 const_cast<char*>(protocol.c_str()), nullptr};
  pid_t child = fork();
  if (child < 0) return;
  if (child == 0) {
    if (dup2(client, STDIN_FILENO) < 0 || dup2(client, STDOUT_FILENO) < 0) _exit(126);
    // Linux target: remove all inherited sockets, including other workers'.
    if (syscall(SYS_close_range, 3u, UINT_MAX, 0u) < 0) _exit(126);
    execvp(args[0], args);
    _exit(127);
  }
  int status;
  while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
}

int main(int argc, char** argv) {
  try {
    // Default matches the handout; optional port/request count enables CI exit.
    unsigned long port = argc > 1 ? std::stoul(argv[1]) : 80;
    unsigned long limit = argc > 2 ? std::stoul(argv[2]) : 0;
    if (argc > 3 || port > 65535) throw std::invalid_argument("port/request count");
    Descriptor server(socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (server.get() < 0) throw std::runtime_error("socket");
    int yes = 1;
    if (setsockopt(server.get(), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes))
      throw std::runtime_error("setsockopt");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(server.get(), reinterpret_cast<sockaddr*>(&address), sizeof address) ||
        listen(server.get(), 128)) throw std::runtime_error("bind/listen");
    socklen_t size = sizeof address;
    if (getsockname(server.get(), reinterpret_cast<sockaddr*>(&address), &size))
      throw std::runtime_error("getsockname");
    ThreadPool pool(16);
    std::cout << "LISTEN " << ntohs(address.sin_port) << std::endl;
    for (unsigned long accepted = 0; !limit || accepted < limit;) {
      int client = accept4(server.get(), nullptr, nullptr, SOCK_CLOEXEC);
      if (client < 0 && errno == EINTR) continue;
      if (client < 0) throw std::runtime_error("accept");
      ++accepted;
      try { pool.schedule([client] { handleRequest(client); }); }
      catch (...) { close(client); throw; }
    }
    pool.wait();
    std::cout << "DRAINED" << std::endl;
  } catch (const std::exception& error) {
    std::cerr << error.what() << std::endl;
    return 1;
  }
}
