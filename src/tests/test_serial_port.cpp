#include <util.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstdio>
#include <cerrno>
#include <chrono>
#include <optional>
#include <string>
#include <cstring>
#include <thread>

#include "src/tests/check.hpp"
#include "src/serial_port.hpp"


//
void check_bytes_read(std::optional<std::string> bytes_read, std::size_t expected_size, std::string expected_string, std::string label){
    CHECK_EQ_L(bytes_read.has_value(), true, label + ". Bytes Expect a Value");
    if (bytes_read) {
        CHECK_EQ_L(bytes_read->size(), expected_size, label + ". Bytes Read Size Matched Expected Size");
        CHECK_EQ_L(*bytes_read, expected_string, label + ". Read Bytes Match Expected Bytes");
    }
}


// 1. 
void test_port_write(){
    kit::current_test = __func__;

    int master = -1;
    int slave = -1;
    char path[64];
    int rc = ::openpty(&master, &slave, path, nullptr, nullptr);
    CHECK_EQ_L(rc, 0, "Openpty is valid");
    if (rc != 0) {
        return;
    }
    int flags = ::fcntl(master, F_GETFL, 0);
    ::fcntl(master, F_SETFL, flags | O_NONBLOCK);

    SerialPort port(std::chrono::milliseconds{10}, path);
    ::close(slave);

    // Write data from SerialPort (host -> board)
    std::string payload = "ping";
    PortStatus port_status = port.write(payload);
    CHECK_EQ_E(port_status, PortStatus::written, "First Bytes Written");

    // Read from master (board side) with a short deadline
    std::string received;
    char buf[64];
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{20};

    while (received.size() < payload.size() && std::chrono::steady_clock::now() < deadline) {
        ssize_t n = ::read(master, buf, sizeof(buf));
        if (n > 0) {
            received.append(buf, static_cast<std::size_t>(n));
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        } else {
            break; // Unexpected error or EOF
        }
    }

    CHECK_EQ_L(received, payload, "Master Recieved Exact Written Bytes");

    ::close(master);
}

// 2. 
void test_port_read(){
    kit::current_test = __func__;

    int master = -1;
    int slave = -1;
    char path[64];
    int rc = ::openpty(&master, &slave, path, nullptr, nullptr);
    CHECK_EQ_L(rc, 0, "Openpty is valid");
    if (rc != 0) {
        return;
    }
    int flags = ::fcntl(master, F_GETFL, 0);
    ::fcntl(master, F_SETFL, flags | O_NONBLOCK);

    SerialPort port(std::chrono::milliseconds{10}, path);
    ::close(slave);

    // First read comes back empty
    std::optional<std::string> bytes_read = port.read();
    check_bytes_read(bytes_read, 0, "", "First Empty Read");

    // Write to the port
    std::string bytes_written = "ping";
    ssize_t w = ::write(master, bytes_written.data(), bytes_written.size());
    CHECK_EQ_L(static_cast<std::size_t>(w), bytes_written.size(), "Master write bytes size matches");
    if (w < 0) {
        std::fprintf(stderr, "write(master) failed: %s (errno=%d)\n", std::strerror(errno), errno);
        return;
    }

    // Second read comes back 
    bytes_read = port.read();
    check_bytes_read(bytes_read, bytes_written.size(), bytes_written, "Second Read With Bytes");

    // Third read comes back empty
    bytes_read = port.read();
    check_bytes_read(bytes_read, 0, "", "Third Empty Read");

    ::close(master);
}





int main() {

    test_port_write(); // 1
    test_port_read(); // 2


    return kit::finish();
}