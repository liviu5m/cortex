#include "page_slots.hpp"
#include "../data.hpp"
#include <cstring>

void initPageSlots(char *page, uint32_t page_id) {
  Header *header = (Header *)page;
  header->page_id = page_id;
  header->free_space = PAGE_SIZE;
  header->slot_count = 0;
}

int insertRecord(char *page, const char *data, uint16_t len) {
  Header *hdr = reinterpret_cast<Header *>(page);

  uint16_t slot_dir_end = sizeof(Header) + (hdr->slot_count * sizeof(Slot));
  uint16_t needed_space = sizeof(Slot) + len;

  if (slot_dir_end + needed_space > hdr->free_space) {
    return -1;
  }

  hdr->free_space -= len;

  std::memcpy(page + hdr->free_space, data, len);

  Slot *slots = reinterpret_cast<Slot *>(page + sizeof(Header));
  slots[hdr->slot_count].offset = hdr->free_space;
  slots[hdr->slot_count].length = len;

  int slot_id = hdr->slot_count;
  hdr->slot_count++;

  return slot_id;
}

bool getRecord(const char *page, uint16_t slot_id, char *out_buf,
               uint16_t &out_len) {
  const Header *hdr = reinterpret_cast<const Header *>(page);

  if (slot_id >= hdr->slot_count) {
    return false;
  }

  const Slot *slots = reinterpret_cast<const Slot *>(page + sizeof(Header));
  Slot target = slots[slot_id];

  std::memcpy(out_buf, page + target.offset, target.length);
  out_len = target.length;

  return true;
}
