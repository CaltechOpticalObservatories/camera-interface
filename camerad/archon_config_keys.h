/**
 * @file    archon_config_keys.h
 * @brief   map an Archon configuration key to the command that activates it
 */

#pragma once

#include <cctype>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Camera {

  namespace ArchonConfigKeys {

    inline bool is_indexed(std::string_view key, std::string_view prefix) {
      if (key.size() <= prefix.size() || key.substr(0, prefix.size()) != prefix) return false;
      for (const char c : key.substr(prefix.size())) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
      }
      return true;
    }

    inline bool is_one_of(std::string_view key, std::initializer_list<std::string_view> names) {
      for (const auto name : names) {
        if (key == name) return true;
      }
      return false;
    }

    inline std::string module_command(std::string_view command, int module) {
      std::ostringstream oss;
      // Archon numbers modules from 00 in upper-case hex
      oss << command << std::uppercase << std::hex << std::setfill('0') << std::setw(2) << (module - 1);
      return oss.str();
    }

    /// Name from a PARAMETERn or CONSTANTn value of the form "Name=value"
    inline std::string defined_name(std::string_view key, std::string_view value) {
      const auto equals = value.find('=');
      if (equals == std::string_view::npos || equals == 0) {
        const auto kind = key.substr(0, key.find_first_of("0123456789"));
        throw std::runtime_error("expected " + std::string(kind) + "n=<name>=<value>");
      }
      return std::string(value.substr(0, equals));
    }

    inline std::string parameter_name(std::string_view value) { return defined_name("PARAMETER", value); }

    inline bool is_identifier_char(char c) {
      return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    }

    /// True when value mentions name as a whole identifier, as a key referencing a constant does
    inline bool uses_name(std::string_view value, std::string_view name) {
      if (name.empty()) return false;
      for (auto pos = value.find(name); pos != std::string_view::npos; pos = value.find(name, pos + 1)) {
        const auto end = pos + name.size();
        const bool starts = pos == 0 || !is_identifier_char(value[pos - 1]);
        const bool ends = end == value.size() || !is_identifier_char(value[end]);
        if (starts && ends) return true;
      }
      return false;
    }

    /// Return the Archon command that activates a new value for key, or throw
    /// std::runtime_error when the key cannot be changed without APPLYALL or APPLYNET
    inline std::string apply_command(std::string_view key, std::string_view value) {
      const auto slash = key.find('/');
      const auto head = key.substr(0, slash);

      if (slash != std::string_view::npos && is_indexed(head, "MOD")) {
        const int module = std::stoi(std::string(head.substr(3)));
        const auto field = key.substr(slash + 1);
        const bool is_dio = field.substr(0, 4) == "DIO_" || field.substr(0, 5) == "VCPU_";
        return module_command(is_dio ? "APPLYDIO" : "APPLYMOD", module);
      }

      if (is_one_of(key, {"LINES", "STATES", "PARAMETERS"}) || is_indexed(key, "LINE")
          || (slash != std::string_view::npos && is_indexed(head, "STATE"))) {
        return "LOADTIMING";
      }

      if (is_indexed(key, "PARAMETER")) return "LOADPARAM " + parameter_name(value);

      if (is_one_of(key, {"LINECOUNT", "PIXELCOUNT", "SAMPLEMODE", "FRAMEMODE", "LINESCAN",
                          "TAPLINES", "SHP1", "SHP2", "SHD1", "SHD2",
                          "RAWENABLE", "RAWSEL", "RAWSTARTLINE", "RAWENDLINE",
                          "RAWSTARTPIXEL", "RAWSAMPLES"})
          || is_indexed(key, "TAPLINE")) {
        return "APPLYCDS";
      }

      if (is_one_of(key, {"TRIGOUTFORCE", "TRIGOUTLEVEL", "TRIGOUTINVERT", "TRIGOUTPOWER",
                          "TRIGINENABLE", "TRIGININVERT", "EXTCLOCK", "FANDISABLE"})) {
        return "APPLYSYSTEM";
      }

      if (is_one_of(key, {"IP", "PORT"})) {
        throw std::runtime_error(std::string(key) + " takes effect only with APPLYNET");
      }
      throw std::runtime_error(std::string(key) + " takes effect only with LOAD (APPLYALL)");
    }

    inline bool is_timing_command(std::string_view command) { return command == "LOADTIMING"; }

  }
}
