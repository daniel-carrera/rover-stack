#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <termios.h>
#include <cerrno>
#include <cstring>
#include <string>
#include <chrono>
#include <cstddef>
#include <sys/types.h>


#include "src/serial_port.hpp"

void SerialPort::close_port() {
    ::close(fd_);
    fd_ = -1;
}

SerialPort::~SerialPort() {
    if (fd_ >= 0) {
        close_port();
    }
}

bool SerialPort::open_port() {
    if (baud != 115200) {
        return false;
    }

    fd_ = ::open(path_.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd_ < 0) {
        return false;
    }

    auto fail_and_close = [this]() {
        int saved_errno = errno;
        close_port();
        errno = saved_errno;
        return false;
    };

    termios tty{};
    if (tcgetattr(fd_, &tty) != 0) {
        return fail_and_close();
    }

    // Configure raw mode (sets 8N1, disables echo/line buffering/software flow control)
    cfmakeraw(&tty);
    // Ignore modem control lines, enable receiver, and disable RTS/CTS hardware flow control
    tty.c_cflag |= (CLOCAL | CREAD);
    tty.c_cflag &= static_cast<tcflag_t>(~CRTSCTS);
    if (cfsetspeed(&tty, B115200) != 0) {
        return fail_and_close();
    }

    if (tcsetattr(fd_, TCSANOW, &tty) != 0) {
        return fail_and_close();
    }

    return true;
}

PortStatus SerialPort::write(std::string_view bytes){
    if (fd_ < 0 && !open_port()){
        return PortStatus::error;
    }

    Time deadline = std::chrono::steady_clock::now() + wait_time_;
    const char* ptr = bytes.data();
    const char* const end = bytes.data() + bytes.size();

    while (ptr < end) {
        Time now = std::chrono::steady_clock::now();
        if (now > deadline) {
            return PortStatus::timed_out;
        }
        long long remaining_ms = std::chrono::ceil<std::chrono::milliseconds>(deadline - now).count();
        pollfd pfd{};
        pfd.fd = fd_;
        pfd.events = POLLOUT;

        int poll_res = ::poll(&pfd, 1, static_cast<int>(remaining_ms));
        if (poll_res < 0) {
            if (errno == EINTR) continue; // interrupted by signal, retry
            close_port();
            return PortStatus::error;
        }
        if (poll_res == 0){
            return PortStatus::timed_out;
        }
        // where the cable comes out
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            close_port();
            return PortStatus::error;
        }

        ssize_t accepted = ::write(fd_, ptr, static_cast<std::size_t>(end - ptr));
        if (accepted < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                continue;
            }
            close_port();
            return PortStatus::error;
        }
        ptr += accepted;
    }
    return PortStatus::written;
}

std::optional<std::string> SerialPort::read(){
    if (fd_ < 0 && !open_port()){
        return std::nullopt;
    }
    // at 115200 baud and 40 ticks a second, under 300 bytes can arrive between reads
    char buf[512];
    ssize_t n = ::read(fd_, buf, sizeof buf);
    if (n > 0){
        return std::string(buf, static_cast<std::size_t>(n));
    }

    // zero is hang-up, the cable-out path, any other -1 is a device error
    if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)){
        return "";
    }

    close_port();
    return std::nullopt;
}
