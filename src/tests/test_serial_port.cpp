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


struct PtyPair{
    int slave = -1;
    int master = -1;
    std::string path;

    PtyPair(){
        char buf[64];
        int rc = ::openpty(&master, &slave, buf, nullptr, nullptr);
        CHECK_EQ_L(rc, 0, "Openpty is valid");
        if (rc == 0){
            path = buf;
            int flags = ::fcntl(master, F_GETFL, 0);
            ::fcntl(master, F_SETFL, flags | O_NONBLOCK);
        } else {
            std::fprintf(stderr, "openpty() failed: %s (errno=%d)\n", std::strerror(errno), errno);
        }
    }

    void close_slave(){
        if (slave >= 0) {
            ::close(slave);
            slave = -1;
        }
    }

    void close_master() {
        if (master >= 0) {
            ::close(master);
            master = -1;
        }
    }

    bool valid() const { return slave >= 0 && master >= 0; }


    std::string board_receives(){
        char buf[512];
        ssize_t n = ::read(master, buf, sizeof(buf));
        if (n > 0) {
            return std::string(buf, static_cast<std::size_t>(n));
        }
        if ((n == -1 && errno == EAGAIN) || n == 0) {
            return "";
        }
        std::fprintf(stderr, "read(master) failed: %s (errno=%d)\n", std::strerror(errno), errno);
        return "";
    }

    bool board_sends(std::string_view bytes){
        ssize_t w = ::write(master, bytes.data(), bytes.size());
        CHECK_EQ_L(static_cast<std::size_t>(w), bytes.size(), "Master write bytes size matches");
        if (w < 0) {
            std::fprintf(stderr, "write(master) failed: %s (errno=%d)\n", std::strerror(errno), errno);
            return false;
        }
        if (static_cast<std::size_t>(w) != bytes.size()){
            std::fprintf(stderr, "write(master) failed, bytes expected don't match: %zu (expected=%zu)\n", static_cast<std::size_t>(w), bytes.size());
            return false;
        }
        return true;
    }

    // close in the destructor, each end only if still open
    ~PtyPair() {
        if (slave >= 0) close_slave();
        if (master >= 0) close_master();
    }  

    // a descriptor has one owner: copying is refused
    PtyPair(const PtyPair&)            = delete;
    PtyPair& operator=(const PtyPair&) = delete;

    // moving hands the descriptors over and leaves the source empty,
    // so the source's destructor closes nothing
    PtyPair(PtyPair&& other) noexcept
        : slave(other.slave), master(other.master), path(std::move(other.path)) {
            other.slave  = -1;
            other.master = -1;

    }
    PtyPair& operator=(PtyPair&&) = delete;

};


//
void check_bytes_read(std::optional<std::string> bytes_read, std::size_t expected_size, std::string expected_string, std::string label){
    CHECK_EQ_L(bytes_read.has_value(), true, label + ". Bytes Expect a Value");
    if (bytes_read) {
        CHECK_EQ_L(bytes_read->size(), expected_size, label + ". Bytes Read Size Matched Expected Size");
        CHECK_EQ_L(*bytes_read, expected_string, label + ". Read Bytes Match Expected Bytes");
    }
}


// 1. a write answers written and the other end holds the same bytes.
void test_port_write(){
    kit::current_test = __func__;

    PtyPair pty;
    if (!pty.valid()){
        CHECK_EQ_L(false, true, "PtyPair is not valid");
        return;
    }

    SerialPort port(std::chrono::milliseconds{10}, pty.path);
    pty.close_slave();

    // Write data from SerialPort (host -> board)
    std::string payload = "ping";
    PortStatus port_status = port.write(payload);
    CHECK_EQ_E(port_status, PortStatus::written, "First Bytes Written");
    CHECK_EQ_L(pty.board_receives(), payload, "Master Received Exact Written Bytes");
}

// 2. bytes from the other end come back from one read, unchanged. Bytes are delivered once: the next read is empty.
void test_port_read(){
    kit::current_test = __func__;

    PtyPair pty;
    if (!pty.valid()){
        CHECK_EQ_L(false, true, "PtyPair is not valid");
        return;
    }

    SerialPort port(std::chrono::milliseconds{10}, pty.path);
    pty.close_slave();

    // First read comes back empty
    std::optional<std::string> bytes_read = port.read();
    check_bytes_read(bytes_read, 0, "", "First Empty Read");

    // Write to the port
    std::string bytes_written = "ping";
    bool pty_write = pty.board_sends(bytes_written);
    CHECK_EQ_L(pty_write, true, "Bytes Written to Pty");

    // Second read comes back 
    bytes_read = port.read();
    check_bytes_read(bytes_read, bytes_written.size(), bytes_written, "Second Read With Bytes");

    // Third read comes back empty
    bytes_read = port.read();
    check_bytes_read(bytes_read, 0, "", "Third Empty Read");
}


// 3. read on an idle line answers empty string, returns within 5ms
void test_port_nothing_arrived(){
    kit::current_test = __func__;

    PtyPair pty;
    if (!pty.valid()){
        CHECK_EQ_L(false, true, "PtyPair is not valid");
        return;
    }

    SerialPort port(std::chrono::milliseconds{10}, pty.path);
    pty.close_slave();

    // First read comes back empty
    std::optional<std::string> bytes_read = port.read();
    check_bytes_read(bytes_read, 0, "", "First Empty Read");

    // Second read is still empty
    const auto start = std::chrono::steady_clock::now(); 
    bytes_read = port.read();
    const auto end = std::chrono::steady_clock::now();
    CHECK_EQ_L(end - start < std::chrono::milliseconds{5}, true, "Read Took Less Than 5ms");
    check_bytes_read(bytes_read, 0, "", "Second Empty Read");
}

// 4. a newline and a carriage return with a byte after each, so a translation moves the rest
void test_port_raw(){
    kit::current_test = __func__;

    PtyPair pty;
    if (!pty.valid()){
        CHECK_EQ_L(false, true, "PtyPair is not valid");
        return;
    }

    SerialPort port(std::chrono::milliseconds{10}, pty.path);
    pty.close_slave();

    // Write data from SerialPort (host -> board)
    std::string payload = "a\nb\rc";
    PortStatus port_status = port.write(payload);
    CHECK_EQ_E(port_status, PortStatus::written, "First Bytes Written");
    CHECK_EQ_L(pty.board_receives(), payload, "Master Received Exact Written Bytes");

    // Write to the port
    bool pty_write = pty.board_sends(payload);
    CHECK_EQ_L(pty_write, true, "Bytes Written to Pty");
    CHECK_EQ_L(pty.board_receives(), std::string(""), "Master doesn't echo");

    // Bytes read from port
    std::optional<std::string> bytes_read = port.read();
    check_bytes_read(bytes_read, payload.size(), payload, "First Read With Bytes");
}

int main() {

    test_port_write(); // 1
    test_port_read(); // 2
    test_port_nothing_arrived(); // 3
    test_port_raw(); // 4

    return kit::finish();
}