/**
 * File: news-aggregator.cc
 * --------------------------------
 * Presents the implementation of the NewsAggregator class.
 */

#include "news-aggregator.h"
#include <iostream>
#include <iomanip>
#include <thread>
#include <mutex>
#include <set>
#include <map>
#include <memory>
#include <algorithm>
#include <iterator>
#include <functional>
#include <condition_variable>
#include <list>
#include <getopt.h>
#include <libxml/parser.h>
#include <libxml/catalog.h>
// you will almost certainly need to add more system header includes

// I'm not giving away too much detail here by leaking the #includes below,
// which contribute to the official CS110 staff solution.
#include "rss-feed.h"
#include "rss-feed-list.h"
#include "html-document.h"
#include "html-document-exception.h"
#include "rss-feed-exception.h"
#include "rss-feed-list-exception.h"
#include "utils.h"
#include "ostreamlock.h"
#include "string-utils.h"
using namespace std;

/**
 * Factory Method: createNewsAggregator
 * ------------------------------------
 * Factory method that spends most of its energy parsing the argument vector
 * to decide what rss feed list to process and whether to print lots of
 * of logging information as it does so.
 */
static const string kDefaultRSSFeedListURL = "small-feed.xml";
NewsAggregator *NewsAggregator::createNewsAggregator(int argc, char *argv[]) {
  struct option options[] = {
    {"verbose", no_argument, NULL, 'v'},
    {"quiet", no_argument, NULL, 'q'},
    {"url", required_argument, NULL, 'u'},
    {NULL, 0, NULL, 0},
  };
  
  string rssFeedListURI = kDefaultRSSFeedListURL;
  bool verbose = false;
  while (true) {
    int ch = getopt_long(argc, argv, "vqu:", options, NULL);
    if (ch == -1) break;
    switch (ch) {
    case 'v':
      verbose = true;
      break;
    case 'q':
      verbose = false;
      break;
    case 'u':
      rssFeedListURI = optarg;
      break;
    default:
      NewsAggregatorLog::printUsage("Unrecognized flag.", argv[0]);
    }
  }
  
  argc -= optind;
  if (argc > 0) NewsAggregatorLog::printUsage("Too many arguments.", argv[0]);
  return new NewsAggregator(rssFeedListURI, verbose);
}

/**
 * Method: buildIndex
 * ------------------
 * Initalizex the XML parser, processes all feeds, and then
 * cleans up the parser.  The lion's share of the work is passed
 * on to processAllFeeds, which you will need to implement.
 */
void NewsAggregator::buildIndex() {
  if (built) return;
  built = true; // optimistically assume it'll all work out
  xmlInitParser();
  xmlInitializeCatalog();
  processAllFeeds();
  xmlCatalogCleanup();
  xmlCleanupParser();
}

/**
 * Method: queryIndex
 * ------------------
 * Interacts with the user via a custom command line, allowing
 * the user to surface all of the news articles that contains a particular
 * search term.
 */
void NewsAggregator::queryIndex() const {
  static const size_t kMaxMatchesToShow = 15;
  while (true) {
    cout << "Enter a search term [or just hit <enter> to quit]: ";
    string response;
    getline(cin, response);
    response = trim(response);
    if (response.empty()) break;
    const vector<pair<Article, int> >& matches = index.getMatchingArticles(response);
    if (matches.empty()) {
      cout << "Ah, we didn't find the term \"" << response << "\". Try again." << endl;
    } else {
      cout << "That term appears in " << matches.size() << " article"
           << (matches.size() == 1 ? "" : "s") << ".  ";
      if (matches.size() > kMaxMatchesToShow)
        cout << "Here are the top " << kMaxMatchesToShow << " of them:" << endl;
      else if (matches.size() > 1)
        cout << "Here they are:" << endl;
      else
        cout << "Here it is:" << endl;
      size_t count = 0;
      for (const pair<Article, int>& match: matches) {
        if (count == kMaxMatchesToShow) break;
        count++;
        string title = match.first.title;
        if (shouldTruncate(title)) title = truncate(title);
        string url = match.first.url;
        if (shouldTruncate(url)) url = truncate(url);
        string times = match.second == 1 ? "time" : "times";
        cout << "  " << setw(2) << setfill(' ') << count << ".) "
             << "\"" << title << "\" [appears " << match.second << " " << times << "]." << endl;
        cout << "       \"" << url << "\"" << endl;
      }
    }
  }
}

/**
 * Private Constructor: NewsAggregator
 * -----------------------------------
 * Self-explanatory.  You may need to add a few lines of code to
 * initialize any additional fields you add to the private section
 * of the class definition.
 */
NewsAggregator::NewsAggregator(const string& rssFeedListURI, bool verbose): 
  log(verbose), rssFeedListURI(rssFeedListURI), built(false) {}

/**
 * Private Method: processAllFeeds
 * -------------------------------
 * Downloads and parses the encapsulated RSSFeedList, which itself
 * leads to RSSFeeds, which themsleves lead to HTMLDocuemnts, which
 * can be collectively parsed for their tokens to build a huge RSSIndex.
 * 
 * The vast majority of your Assignment 5 work has you implement this
 * method using multithreading while respecting the imposed constraints
 * outlined in the spec.
 */

namespace {
class BoundedThreads {
  struct Task { thread worker; string host; bool done = false; };
  size_t limit, perHost;
  mutex lock;
  condition_variable changed;
  list<unique_ptr<Task>> tasks;
  map<string, size_t> counts;
  void reap() {
    for (auto it = tasks.begin(); it != tasks.end();) {
      if (!(*it)->done) { ++it; continue; }
      (*it)->worker.join(); // Capacity is reusable only after actual thread termination.
      --counts[(*it)->host];
      it = tasks.erase(it);
    }
  }
public:
  BoundedThreads(size_t limit, size_t perHost): limit(limit), perHost(perHost) {}
  ~BoundedThreads() { wait(); }
  void start(const string& host, function<void()> work) {
    unique_lock<mutex> guard(lock);
    for (;;) {
      reap();
      if (tasks.size() < limit && counts[host] < perHost) break;
      changed.wait(guard);
    }
    unique_ptr<Task> task(new Task);
    task->host = host;
    Task *record = task.get();
    tasks.push_back(std::move(task));
    ++counts[host];
    try {
      record->worker = thread([this, record, work] {
        work();
        {
          lock_guard<mutex> guard(lock);
          record->done = true;
        }
        changed.notify_all();
      });
    } catch (...) {
      --counts[host]; tasks.pop_back(); throw;
    }
  }
  void wait() {
    unique_lock<mutex> guard(lock);
    for (;;) {
      reap();
      if (tasks.empty()) return;
      changed.wait(guard);
    }
  }
};
struct CombinedArticle {
  Article article;
  vector<string> tokens;
};
}
void NewsAggregator::processAllFeeds() {
  RSSFeedList list(rssFeedListURI);
  try { list.parse(); }
  catch (const RSSFeedListException&) {
    log.noteFullRSSFeedListDownloadFailureAndExit(rssFeedListURI);
    return;
  }
  log.noteFullRSSFeedListDownloadEnd();
  mutex stateLock;
  set<string> attempted{rssFeedListURI};
  map<pair<string, string>, CombinedArticle> combined;
  vector<pair<string, string>> feeds;
  for (const auto& feed: list.getFeeds()) {
    if (attempted.insert(feed.first).second) feeds.push_back(feed);
    else log.noteSingleFeedDownloadSkipped(feed.first);
  }
  {
    BoundedThreads articleThreads(18, 8);
    BoundedThreads feedThreads(5, 5);
    for (const auto& entry: feeds) {
        feedThreads.start("", [&, entry] {
          try {
            log.noteSingleFeedDownloadBeginning(entry.first);
            RSSFeed feed(entry.first);
            feed.parse();
            log.noteSingleFeedDownloadEnd(entry.first);
            for (const Article& article: feed.getArticles()) {
              {
                lock_guard<mutex> lock(stateLock);
                if (!attempted.insert(article.url).second) {
                  log.noteSingleArticleDownloadSkipped(article);
                  continue;
                }
              }
                articleThreads.start(getURLServer(article.url), [&, article] {
                  try {
                    log.noteSingleArticleDownloadBeginning(article);
                    HTMLDocument document(article.url);
                    document.parse();
                    vector<string> tokens = document.getTokens();
                    sort(tokens.begin(), tokens.end());
                    lock_guard<mutex> lock(stateLock);
                    auto key = make_pair(article.title, getURLServer(article.url));
                    auto found = combined.find(key);
                    if (found == combined.end()) {
                      combined.emplace(key, CombinedArticle{article, std::move(tokens)});
                    } else {
                      vector<string> intersection;
                      set_intersection(tokens.begin(), tokens.end(), found->second.tokens.begin(),
                                       found->second.tokens.end(), back_inserter(intersection));
                      found->second.tokens.swap(intersection);
                      if (article.url < found->second.article.url) found->second.article = article;
                    }
                  } catch (const exception&) { log.noteSingleArticleDownloadFailure(article); }
                });
            }
            log.noteAllArticlesHaveBeenScheduled(entry.second);
          } catch (const exception&) { log.noteSingleFeedDownloadFailure(entry.first); }
        });
    }
    feedThreads.wait();
    articleThreads.wait();
  }
  for (const auto& entry: combined) index.add(entry.second.article, entry.second.tokens);
  log.noteAllRSSFeedsDownloadEnd();
}
