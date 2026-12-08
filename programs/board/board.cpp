#include "board.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <linux/gpio.h>
#include <sstream>
#include <sys/ioctl.h>
#include <unistd.h>

namespace coffee {

std::string root;

std::string at(const std::string& path) { return root + path; }

std::optional<std::string> read_text(const std::string& path) {
    std::ifstream in(at(path));
    if (!in) return std::nullopt;
    std::stringstream text;
    text << in.rdbuf();
    std::string s = text.str();
    while (!s.empty() && (s.back() == '\n' || s.back() == '\0' || s.back() == ' ')) s.pop_back();
    return s;
}

bool write_text(const std::string& path, const std::string& text) {
    std::ofstream out(at(path));
    if (!out) return false;
    out << text;
    out.flush();
    return static_cast<bool>(out);
}

std::vector<std::string> entries(const std::string& folder) {
    std::vector<std::string> names;
    if (DIR* dir = opendir(at(folder).c_str())) {
        while (dirent* e = readdir(dir)) {
            if (e->d_name[0] != '.') names.emplace_back(e->d_name);
        }
        closedir(dir);
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string link_target(const std::string& path) {
    char buffer[512] = {};
    const ssize_t n = readlink(at(path).c_str(), buffer, sizeof buffer - 1);
    return n > 0 ? std::string(buffer, static_cast<size_t>(n)) : std::string();
}

std::optional<std::string> iio_device(const std::string& name) {
    for (const auto& e : entries("/sys/bus/iio/devices")) {
        if (e.rfind("iio:device", 0) == 0 && read_text("/sys/bus/iio/devices/" + e + "/name") == name)
            return "/sys/bus/iio/devices/" + e;
    }
    return std::nullopt;
}

std::optional<std::string> input_device(const std::string& name) {
    for (const auto& e : entries("/sys/class/input")) {
        if (e.rfind("event", 0) == 0 && read_text("/sys/class/input/" + e + "/device/name") == name) return "/dev/input/" + e;
    }
    return std::nullopt;
}

std::optional<std::string> by_parent(const std::string& klass, const std::string& prefix, const std::string& parent) {
    for (const auto& e : entries(klass)) {
        if (e.rfind(prefix, 0) == 0 && link_target(klass + "/" + e).find(parent) != std::string::npos) return klass + "/" + e;
    }
    return std::nullopt;
}

std::optional<std::string> gpio_chip(const std::string& label) {
    for (const auto& e : entries("/sys/bus/gpio/devices")) {
        if (e.rfind("gpiochip", 0) != 0) continue;
        const int fd = open(at("/dev/" + e).c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        gpiochip_info info{};
        const bool named = ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &info) == 0 && label == info.label;
        close(fd);
        if (named) return "/dev/" + e;
    }
    return std::nullopt;
}

std::string set_gpio_line(const std::string& chip, unsigned offset, int value, const char* consumer) {
    const int fd = open(at(chip).c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return chip + ": " + std::strerror(errno);
    gpio_v2_line_request request{};
    request.offsets[0] = offset;
    request.num_lines = 1;
    request.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    request.config.num_attrs = 1;
    request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
    request.config.attrs[0].attr.values = value ? 1 : 0;
    request.config.attrs[0].mask = 1;
    std::snprintf(request.consumer, sizeof request.consumer, "%s", consumer);
    std::string error;
    if (ioctl(fd, GPIO_V2_GET_LINE_IOCTL, &request) == 0) {
        close(request.fd);
    } else {
        error = std::string("line request: ") + std::strerror(errno);
    }
    close(fd);
    return error;
}

}  // namespace coffee
