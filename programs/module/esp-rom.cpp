// The ESP32 ROM loader's protocol: esp-rom.hpp says what this is and where it comes from.
#include "esp-rom.hpp"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <thread>
#include <unistd.h>

#ifdef __linux__
#include "../board/board.hpp"
#else
#include <IOKit/serial/ioss.h>
#endif

namespace coffee::esp {
namespace {

// The ROM's command numbers [esptool's serial protocol].
enum : uint8_t {
    FLASH_BEGIN = 0x02, FLASH_DATA = 0x03, FLASH_END = 0x04, SYNC = 0x08, WRITE_REG = 0x09, READ_REG = 0x0a,
    SPI_SET_PARAMS = 0x0b, SPI_ATTACH = 0x0d, READ_FLASH_SLOW = 0x0e, CHANGE_BAUDRATE = 0x0f, SPI_FLASH_MD5 = 0x13,
};
constexpr size_t STATUS_BYTES = 4;          // the ESP32 ROM ends each reply with 4 status bytes; 0 first is success
constexpr uint32_t WRITE_BLOCK = 0x400;     // the ROM's flash block, the stock flasher's too
constexpr uint32_t READ_BLOCK = 64;         // READ_FLASH_SLOW's most

// ESP32 registers [ESP32 technical reference; esptool's ESP32ROM].
constexpr uint32_t CHIP_MAGIC_ADDR = 0x40001000, ESP32_MAGIC = 0x00f01d83;
constexpr uint32_t EFUSE_BLK0 = 0x3ff5a000;
constexpr uint32_t UART0_CLKDIV = 0x3ff40014;
constexpr uint32_t APB_CTRL_DATE = 0x3ff6607c;
constexpr uint32_t SPI1 = 0x3ff42000, SPI_CMD = SPI1 + 0x00, SPI_USR = SPI1 + 0x1c,
                   SPI_USR2 = SPI1 + 0x24, SPI_MOSI_DLEN = SPI1 + 0x28, SPI_MISO_DLEN = SPI1 + 0x2c, SPI_W0 = SPI1 + 0x80;

void le32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); }
uint32_t get32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }

bool set_line_baud(int fd, int baud) {
#ifdef __linux__
    return coffee::set_baud(fd, baud);
#else
    speed_t s = speed_t(baud);
    return ioctl(fd, IOSSIOSPEED, &s) == 0;
#endif
}

}  // namespace

std::string hex(const Bytes& b, size_t most) {
    std::string s;
    char t[4];
    for (size_t i = 0; i < b.size() && i < most; ++i) { std::snprintf(t, sizeof t, "%02x", b[i]); s += t; }
    if (b.size() > most) s += "...";
    return s;
}

bool Rom::fail(const std::string& what) { error_ = what; return false; }

bool Rom::open(const std::string& line) {
    fd_ = ::open(line.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd_ < 0) return fail(line + ": " + std::strerror(errno));
    termios t{};
    if (tcgetattr(fd_, &t) != 0) return fail(line + ": not a serial line");
    cfmakeraw(&t);
    t.c_cflag |= CLOCAL | CREAD;
    t.c_cflag &= ~(CRTSCTS | CSTOPB | PARENB);
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    cfsetspeed(&t, B115200);
    if (tcsetattr(fd_, TCSANOW, &t) != 0) return fail(line + ": cannot be set raw at 115200");
    tcflush(fd_, TCIOFLUSH);
    return true;
}

Rom::~Rom() { if (fd_ >= 0) ::close(fd_); }

bool Rom::send(uint8_t op, const Bytes& data, uint32_t checksum) {
    Bytes p = {0x00, op, uint8_t(data.size()), uint8_t(data.size() >> 8)};
    le32(p, checksum);
    p.insert(p.end(), data.begin(), data.end());
    Bytes f = {0xc0};
    for (uint8_t b : p) {
        if (b == 0xc0) { f.push_back(0xdb); f.push_back(0xdc); }
        else if (b == 0xdb) { f.push_back(0xdb); f.push_back(0xdd); }
        else f.push_back(b);
    }
    f.push_back(0xc0);
    size_t done = 0;
    while (done < f.size()) {
        ssize_t n = ::write(fd_, f.data() + done, f.size() - done);
        if (n > 0) { done += size_t(n); continue; }
        if (n < 0 && errno != EAGAIN && errno != EINTR) return fail(std::string("write: ") + std::strerror(errno));
        pollfd pf{fd_, POLLOUT, 0};
        ::poll(&pf, 1, 100);
    }
    return true;
}

// One whole SLIP frame that is a reply, within `timeout_ms`.
bool Rom::receive(Reply& reply, int timeout_ms) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    Bytes frame;
    bool in = false, escape = false;
    size_t used = 0;
    for (;;) {
        while (used < pending_.size()) {
            uint8_t b = pending_[used++];
            if (!in) { if (b == 0xc0) { in = true; frame.clear(); } continue; }
            if (b == 0xc0) {
                if (frame.empty()) continue;            // two ends in a row: the second starts the frame
                pending_.erase(pending_.begin(), pending_.begin() + long(used));
                if (frame.size() < 8 || frame[0] != 0x01) return fail("a frame that is not a reply: " + hex(frame));
                reply.op = frame[1];
                const size_t n = frame[2] | frame[3] << 8;
                reply.value = get32(&frame[4]);
                if (frame.size() < 8 + n) return fail("a reply shorter than it says: " + hex(frame));
                reply.data.assign(frame.begin() + 8, frame.begin() + long(8 + n));
                return true;
            }
            if (escape) { frame.push_back(b == 0xdc ? 0xc0 : b == 0xdd ? 0xdb : b); escape = false; }
            else if (b == 0xdb) escape = true;
            else frame.push_back(b);
        }
        pending_.clear();
        used = 0;
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count();
        if (left <= 0) return fail("no reply within " + std::to_string(timeout_ms) + " ms");
        pollfd pf{fd_, POLLIN, 0};
        if (::poll(&pf, 1, int(left)) <= 0) continue;
        uint8_t buf[4096];
        ssize_t n = ::read(fd_, buf, sizeof buf);
        if (n > 0) pending_.insert(pending_.end(), buf, buf + n);
    }
}

bool Rom::command(uint8_t op, const Bytes& data, Reply& reply, int timeout_ms, uint32_t checksum) {
    if (!send(op, data, checksum)) return false;
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count();
        if (left <= 0 || !receive(reply, int(std::max<long long>(left, 1))))
            return fail("command 0x" + hex({op}) + ": " + (error_.empty() ? "no reply" : error_));
        if (reply.op != op) continue;                   // a late reply to an earlier command (SYNC sends several)
        if (reply.data.size() < STATUS_BYTES) return fail("command 0x" + hex({op}) + ": no status in " + hex(reply.data));
        const uint8_t status = reply.data[reply.data.size() - STATUS_BYTES];
        const uint8_t code = reply.data[reply.data.size() - STATUS_BYTES + 1];
        reply.data.resize(reply.data.size() - STATUS_BYTES);
        if (status != 0) return fail("command 0x" + hex({op}) + " failed, error 0x" + hex({code}));
        return true;
    }
}

bool Rom::sync() {
    Bytes d(36, 0x55);                                  // 07 07 12 20, then 32 times 55
    d[0] = 0x07; d[1] = 0x07; d[2] = 0x12; d[3] = 0x20;
    for (int i = 0; i < 10; ++i) {
        Reply r;
        if (command(SYNC, d, r, 300)) {
            // The ROM answers a SYNC up to eight times: the rest are read and dropped.
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            Reply extra;
            while (receive(extra, 50)) {}
            pending_.clear();
            error_.clear();
            return true;
        }
    }
    return fail("the chip did not answer SYNC: is it in download mode? (" + error_ + ")");
}

bool Rom::read_reg(uint32_t address, uint32_t& value) {
    Bytes d;
    le32(d, address);
    Reply r;
    if (!command(READ_REG, d, r, 1000)) return false;
    value = r.value;
    return true;
}

bool Rom::write_reg(uint32_t address, uint32_t value) {
    Bytes d;
    le32(d, address); le32(d, value); le32(d, 0xffffffff); le32(d, 0);
    Reply r;
    return command(WRITE_REG, d, r, 1000);
}

bool Rom::spi_attach() {
    Bytes d(8, 0);                                      // the default SPI pins, as the module's flash uses
    Reply r;
    return command(SPI_ATTACH, d, r, 3000);
}

// esptool's run_spiflash_command: one command byte to the flash through SPI1's user mode, up to 32 bits back.
bool Rom::flash_command(uint8_t cmd, int read_bits, uint32_t& value) {
    uint32_t usr = 0, usr2 = 0;
    if (!read_reg(SPI_USR, usr) || !read_reg(SPI_USR2, usr2)) return false;
    if (!write_reg(SPI_MOSI_DLEN, 0) || !write_reg(SPI_MISO_DLEN, read_bits > 0 ? uint32_t(read_bits - 1) : 0)) return false;
    const uint32_t user = (1u << 31) | (read_bits > 0 ? 1u << 28 : 0);   // SPI_USR_COMMAND, SPI_USR_MISO
    if (!write_reg(SPI_USR, user) || !write_reg(SPI_USR2, (7u << 28) | cmd) || !write_reg(SPI_W0, 0)) return false;
    if (!write_reg(SPI_CMD, 1u << 18)) return false;   // SPI_USR: go
    uint32_t c = 0;
    for (int i = 0; i < 10; ++i) {
        if (!read_reg(SPI_CMD, c)) return false;
        if ((c & (1u << 18)) == 0) break;
    }
    if (c & (1u << 18)) return fail("the flash command did not finish");
    if (!read_reg(SPI_W0, value)) return false;
    return write_reg(SPI_USR, usr) && write_reg(SPI_USR2, usr2);
}

bool Rom::identify(Chip& chip) {
    if (!read_reg(CHIP_MAGIC_ADDR, chip.magic)) return false;
    if (chip.magic != ESP32_MAGIC) return fail("not an ESP32: its magic word is 0x" + hex({uint8_t(chip.magic >> 24),
        uint8_t(chip.magic >> 16), uint8_t(chip.magic >> 8), uint8_t(chip.magic)}));
    for (int i = 0; i < 7; ++i)
        if (!read_reg(EFUSE_BLK0 + 4 * uint32_t(i), chip.efuse[i])) return false;
    const uint32_t w1 = chip.efuse[1], w2 = chip.efuse[2], w3 = chip.efuse[3], w4 = chip.efuse[4], w5 = chip.efuse[5];
    const uint8_t m[6] = {uint8_t(w2 >> 8), uint8_t(w2), uint8_t(w1 >> 24), uint8_t(w1 >> 16), uint8_t(w1 >> 8), uint8_t(w1)};
    char mac[18];
    std::snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    chip.mac = mac;
    // esptool's ESP32ROM.get_major_chip_version and get_pkg_version.
    uint32_t date = 0;
    if (!read_reg(APB_CTRL_DATE, date)) return false;
    const bool rev1 = (w3 >> 15) & 1, rev2 = (w5 >> 20) & 1, rev3 = (date >> 31) & 1;
    chip.revision = rev1 ? (rev2 ? (rev3 ? 3 : 2) : 1) : 0;
    chip.package = int(((w3 >> 9) & 7) | (((w3 >> 2) & 1) << 3));
    chip.xpd_sdio_force = (w4 >> 16) & 1;
    chip.xpd_sdio_reg = (w4 >> 14) & 1;
    chip.xpd_sdio_tieh = (w4 >> 15) & 1;
    uint32_t div = 0;
    if (!read_reg(UART0_CLKDIV, div)) return false;
    // The ROM sets its divider from the crystal it found: the estimate is near 26 or 40, and is said as that one.
    const double estimate = 115200.0 * double(div & 0xfffff) / 1e6;
    chip.crystal_mhz = estimate > 33 ? 40 : 26;
    if (!spi_attach()) return false;
    if (!flash_command(0x9f, 24, chip.flash_id)) return false;   // RDID
    const uint8_t capacity = uint8_t(chip.flash_id >> 16);
    chip.flash_bytes = capacity >= 0x10 && capacity <= 0x1a ? 1u << capacity : 0;
    if (chip.flash_bytes == 0) return fail("the flash's capacity byte is not one known: id 0x" + std::to_string(chip.flash_id));
    // The ROM's flash parameters, as esptool sets them before any read or write.
    Bytes d;
    le32(d, 0); le32(d, chip.flash_bytes); le32(d, 64 * 1024); le32(d, 4096); le32(d, 256); le32(d, 0xffff);
    Reply r;
    return command(SPI_SET_PARAMS, d, r, 1000);
}

bool Rom::change_baud(int baud) {
    Bytes d;
    le32(d, uint32_t(baud)); le32(d, 0);               // 0: the ROM's own rate is the one it runs at
    Reply r;
    if (!command(CHANGE_BAUDRATE, d, r, 1000)) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (!set_line_baud(fd_, baud)) return fail("this end refuses " + std::to_string(baud) + " baud");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    tcflush(fd_, TCIFLUSH);
    pending_.clear();
    return sync();                                       // proves the new rate both ways
}

bool Rom::read_flash(uint32_t address, uint32_t size, Bytes& out, const std::function<void(uint32_t)>& progress) {
    out.clear();
    out.reserve(size);
    for (uint32_t done = 0; done < size;) {
        const uint32_t n = std::min(READ_BLOCK, size - done);
        Bytes d;
        le32(d, address + done); le32(d, n);
        Reply r;
        bool ok = false;
        for (int attempt = 0; attempt < 3 && !ok; ++attempt) ok = command(READ_FLASH_SLOW, d, r, 2000);
        if (!ok) return fail("reading 0x" + std::to_string(address + done) + ": " + error_);
        if (r.data.size() < n) return fail("a read of " + std::to_string(n) + " bytes gave " + std::to_string(r.data.size()));
        out.insert(out.end(), r.data.begin(), r.data.begin() + n);
        done += n;
        if (progress && (done % 0x10000 == 0 || done == size)) progress(done);
    }
    return true;
}

bool Rom::write_flash(uint32_t address, const Bytes& data, const std::function<void(uint32_t)>& progress) {
    if (address % 4096) return fail("a write must start on a 4 KiB sector");
    const uint32_t blocks = uint32_t((data.size() + WRITE_BLOCK - 1) / WRITE_BLOCK);
    const uint32_t erase = (uint32_t(data.size()) + 4095) / 4096 * 4096;
    Bytes d;
    le32(d, erase); le32(d, blocks); le32(d, WRITE_BLOCK); le32(d, address);
    Reply r;
    // The ROM erases all of it before it answers: about 30 s for a 4 MB chip, so a margin.
    if (!command(FLASH_BEGIN, d, r, 30000 + int(erase / 4096) * 40)) return false;
    for (uint32_t seq = 0; seq < blocks; ++seq) {
        Bytes block(data.begin() + long(seq * WRITE_BLOCK),
                    data.begin() + long(std::min<size_t>(data.size(), size_t(seq + 1) * WRITE_BLOCK)));
        block.resize(WRITE_BLOCK, 0xff);
        uint8_t sum = 0xef;
        for (uint8_t b : block) sum ^= b;
        Bytes p;
        le32(p, WRITE_BLOCK); le32(p, seq); le32(p, 0); le32(p, 0);
        p.insert(p.end(), block.begin(), block.end());
        bool ok = false;
        for (int attempt = 0; attempt < 3 && !ok; ++attempt) ok = command(FLASH_DATA, p, r, 5000, sum);
        if (!ok) return fail("block " + std::to_string(seq) + ": " + error_);
        if (progress && ((seq + 1) % 64 == 0 || seq + 1 == blocks)) progress(std::min<uint32_t>((seq + 1) * WRITE_BLOCK, uint32_t(data.size())));
    }
    return true;   // no FLASH_END: the chip stays in the loader for the check, then is reset by its line
}

bool Rom::flash_md5(uint32_t address, uint32_t size, std::string& out) {
    Bytes d;
    le32(d, address); le32(d, size); le32(d, 0); le32(d, 0);
    Reply r;
    // The ROM hashes about 1 MB in 8 s: a margin on that.
    if (!command(SPI_FLASH_MD5, d, r, 10000 + int(size / 1024) * 20)) return false;
    if (r.data.size() < 32) return fail("an MD5 reply of " + std::to_string(r.data.size()) + " bytes");
    out.assign(r.data.begin(), r.data.begin() + 32);
    return true;
}

// MD5 [RFC 1321], for comparing what was read or written with the chip's own digest.
std::string md5_hex(const Bytes& input) {
    static const uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8,
        0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340,
        0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87,
        0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
        0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039,
        0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92,
        0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb,
        0xeb86d391};
    static const int S[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20,
                              5, 9, 14, 20, 5, 9, 14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                              6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
    Bytes m = input;
    const uint64_t bits = uint64_t(input.size()) * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 0; i < 8; ++i) m.push_back(uint8_t(bits >> (8 * i)));
    uint32_t a0 = 0x67452301, b0 = 0xefcdab89, c0 = 0x98badcfe, d0 = 0x10325476;
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[16];
        for (int i = 0; i < 16; ++i) w[i] = get32(&m[off + 4 * size_t(i)]);
        uint32_t a = a0, b = b0, c = c0, d = d0;
        for (int i = 0; i < 64; ++i) {
            uint32_t f;
            int g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) % 16; }
            else { f = c ^ (b | ~d); g = (7 * i) % 16; }
            f += a + K[i] + w[g];
            a = d; d = c; c = b;
            b += (f << S[i]) | (f >> (32 - S[i]));
        }
        a0 += a; b0 += b; c0 += c; d0 += d;
    }
    Bytes out;
    for (uint32_t v : {a0, b0, c0, d0}) le32(out, v);
    return hex(out, 16);
}

}  // namespace coffee::esp
