#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// Parse CSV fields, including commas and doubled quotes inside quoted fields.
static bool fields(const std::string& line, std::vector<std::string>& result) {
  size_t i = 0;
  while (true) {
    std::string value;
    if (i < line.size() && line[i] == '"') {
      ++i; bool closed = false;
      while (i < line.size()) {
        char c = line[i++];
        if (c != '"') { value += c; continue; }
        if (i < line.size() && line[i] == '"') { value += '"'; ++i; }
        else { closed = true; break; }
      }
      if (!closed || (i < line.size() && line[i] != ',')) return false;
    } else {
      while (i < line.size() && line[i] != ',') value += line[i++];
    }
    result.push_back(value);
    if (result.size() == 3 || i == line.size()) return true;
    ++i;
  }
}

int main(int argc, char** argv) {
  if (argc != 3) { std::cerr << "usage: mapper input output\n"; return 1; }
  std::ifstream input(argv[1]); std::ofstream output(argv[2]);
  if (!input || !output) return 1;
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::vector<std::string> values;
    if (!fields(line, values) || values.size() != 3 || values[1].empty()) return 1;
    int score; char extra; std::istringstream number(values[2]);
    if (!(number >> score) || (number >> extra) || score < 0 || score > 100) return 1;
    std::replace(values[1].begin(), values[1].end(), ' ', '-');
    if (values[1].find_first_of("\t\r\n") != std::string::npos) return 1;
    output << values[1] << ' ' << score << '\n';
  }
  output.flush();
  return input.bad() || !output ? 1 : 0;
}
