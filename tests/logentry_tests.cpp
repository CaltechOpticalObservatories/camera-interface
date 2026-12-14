#include "gtest/gtest.h"
#include "../utils/logentry.h"

#include <string>

TEST(LogEntryTest, KeepsErrorsAndWarningsWithoutTheirSeverityWord) {
  const uint64_t start = log_sequence();
  logwrite("test::kept", "ERROR: controller unreachable");
  logwrite("test::kept", "NOTICE routine message");
  logwrite("test::kept", "WARNING buffer dims unavailable");

  const auto entries = logged_since(start);
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0].severity, LogSeverity::Error);
  EXPECT_EQ(entries[0].function, "test::kept");
  EXPECT_EQ(entries[0].message, "controller unreachable");
  EXPECT_EQ(entries[1].severity, LogSeverity::Warning);
  EXPECT_EQ(entries[1].message, "buffer dims unavailable");
  EXPECT_EQ(log_sequence(), entries[1].sequence);
}

TEST(LogEntryTest, HistoryIsBounded) {
  const uint64_t start = log_sequence();
  for (int i = 0; i < 1000; ++i) logwrite("test::bounded", "ERROR " + std::to_string(i));

  const auto entries = logged_since(start);
  ASSERT_FALSE(entries.empty());
  EXPECT_LT(entries.size(), 1000u);
  EXPECT_EQ(entries.back().message, "999");
}
