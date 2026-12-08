// The ESP32's ROM loader, as the radio module answers it in download mode: SLIP frames over a serial line, and the
// commands to identify the chip, read and write its SPI flash and check it by MD5. Espressif's published protocol
// (esptool's "Serial Protocol" document), the ROM's own subset: no stub is loaded, so the module's ROM, which no
// write can change, does all of it. Plain POSIX, so the same code runs on the grinder and on a Mac against a bench
// board. The stock flashes the module the same way, with Espressif's serial flasher (the decompiled stock's notes/radio-module.md, 5).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace coffee::esp {

using Bytes = std::vector<uint8_t>;

// What the chip says of itself, read from its eFuses and registers [Espressif's ESP32 technical reference].
struct Chip {
    uint32_t magic = 0;        // the word at 0x40001000: 0x00f01d83 on an ESP32
    uint32_t efuse[7] = {};    // eFuse block 0, words 0..6
    std::string mac;           // the factory MAC, from words 1 and 2
    int revision = -1;         // major chip revision, 0..3
    int package = -1;          // the package version, from word 3
    bool xpd_sdio_force = false, xpd_sdio_reg = false, xpd_sdio_tieh = false;   // word 4: the SDIO pins' supply fuses
    double crystal_mhz = 0;    // from the ROM's UART0 divider at 115200
    uint32_t flash_id = 0;     // the SPI flash's JEDEC id, maker in the low byte
    uint32_t flash_bytes = 0;  // 1 << the id's capacity byte
};

// One serial line, opened raw at 115200, to a chip already in download mode.
class Rom {
public:
    // `line`: a /dev/tty... path. False and `error` set when it cannot be opened or set.
    bool open(const std::string& line);
    ~Rom();
    const std::string& error() const { return error_; }
    int fd() const { return fd_; }

    bool sync();                                        // up to 10 tries of the SYNC command
    bool identify(Chip& chip);                          // also attaches the SPI flash, as everything after it needs
    bool change_baud(int baud);                         // the chip first, then this end
    // Reads `size` bytes from `address`, 64 at a time (READ_FLASH_SLOW, the ROM's own); `progress` gets bytes done.
    bool read_flash(uint32_t address, uint32_t size, Bytes& out, const std::function<void(uint32_t)>& progress = {});
    // Erases and writes `data` at `address` (4 KiB-aligned), 1 KiB blocks, as the stock's flasher does.
    bool write_flash(uint32_t address, const Bytes& data, const std::function<void(uint32_t)>& progress = {});
    // The chip's MD5 of `size` bytes at `address`, as 32 hex digits.
    bool flash_md5(uint32_t address, uint32_t size, std::string& hex);

private:
    struct Reply { uint8_t op = 0; uint32_t value = 0; Bytes data; };
    bool command(uint8_t op, const Bytes& data, Reply& reply, int timeout_ms, uint32_t checksum = 0);
    bool send(uint8_t op, const Bytes& data, uint32_t checksum);
    bool receive(Reply& reply, int timeout_ms);
    bool read_reg(uint32_t address, uint32_t& value);
    bool write_reg(uint32_t address, uint32_t value);
    bool spi_attach();
    bool flash_command(uint8_t command, int read_bits, uint32_t& value);
    bool fail(const std::string& what);

    int fd_ = -1;
    std::string error_;
    Bytes pending_;   // bytes read past the last frame
};

std::string md5_hex(const Bytes& data);   // the same digest on this side
std::string hex(const Bytes& b, size_t most = 64);

}  // namespace coffee::esp
