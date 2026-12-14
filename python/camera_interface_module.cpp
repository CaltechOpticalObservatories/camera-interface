/**
 * @file    python/camera_interface_module.cpp
 * @brief   Python bindings for the camera-interface stack
 * @details Exposes Camera::Interface so a Python process can own the camera
 *          directly, without a camerad process or its text protocol in
 *          between. The controller and instrument are selected at CMake
 *          configure time, so a given build of this module drives exactly one
 *          of them; call instrument_name() and controller_name() to confirm
 *          which build was loaded.
 */

#include "camera_interface.h"
#include "common.h"
#include "logentry.h"

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace py = pybind11;

namespace {

  /// Name of the instrument this module was configured with, or "none"
  constexpr const char* INSTRUMENT_NAME =
#ifdef CAMERAD_INSTRUMENT_NAME
    CAMERAD_INSTRUMENT_NAME;
#else
    "none";
#endif

  /// Name of the controller this module was configured with
  constexpr const char* CONTROLLER_NAME =
#if defined(CONTROLLER_ARCHON)
    "archon";
#elif defined(CONTROLLER_ASTROCAM)
    "astrocam";
#elif defined(CONTROLLER_BOB)
    "bob";
#elif defined(CONTROLLER_JOE)
    "joe";
#else
    "unknown";
#endif

  /// Look up a configuration value, returning fallback when the key is absent
  std::string config_value(Config &configfile,
                           const std::string &key,
                           const std::string &fallback) {
    for (int row = 0; row < configfile.n_rows; ++row) {
      if (configfile.param[row] == key) return configfile.arg[row];
    }
    return fallback;
  }

  /// Error messages named in a CommandError's text; the rest stay in its messages
  constexpr size_t ERRORS_IN_TEXT = 5;

  /// A failed camera command and the ERROR entries camerad logged while it ran
  class CommandError : public std::runtime_error {
    public:
      CommandError(std::string command, const std::string &retstring,
                   const std::vector<LoggedMessage> &errors)
        : std::runtime_error(describe(command, retstring, errors)),
          command(std::move(command)) {
        this->messages.reserve(errors.size());
        for (const auto &entry : errors) this->messages.emplace_back(entry.function, entry.message);
      }

      std::string command;
      std::vector<std::pair<std::string, std::string>> messages;   // (function, message)

    private:
      static std::string describe(const std::string &command, const std::string &retstring,
                                  const std::vector<LoggedMessage> &errors) {
        std::vector<std::string> parts;
        if (!retstring.empty()) parts.push_back(retstring);
        size_t named = 0;
        for (const auto &entry : errors) {
          // Most error paths log the reason they also return
          if (retstring.find(entry.message) != std::string::npos) continue;
          if (named++ < ERRORS_IN_TEXT) parts.push_back(entry.message);
        }
        if (named > ERRORS_IN_TEXT) parts.push_back(std::to_string(named - ERRORS_IN_TEXT) + " more");

        std::string text = command + " failed: ";
        if (parts.empty()) return text + "no detail";
        for (size_t i = 0; i < parts.size(); ++i) text += (i ? "; " : "") + parts[i];
        return text;
      }
  };

  std::vector<LoggedMessage> errors_since(uint64_t sequence) {
    std::vector<LoggedMessage> errors;
    for (auto &entry : logged_since(sequence)) {
      if (entry.severity == LogSeverity::Error) errors.push_back(std::move(entry));
    }
    return errors;
  }

  // Newest warning already handed to Python; the GIL guards it, so concurrent
  // commands never report one twice
  uint64_t warnings_reported = 0;

  // An instrument build installs this module inside its own package, so it is
  // reached through this handle rather than imported by name
  PYBIND11_CONSTINIT py::gil_safe_call_once_and_store<py::object> this_module;

  /// Pass warnings logged since the last report to set_warning_handler's callable
  void report_warnings() {
    const uint64_t newest = log_sequence();
    if (newest <= warnings_reported) return;
    const uint64_t previous = std::exchange(warnings_reported, newest);

    const py::object handler = this_module.get_stored().attr("_warning_handler");
    if (handler.is_none()) return;
    for (const auto &entry : logged_since(previous)) {
      if (entry.severity != LogSeverity::Warning || entry.sequence > newest) continue;
      try {
        handler(entry.function, entry.message);
      }
      // A broken handler must not fail the command that logged the warning
      catch (py::error_already_set &error) {
        error.discard_as_unraisable("camera_interface warning handler");
      }
    }
  }

  /**
   * @brief  Run a camera command and return its result string
   * @details Every Camera::Interface command shares the same
   *          (args in, retstring out, long status) shape, so one helper covers
   *          all of them. The command runs without the GIL so a long exposure
   *          cannot stall the rest of the Python process. Failure raises
   *          CommandError, a RuntimeError carrying the ERROR entries logged
   *          while it ran, from any thread (readout threads included).
   */
  template <typename Command>
  std::string run(const std::string &name, Command &&command) {
    const uint64_t start = log_sequence();
    std::string retstring;
    long status = ERROR;
    {
      py::gil_scoped_release release;
      status = command(retstring);
    }
    report_warnings();
    if (status == NO_ERROR || status == HELP) return retstring;
    throw CommandError(name, retstring, errors_since(start));
  }

  /**
   * @brief  Owns a Camera::Interface and the one-time setup camerad performs
   *
   * camerad.cpp reads the config, initializes logging, then runs four
   * configure steps before serving. Anything driving the interface has to do
   * the same, so that sequence lives here rather than being reimplemented by
   * every caller.
   */
  class CameraSession {
    public:
      /// Build an interface and run the full configure sequence
      CameraSession(const std::string &config_path, std::optional<bool> log_to_stderr) {
        this->interface = Camera::Interface::create();
        this->interface->configfile.filename = config_path;

        if (this->interface->configfile.read_config() != NO_ERROR) {
          throw std::runtime_error("could not read configuration " + config_path);
        }

        const std::string logpath = config_value(this->interface->configfile, "LOGPATH", "");
        if (logpath.empty()) {
          throw std::runtime_error("LOGPATH not specified in " + config_path);
        }
        const std::string log_tmzone = config_value(this->interface->configfile, "TM_ZONE_LOG", "local");
        const std::string configured = config_value(this->interface->configfile, "LOG_STDERR", "true");
        const bool to_console = log_to_stderr.value_or(configured != "false");
        if (init_log("camerad", logpath, to_console ? "true" : "false", log_tmzone) != NO_ERROR) {
          throw std::runtime_error("could not initialize logging in " + logpath);
        }

        this->interface->configure_controller();
        this->interface->configure_interface();
        this->interface->configure_instrument();
        this->interface->configure_frame_outputs();
      }

      /// Release both Archon sockets; the controller has few and reclaims
      /// them only once it notices a peer has gone
      ~CameraSession() {
        try {
          std::string retstring;
          this->interface->disconnect_controller("", retstring);
        }
        // A destructor must not throw, and a failed close is not worth
        // taking the process down for
        catch (...) {}
      }

      CameraSession(const CameraSession&) = delete;
      CameraSession& operator=(const CameraSession&) = delete;

      Camera::Interface& operator*() const { return *this->interface; }

    private:
      std::unique_ptr<Camera::Interface> interface;
  };

}

PYBIND11_MODULE(camera_interface, module) {
  module.doc() = "Direct control of a camera-interface camera, without camerad";

  module.def("instrument_name", [] { return std::string(INSTRUMENT_NAME); },
             "Return the instrument this module was built for");
  module.def("controller_name", [] { return std::string(CONTROLLER_NAME); },
             "Return the controller this module was built for");

  this_module.call_once_and_store_result([&] { return py::object(module); });

  PYBIND11_CONSTINIT static py::gil_safe_call_once_and_store<py::object> command_error;
  command_error.call_once_and_store_result([&] {
    return py::object(py::exception<CommandError>(module, "CommandError", PyExc_RuntimeError));
  });
  command_error.get_stored().attr("__doc__") =
      "A camera command failed. command names it; messages lists the\n"
      "(function, message) ERROR entries camerad logged while it ran.";
  py::register_exception_translator([](std::exception_ptr pointer) {
    try {
      if (pointer) std::rethrow_exception(pointer);
    }
    catch (const CommandError &failure) {
      const py::object type = command_error.get_stored();
      py::object error = type(failure.what());
      error.attr("command")  = failure.command;
      error.attr("messages") = failure.messages;
      py::set_error(type, error);
    }
  });

  module.attr("_warning_handler") = py::none();
  module.def("set_warning_handler",
             [](py::object handler) {
               this_module.get_stored().attr("_warning_handler") = std::move(handler);
             },
             py::arg("handler"),
             "Call handler(function, message) for each WARNING camerad logs, once\n"
             "the command or construction that was running returns; None stops it");

  py::class_<CameraSession>(module, "Camera",
      "One camera, configured from a camerad .cfg file.\n\n"
      "Construction performs the same setup camerad does at startup: read the\n"
      "config, initialize logging, then configure the controller, interface,\n"
      "instrument and frame outputs. It does not connect to the controller;\n"
      "call open() for that.")

    // None defers to LOG_STDERR in the config, so a console session and a
    // daemon can share one setting
    .def(py::init([](const std::string &config_path, std::optional<bool> log_to_stderr) {
           auto session = std::make_unique<CameraSession>(config_path, log_to_stderr);
           report_warnings();
           return session;
         }),
         py::arg("config_path"), py::arg("log_to_stderr") = py::none())

    // Commands release the GIL while they run (see run()), so a long exposure
    // cannot stall a daemon's whole RPC loop
    .def("open",
         [](CameraSession &self, const std::string &args) {
           return run("open", [&](std::string &retstring) {
             return (*self).connect_controller(args, retstring);
           });
         },
         py::arg("args") = "",
         "Connect to the controller")

    .def("close",
         [](CameraSession &self, const std::string &args) {
           return run("close", [&](std::string &retstring) {
             return (*self).disconnect_controller(args, retstring);
           });
         },
         py::arg("args") = "",
         "Disconnect from the controller")

    .def("load",
         [](CameraSession &self, const std::string &args) {
           return run("load", [&](std::string &retstring) {
             return (*self).load_firmware(args, retstring);
           });
         },
         py::arg("args") = "",
         "Load firmware, defaulting to DEFAULT_FIRMWARE from the config")

    .def("power",
         [](CameraSession &self, const std::string &args) {
           return run("power", [&](std::string &retstring) {
             return (*self).power(args, retstring);
           });
         },
         py::arg("args") = "",
         "Query power state, or set it with \"on\" or \"off\"")

    .def("exptime",
         [](CameraSession &self, const std::string &args) {
           return run("exptime", [&](std::string &retstring) {
             return (*self).exptime(args, retstring);
           });
         },
         py::arg("args") = "",
         "Query the exposure time in seconds, or set it")

    .def("expose",
         [](CameraSession &self, const std::string &args) {
           return run("expose", [&](std::string &retstring) {
             return (*self).expose(args, retstring);
           });
         },
         py::arg("args") = "",
         "Take an exposure, or a counted series of them")

    .def("abort",
         [](CameraSession &self, const std::string &args) {
           return run("abort", [&](std::string &retstring) {
             return (*self).abort(args, retstring);
           });
         },
         py::arg("args") = "",
         "Abort the exposure in progress")

    .def("autodir",
         [](CameraSession &self, const std::string &args) {
           return run("autodir", [&](std::string &retstring) {
             return (*self).autodir(args, retstring);
           });
         },
         py::arg("args") = "",
         "Query whether images go in a dated subdirectory, or set it")

    .def("basename",
         [](CameraSession &self, const std::string &args) {
           return run("basename", [&](std::string &retstring) {
             return (*self).basename(args, retstring);
           });
         },
         py::arg("args") = "",
         "Query the image base filename, or set it")

    .def("bias",
         [](CameraSession &self, const std::string &args) {
           return run("bias", [&](std::string &retstring) {
             return (*self).bias(args, retstring);
           });
         },
         py::arg("args") = "",
         "Read or set the attributes of a bias channel, or list them all")

    .def("bin",
         [](CameraSession &self, const std::string &args) {
           return run("bin", [&](std::string &retstring) {
             return (*self).bin(args, retstring);
           });
         },
         py::arg("args") = "",
         "Query the binning factor for an axis, or set it")

    .def("datacube",
         [](CameraSession &self, const std::string &args) {
           return run("datacube", [&](std::string &retstring) {
             return (*self).datacube(args, retstring);
           });
         },
         py::arg("args") = "",
         "Query whether frames are written as a datacube, or set it")

    .def("exposure_mode",
         [](CameraSession &self, const std::string &args) {
           return run("exposure_mode", [&](std::string &retstring) {
             return (*self).exposure_mode(args, retstring);
           });
         },
         py::arg("args") = "",
         "Query the exposure mode pipeline, or set it")

    .def("key",
         [](CameraSession &self, const std::string &args) {
           return run("key", [&](std::string &retstring) {
             return (*self).key(args, retstring);
           });
         },
         py::arg("args") = "",
         "Add, list or remove a user FITS header key")

    .def("test",
         [](CameraSession &self, const std::string &args) {
           return run("test", [&](std::string &retstring) {
             return (*self).test(args, retstring);
           });
         },
         py::arg("args") = "",
         "Run a named interface test")

    // Runs a command unique to the controller. A name the controller does not
    // own is forwarded to the instrument, as camerad does
    .def("controller_cmd",
         [](CameraSession &self, const std::string &command, const std::string &args) {
           return run(command, [&](std::string &retstring) {
             return (*self).controller_cmd(command, args, retstring);
           });
         },
         py::arg("command"), py::arg("args") = "",
         "Run a controller-specific command")

    .def("native",
         [](CameraSession &self, const std::string &args) {
           return run("native", [&](std::string &retstring) {
             return (*self).native(args, retstring);
           });
         },
         py::arg("args"),
         "Send a raw command straight to the controller")

    .def("instrument_commands",
         [](CameraSession &self) { return (*self).instrument_commands(); },
         "Return the instrument-specific command names this build supports")

    // Instrument commands stay a passthrough rather than one binding each, so
    // a build whose instrument gains a command exposes it with no change here.
    .def("instrument_cmd",
         [](CameraSession &self, const std::string &command, const std::string &args) {
           return run(command, [&](std::string &retstring) {
             return (*self).instrument_cmd(command, args, retstring);
           });
         },
         py::arg("command"), py::arg("args") = "",
         "Run an instrument-specific command")

    .def("exposure_modes",
         [](CameraSession &self) { return (*self).get_exposure_modes(); },
         "Return the exposure mode names this build supports")

    // Snapshot, not a barrier: the FITS writer queues and drops by design
    .def("output_status",
         [](CameraSession &self) {
           py::list all;
           for (const auto &status : (*self).frame_output_status()) {
             py::dict entry;
             entry["name"]           = status.name;
             entry["frames_written"] = status.frames_written;
             entry["frames_dropped"] = status.frames_dropped;
             entry["last_written"]   = status.last_written;
             entry["last_error"]     = status.last_error;
             all.append(std::move(entry));
           }
           return all;
         },
         "Return a per-output snapshot of frames written, dropped, last file and last error");
}
