#include <fstream>
#include <iostream>

int main() {
  std::string s = "";
  std::ofstream file("sample.db", std::ios::binary);
  std::string content = "Hello World!";
  file.write(content.c_str(), content.size());
  file.close();

  std::ifstream ifile("sample.db", std::ios::binary);
  ifile.seekg(0, std::ios::end);
  s.resize(ifile.tellg());
  ifile.seekg(0, std::ios::beg);
  ifile.read(reinterpret_cast<char *>(&s[0]), s.size());
  ifile.close();
  std::cout << s;
  return 0;
}
