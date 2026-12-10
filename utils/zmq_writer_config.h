/**
 * @file    zmq_writer_config.h
 * @brief   ZmqWriter settings, kept apart so builds without ZeroMQ can still parse them
 *
 */
#pragma once

#include <string>

namespace Camera {

  struct ZmqWriterConfig {
    std::string endpoint{"tcp://*:5556"};
    std::string topic{"camera"};
    int         send_hwm{4};
  };

}
