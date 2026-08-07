#include "lru_replacer.hpp"
#include "../data.hpp"
#include <list>
#include <mutex>
#include <unordered_map>
LRUReplacer::LRUReplacer(size_t num_pages) { capacity_ = num_pages; }
bool LRUReplacer ::Victim(frame_id_t *frame_id) {
  std::lock_guard<std::mutex> lock(latch_);
  if (lru_list_.empty()) {
    return false;
  }
  *frame_id = lru_list_.back();
  lru_map_.erase(*frame_id);
  lru_list_.pop_back();
  return true;
}

void LRUReplacer ::Pin(frame_id_t frame_id) {
  std::lock_guard<std::mutex> lock(latch_);
  if (lru_map_.find(frame_id) != lru_map_.end()) {
    lru_list_.erase(lru_map_[frame_id]);
    lru_map_.erase(frame_id);
  }
}

void LRUReplacer ::Unpin(frame_id_t frame_id) {
  std::lock_guard<std::mutex> lock(latch_);
  if (lru_map_.find(frame_id) == lru_map_.end()) {
    lru_list_.push_front(frame_id);
    lru_map_[frame_id] = lru_list_.begin();
  }
}

size_t LRUReplacer::Size() {
  std::lock_guard<std::mutex> lock(latch_);
  return lru_list_.size();
}
