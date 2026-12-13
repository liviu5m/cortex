#include "cortex/slotted_page.hpp"
#include "cortex/errors.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <cstring> 
#include <vector>
#include <string>
namespace cortex {

std::uint16_t SlottedPage::read_slot_len(slot_id_t id) const noexcept {
  return read_u16(page_.data(), kSlotDirOffset + id*kSlotEntryBytes+2);
}

void SlottedPage::write_slot(slot_id_t id, std::uint16_t off, std::uint16_t len) noexcept {
  write_u16(page_.data(), kSlotDirOffset + id*kSlotEntryBytes, off);
  write_u16(page_.data(), kSlotDirOffset + id*kSlotEntryBytes+2, len);
}

void SlottedPage::set_free_offset(std::uint16_t n) noexcept {
  write_u16(page_.data(), kSlotHdrFreeOff, n);
}

void SlottedPage::set_slot_count(std::uint16_t n) noexcept {
  write_u16(page_.data(), kSlotHdrSlotCount, n);  
}

void SlottedPage::check_invariants() const {
  const std::uint16_t free_off = read_u16(page_.data(), kSlotHdrFreeOff);
  const std::uint16_t n = slot_count();
  constexpr std::size_t kMaxSlots = (kPageSize - kSlotDirOffset) / kSlotEntryBytes;
  assert(n <= kMaxSlots);
  assert(free_off >= kSlotDirOffset + kSlotEntryBytes * n);  // list and rows must not overlap
  assert(free_off <= kPageSize);                             // inside the block
}

bool SlottedPage::slot_exists(slot_id_t id) const noexcept {
  return id < slot_count() && read_slot_len(id) > 0;
}

std::optional<std::span<const std::byte>> SlottedPage::get(slot_id_t slot) const {
  if (slot >= slot_count()) return std::nullopt;
  const std::uint16_t len = read_slot_len(slot);
  if (len == 0) return std::nullopt;
  const std::uint16_t off = read_slot_offset(slot);
  const std::size_t free_off = read_u16(page_.data(), kSlotHdrFreeOff);
  if (off < free_off || off > kPageSize || len > kPageSize - off) {
    throw CorruptPageError(page_id_, "slot " + std::to_string(slot) + " out of range");
  }
  return std::span<const std::byte>(page_.data() + off, len);
}
std::uint16_t SlottedPage::read_slot_offset(slot_id_t slot) const noexcept {
  return read_u16(page_.data(), kSlotDirOffset + kSlotEntryBytes * slot);
}

std::uint16_t SlottedPage::slot_count() const noexcept {
  return read_u16(page_.data(), kSlotHdrSlotCount);
}
 
std::size_t SlottedPage::free_bytes() const noexcept {
  const std::size_t free_off = read_u16(page_.data(), kSlotHdrFreeOff);
  const std::size_t used = kSlotDirOffset + kSlotEntryBytes * slot_count();
  if (free_off <= used) return 0;
  return free_off - used;
}
void SlottedPage::init() {
  write_u32(page_.data(), kSlotHdrPageId, page_id_);
  write_u16(page_.data(), kSlotHdrSlotCount, 0);
  write_u16(page_.data(), kSlotHdrFreeOff, static_cast<std::uint16_t>(kPageSize));
  write_u16(page_.data(), kSlotHdrFlags, 0);
  for (std::size_t i = kSlotHdrFlags + 2; i < kSlotDirOffset; ++i)
    page_[i] = std::byte{0};
  check_invariants();
}

void SlottedPage::open() {
  const page_id_t page_id = read_u32(page_.data(), kSlotHdrPageId); 
  if(page_id_ != page_id)
    throw CorruptPageError(page_id_, "page id mismatched");

  const std::uint16_t n        = slot_count();
  const std::uint16_t free_off = read_u16(page_.data(), kSlotHdrFreeOff);
  
  constexpr std::size_t kMaxSlots = (kPageSize - kSlotDirOffset) / kSlotEntryBytes;
  if (n > kMaxSlots) {
    throw CorruptPageError(page_id_, "slot count out of range");
  }

  const std::size_t dir_end = kSlotDirOffset + kSlotEntryBytes * n;
  if (free_off < dir_end || free_off > kPageSize) {
    throw CorruptPageError(page_id_, "free offset out of range");
  }
 
  for (slot_id_t i = 0; i < n; ++i) {
    const std::uint16_t off = read_slot_offset(i);
    const std::uint16_t len = read_slot_len(i);
    if (len == 0) continue;                        // tombstone: no record
    if (off < free_off || off > kPageSize || len > kPageSize - off) {
      throw CorruptPageError(page_id_, "slot " + std::to_string(i) + " out of range");
    }
  }
 
  check_invariants();
}

std::optional<slot_id_t> SlottedPage::insert(std::span<const std::byte> record) {
  if (record.empty() || record.size() > kMaxRecordBytes) return std::nullopt;
 
  const std::size_t need = kSlotEntryBytes + record.size();
  if (free_bytes() < need) {
    compact();
    if (free_bytes() < need) return std::nullopt;
  }
 
  const std::uint16_t n = slot_count();
  const std::size_t free_off = read_u16(page_.data(), kSlotHdrFreeOff);
  const std::size_t off = free_off - record.size();
 
  std::memcpy(page_.data() + off, record.data(), record.size());
  write_slot(n, static_cast<std::uint16_t>(off), static_cast<std::uint16_t>(record.size()));
  set_free_offset(static_cast<std::uint16_t>(off));
  set_slot_count(static_cast<std::uint16_t>(n + 1));
 
  check_invariants();
  return n;
}

bool SlottedPage::remove(slot_id_t slot) {
  if (!slot_exists(slot)) return false;
  write_slot(slot, read_slot_offset(slot), 0);
  check_invariants();
  return true;
}

void SlottedPage::compact() {
  const std::uint16_t n = slot_count();
  const std::size_t old_free = read_u16(page_.data(), kSlotHdrFreeOff);
  const std::vector<std::byte> region(page_.begin() + old_free, page_.end());
 
  std::size_t write = kPageSize;
  for (slot_id_t i = 0; i < n; ++i) {
    const std::uint16_t len = read_slot_len(i);
    if (len == 0) continue;
    const std::size_t off = read_slot_offset(i);
    write -= len;
    std::memcpy(page_.data() + write, region.data() + (off - old_free), len);
    write_slot(i, static_cast<std::uint16_t>(write), len);
  }
  set_free_offset(static_cast<std::uint16_t>(write));
 
  check_invariants();
}

std::string SlottedPage::dump() const {
  std::string out = "page " + std::to_string(page_id_) +
                    " slots=" + std::to_string(slot_count()) +
                    " free_off=" + std::to_string(read_u16(page_.data(), kSlotHdrFreeOff)) +
                    " free_bytes=" + std::to_string(free_bytes()) + "\n";
  for (slot_id_t i = 0; i < slot_count(); ++i) {
    const std::uint16_t len = read_slot_len(i);
    out += "  slot " + std::to_string(i) +
           " off=" + std::to_string(read_slot_offset(i)) +
           " len=" + std::to_string(len) + (len ? " live\n" : " dead\n");
  }
  return out;
}

SlottedPage::SlottedPage(Page& page, page_id_t id)
    : page_(page), page_id_(id) {}

}
