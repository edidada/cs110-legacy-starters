#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

int main(int argc, char** argv) {
  if (argc != 3) { std::cerr << "usage: reducer input output\n"; return 1; }
  std::ifstream input(argv[1]); std::ofstream output(argv[2]);
  if (!input || !output) return 1;
  output << std::setprecision(15);
  std::string line, previous;
  while (std::getline(input, line)) {
    std::istringstream row(line); std::string country;
    if (!(row >> country) || (!previous.empty() && country <= previous)) return 1;
    long double sum = 0; size_t count = 0; int score;
    while (row >> score) {
      if (score < 0 || score > 100) return 1;
      sum += score; ++count;
    }
    if (!row.eof() || !count) return 1;
    output << country << ' ' << sum / count << '\n';
    previous = country;
  }
  output.flush();
  return input.bad() || !output ? 1 : 0;
}
