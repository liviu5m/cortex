#include "disk_manager.hpp"
#include "../data.hpp"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
namespace fs = std::filesystem;

DiskManager::DiskManager(std::string filename) : filename_(filename) {
  if (!(fs::exists(filename) && fs::is_regular_file(filename))) {
    std::ofstream file(filename, std::ios::out | std::ios::binary);
    file.close();
  }
  file_.open(filename, std::ios::in | std::ios::out | std::ios::binary);
}

DiskManager::~DiskManager() { file_.close(); }

void DiskManager::readPage(page_id_t pageId, char *page) {
  file_.seekg(pageId * PAGE_SIZE);
  file_.read(page, PAGE_SIZE);

  std::streamsize bytesRead = file_.gcount();
  if (bytesRead < PAGE_SIZE) {
    std::memset(page + bytesRead, 0, PAGE_SIZE - bytesRead);
  }
}

void DiskManager::writePage(page_id_t pageId, char *page) {
  file_.seekp(pageId * PAGE_SIZE);
  file_.write(page, PAGE_SIZE);
  file_.flush();
}

page_id_t DiskManager::allocatePage() {
  std::streamsize fileSize = fs::file_size(filename_);
  page_id_t newPageId = static_cast<page_id_t>(fileSize / PAGE_SIZE);

  char blankPage[PAGE_SIZE];
  std::memset(blankPage, 0, PAGE_SIZE);

  writePage(newPageId, blankPage);

  return newPageId;
}

int DiskManager::getNumPages() {
  std::streamsize fileSize = fs::file_size(filename_);
  return static_cast<int>(fileSize / PAGE_SIZE);
}
