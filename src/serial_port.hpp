#pragma once

#include "src/port.hpp"
#include "src/clock.hpp"


class SerialPort : public Port {
public:
    SerialPort(
        Duration wait_time,
        const std::string& path
    ): 
    wait_time_(wait_time),
    path_(path){}

    ~SerialPort() override;
    PortStatus write(std::string_view bytes) override;
    std::optional<std::string> read() override;

    // Copy and Move are refused
    SerialPort(const SerialPort&) = delete;             // copy constructor
    SerialPort& operator=(const SerialPort&) = delete;  // copy assignment
    SerialPort(SerialPort&&) = delete;                  // move constructor
    SerialPort& operator=(SerialPort&&) = delete;       // move assignment

private:

    bool open_port();   
    void close_port(); 

    int fd_ = -1;
    Duration wait_time_;
    std::string path_;
    static constexpr int baud = 115200;
};