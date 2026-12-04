#include <vector>
#include <iostream>
#include <cstdlib>
#include <map>
#include <queue>
#include <set>
#include "imdb.h"
#include "path.h"
using namespace std;

namespace {
struct Predecessor { string actor; film movie; };

bool shortestPath(const imdb& db, const string& source, const string& target, path& result) {
  if (source == target) return true;
  queue<pair<string, unsigned>> frontier;
  frontier.push({source, 0});
  map<string, Predecessor> predecessors;
  predecessors.emplace(source, Predecessor{});
  set<film> visitedMovies;
  while (!frontier.empty()) {
    auto current = frontier.front();
    frontier.pop();
    if (current.second == 6) continue;
    vector<film> credits;
    if (!db.getCredits(current.first, credits)) continue;
    for (const film& movie : credits) {
      if (!visitedMovies.insert(movie).second) continue;
      vector<string> cast;
      if (!db.getCast(movie, cast)) continue;
      for (const string& actor : cast) {
        if (!predecessors.emplace(actor, Predecessor{current.first, movie}).second) continue;
        if (actor == target) {
          vector<pair<film, string>> reverseLinks;
          string cursor = target;
          while (cursor != source) {
            const auto& previous = predecessors.at(cursor);
            reverseLinks.push_back({previous.movie, cursor});
            cursor = previous.actor;
          }
          for (auto it = reverseLinks.rbegin(); it != reverseLinks.rend(); ++it)
            result.addConnection(it->first, it->second);
          return true;
        }
        frontier.push({actor, current.second + 1});
      }
    }
  }
  return false;
}
}

int main(int argc, char *argv[]) {
  if (argc != 3) {
    cerr << "Usage: " << argv[0] << " <actor> <actor>" << endl;
    return 1;
  }
  // Keep the historical default; allow portable copies of the original images.
  const char *directory = getenv("CS110_IMDB_DATA");
  imdb db(directory ? directory : kIMDBDataDirectory);
  if (!db.good()) {
    cerr << "Data directory not found!  Aborting..." << endl;
    return 2;
  }
  for (int i = 1; i <= 2; ++i) {
    vector<film> credits;
    if (!db.getCredits(argv[i], credits)) {
      cerr << "We're sorry, but " << argv[i] << " doesn't appear to be in our database." << endl;
      return 3;
    }
  }
  path result(argv[1]);
  if (shortestPath(db, argv[1], argv[2], result)) cout << result;
  else cout << "No path of length six or less could be found." << endl;
  return 0;
}
