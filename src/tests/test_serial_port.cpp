#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <util.h>
#include <unistd.h>
#include <fcntl.h>


#include "src/tests/check.hpp"
#include "src/serial_port.hpp"

//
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
struct TempFile {
    std::string path;
    TempFile() {
        char name[] = "/tmp/dummy-XXXXXX";       // the X's are replaced in place
        int fd = ::mkstemp(name);                 // creates and opens it
        if (fd >= 0) { path = name; ::close(fd); }   // keep the path, drop the descriptor
    }
    ~TempFile() { if (!path.empty()) ::unlink(path.c_str()); }   // remove the name
    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;
};

//
std::string make_byte_pattern(std::size_t size) {
    std::string data(size, '\0');
    for (std::size_t i = 0; i < size; ++i) {
        data[i] = static_cast<char>(static_cast<std::uint8_t>(i % 251));
    }
    return data;
}

//
int lowest_free_fd() {
    int fd = ::open("/dev/null", O_RDONLY);
    ::close(fd);
    return fd;
}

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

// 5. 
void test_port_old_bytes(){
    kit::current_test = __func__;

    PtyPair pty;
    if (!pty.valid()){
        CHECK_EQ_L(false, true, "PtyPair is not valid");
        return;
    }

    SerialPort port(std::chrono::milliseconds{10}, pty.path);

    // whole frame and the first half of the next is the real shape of a reopen mid-stream
    // on the Mac the half line survives the switch to raw, 
    // and the port hands over everything with no flush 
    std::string payload = "{\"L\":0,\"R\":0}\n{\"L\":0,";
    bool pty_write = pty.board_sends(payload);
    CHECK_EQ_L(pty_write, true, "Bytes Written to Pty");

    std::optional<std::string> bytes_read = port.read();
    check_bytes_read(bytes_read, payload.size(), payload, "First Read With Bytes");

    bytes_read = port.read();
    check_bytes_read(bytes_read, 0, "", "Second Empty Read");

    pty.close_slave();
}

// 6.
void test_port_many_bytes(){
    kit::current_test = __func__;

    PtyPair pty;
    if (!pty.valid()){
        CHECK_EQ_L(false, true, "PtyPair is not valid");
        return;
    }

    SerialPort port(std::chrono::milliseconds{10}, pty.path);

    check_bytes_read(port.read(), 0, "", "First Empty Read");
    pty.close_slave();

    std::size_t size = 1000;
    std::string payload = make_byte_pattern(size);
    bool pty_write = pty.board_sends(payload); 
    CHECK_EQ_L(pty_write, true, "Bytes Written to Pty");
    if (!pty_write){
        return;
    }
    
    std::string bytes_read = "";
    for (int i = 0; i < 20; i ++){
        std::optional<std::string> port_read = port.read();
        if (!port_read){
            CHECK_EQ_L(port_read.has_value(), true, "Port Read Succeeds at iteration: " + std::to_string(i));
            break;
        }
        bytes_read += *port_read;
        std::fprintf(stderr, "Bytes Read: %zu. Iteration: %d\n", port_read->size(), i);
        if (port_read->size() == 0) break;
    }
    check_bytes_read(bytes_read, payload.size(), payload, "1000 Bytes Read Matches Payload");
    check_bytes_read(port.read(), 0, "", "Final Empty Read");
}

// 7.
void test_port_starts_closed(){
    kit::current_test = __func__;

    SerialPort port(std::chrono::milliseconds{10}, "/dev/does-not-exist");
    std::optional<std::string> bytes_read = port.read();
    CHECK_EQ_L(bytes_read.has_value(), false, "Invalid Path Port Error on Read");

    PortStatus port_status = port.write("Hello");
    CHECK_EQ_E(port_status, PortStatus::error, "Nothing Written");

    bytes_read = port.read();
    CHECK_EQ_L(bytes_read.has_value(), false, "Second Attempt: Invalid Path Port Error on Read");

    port_status = port.write("Hello There");
    CHECK_EQ_E(port_status, PortStatus::error, "Second Attempt: Nothing Written");
}

// 8. 
void test_port_not_a_terminal(){
    kit::current_test = __func__;
    
    TempFile file;
    CHECK_EQ_L(file.path.empty(), false, "Temporary File Is Valid");
    if (file.path.empty()) return;

    SerialPort port(std::chrono::milliseconds{10}, file.path);

    int before = lowest_free_fd();
    for (int i = 0; i < 1000; i++){
        std::optional<std::string> bytes_read = port.read();
        CHECK_EQ_L(bytes_read.has_value(), false, "Port Error on Read");
        PortStatus port_status = port.write("Hello");
        CHECK_EQ_E(port_status, PortStatus::error, "Port Error on Write");
    }
    int after = lowest_free_fd();
    CHECK_EQ_L(after, before, "No Descriptors Leaked Over 1000 Calls");
}

// 9.
void test_port_write_timeout(){
    kit::current_test = __func__;

    PtyPair pty;
    if (!pty.valid()){
        CHECK_EQ_L(false, true, "PtyPair is not valid");
        return;
    }

    SerialPort port(std::chrono::milliseconds{10}, pty.path);

    check_bytes_read(port.read(), 0, "", "First Empty Read");
    pty.close_slave();

    std::string payload = make_byte_pattern(32);
    bool timeout = false;
    bool port_error = false;
    for (int i = 0; i < 200; i++){
        auto start = std::chrono::steady_clock::now();
        PortStatus port_status = port.write(payload);
        auto end = std::chrono::steady_clock::now();
        if (port_status == PortStatus::timed_out){
            auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
            CHECK_EQ_L(elapsed_ms >= 10, true, "Timeout at least 10ms");
            CHECK_EQ_L(elapsed_ms <= 100, true, "Timeout at most 100ms");
            std::fprintf(stderr, "Timeout Duration: %jd. Iteration: %d\n", static_cast<std::intmax_t>(elapsed_ms), i);
            timeout = true;
            break;
        }
        if (port_status == PortStatus::error){
            port_error = true;
            break;
        }
        CHECK_EQ_E(port_status, PortStatus::written, "Wrote to Port");
    }
    CHECK_EQ_L(timeout, true, "Port Timed Out Before Loop Finished");
    CHECK_EQ_L(port_error, false, "Port Didn't Error Out When Writting");
    if (port_error){
        return;
    }

    bool drained = false;
    for (int j = 0; j < 1000; j++) {
        std::string bytes = pty.board_receives();
        if (bytes.size() == 0){
            drained = true;
        }
    }
    CHECK_EQ_L(drained, true, "Completed Draining");

    payload = "{Frame}\n";
    PortStatus port_status = port.write(payload);
    CHECK_EQ_E(port_status, PortStatus::written, "Bytes Written After Drainage");
    std::string bytes = pty.board_receives();
    check_bytes_read(bytes, payload.size(), payload, "Bytes Arrived Whole");
}



int main() {

    test_port_write(); // 1
    test_port_read(); // 2
    test_port_nothing_arrived(); // 3
    test_port_raw(); // 4
    test_port_old_bytes(); // 5
    test_port_many_bytes(); // 6
    test_port_starts_closed(); // 7
    test_port_not_a_terminal(); // 8
    test_port_write_timeout(); // 9

    return kit::finish();
}