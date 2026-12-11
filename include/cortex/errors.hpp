#pragma once
 
#include <cstdint>
#include <stdexcept>
#include <string>
 
namespace cortex {
 
class StorageError : public std::runtime_error {
 public:
  explicit StorageError(const std::string& what) : std::runtime_error(what) {}
};
 
class InvalidFileError : public StorageError {
 public:
  InvalidFileError(const std::string& path, const std::string& detail)
      : StorageError("invalid database file '" + path + "': " + detail) {}
};
 
class CorruptPageError : public StorageError {
 public:
  CorruptPageError(std::uint32_t page_id, const std::string& detail)
      : StorageError("corrupt page " + std::to_string(page_id) + ": " + detail),
        page_id_(page_id) {}
 
  std::uint32_t page_id() const noexcept { return page_id_; }
 
 private:
  std::uint32_t page_id_;
};
 
class DiskIOError : public StorageError {
 public:
  explicit DiskIOError(const std::string& detail)
      : StorageError("I/O error: " + detail) {}
};
 
}  // namespace cortex
