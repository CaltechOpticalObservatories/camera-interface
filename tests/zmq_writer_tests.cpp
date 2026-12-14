#include "zmq_writer.h"
#include "common.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <zmq_addon.hpp>

#include <chrono>
#include <cstring>
#include <unistd.h>
#include <vector>

namespace {

  constexpr uint32_t WIDTH = 4;
  constexpr uint32_t HEIGHT = 3;
  constexpr int RECEIVE_TIMEOUT_MS = 100;
  constexpr int MAX_ATTEMPTS = 50;

  std::string test_endpoint() {
    return "ipc:///tmp/camerad-zmq-test-" + std::to_string(::getpid());
  }

  // Publish until the subscriber gets a message, since PUB drops everything sent before it joins
  std::vector<zmq::message_t> publish_and_receive(Camera::ZmqWriter &writer, zmq::socket_t &sub,
                                                  const std::vector<uint16_t> &pixels,
                                                  const Camera::FrameMetadata &meta) {
    std::vector<zmq::message_t> parts;
    for (int attempt = 0; attempt < MAX_ATTEMPTS && parts.empty(); ++attempt) {
      writer.write(reinterpret_cast<const char*>(pixels.data()),
                   pixels.size() * sizeof(uint16_t), meta);
      (void)zmq::recv_multipart(sub, std::back_inserter(parts));
    }
    return parts;
  }

}

TEST(ZmqWriter, PublishesTopicMetadataAndPixels) {
  Camera::ZmqWriter writer({test_endpoint(), "cam", 4});
  ASSERT_EQ(writer.open(), NO_ERROR);

  zmq::context_t context;
  zmq::socket_t sub(context, zmq::socket_type::sub);
  sub.set(zmq::sockopt::subscribe, "cam");
  sub.set(zmq::sockopt::rcvtimeo, RECEIVE_TIMEOUT_MS);
  sub.connect(test_endpoint());

  auto keys = std::make_shared<Common::FitsKeys>();
  keys->addkey("EXPTIME", 1.5, "exposure time");
  keys->addkey("OBJECT", std::string("dark"), "target");

  Camera::FrameMetadata meta;
  meta.frame_number = 7;
  meta.width = WIDTH;
  meta.height = HEIGHT;
  meta.bytes_per_pixel = 2;
  meta.stream = "raw";
  meta.header_set = keys;

  std::vector<uint16_t> pixels(WIDTH * HEIGHT);
  for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<uint16_t>(i * 100);

  const auto parts = publish_and_receive(writer, sub, pixels, meta);
  ASSERT_EQ(parts.size(), 3u);
  EXPECT_EQ(parts[0].to_string(), "cam.raw");

  const auto metadata = nlohmann::json::parse(parts[1].to_string());
  EXPECT_EQ(metadata["version"], Camera::ZmqWriter::WIRE_VERSION);
  EXPECT_EQ(metadata["type"], "frame");
  EXPECT_EQ(metadata["frame_number"], 7);
  EXPECT_EQ(metadata["shape"], nlohmann::json::array({HEIGHT, WIDTH}));
  EXPECT_EQ(metadata["dtype"], "<u2");
  EXPECT_EQ(metadata["header"][0], nlohmann::json::array({"EXPTIME", 1.5, "exposure time"}));
  EXPECT_EQ(metadata["header"][1], nlohmann::json::array({"OBJECT", "dark", "target"}));

  ASSERT_EQ(parts[2].size(), pixels.size() * sizeof(uint16_t));
  EXPECT_EQ(std::memcmp(parts[2].data(), pixels.data(), parts[2].size()), 0);

}

TEST(ZmqWriter, ReportsExposureStartAndResult) {
  Camera::ZmqWriter writer({test_endpoint() + "-control", "cam", 4});
  ASSERT_EQ(writer.open(), NO_ERROR);

  zmq::context_t context;
  zmq::socket_t sub(context, zmq::socket_type::sub);
  sub.set(zmq::sockopt::subscribe, "cam");
  sub.set(zmq::sockopt::rcvtimeo, RECEIVE_TIMEOUT_MS);
  sub.connect(test_endpoint() + "-control");

  Camera::FrameMetadata meta;
  meta.width = WIDTH;
  meta.height = HEIGHT;
  meta.bytes_per_pixel = 2;
  const std::vector<uint16_t> pixels(WIDTH * HEIGHT);
  ASSERT_EQ(publish_and_receive(writer, sub, pixels, meta).size(), 3u);

  const auto receive_control = [&sub]() {
    std::vector<zmq::message_t> parts;
    (void)zmq::recv_multipart(sub, std::back_inserter(parts));
    EXPECT_EQ(parts.size(), 2u);
    return parts.size() == 2 ? nlohmann::json::parse(parts[1].to_string()) : nlohmann::json{};
  };

  writer.begin_exposure(5);
  const auto started = receive_control();
  EXPECT_EQ(started["type"], "status");
  EXPECT_EQ(started["state"], "exposure_started");
  EXPECT_EQ(started["nseq"], 5);

  writer.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * sizeof(uint16_t), meta);
  std::vector<zmq::message_t> frame;
  ASSERT_TRUE(zmq::recv_multipart(sub, std::back_inserter(frame)));

  writer.end_exposure({false, "readout timeout"});
  const auto ended = receive_control();
  EXPECT_EQ(ended["type"], "end_exposure");
  EXPECT_EQ(ended["status"], "error");
  EXPECT_EQ(ended["message"], "readout timeout");
  EXPECT_EQ(ended["frames_sent"], 1);
}

TEST(ZmqWriter, RejectsShortFrame) {
  Camera::ZmqWriter writer({test_endpoint() + "-size", "cam", 4});
  ASSERT_EQ(writer.open(), NO_ERROR);
  Camera::FrameMetadata meta;
  meta.width = WIDTH;
  meta.height = HEIGHT;
  meta.bytes_per_pixel = 2;
  const std::vector<char> short_frame(3);
  EXPECT_EQ(writer.write(short_frame.data(), short_frame.size(), meta), ERROR);
}
