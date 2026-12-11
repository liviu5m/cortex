#include "cortex/disk_manager.hpp"
#include "cortex/crc32c.hpp"
#include "cortex/errors.hpp"
 
#include <array>
#include <cstring>
#include <span>
#include <string>
#include <system_error>
 
namespace fs = std::filesystem;
 
namespace cortex {
 
std::streamoff DiskManager::page_offset(page_id_t id) const noexcept {
  return static_cast<std::streamoff>(kFileHeaderBytes) +
         static_cast<std::streamoff>(id) *
             static_cast<std::streamoff>(kPageSize);
}
 
void DiskManager::write_file_header() {
  std::array<std::byte, kFileHeaderBytes> hdr{};
  std::memcpy(hdr.data(), kFileMagic.data(), kFileMagic.size());
  write_u16(hdr.data(), kHdrOffsetVersion, kFormatVersion);
  write_u16(hdr.data(), kHdrOffsetPageSize, static_cast<std::uint16_t>(kPageSize));
  write_u32(hdr.data(), kHdrOffsetReserved, 0);
 
  file_.clear();
  file_.seekp(0, std::ios::beg);
  file_.write(reinterpret_cast<const char*>(hdr.data()),
              static_cast<std::streamsize>(hdr.size()));
  if (!file_.good()) {
    throw DiskIOError("failed to write file header to '" + path_.string() + "'");
  }
}
 
void DiskManager::read_file_header() {
  std::array<std::byte, kFileHeaderBytes> hdr{};
  file_.clear();
  file_.seekg(0, std::ios::beg);
  file_.read(reinterpret_cast<char*>(hdr.data()),
             static_cast<std::streamsize>(hdr.size()));
  if (file_.gcount() != static_cast<std::streamsize>(hdr.size())) {
    throw InvalidFileError(path_.string(), "short read on file header");
  }
  if (std::memcmp(hdr.data(), kFileMagic.data(), kFileMagic.size()) != 0) {
    throw InvalidFileError(path_.string(), "bad magic: not a cortex database");
  }
 
  const std::uint16_t version = read_u16(hdr.data(), kHdrOffsetVersion);
  if (version != kFormatVersion) {
    throw InvalidFileError(path_.string(),
                           "unsupported format version " + std::to_string(version));
  }
 
  const std::uint16_t page_size = read_u16(hdr.data(), kHdrOffsetPageSize);
  if (page_size != static_cast<std::uint16_t>(kPageSize)) {
    throw InvalidFileError(
        path_.string(), "unsupported page size " + std::to_string(page_size));
  }
 
  if (read_u32(hdr.data(), kHdrOffsetReserved) != 0) {
    throw InvalidFileError(path_.string(), "reserved header field must be zero");
  }
}
 
DiskManager::DiskManager(const std::filesystem::path& path) : path_(path) {
  std::error_code ec;
  const bool exists = fs::exists(path_, ec);
  if (ec) {
    throw DiskIOError("cannot stat '" + path_.string() + "': " + ec.message());
  }
 
  if (!exists) {
    file_.open(path_, std::ios::binary | std::ios::in | std::ios::out |
                          std::ios::trunc);
    if (!file_.is_open()) {
      throw DiskIOError("cannot create '" + path_.string() + "'");
    }
    write_file_header();
    return;  
  }
 
  file_.open(path_, std::ios::binary | std::ios::in | std::ios::out);
  if (!file_.is_open()) {
    throw DiskIOError("cannot open '" + path_.string() + "'");
  }
 
  const std::uintmax_t size = fs::file_size(path_, ec);
  if (ec) {
    throw DiskIOError("cannot size '" + path_.string() + "': " + ec.message());
  }
 
  if (size == 0) {
    write_file_header();
    return;
  }
  if (size < kFileHeaderBytes) {
    throw InvalidFileError(path_.string(),
                           "file smaller than the " +
                               std::to_string(kFileHeaderBytes) + "-byte header");
  }
  if ((size - kFileHeaderBytes) % kPageSize != 0) {
    throw InvalidFileError(path_.string(),
                           "size is not header plus a whole number of pages");
  }
 
  read_file_header();
  num_pages_ = static_cast<std::uint32_t>((size - kFileHeaderBytes) / kPageSize);
}
 
DiskManager::~DiskManager() {
  try {
    flush();
  } catch (...) {
  }
}
 
void DiskManager::write_page_unchecked(page_id_t id, Page page) {
  write_u32(page.data(), 0,
            crc32c(std::span<const std::byte>(page).subspan(kPageBodyOffset)));
 
  file_.clear();
  file_.seekp(page_offset(id), std::ios::beg);
  file_.write(reinterpret_cast<const char*>(page.data()),
              static_cast<std::streamsize>(page.size()));
  if (!file_.good()) {
    throw DiskIOError("failed to write page " + std::to_string(id) + " to '" +
                      path_.string() + "'");
  }
}
 
page_id_t DiskManager::allocate_page() {
  const page_id_t id = num_pages_;
  const Page zero{};
  write_page_unchecked(id, zero);
  ++num_pages_;
  return id;
}
 
void DiskManager::read_page(page_id_t id, Page& out) {
  if (id >= num_pages_) {
    throw std::out_of_range("read_page: bad page id " + std::to_string(id));
  }
 
  file_.clear();
  file_.seekg(page_offset(id), std::ios::beg);
  file_.read(reinterpret_cast<char*>(out.data()),
             static_cast<std::streamsize>(out.size()));
  if (file_.gcount() != static_cast<std::streamsize>(out.size())) {
    throw InvalidFileError(path_.string(),
                           "short read on page " + std::to_string(id));
  }
 
  const std::uint32_t stored = read_u32(out.data(), 0);
  const std::uint32_t actual =
      crc32c(std::span<const std::byte>(out).subspan(kPageBodyOffset));
  if (stored != actual) {
    throw CorruptPageError(id, "checksum mismatch");
  }
}
 
void DiskManager::write_page(page_id_t id, const Page& page) {
  if (id >= num_pages_) {
    throw std::out_of_range("write_page: bad page id " + std::to_string(id));
  }
  write_page_unchecked(id, page);
}
 
std::uint32_t DiskManager::num_pages() const noexcept { return num_pages_; }
 
void DiskManager::flush() {
  file_.flush();
  if (!file_.good()) {
    throw DiskIOError("failed to flush '" + path_.string() + "'");
  }
}
 
} 
