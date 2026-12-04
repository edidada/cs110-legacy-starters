// Streaming equivalent of the historical Python2 group-by-key resource.
#include <iostream>
#include <string>
int main() {
  std::string key, value, previous;
  while (std::cin >> key >> value) {
    if (key != previous) {
      if (!previous.empty()) std::cout << '\n';
      std::cout << key;
      previous = key;
    }
    std::cout << ' ' << value;
  }
  if (!previous.empty()) std::cout << '\n';
  return std::cin.bad() || !std::cout ? 1 : 0;
}
