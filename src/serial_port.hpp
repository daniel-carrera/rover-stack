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

private:

    bool open_port();    

    Duration wait_time_;
    int fd_ = -1;
    std::string path_;
};