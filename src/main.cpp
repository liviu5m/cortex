#include <cstring>
#include <iostream>

#include "cortex/version.hpp"

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--version") == 0 || std::strcmp(argv[i], "-v") == 0) {
      std::cout << "cortex " << cortex::version() << '\n';
      return 0;
    }
    if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
      std::cout << "usage: cortex [--version] [--help] <database.db>\n";
      return 0;
    }
  }
 
  std::cerr << "cortex " << cortex::version()
            << ": storage engine not implemented yet\n";

  return 1;
}
