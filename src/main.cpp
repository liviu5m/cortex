#include "data.hpp"
#include "storage/disk_manager.hpp"
#include "storage/page_slots.hpp"
#include <cassert>
int main() {

  std::string db_filename = "database.db";

  if (std::filesystem::exists(db_filename)) {
    std::filesystem::remove(db_filename);
  }

  {
    DiskManager dm(db_filename);

    char current_page[PAGE_SIZE];
    page_id_t current_page_id = dm.allocatePage();
    initPageSlots(current_page, current_page_id);

    std::cout << "Inserting 10,000 records...\n";

    for (int i = 1; i <= 10000; ++i) {
      std::string rec_str = "Record_" + std::to_string(i);
      const char *data = rec_str.c_str();
      uint16_t len = static_cast<uint16_t>(rec_str.length() + 1);

      int slot_idx = insertRecord(current_page, data, len);

      if (slot_idx == -1) {
        dm.writePage(current_page_id, current_page);

        current_page_id = dm.allocatePage();
        initPageSlots(current_page, current_page_id);

        slot_idx = insertRecord(current_page, data, len);
        assert(slot_idx != -1 && "Record too big for a single page!");
      }
    }

    dm.writePage(current_page_id, current_page);
    std::cout << "All records written and flushed to disk.\n";
  }
  {
    std::cout << "Re-opening database to verify persistence...\n";
    DiskManager dm(db_filename);

    char read_buffer[PAGE_SIZE];
    int total_pages = dm.getNumPages();
    int verified_count = 0;

    for (page_id_t pid = 0; pid < total_pages; ++pid) {
      dm.readPage(pid, read_buffer);

      Header *hdr = reinterpret_cast<Header *>(read_buffer);

      for (uint16_t s = 0; s < hdr->slot_count; ++s) {
        verified_count++;

        char retrieved_data[PAGE_SIZE];
        uint16_t out_len = 0;

        getRecord(read_buffer, s, retrieved_data, out_len);

        std::string expected_str = "Record_" + std::to_string(verified_count);
        assert(std::string(retrieved_data) == expected_str &&
               "Data mismatch found!");
      }
    }

    std::cout << "Success! Verified all " << verified_count
              << " records from disk.\n";
  }
  return 0;
}
