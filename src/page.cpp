#include "cortex/page.hpp"

namespace cortex {

std::uint16_t read_u16(const std::byte* p, std::size_t off) noexcept {
  return static_cast<std::uint16_t>(
      static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(p[off])) |
      (static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(p[off + 1])) << 8));
}
 
void write_u16(std::byte* p, std::size_t off, std::uint16_t v) noexcept {
  p[off]     = static_cast<std::byte>(v & 0xFF);
  p[off + 1] = static_cast<std::byte>((v >> 8) & 0xFF);
}


std::uint32_t read_u32(const std::byte* p, std::size_t off) noexcept {
  return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[off])) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[off + 1])) << 8) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[off + 2])) << 16) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[off + 3])) << 24);
}
 
void write_u32(std::byte* p, std::size_t off, std::uint32_t v) noexcept {
  p[off]     = static_cast<std::byte>(v & 0xFF);
  p[off + 1] = static_cast<std::byte>((v >> 8) & 0xFF);
  p[off + 2] = static_cast<std::byte>((v >> 16) & 0xFF);
  p[off + 3] = static_cast<std::byte>((v >> 24) & 0xFF);
}

}  // namespace cortex

