#include "../buffer/lru_replacer.hpp"
#include "../storage/disk_manager.hpp"
#include <list>
#include <mutex>
#include <unordered_map>
#include <vector>
class BufferPoolManager {
public:
  BufferPoolManager(std ::size_t pool_size, DiskManager *disk_manager)
      : pool_size_(pool_size), disk_manager_(disk_manager) {
    pages_ = new char[pool_size * PAGE_SIZE];
    pin_counts_ = std::vector<int>(pool_size_, 0);
    is_dirty_ = std::vector<bool>(pool_size_, false);
    page_ids_ = std::vector<page_id_t>(pool_size_, INVALID_PAGE_ID);
    for (int i = 0; i < pool_size_; i++)
      free_list_.push_back(static_cast<page_id_t>(i));

    replacer_ = new LRUReplacer(pool_size_);
  }

  ~BufferPoolManager() {
    for (size_t i = 0; i < pool_size_; i++) {
      if (page_ids_[i] != INVALID_PAGE_ID && is_dirty_[i]) {
        disk_manager_->writePage(page_ids_[i], pages_ + i * PAGE_SIZE);
      }
    }
    delete[] pages_;
    delete replacer_;
  }

  char *FetchPage(page_id_t page_id) {
    std::lock_guard<std::mutex> lock(latch_);

    auto it = page_table_.find(page_id);
    if (it != page_table_.end()) {
      frame_id_t frame_id = it->second;
      pin_counts_[frame_id]++;
      replacer_->Pin(frame_id);
      return pages_ + frame_id * PAGE_SIZE;
    }

    frame_id_t frame_id = INVALID_FRAME_ID;
    if (!FindAvailableFrame(frame_id)) {
      return nullptr;
    }

    page_id_t old_page_id = page_ids_[frame_id];
    if (old_page_id != INVALID_PAGE_ID) {
      if (is_dirty_[frame_id]) {
        disk_manager_->writePage(old_page_id, pages_ + frame_id * PAGE_SIZE);
        is_dirty_[frame_id] = false;
      }
      page_table_.erase(old_page_id);
    }

    disk_manager_->readPage(page_id, pages_ + frame_id * PAGE_SIZE);

    page_ids_[frame_id] = page_id;
    pin_counts_[frame_id] = 1;
    is_dirty_[frame_id] = false;
    page_table_[page_id] = frame_id;

    return pages_ + frame_id * PAGE_SIZE;
  }

  bool UnpinPage(page_id_t page_id, bool is_dirty) {
    std::lock_guard<std::mutex> lock(latch_);

    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
      return false;
    }

    frame_id_t frame_id = it->second;

    if (pin_counts_[frame_id] <= 0) {
      return false;
    }

    if (is_dirty) {
      is_dirty_[frame_id] = true;
    }

    pin_counts_[frame_id]--;
    if (pin_counts_[frame_id] == 0) {
      replacer_->Unpin(frame_id);
    }

    return true;
  }

  char *NewPage(page_id_t *page_id) {
    std::lock_guard<std::mutex> lock(latch_);

    *page_id = disk_manager_->allocatePage();

    frame_id_t frame_id = INVALID_FRAME_ID;
    if (!FindAvailableFrame(frame_id)) {
      return nullptr;
    }

    page_id_t old_page_id = page_ids_[frame_id];
    if (old_page_id != INVALID_PAGE_ID) {
      if (is_dirty_[frame_id]) {
        disk_manager_->writePage(old_page_id, pages_ + frame_id * PAGE_SIZE);
        is_dirty_[frame_id] = false;
      }
      page_table_.erase(old_page_id);
    }

    std::memset(pages_ + frame_id * PAGE_SIZE, 0, PAGE_SIZE);

    page_ids_[frame_id] = *page_id;
    pin_counts_[frame_id] = 1;
    is_dirty_[frame_id] = true;
    page_table_[*page_id] = frame_id;

    return pages_ + frame_id * PAGE_SIZE;
  }

private:
  bool FindAvailableFrame(frame_id_t &frame_id) {
    if (!free_list_.empty()) {
      frame_id = free_list_.front();
      free_list_.pop_front();
      return true;
    }
    return replacer_->Victim(&frame_id);
  }

  size_t pool_size_;
  DiskManager *disk_manager_;
  char *pages_;
  std::vector<page_id_t> page_ids_;
  std::vector<int> pin_counts_;
  std::vector<bool> is_dirty_;

  std::unordered_map<page_id_t, frame_id_t> page_table_;
  std::list<frame_id_t> free_list_;
  LRUReplacer *replacer_;
  std::mutex latch_;
};
