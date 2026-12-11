#include "cortex/crc32c.hpp"
 
#include <array>
 
namespace cortex {
namespace {
 
constexpr std::uint32_t kPoly = 0x82F63B78u;  // reflected 0x1EDC6F41
 
constexpr std::array<std::uint32_t, 256> make_table() {
  std::array<std::uint32_t, 256> t{};
  for (std::uint32_t i = 0; i < 256; ++i) {
    std::uint32_t c = i;
    for (int bit = 0; bit < 8; ++bit) {
      c = (c & 1u) ? ((c >> 1) ^ kPoly) : (c >> 1);
    }
    t[i] = c;
  }
  return t;
}
 
constexpr auto kTable = make_table();
static_assert(kTable[1] == 0xF26B8303u);
 
}  // namespace
 
std::uint32_t crc32c(std::span<const std::byte> data) noexcept {
  std::uint32_t crc = 0xFFFFFFFFu;
  for (const std::byte b : data) {
    crc = kTable[(crc ^ std::to_integer<std::uint32_t>(b)) & 0xFFu] ^ (crc >> 8);
  }
  return crc ^ 0xFFFFFFFFu;
}
 
}  // namespace cortex
