#ifndef DATA_HPP
#define DATA_HPP
#include <cstdint>

const int PAGE_SIZE = 4096;
using page_id_t = uint32_t;
using slot_id_t = uint16_t;

struct PageHeader {
  page_id_t pageId;
  uint8_t page_type;
  uint16_t free_space;
  slot_id_t slot_count;
};

struct Slot {
  uint16_t offset;
  uint16_t length;
};

struct Page {
  PageHeader header;
  Slot slots[1];
};

struct Header {
  uint32_t page_id;
  uint16_t slot_count;
  uint16_t free_space;
};
#endif
