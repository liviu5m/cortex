#include "cortex/lru_replacer.hpp"
 
namespace cortex {
 
LruReplacer::LruReplacer(std::size_t capacity) : capacity_(capacity) {}
 
void LruReplacer::pin(frame_id_t frame) {
  auto it = map_.find(frame);
  if (it == map_.end()) return;
  list_.erase(it->second);
  map_.erase(it);
}
 
void LruReplacer::unpin(frame_id_t frame) {
  if (capacity_ == 0) return;
  auto it = map_.find(frame);
  if (it != map_.end()) {
    list_.splice(list_.end(), list_, it->second);
    return;
  }
  if (list_.size() >= capacity_) return;
  list_.push_back(frame);
  map_[frame] = std::prev(list_.end());
}
 
std::optional<frame_id_t> LruReplacer::victim() {
  if (list_.empty()) return std::nullopt;
  frame_id_t v = list_.front();
  map_.erase(v);
  list_.pop_front();
  return v;
}
 
std::size_t LruReplacer::size() const noexcept { return list_.size(); }
 
}
