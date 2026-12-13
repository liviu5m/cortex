#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cortex {
inline constexpr std::size_t kPageSize = 4096;
inline constexpr std::size_t kPageChecksumBytes = 4;
inline constexpr std::size_t kPageBodyOffset = 4;
using page_id_t = std::uint32_t;
using Page = std::array<std::byte, kPageSize>;
std::uint16_t read_u16(const std::byte* p, std::size_t off) noexcept;
void          write_u16(std::byte* p, std::size_t off, std::uint16_t) noexcept;
std::uint32_t read_u32(const std::byte* p, std::size_t off) noexcept;
void          write_u32(std::byte* p, std::size_t off, std::uint32_t) noexcept;
inline constexpr std::size_t kFileHeaderBytes = 16;
inline constexpr std::string_view kFileMagic = "CORTEXDB";
inline constexpr std::uint16_t kFormatVersion = 1;
inline constexpr std::size_t kHdrOffsetMagic    = 0;   
inline constexpr std::size_t kHdrOffsetVersion  = 8;   
inline constexpr std::size_t kHdrOffsetPageSize = 10;  
inline constexpr std::size_t kHdrOffsetReserved = 12;
inline constexpr std::size_t kSlotIdBytes = 4;
}
