/**
 * File: request-handler.h
 * -----------------------
 * Defines the HTTPRequestHandler class, which fully proxies and
 * services a single client request.  
 */

#ifndef _request_handler_
#define _request_handler_

#include <utility>
#include <string>
#include <shared_mutex>
#include "blacklist.h"
#include "cache.h"

class HTTPRequestHandler {
 public:
  HTTPRequestHandler();
  void setProxy(const std::string& server, unsigned short port);
  void serviceRequest(const std::pair<int, std::string>& connection) throw();
  void clearCache();
  void setCacheMaxAge(long maxAge);
 private:
  HTTPBlacklist blacklist;
  HTTPCache cache;
  std::shared_timed_mutex configuration;
  std::string proxyServer;
  unsigned short proxyPort = 0;
};

#endif
