/**
 * @file    camera_interface.h
 * @brief   this defines the Camera::Interface base class
 * @author  David Hale <dhale@astro.caltech.edu>
 *
 */

#pragma once

#include "config.h"
#include "common.h"
#include "camera_information.h"
#include "camerad_commands.h"
#include "exposure_modes.h"
#include "frame_output.h"
#include "frame_output_factory.h"

#include <memory>
#include <vector>

namespace Camera {

  class Server;  // forward declaration for Interface class

  /** @struct   ImageBuffer
   *  @brief    holds one or more frames of type T from the controller
   *  @details  A single ImageBuffer object can contain multiple frames,
   *            or slices, as would be the case for a datacube.
   */
  template <typename T>
  struct ImageBuffer {
    int n_slices;                    ///< number of slices in this image
    std::shared_ptr<T[]> rawpixels;  ///< frame buffer(s)
  };

  class Controller {
    public:
      virtual ~Controller() = default;
      virtual void configure_controller() = 0;
      virtual long abort() = 0;
  };

  class Interface {
    protected:
      Camera::Server* server=nullptr;

      std::shared_ptr<ExposureMode> exposuremode;
      std::unique_ptr<Controller> controller;

      std::atomic<bool> abortstate{false};

    public:
      virtual ~Interface() = default;

      // Every interface will have this factory function to create a pointer
      // to the appropriate derived interface class.
      //
      static std::unique_ptr<Interface> create();

      Config configfile;
      Camera::Information camera_info;

      // Frame output destinations populated by Camera::make_frame_outputs()
      std::vector<std::unique_ptr<FrameOutput>> frame_outputs;

      // Fan a frame out to every configured FrameOutput
      void dispatch_frame(const char* data, size_t size, const FrameMetadata &meta) {
        for (auto &output : this->frame_outputs) {
          output->write(data, size, meta);
        }
      }

      // Tell every FrameOutput an exposure command of nseq exposures is starting
      void begin_exposure(int nseq) {
        for (auto &output : this->frame_outputs) {
          output->begin_exposure(nseq);
        }
      }

      // Tell every FrameOutput the current exposure command has finished
      void end_exposure(const ExposureResult &result = {}) {
        for (auto &output : this->frame_outputs) {
          output->end_exposure(result);
        }
      }

      // Snapshot every FrameOutput. Non-blocking by contract: see FrameOutput::status
      std::vector<OutputStatus> frame_output_status() const {
        std::vector<OutputStatus> all;
        all.reserve(this->frame_outputs.size());
        for (const auto &output : this->frame_outputs) {
          all.push_back(output->status());
        }
        return all;
      }

      // These functions are shared by all interfaces with common implementations,
      // and are implemented in camera_interface.cpp
      //
      void set_server(Camera::Server* s);
      void func_shared();
      void disconnect_controller();
      long key(std::string args, std::string &retstring);
      long datacube(std::string args, std::string &retstring);
      void configure_frame_outputs();
      bool is_exposuremode_set() { return ( this->exposuremode && !this->exposuremode->get_type().empty() ); }

      void set_abortstate()   { this->abortstate.store(true, std::memory_order_seq_cst); }
      void clear_abortstate() { this->abortstate.store(false, std::memory_order_seq_cst); }
      bool is_aborted()       { return this->abortstate.load(std::memory_order_seq_cst); }

      // These virtual functions have interface-specific implementations
      // and must be implemented by derived classes, implemented in xxxx_interface.cpp
      //
      virtual void configure_interface() = 0;
      virtual void configure_instrument() { }
      virtual long abort( std::string args, std::string &retstring ) = 0;
      virtual long autodir( std::string args, std::string &retstring ) = 0;
      virtual long basename( std::string args, std::string &retstring ) = 0;
      virtual long bias( std::string args, std::string &retstring ) = 0;
      virtual long bin( std::string args, std::string &retstring ) = 0;
      virtual void configure_controller() { if (this->controller) this->controller->configure_controller(); }
      virtual long connect_controller( std::string args, std::string &retstring ) = 0;
      virtual long disconnect_controller( std::string args, std::string &retstring ) = 0;
      virtual long exptime( std::string args, std::string &retstring ) = 0;
      virtual void set_exptime(double exptime) = 0;
      virtual long expose( std::string args, std::string &retstring ) = 0;
      virtual long exposure_mode( std::string args, std::string &retstring ) = 0;
      virtual std::vector<std::string> get_exposure_modes() = 0;
      virtual long set_exposure_mode(const std::string &modein, const std::vector<std::string> &modeargs) = 0;
      virtual long load_firmware( const std::string &args, std::string &retstring ) = 0;
      virtual long native( std::string args, std::string &retstring ) = 0;
      virtual long power( std::string args, std::string &retstring ) = 0;
      virtual long test( std::string args, std::string &retstring ) = 0;

      virtual long do_expose() = 0;

      // Names this instrument handles, so a caller can enumerate rather than
      // guess. CAMERAD_SYNTAX lists none of them
      virtual std::vector<std::string> instrument_commands() const { return {}; }

      /** @brief  returns error if not overridden
       *  @details The end of the dispatch chain. A name that reaches this
       *           default is claimed by no handler.
       */
      virtual long instrument_cmd(const std::string &cmd,
                                  const std::string &args,
                                  std::string &retstring) {
	const std::string function("Camera::Interface::instrument_cmd");
	logwrite(function, "ERROR unknown command: "+cmd);
	retstring="not_supported";
	return ERROR;
      }

      /** @brief  handles commands unique to the controller
       *  @details The server calls this for every name the core does not
       *           recognize centrally. A controller interface handles its own
       *           commands and passes any other name to instrument_cmd.
       */
      virtual long controller_cmd(const std::string &cmd,
                                  const std::string &args,
                                  std::string &retstring) {
	return this->instrument_cmd(cmd, args, retstring);
      }
  };

}
