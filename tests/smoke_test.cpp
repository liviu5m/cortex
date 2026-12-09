#include <gtest/gtest.h>

#include "cortex/version.hpp"

TEST(Version, IsNotEmpty) {
  EXPECT_FALSE(cortex::version().empty());
}

TEST(Version, HasNoSpaces) {
  EXPECT_EQ(cortex::version().find(' '), std::string_view::npos);
}
