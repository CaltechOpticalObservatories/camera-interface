/** ---------------------------------------------------------------------------
 * @file     logentry.h
 * @brief    include file for logging functions
 * @author   David Hale <dhale@astro.caltech.edu>
 *
 */

#pragma once

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <queue>
#include <chrono>
#include <cstdint>
#include <thread>
#include <ctime>
#include <vector>
#include "utilities.h"

extern unsigned int nextday; /// number of seconds until the next day is a global

long init_log(std::string name, std::string logpath, std::string logstderr, std::string logtmzone);

/// initialize the logging system
void close_log(); /// close the log file stream
void logwrite(const std::string &function, const std::string &message);

/// create a time-stamped log entry "message" from "function"

enum class LogSeverity { Error, Warning };

/// An ERROR or WARNING entry, with the severity word stripped from its message
struct LoggedMessage {
  uint64_t    sequence{0};
  LogSeverity severity{LogSeverity::Error};
  std::string function;
  std::string message;
};

/// Sequence number of the newest ERROR or WARNING entry, 0 before the first
uint64_t log_sequence();

/// ERROR and WARNING entries newer than sequence, oldest first, from a bounded history
std::vector<LoggedMessage> logged_since(uint64_t sequence);
