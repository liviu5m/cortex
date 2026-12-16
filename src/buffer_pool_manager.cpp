#include "cortex/buffer_pool_manager.hpp"

namespace cortex {

BufferPoolManager::BufferPoolManager(std::size_t pool_size, DiskManager& disk)
    : disk_(disk), frames_(pool_size), replacer_(pool_size) {
  for (std::size_t i = 0; i < pool_size; ++i) {
    free_list_.push_back(static_cast<frame_id_t>(i));
  }
}

std::optional<frame_id_t> BufferPoolManager::find_free_frame() {
  if (!free_list_.empty()) {
    frame_id_t f = free_list_.front();
    free_list_.pop_front();
    return f;
  }
  return replacer_.victim();
}

// Free frame fid by removing the page it holds. Writes a dirty page back
// first. If that write fails, the frame goes back on the evictable list and
// the pool state stays consistent.
void BufferPoolManager::evict_frame(frame_id_t fid) {
  Frame& frame = frames_[fid];
  if (!frame.page_id.has_value()) return;  // never used, or deleted
  if (frame.is_dirty) {
    try {
      disk_.write_page(*frame.page_id, frame.data);
    } catch (...) {
      replacer_.unpin(fid);  // pin_count is 0 here; make it evictable again
      throw;
    }
    frame.is_dirty = false;
  }
  page_table_.erase(*frame.page_id);
}

Page* BufferPoolManager::fetch_page(page_id_t page_id) {
  // Path 1: page is already in memory.
  auto it = page_table_.find(page_id);
  if (it != page_table_.end()) {
    frame_id_t fid = it->second;
    Frame& frame = frames_[fid];
    ++frame.pin_count;
    if (frame.pin_count == 1) replacer_.pin(fid);
    ++hits_;
    return &frame.data;
  }

  // Path 2: page is not in memory. Validate and read from disk first, so a
  // bad page id or corrupt page leaves the pool unchanged.
  ++misses_;
  Page loaded{};
  disk_.read_page(page_id, loaded);  // may throw; nothing has changed yet

  auto free_f = find_free_frame();
  if (!free_f) return nullptr;  // pool is full of pinned pages
  frame_id_t fid = *free_f;
  evict_frame(fid);

  Frame& frame = frames_[fid];
  frame.data = loaded;
  frame.page_id = page_id;
  frame.is_dirty = false;
  frame.pin_count = 1;
  page_table_[page_id] = fid;
  return &frame.data;
}

void BufferPoolManager::unpin_page(page_id_t page_id, bool is_dirty) {
  auto it = page_table_.find(page_id);
  if (it == page_table_.end()) return;
  Frame& frame = frames_[it->second];
  if (frame.pin_count == 0) return;

  if (is_dirty) frame.is_dirty = true;

  --frame.pin_count;
  if (frame.pin_count == 0) replacer_.unpin(it->second);
}

Page* BufferPoolManager::new_page() {
  // Do not allocate a page if no frame can hold it.
  if (free_list_.empty() && replacer_.size() == 0) return nullptr;

  // Allocate first so a disk error leaves the pool unchanged.
  page_id_t new_pid = disk_.allocate_page();

  auto free_f = find_free_frame();
  if (!free_f) return nullptr;  // cannot happen: checked above
  frame_id_t fid = *free_f;
  evict_frame(fid);

  Frame& frame = frames_[fid];
  frame.data.fill(std::byte{0});
  frame.page_id = new_pid;
  frame.is_dirty = false;
  frame.pin_count = 1;
  page_table_[new_pid] = fid;
  return &frame.data;
}

void BufferPoolManager::delete_page(page_id_t page_id) {
  auto it = page_table_.find(page_id);
  if (it == page_table_.end()) return;
  frame_id_t fid = it->second;
  Frame& frame = frames_[fid];

  if (frame.pin_count > 0) return;

  replacer_.pin(fid);  // remove from evictable list
  page_table_.erase(it);
  frame.page_id.reset();
  frame.is_dirty = false;
  free_list_.push_back(fid);
}

void BufferPoolManager::flush_all() {
  for (Frame& frame : frames_) {
    if (frame.page_id.has_value() && frame.is_dirty) {
      disk_.write_page(*frame.page_id, frame.data);
      frame.is_dirty = false;
    }
  }
  disk_.flush();
}

std::size_t BufferPoolManager::hit_count() const noexcept { return hits_; }
std::size_t BufferPoolManager::miss_count() const noexcept { return misses_; }
}
