#pragma once
#include <cstddef>
#include <list>
#include <optional>
#include <unordered_map>


namespace cortex {
using frame_id_t = std::size_t;


class LruReplacer {
 public:
  explicit LruReplacer(std::size_t capacity);
 
  void pin(frame_id_t frame);
 
  void unpin(frame_id_t frame);
 
  std::optional<frame_id_t> victim();
 
  std::size_t size() const noexcept;
 
 private:
  std::size_t capacity_;
  std::list<frame_id_t> list_;  // front = oldest, back = newest
  std::unordered_map<frame_id_t, std::list<frame_id_t>::iterator> map_;
};
}
