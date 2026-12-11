#include <string>
#include <optional>
#include <cerrno>
#include <cstdlib>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <util.h>
#include <fcntl.h>
#include <unistd.h>

#include "check.hpp"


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