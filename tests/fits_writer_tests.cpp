#include "gtest/gtest.h"
#include "../utils/fits_writer.h"

#include <chrono>
#include <filesystem>
#include <thread>
#include <unistd.h>
#include <vector>

TEST(FitsWriterTest, StatusReportsAWorkerFailure) {
  const auto dir = std::filesystem::temp_directory_path() /
                   ("fits_writer_test_" + std::to_string(getpid()));
  std::filesystem::create_directories(dir);

  Camera::FitsWriterConfig config;
  config.output_dir = dir.string();
  Camera::FitsWriter writer(config);
  ASSERT_EQ(writer.open(), 0);
  EXPECT_EQ(writer.status().last_error, "");

  // The worker writes after write() returns, so its failure reaches no caller
  std::filesystem::remove_all(dir);
  Camera::FrameMetadata meta;
  meta.width = 4;
  meta.height = 4;
  meta.bytes_per_pixel = 2;
  const std::vector<char> pixels(meta.width * meta.height * meta.bytes_per_pixel, 0);
  writer.write(pixels.data(), pixels.size(), meta);

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (writer.status().last_error.empty() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  EXPECT_NE(writer.status().last_error.find(dir.string()), std::string::npos)
      << writer.status().last_error;
  writer.close();
}
