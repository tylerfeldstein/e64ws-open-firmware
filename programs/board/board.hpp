// What every program of ours needs of the board: paths under a root that a test can move, devices found by their
// names, GPIO lines, and a serial line's baud rate. The hardware map is behind each.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace coffee {

// Put before every path: empty on the grinder, a made-up tree in a test.
extern std::string root;
std::string at(const std::string& path);

// A file's text with trailing newlines, NULs and spaces taken off; nothing when it cannot be read.
std::optional<std::string> read_text(const std::string& path);
bool write_text(const std::string& path, const std::string& text);
// A folder's entries, sorted, without the dot files.
std::vector<std::string> entries(const std::string& folder);
std::string link_target(const std::string& path);

// Devices found by name: our kernel numbers them its own way, so no device number is written into code.
// The folder under /sys/bus/iio/devices whose `name` is `name`.
std::optional<std::string> iio_device(const std::string& name);
// The /dev/input/eventN whose device's name is `name`.
std::optional<std::string> input_device(const std::string& name);
// The entry of a sysfs class, its name starting with `prefix`, whose link points into `parent` (e.g.
// "44001000.timer").
std::optional<std::string> by_parent(const std::string& klass, const std::string& prefix, const std::string& parent);

// The /dev/gpiochipN whose label is `label` ("GPIOD"). Only the chip itself says its label, through
// GPIO_GET_CHIPINFO_IOCTL: sysfs has no label for it.
std::optional<std::string> gpio_chip(const std::string& label);
// Drives line `offset` of `chip` (as gpio_chip gives it) to `value`, and releases it: the STM32's pin keeps its
// last value once released [live]. Empty when it was done, else what went wrong.
std::string set_gpio_line(const std::string& chip, unsigned offset, int value, const char* consumer);

// Raw, 8N1, no flow control, reads that return at once, at `baud`, also one that is not standard (the radio
// module's 576000 [firmware]). False when the line refuses it. Through termios2, which <termios.h> cannot be
// included beside; so it is alone in termios2.cpp.
bool set_baud(int fd, int baud);

}  // namespace coffee
