#include <gtest/gtest.h>
 
#include "cortex/disk_manager.hpp"
#include "cortex/errors.hpp"
 
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
 
namespace {
 
namespace fs = std::filesystem;
 
class TempDb {
 public:
  TempDb() {
    static std::mt19937_64 rng{std::random_device{}()};
    path_ = fs::temp_directory_path() /
            ("cortex_test_" + std::to_string(rng()) + ".db");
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
 
void poke_byte(const fs::path& path, std::streamoff off, char value) {
  std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
  ASSERT_TRUE(f.is_open());
  f.seekp(off);
  f.put(value);
  f.flush();
  ASSERT_TRUE(f.good());
}
 
}  // namespace
 
TEST(DiskManager, NewDatabaseStartsWithNoPages) {
  TempDb db;
  cortex::DiskManager dm(db.path());
  EXPECT_EQ(dm.num_pages(), 0u);
  dm.flush();  // the header lives in the stream buffer until flushed
  EXPECT_EQ(fs::file_size(db.path()), cortex::kFileHeaderBytes);
}
 
TEST(DiskManager, AllocatesSequentialIds) {
  TempDb db;
  cortex::DiskManager dm(db.path());
  EXPECT_EQ(dm.allocate_page(), 0u);
  EXPECT_EQ(dm.allocate_page(), 1u);
  EXPECT_EQ(dm.allocate_page(), 2u);
  EXPECT_EQ(dm.num_pages(), 3u);
}
 
TEST(DiskManager, ReopenSeesPageCount) {
  TempDb db;
  {
    cortex::DiskManager dm(db.path());
    for (int i = 0; i < 5; ++i) dm.allocate_page();
  }
  cortex::DiskManager reopened(db.path());
  EXPECT_EQ(reopened.num_pages(), 5u);
}
 
TEST(DiskManager, PageSurvivesReopen) {
  TempDb db;
  cortex::Page written{};
  for (std::size_t i = cortex::kPageBodyOffset; i < written.size(); ++i) {
    written[i] = static_cast<std::byte>(i & 0xFF);
  }
 
  {
    cortex::DiskManager dm(db.path());
    const auto id = dm.allocate_page();
    dm.write_page(id, written);
    dm.flush();
  }
 
  cortex::DiskManager reopened(db.path());
  cortex::Page read{};
  reopened.read_page(0, read);
  // Bytes [0,4) are the checksum slot, which DiskManager owns and rewrites.
  EXPECT_EQ(std::memcmp(read.data() + cortex::kPageBodyOffset,
                        written.data() + cortex::kPageBodyOffset,
                        cortex::kPageSize - cortex::kPageBodyOffset), 0);
}
 
TEST(DiskManager, OutOfRangeIdsThrow) {
  TempDb db;
  cortex::DiskManager dm(db.path());
  dm.allocate_page();
  cortex::Page page{};
  EXPECT_THROW(dm.read_page(1, page), std::out_of_range);
  EXPECT_THROW(dm.write_page(1, page), std::out_of_range);
}
 
TEST(DiskManager, DetectsCorruptedBody) {
  TempDb db;
  {
    cortex::DiskManager dm(db.path());
    dm.allocate_page();
  }
  // Flip one body byte, leaving the stored checksum stale.
  poke_byte(db.path(), static_cast<std::streamoff>(cortex::kFileHeaderBytes) + 100,
            '\x7f');
 
  cortex::DiskManager dm(db.path());
  cortex::Page page{};
  EXPECT_THROW(dm.read_page(0, page), cortex::CorruptPageError);
}
 
TEST(DiskManager, RejectsBadMagic) {
  TempDb db;
  { cortex::DiskManager dm(db.path()); }
  poke_byte(db.path(), 0, 'X');
 
  EXPECT_THROW(cortex::DiskManager dm(db.path()), cortex::InvalidFileError);
}
 
TEST(DiskManager, TreatsZeroByteFileAsNewDatabase) {
  TempDb db;
  { std::ofstream touch(db.path(), std::ios::binary); }
 
  cortex::DiskManager dm(db.path());
  EXPECT_EQ(dm.num_pages(), 0u);
  EXPECT_EQ(dm.allocate_page(), 0u);
}
 
TEST(DiskManager, RejectsUnalignedFileSize) {
  TempDb db;
  { cortex::DiskManager dm(db.path()); }
  {
    std::ofstream tail(db.path(), std::ios::binary | std::ios::app);
    tail.put('\0');
  }
  EXPECT_THROW(cortex::DiskManager dm(db.path()), cortex::InvalidFileError);
}
 
TEST(DiskManager, RejectsNonZeroReservedField) {
  TempDb db;
  { cortex::DiskManager dm(db.path()); }
  poke_byte(db.path(), static_cast<std::streamoff>(cortex::kHdrOffsetReserved),
            '\x01');
  EXPECT_THROW(cortex::DiskManager dm(db.path()), cortex::InvalidFileError);
}
