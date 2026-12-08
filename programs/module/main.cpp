// coffee-module: the radio module's flash, read and written from the grinder itself, with no network: what makes a
// new module firmware safe to try, since the module is the grinder's only Wi-Fi.
//
//   coffee-module [--bench PORT] [--baud N] [--dry-run] identify
//   coffee-module [--bench PORT] [--baud N] [--dry-run] backup FILE      the whole flash into FILE, checked by MD5
//   coffee-module [--bench PORT] [--baud N] [--dry-run] write FILE ADDRESS   FILE written at ADDRESS, checked by MD5
//   coffee-module [--bench PORT] run                                     the module reset into its own firmware
//
// The module is an ESP32 (the hardware map, "The radio module"): held in its ROM's download mode by the boot line
// PD11 low through a pulse of the reset line PD12, as the stock's EspFlashDriver::enableBootMode does, and spoken to on
// USART3 (ttySTM5, found by its device 4000f000.serial) [dt] [firmware]. Its ROM cannot be written, so whatever is in
// its flash, this can always put back what a backup holds. A full backup restored is `write FILE 0`.
// --bench PORT: a development board on a USB serial line instead, put in download mode by its DTR and RTS lines as
// esptool does, for trying this on a Mac. --baud N: the rate after the first sync (default 921600; 115200 keeps it).
// --dry-run: says what it would do and touches neither line.
// Every step is bounded: the ROM's replies by their own time-outs, the whole by the size of the flash.
// Exit: 0 done, 1 failed, 2 usage.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>

#include "esp-rom.hpp"
#ifdef __linux__
#include "../board/board.hpp"
#endif

using namespace coffee::esp;
using std::chrono::milliseconds;
using std::this_thread::sleep_for;

namespace {

struct Options {
    std::string bench;      // a bench board's port, or empty for the grinder's module
    int baud = 921600;
    bool dry_run = false;
};

int fail(const std::string& what) { std::cerr << "coffee-module: " << what << "\n"; return 1; }

// The two lines, boot and reset, as the grinder has them (GPIOD 11 and 12) or as a bench board's DTR and RTS.
class Lines {
public:
    explicit Lines(const Options& o) : o_(o) {}

    // The serial line the ROM speaks on.
    std::string port() const {
        if (!o_.bench.empty()) return o_.bench;
#ifdef __linux__
        if (const auto entry = coffee::by_parent("/sys/class/tty", "ttySTM", "4000f000.serial"))
            return "/dev/" + entry->substr(entry->rfind('/') + 1);
#endif
        return "";
    }

    // Download mode: boot low through a reset pulse, then boot released [the stock's enableBootMode; esptool's
    // classic reset].
    std::string download(int fd) {
        if (!o_.bench.empty()) {
            set(fd, false, true); sleep_for(milliseconds(100));   // EN low
            set(fd, true, false); sleep_for(milliseconds(50));    // IO0 low, EN high
            set(fd, false, false);
            return "";
        }
        return grinder(0);
    }

    // The module's own firmware: boot high through a reset pulse [the stock's S50esp].
    std::string run(int fd) {
        if (!o_.bench.empty()) {
            set(fd, false, true); sleep_for(milliseconds(100));
            set(fd, false, false);
            return "";
        }
        return grinder(1);
    }

private:
    // DTR and RTS asserted or not; on the usual board RTS pulls EN low and DTR pulls IO0 low.
    static void set(int fd, bool dtr, bool rts) {
        int bits = TIOCM_DTR;
        ioctl(fd, dtr ? TIOCMBIS : TIOCMBIC, &bits);
        bits = TIOCM_RTS;
        ioctl(fd, rts ? TIOCMBIS : TIOCMBIC, &bits);
    }

    std::string grinder(int boot) {
#ifdef __linux__
        const auto chip = coffee::gpio_chip("GPIOD");
        if (!chip) return "no gpiochip labelled GPIOD";
        std::string e = coffee::set_gpio_line(*chip, 11, boot, "coffee-module");
        if (e.empty()) e = coffee::set_gpio_line(*chip, 12, 0, "coffee-module");
        sleep_for(milliseconds(50));
        if (e.empty()) e = coffee::set_gpio_line(*chip, 12, 1, "coffee-module");
        sleep_for(milliseconds(50));
        if (e.empty() && boot == 0) e = coffee::set_gpio_line(*chip, 11, 1, "coffee-module");
        return e;
#else
        (void)boot;
        return "the grinder's lines exist only on the grinder: use --bench PORT here";
#endif
    }

    const Options& o_;
};

void progress(const char* what, uint32_t done, uint32_t total) {
    std::fprintf(stderr, "\r%s %u of %u KiB", what, done / 1024, total / 1024);
    if (done == total) std::fprintf(stderr, "\n");
}

bool read_file(const std::string& path, Bytes& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

// Download mode, a sync, the chip identified and the rate raised: what every flash command starts with.
int connect(Lines& lines, Rom& rom, Chip& chip, const Options& o) {
    const std::string e = lines.download(rom.fd());
    if (!e.empty()) return fail(e);
    sleep_for(milliseconds(100));
    if (!rom.sync()) return fail(rom.error());
    if (!rom.identify(chip)) return fail(rom.error());
    std::printf("chip        ESP32, revision v%d, package %d, crystal %.0f MHz\n", chip.revision, chip.package, chip.crystal_mhz);
    std::printf("mac         %s\n", chip.mac.c_str());
    std::printf("sdio fuses  XPD_SDIO_FORCE %d, XPD_SDIO_REG %d, XPD_SDIO_TIEH %d\n", chip.xpd_sdio_force, chip.xpd_sdio_reg, chip.xpd_sdio_tieh);
    std::printf("flash       id 0x%06x, %u MiB\n", chip.flash_id, chip.flash_bytes >> 20);
    std::printf("efuse blk0 ");
    for (uint32_t w : chip.efuse) std::printf(" %08x", w);
    std::printf("\n");
    if (o.baud != 115200 && !rom.change_baud(o.baud)) return fail(rom.error());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    int i = 1;
    for (; i < argc && std::strncmp(argv[i], "--", 2) == 0; ++i) {
        const std::string a = argv[i];
        if (a == "--dry-run") o.dry_run = true;
        else if (a == "--bench" && i + 1 < argc) o.bench = argv[++i];
        else if (a == "--baud" && i + 1 < argc) o.baud = std::atoi(argv[++i]);
        else { std::cerr << "coffee-module: unknown option " << a << "\n"; return 2; }
    }
    if (i >= argc) { std::cerr << "usage: coffee-module [--bench PORT] [--baud N] [--dry-run] identify | backup FILE | write FILE ADDRESS | run\n"; return 2; }
    const std::string what = argv[i++];
    std::string file;
    uint32_t address = 0;
    if (what == "backup" || what == "write") {
        if (i >= argc) { std::cerr << "coffee-module: " << what << " needs a file\n"; return 2; }
        file = argv[i++];
    }
    if (what == "write") {
        if (i >= argc) { std::cerr << "coffee-module: write needs an address\n"; return 2; }
        char* end = nullptr;
        const unsigned long a = std::strtoul(argv[i++], &end, 0);
        if (!end || *end || a % 4096 || a >= 16u << 20) { std::cerr << "coffee-module: the address must be a 4 KiB sector of the flash\n"; return 2; }
        address = uint32_t(a);
    }
    if (i != argc || (what != "identify" && what != "backup" && what != "write" && what != "run")) {
        std::cerr << "coffee-module: identify | backup FILE | write FILE ADDRESS | run\n"; return 2;
    }
    if (o.baud < 115200 || o.baud > 2000000) { std::cerr << "coffee-module: --baud is 115200 to 2000000\n"; return 2; }

    Bytes data;
    if (what == "write") {
        if (!read_file(file, data) || data.empty()) return fail(file + ": cannot be read, or empty");
        if (address + data.size() > (16u << 20)) return fail("the file does not fit in a 16 MiB flash at that address");
    }
    Lines lines(o);
    const std::string port = lines.port();
    if (port.empty()) return fail("no serial line for the module (4000f000.serial)");
    if (o.dry_run) {
        std::printf("would put the module in download mode and use %s\n", port.c_str());
        if (what == "backup") std::printf("would read the whole flash into %s and check it by MD5\n", file.c_str());
        if (what == "write") std::printf("would write %zu bytes of %s at 0x%x and check them by MD5 (%s)\n", data.size(), file.c_str(), address, md5_hex(data).c_str());
        if (what != "identify" && what != "run") std::printf("then reset the module into its firmware\n");
        if (what == "run") std::printf("would reset the module into its firmware\n");
        return 0;
    }
    Rom rom;
    if (!rom.open(port)) return fail(rom.error());
    if (what == "run") {
        const std::string e = lines.run(rom.fd());
        if (!e.empty()) return fail(e);
        std::printf("the module reset into its firmware\n");
        return 0;
    }
    Chip chip;
    if (int r = connect(lines, rom, chip, o)) { lines.run(rom.fd()); return r; }
    int result = 0;
    if (what == "backup") {
        Bytes flash;
        const uint32_t total = chip.flash_bytes;
        if (!rom.read_flash(0, total, flash, [&](uint32_t d) { progress("read", d, total); })) result = fail(rom.error());
        std::string theirs;
        if (result == 0 && !rom.flash_md5(0, total, theirs)) result = fail(rom.error());
        const std::string ours = result == 0 ? md5_hex(flash) : "";
        if (result == 0 && theirs != ours) result = fail("what was read is not what the chip holds: MD5 " + ours + ", the chip's " + theirs);
        if (result == 0) {
            const std::string part = file + ".part";
            std::ofstream f(part, std::ios::binary | std::ios::trunc);
            f.write(reinterpret_cast<const char*>(flash.data()), std::streamsize(flash.size()));
            f.close();
            if (!f || std::rename(part.c_str(), file.c_str()) != 0) result = fail(file + ": cannot be written");
            else std::printf("backup      %s, %u bytes, MD5 %s, the chip's too\n", file.c_str(), total, ours.c_str());
        }
    } else if (what == "write") {
        if (address + data.size() > chip.flash_bytes) result = fail("the file does not fit in this chip's flash at that address");
        if (result == 0 && !rom.write_flash(address, data, [&](uint32_t d) { progress("written", d, uint32_t(data.size())); })) result = fail(rom.error());
        std::string theirs;
        if (result == 0 && !rom.flash_md5(address, uint32_t(data.size()), theirs)) result = fail(rom.error());
        const std::string ours = md5_hex(data);
        if (result == 0 && theirs != ours) result = fail("the flash does not hold what was written: MD5 " + ours + ", the chip's " + theirs);
        if (result == 0) std::printf("written     %zu bytes at 0x%x, MD5 %s, the chip's too\n", data.size(), address, ours.c_str());
    }
    const std::string e = lines.run(rom.fd());
    if (!e.empty()) return fail(e);
    std::printf("the module reset into its firmware\n");
    return result;
}
