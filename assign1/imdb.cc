#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include "imdb.h"
#include <algorithm>
#include <cstring>
#include <cstdint>
#include <stdexcept>
using namespace std;

const char *const imdb::kActorFileName = "actordata";
const char *const imdb::kMovieFileName = "moviedata";
imdb::imdb(const string& directory) {
  const string actorFileName = directory + "/" + kActorFileName;
  const string movieFileName = directory + "/" + kMovieFileName;  
  actorFile = acquireFileMap(actorFileName, actorInfo);
  movieFile = acquireFileMap(movieFileName, movieInfo);
}

bool imdb::good() const {
  return actorFile != MAP_FAILED && movieFile != MAP_FAILED;
}

imdb::~imdb() {
  releaseFileMap(actorInfo);
  releaseFileMap(movieInfo);
}

namespace {
struct Image {
  const char *data;
  size_t size;
  void check(size_t offset, size_t length) const {
    if (offset > size || length > size - offset) throw runtime_error("Invalid IMDB record");
  }
  template<typename T> T number(size_t offset) const {
    check(offset, sizeof(T));
    T value;
    memcpy(&value, data + offset, sizeof(value));
    return value;
  }
  string text(size_t offset) const {
    check(offset, 1);
    const char *end = static_cast<const char *>(memchr(data + offset, 0, size - offset));
    if (!end) throw runtime_error("Unterminated IMDB string");
    return string(data + offset, end);
  }
  film movie(size_t offset) const {
    string title = text(offset);
    int year = 1900 + number<uint8_t>(offset + title.size() + 1);
    return film{title, year};
  }
};
size_t alignTo(size_t value, size_t alignment) {
  return (value + alignment - 1) / alignment * alignment;
}
}

bool imdb::getCredits(const string& player, vector<film>& films) const {
  films.clear();
  if (!good()) return false;
  try {
    Image actors{static_cast<const char *>(actorFile), actorInfo.fileSize};
    Image movies{static_cast<const char *>(movieFile), movieInfo.fileSize};
    const int *offsets = reinterpret_cast<const int *>(actors.data) + 1;
    int count = actors.number<int>(0);
    auto found = lower_bound(offsets, offsets + count, player,
        [&](int offset, const string& name) { return actors.text(offset) < name; });
    if (found == offsets + count || actors.text(*found) != player) return false;
    size_t cursor = *found + alignTo(player.size() + 1, 2);
    uint16_t credits = actors.number<uint16_t>(cursor);
    cursor = alignTo(cursor + 2, 4);
    vector<film> result;
    for (size_t i = 0; i < credits; ++i)
      result.push_back(movies.movie(actors.number<int32_t>(cursor + i * 4)));
    films.swap(result);
    return true;
  } catch (const runtime_error&) { return false; }
}

bool imdb::getCast(const film& movie, vector<string>& players) const {
  players.clear();
  if (!good()) return false;
  try {
    Image actors{static_cast<const char *>(actorFile), actorInfo.fileSize};
    Image movies{static_cast<const char *>(movieFile), movieInfo.fileSize};
    const int *offsets = reinterpret_cast<const int *>(movies.data) + 1;
    int count = movies.number<int>(0);
    auto found = lower_bound(offsets, offsets + count, movie,
        [&](int offset, const film& key) { return movies.movie(offset) < key; });
    if (found == offsets + count || !(movies.movie(*found) == movie)) return false;
    size_t cursor = *found + alignTo(movie.title.size() + 2, 2);
    uint16_t castSize = movies.number<uint16_t>(cursor);
    cursor = alignTo(cursor + 2, 4);
    vector<string> result;
    for (size_t i = 0; i < castSize; ++i)
      result.push_back(actors.text(movies.number<int32_t>(cursor + i * 4)));
    players.swap(result);
    return true;
  } catch (const runtime_error&) { return false; }
}

const void *imdb::acquireFileMap(const string& fileName, struct fileInfo& info) {
  info = {-1, 0, MAP_FAILED};
  info.fd = open(fileName.c_str(), O_RDONLY);
  struct stat stats;
  if (info.fd == -1 || fstat(info.fd, &stats) != 0 || stats.st_size < 4) return MAP_FAILED;
  info.fileSize = static_cast<size_t>(stats.st_size);
  info.fileMap = mmap(0, info.fileSize, PROT_READ, MAP_SHARED, info.fd, 0);
  if (info.fileMap != MAP_FAILED) {
    int count;
    memcpy(&count, info.fileMap, sizeof(count));
    if (count < 0 || static_cast<size_t>(count) > (info.fileSize - 4) / 4) {
      munmap(const_cast<void *>(info.fileMap), info.fileSize);
      info.fileMap = MAP_FAILED;
    }
  }
  return info.fileMap;
}

void imdb::releaseFileMap(struct fileInfo& info) {
  if (info.fileMap != MAP_FAILED) munmap(const_cast<void *>(info.fileMap), info.fileSize);
  if (info.fd != -1) close(info.fd);
}
