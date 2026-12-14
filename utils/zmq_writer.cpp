/**
 * @file    zmq_writer.cpp
 * @brief   FrameOutput implementation publishing frames on a ZeroMQ PUB socket
 *
 */

#include "zmq_writer.h"
#include "common.h"

#include <nlohmann/json.hpp>
#include <zmq_addon.hpp>

#include <array>
#include <utility>

namespace Camera {

  namespace {

    nlohmann::json key_value(const Common::FitsKeys::user_key_t &entry) {
      try {
        if (entry.keytype == "DOUBLE" || entry.keytype == "FLOAT") return std::stod(entry.keyvalue);
        if (entry.keytype == "INT" || entry.keytype == "LONG") return std::stol(entry.keyvalue);
      }
      catch (const std::exception &) {
        return entry.keyvalue;
      }
      if (entry.keytype == "BOOL") return entry.keyvalue == "T";
      return entry.keyvalue;
    }

    void append_keys(nlohmann::json &header, const Common::FitsKeys *keys) {
      if (!keys) return;
      for (const auto &[name, entry] : keys->keydb) {
        header.push_back({entry.keyword, key_value(entry), entry.keycomment});
      }
    }

    // numpy dtype strings; camerad pixels are little-endian unsigned
    const char *dtype_for(uint32_t bytes_per_pixel) {
      switch (bytes_per_pixel) {
        case 2: return "<u2";
        case 4: return "<u4";
        default: return nullptr;
      }
    }

  }

  ZmqWriter::ZmqWriter(ZmqWriterConfig cfg)
    : cfg_(std::move(cfg)), socket_(context_, zmq::socket_type::pub) {
  }

  ZmqWriter::~ZmqWriter() {
    this->close();
  }

  long ZmqWriter::open() {
    const std::string function("Camera::ZmqWriter::open");
    try {
      socket_.set(zmq::sockopt::sndhwm, cfg_.send_hwm);
      socket_.set(zmq::sockopt::linger, 0);
      socket_.bind(cfg_.endpoint);
    }
    catch (const zmq::error_t &e) {
      logwrite(function, "ERROR binding " + cfg_.endpoint + ": " + e.what());
      return ERROR;
    }
    opened_ = true;
    return NO_ERROR;
  }

  void ZmqWriter::close() {
    std::lock_guard<std::mutex> lock(socket_mtx_);
    if (!opened_) return;
    socket_.close();
    opened_ = false;
  }

  std::string ZmqWriter::topic_for(const std::string &stream) const {
    return stream.empty() ? cfg_.topic : cfg_.topic + "." + stream;
  }

  long ZmqWriter::write(const char* data, size_t size, const FrameMetadata& meta) {
    const std::string function("Camera::ZmqWriter::write");
    const char *dtype = dtype_for(meta.bytes_per_pixel);
    const size_t expected = static_cast<size_t>(meta.width) * meta.height * meta.bytes_per_pixel;
    // Like the other writers, accept a buffer longer than the frame and send only the frame
    if (!dtype || size < expected) {
      logwrite(function, "ERROR frame of " + std::to_string(size) + " bytes is short of " +
               std::to_string(meta.width) + "x" + std::to_string(meta.height) + "x" +
               std::to_string(meta.bytes_per_pixel));
      return ERROR;
    }

    nlohmann::json header = nlohmann::json::array();
    append_keys(header, meta.header_set.get());
    append_keys(header, meta.frame_keys.get());
    const nlohmann::json metadata = {
      {"version", WIRE_VERSION},
      {"type", "frame"},
      {"frame_number", meta.frame_number},
      {"sequence_number", meta.sequence_number},
      {"timestamp", meta.timestamp},
      {"stream", meta.stream},
      {"shape", {meta.height, meta.width}},
      {"dtype", dtype},
      {"header", std::move(header)},
    };

    const std::string topic = this->topic_for(meta.stream);
    const std::string json = metadata.dump();
    const std::array<zmq::const_buffer, 3> parts{
      zmq::buffer(topic), zmq::buffer(json), zmq::const_buffer(data, expected)};

    std::lock_guard<std::mutex> lock(socket_mtx_);
    if (!opened_) return ERROR;
    if (!zmq::send_multipart(socket_, parts, zmq::send_flags::dontwait)) {
      frames_dropped_.fetch_add(1);
      return NO_ERROR;
    }
    frames_written_.fetch_add(1);
    exposure_frames_sent_.fetch_add(1);
    return NO_ERROR;
  }

  void ZmqWriter::send_control(const std::string &json) {
    const std::array<zmq::const_buffer, 2> parts{zmq::buffer(cfg_.topic), zmq::buffer(json)};
    std::lock_guard<std::mutex> lock(socket_mtx_);
    if (opened_) zmq::send_multipart(socket_, parts, zmq::send_flags::dontwait);
  }

  void ZmqWriter::begin_exposure(int nseq) {
    exposure_frames_sent_.store(0);
    this->send_control(nlohmann::json{{"version", WIRE_VERSION}, {"type", "status"},
                                      {"state", "exposure_started"}, {"nseq", nseq}}.dump());
  }

  void ZmqWriter::end_exposure(const ExposureResult &result) {
    this->send_control(nlohmann::json{{"version", WIRE_VERSION}, {"type", "end_exposure"},
                                      {"status", result.ok ? "ok" : "error"}, {"message", result.message},
                                      {"frames_sent", exposure_frames_sent_.exchange(0)}}.dump());
  }

  OutputStatus ZmqWriter::status() const {
    return {"zmq", frames_written_.load(), frames_dropped_.load(), ""};
  }

}
