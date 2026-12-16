#include <gtest/gtest.h>

#include "cortex/buffer_pool_manager.hpp"
#include "cortex/disk_manager.hpp"
#include "cortex/errors.hpp"
#include "cortex/lru_replacer.hpp"
#include "cortex/page.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>

namespace {

namespace fs = std::filesystem;

class TempDb {
 public:
  TempDb() {
    static std::mt19937_64 rng{std::random_device{}()};
    path_ = fs::temp_directory_path() /
            ("cortex_bpm_test_" + std::to_string(rng()) + ".db");
    std::error_code ec;
    fs::remove(path_, ec);
  }
  ~TempDb() {
    std::error_code ec;
    fs::remove(path_, ec);
  }
  TempDb(const TempDb&)            = delete;
  TempDb& operator=(const TempDb&) = delete;

  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

// DiskManager that counts read_page and write_page calls.
class CountingDisk : public cortex::DiskManager {
 public:
  explicit CountingDisk(const fs::path& path) : DiskManager(path) {}

  void read_page(cortex::page_id_t id, cortex::Page& out) override {
    ++reads;
    DiskManager::read_page(id, out);
  }

  void write_page(cortex::page_id_t id, const cortex::Page& page) override {
    ++writes;
    DiskManager::write_page(id, page);
  }

  std::size_t reads  = 0;
  std::size_t writes = 0;
};

// Known pattern for a page body. The first 4 bytes are left for the checksum.
cortex::Page make_page(std::uint32_t id, std::uint8_t tag) {
  cortex::Page p{};
  for (std::size_t i = cortex::kPageBodyOffset; i < cortex::kPageSize; ++i) {
    p[i] = static_cast<std::byte>((id * 131u + tag + i) & 0xFFu);
  }
  return p;
}

bool body_matches(const cortex::Page& a, const cortex::Page& b) {
  return std::memcmp(a.data() + cortex::kPageBodyOffset,
                     b.data() + cortex::kPageBodyOffset,
                     cortex::kPageSize - cortex::kPageBodyOffset) == 0;
}

void poke_byte(const fs::path& path, std::streamoff off, char value) {
  std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
  ASSERT_TRUE(f.is_open());
  f.seekp(off);
  f.put(value);
  f.flush();
  ASSERT_TRUE(f.good());
}

}  // namespace

TEST(BufferPoolManager, DataIsCorrectUnderRandomAccess) {
  TempDb db;
  constexpr std::uint32_t kPages    = 10;
  constexpr std::size_t kPool       = 3;
  constexpr int kAccesses           = 10000;

  std::vector<cortex::Page> expected;
  {
    cortex::DiskManager dm(db.path());
    for (std::uint32_t id = 0; id < kPages; ++id) {
      ASSERT_EQ(dm.allocate_page(), id);
      expected.push_back(make_page(id, 7));
      dm.write_page(id, expected.back());
    }
    dm.flush();
  }

  CountingDisk disk(db.path());
  cortex::BufferPoolManager bpm(kPool, disk);
  std::mt19937 rng(42);
  std::uniform_int_distribution<std::uint32_t> pick(0, kPages - 1);

  for (int i = 0; i < kAccesses; ++i) {
    const auto pid = pick(rng);
    cortex::Page* page = bpm.fetch_page(pid);
    ASSERT_NE(page, nullptr) << "access " << i;
    ASSERT_TRUE(body_matches(*page, expected[pid]))
        << "page " << pid << " wrong at access " << i;
    bpm.unpin_page(pid, false);
  }

  EXPECT_EQ(bpm.hit_count() + bpm.miss_count(),
            static_cast<std::size_t>(kAccesses));
  EXPECT_EQ(disk.writes, 0u);  // no page was ever marked dirty
}

TEST(BufferPoolManager, WriteCountMatchesDirtyEvictions) {
  TempDb db;
  {
    cortex::DiskManager dm(db.path());
    for (int i = 0; i < 4; ++i) dm.allocate_page();
    dm.flush();
  }

  CountingDisk disk(db.path());
  cortex::BufferPoolManager bpm(3, disk);

  // Dirty pages 0, 1, 2 in that order. Page 0 is the oldest use.
  for (std::uint32_t pid = 0; pid < 3; ++pid) {
    cortex::Page* p = bpm.fetch_page(pid);
    ASSERT_NE(p, nullptr);
    (*p)[cortex::kPageBodyOffset] = static_cast<std::byte>(0xA0 + pid);
    bpm.unpin_page(pid, true);
  }
  EXPECT_EQ(disk.writes, 0u);

  // Fetch page 3: the pool must evict dirty page 0, so exactly one write.
  cortex::Page* p3 = bpm.fetch_page(3);
  ASSERT_NE(p3, nullptr);
  EXPECT_EQ(disk.writes, 1u);
  bpm.unpin_page(3, false);

  // Page 0 was saved with the new byte.
  cortex::Page check{};
  disk.read_page(0, check);
  EXPECT_EQ(check[cortex::kPageBodyOffset], static_cast<std::byte>(0xA0));

  // Fetch page 0 again: evicts dirty page 1, so one more write.
  cortex::Page* p0 = bpm.fetch_page(0);
  ASSERT_NE(p0, nullptr);
  EXPECT_EQ(disk.writes, 2u);
  EXPECT_EQ((*p0)[cortex::kPageBodyOffset], static_cast<std::byte>(0xA0));
  bpm.unpin_page(0, false);

  // Fetch page 0 while it is still in memory: hit, no write.
  const auto hits_before = bpm.hit_count();
  ASSERT_EQ(bpm.fetch_page(0), p0);
  EXPECT_EQ(disk.writes, 2u);
  EXPECT_EQ(bpm.hit_count(), hits_before + 1);
  bpm.unpin_page(0, false);
}

TEST(BufferPoolManager, PinnedPageIsNeverEvicted) {
  TempDb db;
  {
    cortex::DiskManager dm(db.path());
    for (int i = 0; i < 4; ++i) dm.allocate_page();
    dm.flush();
  }
  CountingDisk disk(db.path());
  cortex::BufferPoolManager bpm(2, disk);

  cortex::Page* p0 = bpm.fetch_page(0);
  ASSERT_NE(p0, nullptr);
  // p0 stays pinned for the whole test.

  cortex::Page* p1 = bpm.fetch_page(1);
  ASSERT_NE(p1, nullptr);
  bpm.unpin_page(1, false);

  // Pool is full, but page 1 is evictable. Page 2 must evict page 1.
  cortex::Page* p2 = bpm.fetch_page(2);
  ASSERT_NE(p2, nullptr);
  bpm.unpin_page(2, false);

  // Page 0 is still in memory: fetch is a hit and returns the same pointer.
  const auto hits_before = bpm.hit_count();
  EXPECT_EQ(bpm.fetch_page(0), p0);
  EXPECT_EQ(bpm.hit_count(), hits_before + 1);

  // Pin page 2 as well: both frames are pinned now.
  cortex::Page* p2_again = bpm.fetch_page(2);
  ASSERT_EQ(p2_again, p2);  // hit, and pin count is now 2
  EXPECT_EQ(bpm.fetch_page(3), nullptr);  // no frame can be evicted

  // Release page 2: the pool works again.
  bpm.unpin_page(2, false);
  bpm.unpin_page(2, false);
  cortex::Page* p3 = bpm.fetch_page(3);
  ASSERT_NE(p3, nullptr);
  bpm.unpin_page(3, false);

  bpm.unpin_page(0, false);
}

TEST(BufferPoolManager, EvictsLeastRecentlyUsed) {
  TempDb db;
  {
    cortex::DiskManager dm(db.path());
    for (int i = 0; i < 3; ++i) dm.allocate_page();
    dm.flush();
  }
  CountingDisk disk(db.path());
  cortex::BufferPoolManager bpm(2, disk);

  ASSERT_NE(bpm.fetch_page(0), nullptr);
  bpm.unpin_page(0, false);
  ASSERT_NE(bpm.fetch_page(1), nullptr);
  bpm.unpin_page(1, false);

  // Use page 0 again: page 1 is now the oldest use.
  ASSERT_NE(bpm.fetch_page(0), nullptr);
  bpm.unpin_page(0, false);

  ASSERT_NE(bpm.fetch_page(2), nullptr);  // evicts page 1, not page 0
  bpm.unpin_page(2, false);

  const auto hits_before   = bpm.hit_count();
  const auto misses_before = bpm.miss_count();
  EXPECT_NE(bpm.fetch_page(0), nullptr);  // hit: page 0 stayed
  EXPECT_EQ(bpm.hit_count(), hits_before + 1);
  bpm.unpin_page(0, false);

  EXPECT_NE(bpm.fetch_page(1), nullptr);  // miss: page 1 was evicted
  EXPECT_EQ(bpm.miss_count(), misses_before + 1);
  bpm.unpin_page(1, false);
}

TEST(BufferPoolManager, DeletePage) {
  TempDb db;
  const auto pattern = make_page(0, 1);
  {
    cortex::DiskManager dm(db.path());
    dm.allocate_page();
    dm.write_page(0, pattern);
    dm.allocate_page();
    dm.flush();
  }
  CountingDisk disk(db.path());
  cortex::BufferPoolManager bpm(1, disk);

  cortex::Page* p0 = bpm.fetch_page(0);
  ASSERT_NE(p0, nullptr);
  (*p0)[cortex::kPageBodyOffset] = std::byte{0xEE};

  // Pinned page cannot be deleted.
  bpm.delete_page(0);
  const auto hits_before = bpm.hit_count();
  ASSERT_EQ(bpm.fetch_page(0), p0);  // still in memory, pin count now 2
  EXPECT_EQ(bpm.hit_count(), hits_before + 1);

  bpm.unpin_page(0, true);
  bpm.unpin_page(0, true);  // pin count 0, dirty
  bpm.delete_page(0);       // removed from the pool, frame becomes free

  // Fetch again: the frame is reused, and the old disk copy comes back.
  // Delete did not write the dirty in-memory change to disk.
  cortex::Page* reloaded = bpm.fetch_page(0);
  ASSERT_NE(reloaded, nullptr);
  EXPECT_TRUE(body_matches(*reloaded, pattern));
  bpm.unpin_page(0, false);

  bpm.delete_page(999);  // unknown page id: no-op
}

TEST(BufferPoolManager, FlushAllWritesDirtyPagesOnce) {
  TempDb db;
  {
    cortex::DiskManager dm(db.path());
    dm.allocate_page();
    dm.allocate_page();
    dm.flush();
  }
  CountingDisk disk(db.path());
  cortex::BufferPoolManager bpm(2, disk);

  cortex::Page* p0 = bpm.fetch_page(0);
  cortex::Page* p1 = bpm.fetch_page(1);
  ASSERT_NE(p0, nullptr);
  ASSERT_NE(p1, nullptr);
  (*p0)[cortex::kPageBodyOffset] = std::byte{0x11};
  (*p1)[cortex::kPageBodyOffset] = std::byte{0x22};
  bpm.unpin_page(0, true);
  bpm.unpin_page(1, true);

  bpm.flush_all();  // writes both dirty frames
  EXPECT_EQ(disk.writes, 2u);

  cortex::Page check{};
  disk.read_page(0, check);
  EXPECT_EQ(check[cortex::kPageBodyOffset], std::byte{0x11});
  disk.read_page(1, check);
  EXPECT_EQ(check[cortex::kPageBodyOffset], std::byte{0x22});

  bpm.flush_all();  // nothing is dirty now
  EXPECT_EQ(disk.writes, 2u);

  // Mark page 0 dirty again, then keep a pin on it and flush.
  p0 = bpm.fetch_page(0);
  ASSERT_NE(p0, nullptr);
  (*p0)[cortex::kPageBodyOffset] = std::byte{0x33};
  bpm.unpin_page(0, true);
  ASSERT_EQ(bpm.fetch_page(0), p0);  // pinned again, dirty flag still set
  (*p0)[cortex::kPageBodyOffset] = std::byte{0x44};
  bpm.flush_all();  // flush saves dirty pinned pages too
  EXPECT_EQ(disk.writes, 3u);
  bpm.flush_all();
  EXPECT_EQ(disk.writes, 3u);
  disk.read_page(0, check);
  EXPECT_EQ(check[cortex::kPageBodyOffset], std::byte{0x44});
  bpm.unpin_page(0, false);
}

TEST(BufferPoolManager, CorruptPageThrowsAndPoolStillWorks) {
  TempDb db;
  const auto page0 = make_page(0, 3);
  const auto page1 = make_page(1, 4);
  {
    cortex::DiskManager dm(db.path());
    dm.allocate_page();
    dm.write_page(0, page0);
    dm.allocate_page();
    dm.write_page(1, page1);
    dm.flush();
  }
  // Flip one body byte in page 0 on disk, leaving its checksum stale.
  poke_byte(db.path(),
            static_cast<std::streamoff>(cortex::kFileHeaderBytes) + 100, '\x5a');

  CountingDisk disk(db.path());
  cortex::BufferPoolManager bpm(2, disk);

  EXPECT_THROW((void)bpm.fetch_page(0), cortex::CorruptPageError);
  EXPECT_THROW((void)bpm.fetch_page(99), std::out_of_range);

  // The failed fetches must not consume a frame: both frames still work.
  cortex::Page* p1 = bpm.fetch_page(1);
  ASSERT_NE(p1, nullptr);
  EXPECT_TRUE(body_matches(*p1, page1));
  bpm.unpin_page(1, false);

  cortex::Page* q1 = bpm.fetch_page(1);
  EXPECT_EQ(q1, p1);  // hit: page 1 is still in memory
  bpm.unpin_page(1, false);
}

TEST(BufferPoolManager, ZipfianHitRate) {
  TempDb db;
  constexpr std::uint32_t kPages = 1000;
  constexpr std::size_t kPool    = 100;
  constexpr int kAccesses        = 20000;
  {
    cortex::DiskManager dm(db.path());
    for (std::uint32_t i = 0; i < kPages; ++i) dm.allocate_page();
    dm.flush();
  }
  CountingDisk disk(db.path());
  cortex::BufferPoolManager bpm(kPool, disk);

  // Zipf-like: page i has weight 1/(i+1), so low page ids are hot.
  std::vector<double> weights(kPages);
  for (std::uint32_t i = 0; i < kPages; ++i) {
    weights[i] = 1.0 / static_cast<double>(i + 1);
  }
  std::mt19937 rng(1234);
  std::discrete_distribution<std::uint32_t> pick(weights.begin(), weights.end());

  for (int i = 0; i < kAccesses; ++i) {
    const auto pid = pick(rng);
    ASSERT_NE(bpm.fetch_page(pid), nullptr);
    bpm.unpin_page(pid, false);
  }

  const double hit_rate = static_cast<double>(bpm.hit_count()) /
                          static_cast<double>(bpm.hit_count() + bpm.miss_count());
  std::cout << "[BufferPoolManager] Zipfian: pages=" << kPages
            << " pool=" << kPool << " accesses=" << kAccesses
            << " hits=" << bpm.hit_count() << " misses=" << bpm.miss_count()
            << " hit_rate=" << hit_rate << "\n";

  EXPECT_EQ(bpm.hit_count() + bpm.miss_count(),
            static_cast<std::size_t>(kAccesses));
  EXPECT_GT(hit_rate, 0.5);
}
