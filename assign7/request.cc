/**
 * File: http-request.cc
 * ---------------------
 * Presents the implementation of the HTTPRequest class and
 * its friend functions as exported by request.h.
 */

#include <sstream>
#include <set>
#include "request.h"
#include "string-utils.h"
using namespace std;

static const string kWhiteSpaceDelimiters = " \r\n\t";
static const string kProtocolPrefix = "http://";
static const unsigned short kDefaultPort = 80;
void HTTPRequest::ingestRequestLine(istream& instream) throw (HTTPBadRequestException) {
  getline(instream, requestLine);
  if (instream.fail()) {
    throw HTTPBadRequestException("First line of request could not be read.");
  }

  requestLine = trim(requestLine);
  istringstream iss(requestLine);
  iss >> method >> url >> protocol;
  if (!iss || url.compare(0, kProtocolPrefix.size(), kProtocolPrefix) != 0 ||
      (protocol != "HTTP/1.0" && protocol != "HTTP/1.1"))
    throw HTTPBadRequestException("Expected an absolute HTTP URL and HTTP version.");
  server = url;
  size_t pos = server.find(kProtocolPrefix);
  server.erase(0, kProtocolPrefix.size());
  pos = server.find_first_of("/?");
  if (pos == string::npos) {
    // url came in as something like http://www.google.com, without the trailing /
    // in that case, least server as is (it'd be www.google.com), and manually set
    // path to be "/"
    path = "/";
  } else {
    path = (server[pos] == '?' ? "/" : "") + server.substr(pos);
    server.erase(pos);
  }
  port = kDefaultPort;
  if (server.empty()) throw HTTPBadRequestException("Empty origin hostname");
  pos = server.find(':');
  if (pos == string::npos) return;
  char *end = nullptr;
  long parsedPort = strtol(server.c_str() + pos + 1, &end, 10);
  if (*end != '\0' || parsedPort < 1 || parsedPort > 65535 || pos == 0)
    throw HTTPBadRequestException("Invalid origin port");
  port = static_cast<unsigned short>(parsedPort);
  server.erase(pos);
}

void HTTPRequest::ingestHeader(istream& instream, const string& clientIPAddress) {
  requestHeader.ingestHeader(instream);
  string chain = requestHeader.getValueAsString("x-forwarded-for");
  istringstream addresses(chain);
  set<string> visited;
  string address;
  while (getline(addresses, address, ',')) {
    address = trim(address);
    if (!address.empty() && !visited.insert(address).second) proxyCycle = true;
  }
  if (!visited.insert(clientIPAddress).second) proxyCycle = true;
  if (!chain.empty()) chain += ", ";
  requestHeader.addHeader("x-forwarded-for", chain + clientIPAddress);
  string proto = requestHeader.getValueAsString("x-forwarded-proto");
  requestHeader.addHeader("x-forwarded-proto", proto.empty() ? "http" : proto + ", http");
}

bool HTTPRequest::containsName(const string& name) const {
  return requestHeader.containsName(name);
}

void HTTPRequest::ingestPayload(istream& instream) {
  if (getMethod() != "POST") return;
  payload.ingestPayload(requestHeader, instream);
}

ostream& operator<<(ostream& os, const HTTPRequest& rh) {
  const string& path = rh.usingProxy ? rh.url : rh.path;
  os << rh.method << " " << path << " " << rh.protocol << "\r\n";
  os << rh.requestHeader;
  os << "\r\n"; // blank line not printed by request header
  os << rh.payload;
  return os;
}
