/**
 * File: request-handler.cc
 * ------------------------
 * Provides the implementation for the HTTPRequestHandler class.
 */

#include "request-handler.h"
#include "client-socket.h"
#include "ostreamlock.h"
#include <mutex>
#include <iostream>
#include <socket++/sockstream.h> // for sockbuf, iosockstream
using namespace std;

HTTPRequestHandler::HTTPRequestHandler() {
  blacklist.addToBlacklist("blocked-domains.txt");
}

void HTTPRequestHandler::setProxy(const string& server, unsigned short port) {
  unique_lock<shared_timed_mutex> lock(configuration);
  proxyServer = server;
  proxyPort = port;
}

namespace {
void errorResponse(ostream& client, int code, const string& message) {
  HTTPResponse response;
  response.setProtocol("HTTP/1.0");
  response.setResponseCode(code);
  response.setPayload(message);
  client << response << flush;
}
}

void HTTPRequestHandler::serviceRequest(const pair<int, string>& connection) throw() {
  sockbuf clientBuffer(connection.first);
  iosockstream client(&clientBuffer);
  try {
    HTTPRequest request;
    request.ingestRequestLine(client);
    request.ingestHeader(client, connection.second);
    request.ingestPayload(client);
    if (request.hasProxyCycle()) {
      errorResponse(client, 504, "Circular Proxy Chain");
      return;
    }
    if (!blacklist.serverIsAllowed(request.getServer())) {
      errorResponse(client, 403, "Forbidden Content");
      return;
    }
    // Readers run concurrently; clear/reconfiguration wait for active transactions.
    shared_lock<shared_timed_mutex> settings(configuration);
    request.setUsingProxy(!proxyServer.empty());
    unique_lock<mutex> entry(cache.mutexFor(request));
    HTTPResponse response;
    if (!cache.containsCacheEntry(request, response)) {
      const string& server = proxyServer.empty() ? request.getServer() : proxyServer;
      unsigned short port = proxyServer.empty() ? request.getPort() : proxyPort;
      int fd = createClientSocket(server, port);
      if (fd == kClientSocketError) {
        errorResponse(client, 502, "Unable to connect to upstream server");
        return;
      }
      sockbuf originBuffer(fd);
      iosockstream origin(&originBuffer);
      origin << request << flush;
      if (!origin) throw HTTPResponseException("Upstream request write failed");
      response.ingestResponseHeader(origin);
      if (request.getMethod() != "HEAD" && response.getResponseCode() != 204 &&
          response.getResponseCode() != 304)
        response.ingestPayload(origin);
      if (cache.shouldCache(request, response)) cache.cacheEntry(request, response);
    }
    entry.unlock();
    cout << oslock << request.getMethod() << " " << request.getURL() << " -> "
         << response.getResponseCode() << endl << osunlock;
    client << response << flush;
  } catch (const HTTPBadRequestException& e) {
    errorResponse(client, 400, e.what());
  } catch (const exception& e) {
    cerr << oslock << "Proxy transaction failed: " << e.what() << endl << osunlock;
    errorResponse(client, 502, "Upstream transaction failed");
  } catch (...) {
    errorResponse(client, 502, "Proxy transaction failed");
  }
}

void HTTPRequestHandler::clearCache() {
  unique_lock<shared_timed_mutex> lock(configuration);
  cache.clear();
}
void HTTPRequestHandler::setCacheMaxAge(long maxAge) {
  unique_lock<shared_timed_mutex> lock(configuration);
  cache.setMaxAge(maxAge);
}
