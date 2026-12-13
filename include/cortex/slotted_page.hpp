#pragma once
#include "page.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace cortex {

using slot_id_t = std::uint16_t;
 
inline constexpr std::size_t kSlotHeaderBytes  = 16;
inline constexpr std::size_t kSlotHdrPageId    = kPageBodyOffset + 0;   // 4,  u32
inline constexpr std::size_t kSlotHdrSlotCount = kPageBodyOffset + 4;   // 8,  u16
inline constexpr std::size_t kSlotHdrFreeOff   = kPageBodyOffset + 6;   // 10, u16
inline constexpr std::size_t kSlotHdrFlags     = kPageBodyOffset + 8;   // 12, u16
 
// --- slot directory ---
inline constexpr std::size_t kSlotEntryBytes = 4;               // offset u16, len u16
inline constexpr std::size_t kSlotDirOffset  = kPageBodyOffset + kSlotHeaderBytes;  // 20
inline constexpr std::size_t kMaxRecordBytes = kPageSize - kSlotDirOffset - kSlotEntryBytes;  // 4072
class SlottedPage {
 public:
  SlottedPage(Page& page, page_id_t id);
 
  void init();                                   // new page: write an empty header
  void open();                                   // existing page: validate header
  std::optional<slot_id_t> insert(std::span<const std::byte> record);
  std::optional<std::span<const std::byte>> get(slot_id_t slot) const;
  bool remove(slot_id_t slot);
  void compact();
  std::size_t free_bytes() const noexcept;
  std::uint16_t slot_count() const noexcept;
  std::string dump() const;                      // debug view; make it testable
 
 private:
  std::uint16_t read_slot_offset(slot_id_t) const noexcept;
  std::uint16_t read_slot_len(slot_id_t) const noexcept;
  void          write_slot(slot_id_t, std::uint16_t off, std::uint16_t len) noexcept;
  void          set_free_offset(std::uint16_t) noexcept;
  void          set_slot_count(std::uint16_t) noexcept;
  bool          slot_exists(slot_id_t) const noexcept;
  void          check_invariants() const;        // #ifndef NDEBUG bodies
 
  Page& page_;
  page_id_t page_id_;
};

}
