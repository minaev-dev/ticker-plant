#include "ticker_plant/version.h"
#include <gtest/gtest.h>

TEST(VersionTest, R1_ReturnsNonEmptyVersion) {
  EXPECT_FALSE(ticker_plant::version().empty());
}