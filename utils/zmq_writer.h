/**
 * @file    zmq_writer.h
 * @brief   FrameOutput implementation publishing frames on a ZeroMQ PUB socket
 *
 */
#pragma once

#include "frame_output.h"
#include "zmq_writer_config.h"

#include <zmq.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace Camera {

  /// FrameOutput that publishes each frame as a [topic, JSON metadata, pixels] message
  class ZmqWriter : public FrameOutput {
    public:
      static constexpr int WIRE_VERSION = 1;

      explicit ZmqWriter(ZmqWriterConfig cfg);
      ~ZmqWriter() override;

      long open() override;
      long write(const char* data, size_t size, const FrameMetadata& meta) override;
      void close() override;
      void begin_exposure(int nseq) override;
      void end_exposure(const ExposureResult &result) override;
      OutputStatus status() const override;

    private:
      ZmqWriterConfig cfg_;
      zmq::context_t context_;
      zmq::socket_t socket_;
      std::mutex socket_mtx_;   // control messages may come from a different thread than write
      bool opened_{false};

      std::atomic<uint64_t> frames_written_{0};
      std::atomic<uint64_t> frames_dropped_{0};
      std::atomic<uint64_t> exposure_frames_sent_{0};

      std::string topic_for(const std::string &stream) const;
      void send_control(const std::string &json);
  };

}
