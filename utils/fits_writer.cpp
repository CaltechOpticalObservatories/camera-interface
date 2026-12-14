/**
 * @file    fits_writer.cpp
 * @brief   FrameOutput implementation that writes FITS files asynchronously
 *
 * Producer enqueues from the readout thread; a dedicated worker thread
 * drains the queue and writes one FITS file per frame via CCfits.
 */

#include "fits_writer.h"
#include "common.h"
#include "utilities.h"

#include <CCfits/CCfits>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <utility>
#include <valarray>

namespace Camera {

  namespace {
    // HDU: common base of PHDU and ExtHDU, so this works for both
    void add_key_from_fits_keys(CCfits::HDU &hdu, const Common::FitsKeys::user_key_t &entry) {
      const std::string function("Camera::FitsWriter::add_key_from_fits_keys");
      try {
        if (entry.keytype == "DOUBLE" || entry.keytype == "FLOAT") {
          hdu.addKey(entry.keyword, std::stod(entry.keyvalue), entry.keycomment);
        } else if (entry.keytype == "INT" || entry.keytype == "LONG") {
          hdu.addKey(entry.keyword, std::stol(entry.keyvalue), entry.keycomment);
        } else if (entry.keytype == "BOOL") {
          hdu.addKey(entry.keyword, entry.keyvalue == "T", entry.keycomment);
        } else {
          hdu.addKey(entry.keyword, entry.keyvalue, entry.keycomment);
        }
      }
      catch (const std::exception &e) {
        logwrite(function, "ERROR formatting key " + entry.keyword + ": " + e.what());
      }
    }

    void add_keys_from(CCfits::HDU &hdu, const Common::FitsKeys *keys) {
      if (!keys) return;
      for (const auto &entry : keys->keydb) add_key_from_fits_keys(hdu, entry.second);
    }
  }

  FitsWriter::FitsWriter(FitsWriterConfig cfg)
    : cfg_(std::move(cfg)) {
  }

  FitsWriter::~FitsWriter() {
    this->close();
  }

  long FitsWriter::open() {
    const std::string function("Camera::FitsWriter::open");

    bool expected = false;
    if (!started_.compare_exchange_strong(expected, true)) {
      logwrite(function, "ERROR already opened");
      return ERROR;
    }

    if (cfg_.queue_size == 0) {
      logwrite(function, "ERROR queue_size must be > 0");
      started_.store(false);
      return ERROR;
    }

    std::error_code ec;
    if (!std::filesystem::is_directory(cfg_.output_dir, ec)) {
      logwrite(function, "ERROR output_dir does not exist: " + cfg_.output_dir);
      started_.store(false);
      return ERROR;
    }

    stop_.store(false);
    worker_ = std::thread(&FitsWriter::worker_loop, this);

    logwrite(function, "started: dir=" + cfg_.output_dir +
             " basename=" + cfg_.basename +
             " queue_size=" + std::to_string(cfg_.queue_size));
    return NO_ERROR;
  }

  long FitsWriter::write(const char* data, size_t size, const FrameMetadata& meta) {
    const std::string function("Camera::FitsWriter::write");

    if (!started_.load()) return ERROR;

    if (meta.width == 0 || meta.height == 0) {
      logwrite(function, "ERROR invalid frame geometry");
      return ERROR;
    }
    if (meta.bytes_per_pixel != 2 && meta.bytes_per_pixel != 4) {
      logwrite(function, "ERROR unsupported bytes_per_pixel=" +
               std::to_string(meta.bytes_per_pixel));
      return ERROR;
    }
    const size_t expected_bytes =
      static_cast<size_t>(meta.width) * meta.height * meta.bytes_per_pixel;
    if (size < expected_bytes) {
      logwrite(function, "ERROR frame data " + std::to_string(size) +
               " < expected " + std::to_string(expected_bytes));
      return ERROR;
    }

    QueuedFrame frame;
    frame.meta = meta;
    frame.data.assign(data, data + size);   // the one memcpy — outside the lock

    {
      std::lock_guard lock(mtx_);
      if (queue_.size() >= cfg_.queue_size) {
        queue_.pop_front();
        n_dropped_queue_.fetch_add(1, std::memory_order_relaxed);
      }
      queue_.push_back(std::move(frame));
    }
    n_received_.fetch_add(1, std::memory_order_relaxed);
    cv_.notify_one();
    return NO_ERROR;
  }

  void FitsWriter::close() {
    if (!started_.load()) return;

    stop_time_ = std::chrono::steady_clock::now();
    stop_.store(true);
    cv_.notify_all();

    if (worker_.joinable()) worker_.join();
    close_cubes();   // worker has exited, safe to touch its state here
    started_.store(false);

    const std::string function("Camera::FitsWriter::close");
    logwrite(function, "stopped: received=" + std::to_string(n_received_.load()) +
             " written=" + std::to_string(n_written_.load()) +
             " dropped_queue=" + std::to_string(n_dropped_queue_.load()) +
             " failed=" + std::to_string(n_failed_.load()) +
             " dropped_shutdown=" + std::to_string(n_dropped_shutdown_.load()));
  }

  void FitsWriter::end_exposure() {
    if (!started_.load()) return;
    // Same queue as real frames, so it's processed after this exposure's frames are written
    QueuedFrame end_marker;
    end_marker.end_of_exposure = true;
    {
      std::lock_guard lock(mtx_);
      queue_.push_back(std::move(end_marker));
    }
    cv_.notify_one();
  }

  bool FitsWriter::set_option(const std::string &key, const std::string &value) {
    if (key != "datacube") return false;

    std::string lower = value;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                    [](unsigned char c) { return std::tolower(c); });
    if (lower == "true")       cube_enabled_.store(true);
    else if (lower == "false") cube_enabled_.store(false);
    else return false;

    logwrite("Camera::FitsWriter::set_option", "datacube=" + lower);
    return true;
  }

  FitsWriter::Stats FitsWriter::stats() const {
    Stats s;
    s.frames_received        = n_received_.load();
    s.frames_written         = n_written_.load();
    s.frames_dropped_queue   = n_dropped_queue_.load();
    s.frames_failed          = n_failed_.load();
    s.frames_dropped_shutdown= n_dropped_shutdown_.load();
    return s;
  }

  OutputStatus FitsWriter::status() const {
    OutputStatus out;
    out.name           = "fits";
    out.frames_written = n_written_.load();
    out.frames_dropped = n_dropped_queue_.load() + n_dropped_shutdown_.load();
    {
      std::lock_guard lock(status_mtx_);
      out.last_written = last_written_;
      out.last_error   = last_error_;
    }
    return out;
  }

  long FitsWriter::fail(const std::string &function, const std::string &message) {
    logwrite(function, "ERROR " + message);
    std::lock_guard lock(status_mtx_);
    last_error_ = message;
    return ERROR;
  }

  void FitsWriter::worker_loop() {
    const auto drain_timeout = std::chrono::milliseconds(cfg_.drain_timeout_ms);

    while (true) {
      QueuedFrame frame;
      {
        std::unique_lock lock(mtx_);
        cv_.wait(lock, [this]{ return !queue_.empty() || stop_.load(); });

        if (queue_.empty()) return;     // stop_ is set and we're drained

        if (stop_.load()) {
          const auto elapsed = std::chrono::steady_clock::now() - stop_time_;
          if (elapsed > drain_timeout) {
            n_dropped_shutdown_.fetch_add(queue_.size(), std::memory_order_relaxed);
            queue_.clear();
            return;
          }
        }

        frame = std::move(queue_.front());
        queue_.pop_front();
      }

      if (frame.end_of_exposure) {
        close_cubes();
        continue;
      }

      if (write_fits_file(frame) == NO_ERROR) {
        n_written_.fetch_add(1, std::memory_order_relaxed);
      } else {
        n_failed_.fetch_add(1, std::memory_order_relaxed);
      }
    }
  }

  long FitsWriter::write_fits_file(const QueuedFrame &frame) {
    if (cube_enabled_.load()) return write_cube_frame(frame);
    if (!cubes_.empty()) close_cubes();   // datacube was just turned off mid-cube; finalize it

    const std::string function("Camera::FitsWriter::write_fits_file");
    const auto &meta = frame.meta;
    const size_t npixels = static_cast<size_t>(meta.width) * meta.height;

    const std::string filename = make_filename(meta);
    // CCfits requires a non-existing path; "!" prefix would overwrite,
    // but make_filename() already resolved any conflict
    const int bitpix = (meta.bytes_per_pixel == 2) ? USHORT_IMG : ULONG_IMG;
    long axes[2] = { static_cast<long>(meta.width),
                     static_cast<long>(meta.height) };

    try {
      auto pFits = std::make_unique<CCfits::FITS>(filename, bitpix, 2, axes);
      auto &phdu = pFits->pHDU();

      phdu.addKey("FRAMENO", static_cast<long>(meta.frame_number),
                  "Frame number");
      phdu.addKey("TIMESTMP", static_cast<long>(meta.timestamp),
                  "Archon timestamp (0.01 us units)");
      phdu.addKey("DATE", get_timestamp(), "FITS file write time");
      // Basename only: a card holds 68 characters, less than a deployment path
      phdu.addKey("FILENAME", std::filesystem::path(filename).filename().string(),
                  "Name of the file");

      add_keys_from(phdu, meta.header_set.get());
      add_keys_from(phdu, meta.frame_keys.get());

      const long first_pixel = 1;
      if (meta.bytes_per_pixel == 2) {
        const auto *src = reinterpret_cast<const uint16_t*>(frame.data.data());
        std::valarray<uint16_t> data(src, npixels);
        phdu.write(first_pixel, npixels, data);
      } else {
        const auto *src = reinterpret_cast<const uint32_t*>(frame.data.data());
        std::valarray<uint32_t> data(src, npixels);
        phdu.write(first_pixel, npixels, data);
      }
    }
    catch (const CCfits::FitsException &e) {
      return fail(function, "FITS exception writing " + filename + ": " + e.message());
    }
    catch (const std::exception &e) {
      return fail(function, "exception writing " + filename + ": " + e.what());
    }

    // Published only after pFits left scope, so the file is readable
    {
      std::lock_guard lock(status_mtx_);
      last_written_ = filename;
    }

    return NO_ERROR;
  }

  long FitsWriter::write_cube_frame(const QueuedFrame &frame) {
    const std::string function("Camera::FitsWriter::write_cube_frame");
    const auto &meta = frame.meta;
    const size_t npixels = static_cast<size_t>(meta.width) * meta.height;
    const int bitpix = (meta.bytes_per_pixel == 2) ? USHORT_IMG : ULONG_IMG;
    OpenCube &cube = cubes_[meta.stream];

    try {
      if (!cube.fits) {
        const std::string filename = make_filename(meta);
        long axes[2] = {0, 0};   // NAXIS=0: header-only primary, matches v1's cube primary
        cube.fits = std::make_unique<CCfits::FITS>(filename, bitpix, 0, axes);
        cube.fits->pHDU().addKey("FILENAME",
                                 std::filesystem::path(filename).filename().string(),
                                 "Name of the file");
        add_keys_from(cube.fits->pHDU(), meta.header_set.get());
        cube.extension_count = 0;
        logwrite(function, "opened cube " + filename);
      }

      std::vector<long> ext_axes = { static_cast<long>(meta.width),
                                      static_cast<long>(meta.height) };
      const std::string extname = std::to_string(cube.extension_count + 1);
      auto *ext = cube.fits->addImage(extname, bitpix, ext_axes);

      if (bitpix == USHORT_IMG) {
        ext->addKey("BZERO", 32768, "offset for signed short int");
        ext->addKey("BSCALE", 1, "scaling factor");
      }
      ext->addKey("FRAMENO", static_cast<long>(meta.frame_number), "Frame number");
      ext->addKey("TIMESTMP", static_cast<long>(meta.timestamp),
                  "Archon timestamp (0.01 us units)");
      add_keys_from(*ext, meta.frame_keys.get());
      ext->addKey("WRTTIME", get_timestamp(), "FITS extension write time");

      const long first_pixel = 1;
      if (meta.bytes_per_pixel == 2) {
        const auto *src = reinterpret_cast<const uint16_t*>(frame.data.data());
        std::valarray<uint16_t> data(src, npixels);
        ext->write(first_pixel, npixels, data);
      } else {
        const auto *src = reinterpret_cast<const uint32_t*>(frame.data.data());
        std::valarray<uint32_t> data(src, npixels);
        ext->write(first_pixel, npixels, data);
      }
      cube.fits->flush();
      ++cube.extension_count;
    }
    catch (const CCfits::FitsException &e) {
      return fail(function, "FITS exception writing cube extension: " + e.message());
    }
    catch (const std::exception &e) {
      return fail(function, "exception writing cube extension: " + std::string(e.what()));
    }

    return NO_ERROR;
  }

  void FitsWriter::close_cubes() {
    for (const auto &[stream, cube] : cubes_) {
      if (!cube.fits) continue;
      logwrite("Camera::FitsWriter::close_cubes",
               "closed cube " + (stream.empty() ? "image" : stream) + " with " +
               std::to_string(cube.extension_count) + " extensions");
    }
    cubes_.clear();
  }

  std::string FitsWriter::resolve_output_dir() {
    if (!cfg_.autodir) return cfg_.output_dir;

    // Date subdir (YYYYMMDD, configured time zone), matching the imdir convention
    const std::string dir = cfg_.output_dir + "/" + get_system_date();
    if (dir != cur_date_dir_) {
      std::error_code ec;
      std::filesystem::create_directories(dir, ec);
      if (ec) {
        logwrite("Camera::FitsWriter::resolve_output_dir",
                 "ERROR creating " + dir + ": " + ec.message() +
                 " -- falling back to " + cfg_.output_dir);
        return cfg_.output_dir;
      }
      cur_date_dir_ = dir;   // cache so we only create/log on date rollover
    }
    return dir;
  }

  std::string FitsWriter::make_filename(const FrameMetadata &meta) {
    char num[32];
    std::snprintf(num, sizeof(num), "%08llu",
                  static_cast<unsigned long long>(meta.frame_number));

    // Stream last, so a frame and its off-geometry companions sort adjacently
    const std::string stream_part = meta.stream.empty() ? "" : "_" + meta.stream;
    const std::string prefix =
      resolve_output_dir() + "/" + cfg_.basename + "_" + num + stream_part;
    std::string filename = prefix + ".fits";

    int suffix = 1;
    while (std::filesystem::exists(filename)) {
      filename = prefix + "_" + std::to_string(suffix) + ".fits";
      suffix++;
    }
    return filename;
  }

}
