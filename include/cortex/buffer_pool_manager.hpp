#pragma once
 
#include "cortex/disk_manager.hpp"
#include "cortex/lru_replacer.hpp"
#include "cortex/page.hpp"
 
#include <cstddef>
#include <deque>
#include <list>
#include <mutex>
#include <optional>
#include <unordered_map>
 
namespace cortex {
 
 
struct Frame {
  std::optional<page_id_t> page_id;  
  Page data{};
  std::size_t pin_count = 0;
  bool is_dirty = false;
  std::mutex latch;
};
 
class BufferPoolManager {
 public:
  BufferPoolManager(std::size_t pool_size, DiskManager& disk);
 
  Page* fetch_page(page_id_t page_id);
 
  void unpin_page(page_id_t page_id, bool is_dirty);
 
  Page* new_page();
 
  void delete_page(page_id_t page_id);
 
  void flush_all();
 
  std::size_t hit_count() const noexcept;
  std::size_t miss_count() const noexcept;
 
 private:
  std::optional<frame_id_t> find_free_frame();
  void evict_frame(frame_id_t fid);
 
  DiskManager& disk_;
  std::deque<Frame> frames_;
  std::unordered_map<page_id_t, frame_id_t> page_table_;
  std::list<frame_id_t> free_list_;
  LruReplacer replacer_;
  std::size_t hits_ = 0;
  std::size_t misses_ = 0;
};
}
