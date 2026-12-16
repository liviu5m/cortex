#pragma once

#include "cortex/page.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
namespace cortex {

class DiskManager {
  public:
    explicit DiskManager(const std::filesystem::path& path);
    virtual ~DiskManager();

    // Virtual so tests can subclass and count calls.
    virtual cortex::page_id_t allocate_page();
    virtual void read_page(cortex::page_id_t, cortex::Page& out);
    virtual void write_page(cortex::page_id_t, const cortex::Page&);
    std::uint32_t num_pages() const noexcept;
    void flush();
  private:
    std::fstream file_;
    std::filesystem::path path_;
    std::uint32_t num_pages_ = 0;
    void write_file_header();
    std::streamoff page_offset(page_id_t id) const noexcept;
    void read_file_header();
    void write_page_unchecked(cortex::page_id_t id, cortex::Page page);
};
}
