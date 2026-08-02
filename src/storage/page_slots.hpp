#ifndef PAGE_SLOTS_HPP
#define PAGE_SLOTS_HPP
#include "../data.hpp"
#include <cstring>
void initPageSlots(char *page, uint32_t page_id);

int insertRecord(char *page, const char *data, uint16_t len);

bool getRecord(const char *page, uint16_t slot_id, char *out_buf,
               uint16_t &out_len);
#endif
