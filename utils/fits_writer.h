/**
 * @file    fits_writer.h
 * @brief   FrameOutput implementation that writes FITS files asynchronously
 *
 * Producer calls write() from the readout thread; data is memcpy'd into
 * a bounded queue (drop-oldest on overflow) and a dedicated worker thread
 * drains the queue to disk. write() never touches CCfits or blocks on
 * disk I/O.
 */
#pragma once

#include "frame_output.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace CCfits { class FITS; }

namespace Camera {

  struct FitsWriterConfig {
    std::string output_dir{"/tmp/images"};
    std::string basename{"tracking"};
    size_t      queue_size{32};
    uint32_t    drain_timeout_ms{5000};
    bool        autodir{false};             // write into a YYYYMMDD subdir of output_dir
  };

  class FitsWriter : public FrameOutput {
    public:
      explicit FitsWriter(FitsWriterConfig cfg);
      ~FitsWriter() override;

      FitsWriter(const FitsWriter&) = delete;
      FitsWriter& operator=(const FitsWriter&) = delete;

      long open() override;
      long write(const char* data, size_t size, const FrameMetadata& meta) override;
      void close() override;
      bool set_option(const std::string &key, const std::string &value) override;
      void end_exposure() override;
      OutputStatus status() const override;

      struct Stats {
        uint64_t frames_received{0};
        uint64_t frames_written{0};
        uint64_t frames_dropped_queue{0};
        uint64_t frames_failed{0};
        uint64_t frames_dropped_shutdown{0};
      };
      Stats stats() const;

    private:
      struct QueuedFrame {
        FrameMetadata meta;
        std::vector<char> data;
        bool end_of_exposure{false};   // sentinel: finalize any open cube, no frame data
      };

      void worker_loop();
      long write_fits_file(const QueuedFrame &frame);
      long write_cube_frame(const QueuedFrame &frame);
      // Log an ERROR and keep it for status(), since the worker's failures reach no caller
      long fail(const std::string &function, const std::string &message);
      void close_cubes();
      std::string make_filename(const FrameMetadata &meta);
      // Resolve the target directory, creating today's autodir subdir on demand.
      // Worker-thread only (uses cur_date_dir_ without locking).
      std::string resolve_output_dir();

      FitsWriterConfig cfg_;

      // Cache of the last autodir path created; touched only on the worker thread
      std::string cur_date_dir_;

      /// One datacube being appended to, per FrameMetadata::stream
      struct OpenCube {
        std::unique_ptr<CCfits::FITS> fits;
        uint32_t extension_count{0};
      };

      // Datacube state, worker-thread only, no locking needed
      std::map<std::string, OpenCube> cubes_;

      std::deque<QueuedFrame> queue_;
      mutable std::mutex mtx_;
      std::condition_variable cv_;

      std::atomic<bool> stop_{false};
      std::atomic<bool> started_{false};
      // Set via set_option("datacube", "true"/"false"); read by write_fits_file()
      std::atomic<bool> cube_enabled_{false};
      std::thread worker_;
      // Set in close() before stop_, so worker can read race-free
      std::chrono::steady_clock::time_point stop_time_;

      // Off mtx_ so a status query never contends with write()
      std::string last_written_;
      std::string last_error_;
      mutable std::mutex status_mtx_;

      std::atomic<uint64_t> n_received_{0};
      std::atomic<uint64_t> n_written_{0};
      std::atomic<uint64_t> n_dropped_queue_{0};
      std::atomic<uint64_t> n_failed_{0};
      std::atomic<uint64_t> n_dropped_shutdown_{0};
  };

}
