#include "cortex/lru_replacer.hpp"

#include <gtest/gtest.h>

using namespace cortex;

TEST(LruReplacerTest, EmptyHasNoVictim) {
  LruReplacer r(3);
  EXPECT_FALSE(r.victim().has_value());
}

TEST(LruReplacerTest, EvictsOldestFirst) {
  LruReplacer r(3);
  r.unpin(0);
  r.unpin(1);
  r.unpin(2);
  ASSERT_EQ(r.size(), 3u);
  EXPECT_EQ(r.victim(), 0);
  EXPECT_EQ(r.victim(), 1);
  EXPECT_EQ(r.victim(), 2);
  EXPECT_FALSE(r.victim().has_value());
}

TEST(LruReplacerTest, PinnedFrameIsNotEvicted) {
  LruReplacer r(3);
  r.unpin(1);
  r.unpin(2);
  r.unpin(3);
  r.pin(1);
  EXPECT_EQ(r.size(), 2u);
  EXPECT_EQ(r.victim(), 2);
  EXPECT_EQ(r.victim(), 3);
  EXPECT_FALSE(r.victim().has_value());
  r.unpin(1);
  EXPECT_EQ(r.victim(), 1);
}

TEST(LruReplacerTest, UnpinAgainMakesItNewest) {
  LruReplacer r(3);
  r.unpin(1);
  r.unpin(2);
  r.unpin(3);
  r.unpin(1);  // 1 is now the newest
  EXPECT_EQ(r.victim(), 2);
  EXPECT_EQ(r.victim(), 3);
  EXPECT_EQ(r.victim(), 1);
}
