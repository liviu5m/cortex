#ifndef DISK_MANAGER_HPP
#define DISK_MANAGER_HPP

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "../data.hpp"
namespace fs = std::filesystem;

class DiskManager {

private:
  std::string filename_;
  std::fstream file_;

public:
  DiskManager(std::string filename = "storage.db");

  ~DiskManager();

  void readPage(page_id_t pageId, char *page);

  void writePage(page_id_t pageId, char *page);
  page_id_t allocatePage();
  int getNumPages();
};
#endif
