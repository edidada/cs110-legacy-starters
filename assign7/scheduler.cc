/**
 * File: scheduler.cc
 * ------------------
 * Presents the implementation of the HTTPProxyScheduler class.
 */

#include "scheduler.h"
#include <utility>
#include <unistd.h>
using namespace std;

void HTTPProxyScheduler::scheduleRequest(int clientfd, const string& clientIPAddress) throw () {
  try {
    auto connection = make_pair(clientfd, clientIPAddress);
    pool.schedule([this, connection] { requestHandler.serviceRequest(connection); });
  } catch (...) { close(clientfd); }
}

void HTTPProxyScheduler::setProxy(const string& server, unsigned short port) {
  requestHandler.setProxy(server, port);
}
