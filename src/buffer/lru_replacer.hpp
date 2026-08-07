#ifndef LRU_REPLACER_HPP
#define LRU_REPLACER_HPP

#include "../data.hpp"
#include <list>
#include <mutex>
#include <unordered_map>

class LRUReplacer {
public:
  explicit LRUReplacer(size_t num_pages);

  bool Victim(frame_id_t *frame_id);

  void Pin(frame_id_t frame_id);

  void Unpin(frame_id_t frame_id);

  size_t Size();

private:
  std::mutex latch_;
  size_t capacity_;
  std::list<frame_id_t> lru_list_;
  std::unordered_map<frame_id_t, std::list<frame_id_t>::iterator> lru_map_;
};
#endif
