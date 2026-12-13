#include <gtest/gtest.h>

#include "cortex/disk_manager.hpp"
#include "cortex/errors.hpp"
#include "cortex/page.hpp"
#include "cortex/slotted_page.hpp"

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <limits>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;

// A database file in the temp directory, removed when the test ends.
class TempDb {
 public:
  TempDb() {
    static std::mt19937_64 rng{std::random_device{}()};
    path_ = fs::temp_directory_path() /
            ("cortex_slot_test_" + std::to_string(rng()) + ".db");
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

// Copy text into bytes, the form SlottedPage::insert wants.
std::vector<std::byte> to_bytes(std::string_view text) {
  std::vector<std::byte> out(text.size());
  if (!text.empty()) {
    std::memcpy(out.data(), text.data(), text.size());
  }
  return out;
}

std::string to_text(std::span<const std::byte> bytes) {
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

}  // namespace

TEST(SlottedPage, EmptyPageOnInit) {
  cortex::Page page{};
  cortex::SlottedPage sp(page, 1);
  sp.init();

  EXPECT_EQ(sp.slot_count(), 0u);
  EXPECT_EQ(sp.free_bytes(), cortex::kPageSize - cortex::kSlotDirOffset);
  EXPECT_EQ(cortex::read_u32(page.data(), cortex::kSlotHdrPageId), 1u);

  EXPECT_FALSE(sp.get(0).has_value());
  EXPECT_FALSE(sp.remove(0));
}

TEST(SlottedPage, InsertThenGet) {
  cortex::Page page{};
  cortex::SlottedPage sp(page, 3);
  sp.init();

  const auto a = sp.insert(to_bytes("hello"));
  const auto b = sp.insert(to_bytes("world!"));

  ASSERT_TRUE(a.has_value());
  ASSERT_TRUE(b.has_value());
  EXPECT_EQ(*a, 0);
  EXPECT_EQ(*b, 1);
  EXPECT_EQ(sp.slot_count(), 2u);

  ASSERT_TRUE(sp.get(*a).has_value());
  ASSERT_TRUE(sp.get(*b).has_value());
  EXPECT_EQ(to_text(*sp.get(*a)), "hello");
  EXPECT_EQ(to_text(*sp.get(*b)), "world!");

  EXPECT_FALSE(sp.get(2).has_value());  // past the last slot

  // 4076 free - 2 slot entries - 11 payload bytes.
  EXPECT_EQ(sp.free_bytes(),
            cortex::kPageSize - cortex::kSlotDirOffset - 2 * cortex::kSlotEntryBytes - 11);
}

TEST(SlottedPage, RejectsEmptyAndOversizedRecords) {
  cortex::Page page{};
  cortex::SlottedPage sp(page, 4);
  sp.init();
  const std::size_t free_before = sp.free_bytes();

  EXPECT_FALSE(sp.insert(std::span<const std::byte>()).has_value());  // empty

  std::vector<std::byte> too_big(cortex::kMaxRecordBytes + 1);
  EXPECT_FALSE(sp.insert(too_big).has_value());

  // A rejected record must not touch the page.
  EXPECT_EQ(sp.slot_count(), 0u);
  EXPECT_EQ(sp.free_bytes(), free_before);

  // The largest record still fits on an empty page: 4 + 4072 = 4076 bytes.
  std::vector<std::byte> biggest(cortex::kMaxRecordBytes);
  const auto rid = sp.insert(biggest);
  ASSERT_TRUE(rid.has_value());
  ASSERT_TRUE(sp.get(*rid).has_value());
  EXPECT_EQ(sp.get(*rid)->size(), cortex::kMaxRecordBytes);
}

TEST(SlottedPage, RemoveLeavesTombstone) {
  cortex::Page page{};
  cortex::SlottedPage sp(page, 5);
  sp.init();

  const auto a = sp.insert(to_bytes("first"));
  const auto b = sp.insert(to_bytes("second"));
  ASSERT_TRUE(a.has_value());
  ASSERT_TRUE(b.has_value());
  const std::size_t free_before = sp.free_bytes();

  EXPECT_TRUE(sp.remove(*a));
  EXPECT_FALSE(sp.get(*a).has_value());
  ASSERT_TRUE(sp.get(*b).has_value());
  EXPECT_EQ(to_text(*sp.get(*b)), "second");

  EXPECT_FALSE(sp.remove(*a));  // already a tombstone
  EXPECT_FALSE(sp.remove(77));  // never existed

  EXPECT_EQ(sp.slot_count(), 2u);            // the slot stays in the directory
  EXPECT_EQ(sp.free_bytes(), free_before);   // remove alone frees no space
}

TEST(SlottedPage, SlotIdsAreNeverReused) {
  cortex::Page page{};
  cortex::SlottedPage sp(page, 6);
  sp.init();

  const auto a = sp.insert(to_bytes("one"));
  ASSERT_TRUE(a.has_value());
  EXPECT_EQ(*a, 0);
  ASSERT_TRUE(sp.remove(*a));

  const auto b = sp.insert(to_bytes("two"));
  ASSERT_TRUE(b.has_value());
  EXPECT_EQ(*b, 1);  // slot 0 is dead and is never handed out again
  EXPECT_EQ(sp.slot_count(), 2u);

  EXPECT_FALSE(sp.get(0).has_value());
  ASSERT_TRUE(sp.get(1).has_value());
  EXPECT_EQ(to_text(*sp.get(1)), "two");
}

TEST(SlottedPage, CompactionReclaimsTombstoneSpace) {
  cortex::Page page{};
  cortex::SlottedPage sp(page, 7);
  sp.init();

  constexpr int kSlots = 10;
  constexpr std::size_t kLen = 200;
  for (int i = 0; i < kSlots; ++i) {
    const std::string text(kLen, static_cast<char>('A' + i));
    ASSERT_TRUE(sp.insert(to_bytes(text)).has_value()) << "insert " << i;
  }
  for (int i = 1; i < kSlots; i += 2) {
    ASSERT_TRUE(sp.remove(static_cast<cortex::slot_id_t>(i)));
  }

  const std::size_t free_before = sp.free_bytes();
  sp.compact();
  const std::size_t free_after = sp.free_bytes();

  EXPECT_EQ(free_after, free_before + (kSlots / 2) * kLen);
  EXPECT_EQ(sp.slot_count(), static_cast<std::uint16_t>(kSlots));

  // Live records keep their bytes, dead slots stay dead.
  for (int i = 0; i < kSlots; ++i) {
    const auto view = sp.get(static_cast<cortex::slot_id_t>(i));
    if (i % 2 == 1) {
      EXPECT_FALSE(view.has_value()) << "slot " << i << " must stay dead";
    } else {
      ASSERT_TRUE(view.has_value()) << "slot " << i;
      EXPECT_EQ(view->size(), kLen);
      EXPECT_EQ(to_text(*view), std::string(kLen, static_cast<char>('A' + i)));
    }
  }
}

TEST(SlottedPage, FillsPageToCapacity) {
  cortex::Page page{};
  cortex::SlottedPage sp(page, 8);
  sp.init();

  constexpr std::size_t kLen = 64;
  constexpr int kExpected = 59;  // 4076 free / (4-byte slot + 64-byte record)

  int count = 0;
  while (true) {
    std::vector<std::byte> rec(kLen, std::byte{static_cast<unsigned char>(count & 0xFF)});
    if (!sp.insert(rec).has_value()) break;
    ++count;
    ASSERT_LT(count, 2000) << "the insert loop did not stop";
  }

  EXPECT_EQ(count, kExpected);
  EXPECT_EQ(sp.slot_count(), static_cast<std::uint16_t>(kExpected));
  EXPECT_LT(sp.free_bytes(), cortex::kSlotEntryBytes + kLen);

  for (int i = 0; i < count; ++i) {
    const auto view = sp.get(static_cast<cortex::slot_id_t>(i));
    ASSERT_TRUE(view.has_value()) << "slot " << i;
    EXPECT_EQ(view->size(), kLen);
    EXPECT_EQ(static_cast<int>(std::to_integer<unsigned char>((*view)[0])), i & 0xFF);
  }
}

TEST(SlottedPage, OpenRejectsCorruptHeader) {
  {  // page id does not match the page in the file
    cortex::Page page{};
    cortex::SlottedPage writer(page, 10);
    writer.init();
    cortex::SlottedPage reader(page, 11);
    EXPECT_THROW(reader.open(), cortex::CorruptPageError);
  }
  {  // slot count larger than the directory can hold
    cortex::Page page{};
    cortex::SlottedPage sp(page, 12);
    sp.init();
    cortex::write_u16(page.data(), cortex::kSlotHdrSlotCount, 2000);
    EXPECT_THROW(sp.open(), cortex::CorruptPageError);
  }
  {  // free offset points inside the slot directory
    cortex::Page page{};
    cortex::SlottedPage sp(page, 13);
    sp.init();
    cortex::write_u16(page.data(), cortex::kSlotHdrFreeOff, 10);
    EXPECT_THROW(sp.open(), cortex::CorruptPageError);
  }
  {  // slot length runs past the end of the page
    cortex::Page page{};
    cortex::SlottedPage sp(page, 14);
    sp.init();
    ASSERT_TRUE(sp.insert(to_bytes("abc")).has_value());
    cortex::write_u16(page.data(), cortex::kSlotDirOffset + 2, 200);
    EXPECT_THROW(sp.open(), cortex::CorruptPageError);
    EXPECT_THROW(sp.get(0), cortex::CorruptPageError);
  }
  {  // a zero page was never initialised
    cortex::Page page{};
    cortex::SlottedPage sp(page, 15);
    cortex::write_u32(page.data(), cortex::kSlotHdrPageId, 15);
    EXPECT_THROW(sp.open(), cortex::CorruptPageError);
  }
}

TEST(SlottedPage, TenThousandRecordsRoundTrip) {
  TempDb db;
  constexpr int kRecords = 10000;

  // Variable-length payloads: every byte depends on the record index.
  std::mt19937 rng(12345);
  std::vector<std::string> expected;
  expected.reserve(kRecords);
  for (int i = 0; i < kRecords; ++i) {
    const std::size_t len = 1 + rng() % 300;
    std::string text(len, '\0');
    for (std::size_t k = 0; k < len; ++k) {
      text[k] = static_cast<char>((i + k) & 0xFF);
    }
    expected.push_back(std::move(text));
  }

  // (page id, slot id) in insert order.
  std::vector<std::pair<cortex::page_id_t, cortex::slot_id_t>> where;
  where.reserve(kRecords);

  std::uint32_t page_count = 0;
  {
    cortex::DiskManager dm(db.path());
    std::size_t next = 0;
    while (next < kRecords) {
      cortex::Page page{};
      const cortex::page_id_t pid = dm.allocate_page();
      cortex::SlottedPage sp(page, pid);
      sp.init();

      bool inserted_any = false;
      while (next < kRecords) {
        const auto text = std::string_view(expected[next]);
        const auto rid  = sp.insert(to_bytes(text));
        if (!rid.has_value()) break;
        where.emplace_back(pid, *rid);
        ++next;
        inserted_any = true;
      }

      dm.write_page(pid, page);
      if (!inserted_any) {
        FAIL() << "record " << next << " did not fit on an empty page";
      }
    }
    dm.flush();
    page_count = dm.num_pages();
  }

  ASSERT_EQ(where.size(), static_cast<std::size_t>(kRecords));
  EXPECT_GT(page_count, 1u);  // the records really did span many pages

  // Close, reopen, read every record back in insert order.
  cortex::DiskManager dm(db.path());
  EXPECT_EQ(dm.num_pages(), page_count);

  std::vector<std::string> got;
  got.reserve(kRecords);

  cortex::Page page{};
  std::optional<cortex::SlottedPage> holder;
  cortex::page_id_t loaded = std::numeric_limits<cortex::page_id_t>::max();

  for (const auto& [pid, slot] : where) {
    if (!holder.has_value() || pid != loaded) {
      dm.read_page(pid, page);  // verifies the CRC
      holder.emplace(page, pid);
      holder->open();           // verifies the page header
      loaded = pid;
    }
    const auto view = holder->get(slot);
    ASSERT_TRUE(view.has_value()) << "page " << pid << " slot " << slot;
    got.push_back(to_text(*view));
  }

  ASSERT_EQ(got.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    if (got[i] != expected[i]) {
      FAIL() << "record " << i << " came back different (len " << got[i].size()
             << ", expected " << expected[i].size() << ")";
    }
  }
}
