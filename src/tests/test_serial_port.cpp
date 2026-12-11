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
void check_bytes_read(std::optional<std::string> bytes_read, std::size_t expected_size, std::optional<std::string> expected_string, std::string label){
    if (!expected_string){
        CHECK_EQ_L(bytes_read.has_value(), false, label + ". Nullopt Bytes Read Expected");
        return;
    }

    CHECK_EQ_L(bytes_read.has_value(), true, label + ". Bytes Expect a Value");
    if (bytes_read) {
        CHECK_EQ_L(bytes_read->size(), expected_size, label + ". Bytes Read Size Matched Expected Size");
        CHECK_EQ_L(*bytes_read, *expected_string, label + ". Read Bytes Match Expected Bytes");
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
        if (port_read->size() == 0) break;
    }
    check_bytes_read(bytes_read, payload.size(), payload, "1000 Bytes Read Matches Payload");
    check_bytes_read(port.read(), 0, "", "Final Empty Read");
}


// Failure Tests:

// 7.
void test_port_starts_closed(){
    kit::current_test = __func__;

    SerialPort port(std::chrono::milliseconds{10}, "/dev/does-not-exist");
    CHECK_EQ_L(port.is_open(), false, "Port is Closed Before Read");
    std::optional<std::string> bytes_read = port.read();
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Read");
    CHECK_EQ_L(bytes_read.has_value(), false, "Invalid Path Port Error on Read");

    CHECK_EQ_L(port.is_open(), false, "Port is Closed Before Write");
    PortStatus port_status = port.write("Hello");
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Write");
    CHECK_EQ_E(port_status, PortStatus::error, "Nothing Written");

    bytes_read = port.read();
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Second Read");
    CHECK_EQ_L(bytes_read.has_value(), false, "Second Attempt: Invalid Path Port Error on Read");

    port_status = port.write("Hello There");
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Second Write");
    CHECK_EQ_E(port_status, PortStatus::error, "Second Attempt: Nothing Written");
}

// 8.
// Path is ordinary file, settings cannot be applied, call fails
void test_port_not_a_terminal(){
    kit::current_test = __func__;
    
    TempFile file;
    CHECK_EQ_L(file.path.empty(), false, "Temporary File Is Valid");
    if (file.path.empty()) return;

    SerialPort port(std::chrono::milliseconds{10}, file.path);
    
    int before = lowest_free_fd();
    for (int i = 0; i < 1000; i++){
        std::optional<std::string> bytes_read = port.read();
        CHECK_EQ_L(port.is_open(), false, "Port is Closed After Read");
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
            CHECK_EQ_L(port.is_open(), true, "Port is Closed After Write Timeout. Iteration: " + std::to_string(i));
            auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
            CHECK_EQ_L(elapsed_ms >= 10, true, "Timeout at least 10ms. Iteration: " + std::to_string(i));
            CHECK_EQ_L(elapsed_ms <= 100, true, "Timeout at most 100ms. Iteration: " + std::to_string(i));
            timeout = true;
            break;
        }
        if (port_status == PortStatus::error){
            CHECK_EQ_L(port.is_open(), false, "Port is Closed After Write Error. Iteration: " + std::to_string(i));
            port_error = true;
            break;
        }
        CHECK_EQ_L(port.is_open(), true, "Port is Open After Write. Iteration: " + std::to_string(i));
        CHECK_EQ_E(port_status, PortStatus::written, "Wrote to Port. Iteration: " + std::to_string(i));
    }
    CHECK_EQ_L(timeout, true, "Port Timed Out Before Loop Finished");
    CHECK_EQ_L(port_error, false, "Port Didn't Error Out When Writting");
    if (port_error || !port.is_open()){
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

// 10. 
void test_port_write_error(){
    kit::current_test = __func__;

    PtyPair pty;
    SerialPort port(std::chrono::milliseconds{10}, pty.path);

    check_bytes_read(port.read(), 0, "", "Empty First Read");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Empty Read");

    pty.close_slave();
    pty.close_master();

    CHECK_EQ_L(port.is_open(), true, "Port is Open Before Write");
    CHECK_EQ_E(port.write("Hello\n"), PortStatus::error, "Master Closed, Port Write Error");
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Write");

}

// 11. 
void test_port_read_after_gone(){
    kit::current_test = __func__;

    PtyPair pty;
    SerialPort port(std::chrono::milliseconds{10}, pty.path);
    check_bytes_read(port.read(), 0, "", "Empty First Read");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Empty Read");

    pty.close_slave();
    pty.close_master();

    check_bytes_read(port.read(), 0, "", "Second Read is Empty");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After Second Read");

    CHECK_EQ_E(port.write("Hello\n"), PortStatus::error, "Master Closed, Port Write Error");
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Write");
}

// Then Opening Again:

// 12.
void test_port_opens_again_on_write(){
    kit::current_test = __func__;

    PtyPair pty;
    const char* target = pty.path.c_str();
    const char* link = "/tmp/dummy_link.txt"; 
    ::unlink(link);
    CHECK_EQ_L(::symlink(target, link), 0, "First Symlink Success");

    SerialPort port(std::chrono::milliseconds{10}, std::string(link));
    check_bytes_read(port.read(), 0, "", "Empty First Read");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Empty Read");
    pty.close_slave();

    std::string payload = "\rHello\n";
    CHECK_EQ_E(port.write(payload), PortStatus::written, "First Write to Port Success");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Write");
    check_bytes_read(pty.board_receives(), payload.size(), payload, "First Write Bytes Match"); 
    
    pty.close_master();
    CHECK_EQ_E(port.write(payload), PortStatus::error, "Scond Write to Port Error");
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Second Write");

    PtyPair pty2;
    const char* second_target = pty2.path.c_str();
    ::unlink(link);
    CHECK_EQ_L(::symlink(second_target, link), 0, "Second Symlink Success");

    CHECK_EQ_E(port.write(payload), PortStatus::written, "Second Write to Port Success on New Symlink");
    pty2.close_slave();

    CHECK_EQ_L(port.is_open(), true, "Port is Open After Second Write");
    check_bytes_read(pty2.board_receives(), payload.size(), payload, "Second Write Bytes Match"); 

    ::unlink(link);
}

// 13. 
void test_port_opens_again_on_read(){
    kit::current_test = __func__;

    PtyPair pty;
    const char* target = pty.path.c_str();
    const char* link = "/tmp/dummy_link.txt"; 
    ::unlink(link);
    CHECK_EQ_L(::symlink(target, link), 0, "First Symlink Success");

    SerialPort port(std::chrono::milliseconds{10}, std::string(link));
    check_bytes_read(port.read(), 0, "", "Empty First Read");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Empty Read");
    pty.close_slave();

    std::string payload = "\rHello\n";
    CHECK_EQ_E(port.write(payload), PortStatus::written, "First Write to Port Success");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Write");
    check_bytes_read(pty.board_receives(), payload.size(), payload, "First Write Bytes Match"); 
    
    pty.close_master();
    CHECK_EQ_E(port.write(payload), PortStatus::error, "Scond Write to Port Error");
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Second Write");

    PtyPair pty2;
    const char* second_target = pty2.path.c_str();
    ::unlink(link);
    CHECK_EQ_L(::symlink(second_target, link), 0, "Second Symlink Success");

    check_bytes_read(port.read(), 0, "", "First Read Success on Second Symlink");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Read on Second Symlink");
    pty2.close_slave();

    CHECK_EQ_L(pty2.board_sends(payload), true, "Board Sends Valid Payload");
    check_bytes_read(port.read(), payload.size(), payload, "Second Read Success on Second Symlink");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Second Read on Second Symlink");

    check_bytes_read(port.read(), 0, "", "Third Read Success on Second Symlink");

    ::unlink(link);
}

// 14.
void test_port_stays_closed(){
    kit::current_test = __func__;

    PtyPair pty;
    const char* target = pty.path.c_str();
    const char* link = "/tmp/dummy_link.txt"; 
    ::unlink(link);
    CHECK_EQ_L(::symlink(target, link), 0, "First Symlink Success");

    SerialPort port(std::chrono::milliseconds{10}, std::string(link));

    std::string payload = "\rHello\n";
    CHECK_EQ_E(port.write(payload), PortStatus::written, "First Write to Port Success");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Write");
    check_bytes_read(pty.board_receives(), payload.size(), payload, "First Write Bytes Match"); 
    pty.close_slave();

    pty.close_master();
    CHECK_EQ_E(port.write(payload), PortStatus::error, "Scond Write to Port Error");
    CHECK_EQ_L(port.is_open(), false, "Port is Closed After Second Write");
    
    ::unlink(link);

    int before = lowest_free_fd();
    for (int i = 0; i < 1000; i++){
        check_bytes_read(port.read(), 0, std::nullopt, "Nullopt Read After Unlink. Iteration: " + std::to_string(i));
        CHECK_EQ_L(port.is_open(), false, "Port Remains Closed. Iteration: " + std::to_string((i)));
        CHECK_EQ_E(port.write(payload), PortStatus::error, "Write to Port Error After Unlink. Iteration: " + std::to_string(i));
    }
    int after = lowest_free_fd();
    CHECK_EQ_L(before == after, true, "No More Open Files Than Before");

    PtyPair pty2;
    const char* second_target = pty2.path.c_str();
    ::unlink(link);
    CHECK_EQ_L(::symlink(second_target, link), 0, "Second Symlink Success");

    CHECK_EQ_E(port.write(payload), PortStatus::written, "First Write to Port Success on New Symlink");
    CHECK_EQ_L(port.is_open(), true, "Port is Open After First Write on New Symlink");
    check_bytes_read(pty2.board_receives(), payload.size(), payload, "First Write Bytes Match on New Symlink"); 

    ::unlink(link);
}

// 15.
void test_port_closes_on_destroy(){
    kit::current_test = __func__;

    PtyPair pty;
    int before = lowest_free_fd();

    {
        SerialPort port(std::chrono::milliseconds{10}, pty.path);
        check_bytes_read(port.read(), 0, "", "Empty First Read");
        CHECK_EQ_L(port.is_open(), true, "Port is Open after First Read");    
    } // port.~SerialPort() is called automatically here

    int after = lowest_free_fd();
    CHECK_EQ_L(before == after, true, "No More Open Files Than Before Port Was Created");
}

// 16.
void test_port_slow_reader(){
    kit::current_test = __func__;

    PtyPair pty;
    if (!pty.valid()){
        CHECK_EQ_L(false, true, "PtyPair is not valid");
        return;
    }

    SerialPort port(std::chrono::milliseconds{10}, pty.path);

    check_bytes_read(port.read(), 0, "", "First Empty Read");
    pty.close_slave();

    std::size_t count = 1000;
    std::string payload = make_byte_pattern(32);
    bool timeout = false;
    bool port_error = false;
    std::size_t success_count = 0;
    for (std::size_t i = 0; i < count; i++){
        PortStatus port_status = port.write(payload);
        if (port_status == PortStatus::timed_out){
            CHECK_EQ_L(port.is_open(), true, "Port is Closed After Write Timeout. Iteration: " + std::to_string(i));
            timeout = true;
            break;
        }
        if (port_status == PortStatus::error){
            CHECK_EQ_L(port.is_open(), false, "Port is Closed After Write Error. Iteration: " + std::to_string(i));
            port_error = true;
            break;
        }
        CHECK_EQ_L(port.is_open(), true, "Port is Open After Write. Iteration: " + std::to_string(i));
        CHECK_EQ_E(port_status, PortStatus::written, "Wrote to Port. Iteration: " + std::to_string(i));
        success_count++;
    }
    CHECK_EQ_L(timeout, true, "Port Timed Out");
    CHECK_EQ_L(port_error, false, "Port Didn't Error Out When Writting");
    if (port_error || !port.is_open()){
        return;
    }

    std::string second_payload = make_byte_pattern(40);
    std::string bytes = "";
    bool drained = false;
    std::atomic<bool> write_done{false};

    std::thread helper([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds{4});
        for (std::size_t j = 0; j < count; j++) {
            std::string bytes_read = pty.board_receives();
            bytes += bytes_read;
            if (bytes_read.size() == 0){
                if (write_done.load()) {
                    drained = true;
                    break;
                } else {
                    std::this_thread::sleep_for(std::chrono::microseconds{200});
                }
            }
        }
    });

    PortStatus port_status = port.write(second_payload);
    write_done.store(true);
    CHECK_EQ_E(port_status, PortStatus::written, "Port Write While Draining Concurrently");
    helper.join();
    CHECK_EQ_L(drained, true, "Completed Draining");

    std::string result;
    result.reserve(payload.size() * success_count);
    for (std::size_t i = 0; i < success_count; ++i) {
        result += payload;
    }
    result += second_payload;
    check_bytes_read(bytes, result.size(), result, "All Bytes Recieved Correctly");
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
    test_port_write_error(); // 10
    test_port_read_after_gone(); // 11
    test_port_opens_again_on_write(); // 12
    test_port_opens_again_on_read(); // 13 
    test_port_stays_closed(); // 14
    test_port_closes_on_destroy(); // 15
    test_port_slow_reader(); // 16


    return kit::finish();
}