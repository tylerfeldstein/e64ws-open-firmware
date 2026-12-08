#include "display.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/kd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../board/board.hpp"

namespace coffee {

namespace {

constexpr int band_rows = 40;  // LVGL draws a band of the picture at a time

}  // namespace

Display::~Display() {
    if (tty_ >= 0) ioctl(tty_, KDSETMODE, KD_TEXT), close(tty_);
    if (display_) lv_display_delete(display_);
    if (fb_) munmap(fb_, size_);
    if (fd_ >= 0) close(fd_);
}

std::string Display::open(const std::string& fb_name) {
    std::string fb;
    for (const auto& e : entries("/sys/class/graphics")) {
        if (e.rfind("fb", 0) == 0 && read_text("/sys/class/graphics/" + e + "/name") == fb_name) fb = e;
    }
    if (fb.empty()) return "no framebuffer named " + fb_name;
    const std::string sys = "/sys/class/graphics/" + fb;
    const auto size = read_text(sys + "/virtual_size"), bpp = read_text(sys + "/bits_per_pixel"), stride = read_text(sys + "/stride");
    if (!size || !bpp || !stride) return fb + ": its size, depth or stride does not read";
    width_ = std::atoi(size->c_str());
    const auto comma = size->find(',');
    height_ = comma == std::string::npos ? 0 : std::atoi(size->c_str() + comma + 1);
    bpp_ = std::atoi(bpp->c_str());
    stride_ = std::atoi(stride->c_str());
    if (width_ != screen_height || height_ < screen_width || (bpp_ != 16 && bpp_ != 32) || stride_ < width_ * bpp_ / 8)
        return fb + ": " + *size + " at " + *bpp + " bits, stride " + *stride + ": not the panel's 320 × 480 at 16 or 32 bits";
    fd_ = ::open(at("/dev/" + fb).c_str(), O_RDWR | O_CLOEXEC);
    if (fd_ < 0) return "/dev/" + fb + ": " + std::strerror(errno);
    size_ = static_cast<std::size_t>(stride_) * static_cast<std::size_t>(screen_width);
    void* m = mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
    if (m == MAP_FAILED) return "/dev/" + fb + ": mmap: " + std::strerror(errno);
    fb_ = static_cast<uint8_t*>(m);
    // The kernel's console draws on the same framebuffer, its cursor blinking in the panel's corner [live]: in graphics
    // mode it draws nothing until this program lets go. Without a console, as on the bench, there is nothing to stop.
    tty_ = ::open(at("/dev/tty0").c_str(), O_RDWR | O_CLOEXEC);
    if (tty_ >= 0 && ioctl(tty_, KDSETMODE, KD_GRAPHICS) != 0) close(tty_), tty_ = -1;

    display_ = lv_display_create(screen_width, screen_height);
    lv_display_set_color_format(display_, LV_COLOR_FORMAT_RGB565);
    buffer_.resize(static_cast<std::size_t>(screen_width) * band_rows * 2);
    lv_display_set_buffers(display_, buffer_.data(), nullptr, static_cast<uint32_t>(buffer_.size()), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_user_data(display_, this);
    lv_display_set_flush_cb(display_, flush);
    return "";
}

// Each pixel of the band to its place on the panel, a quarter turn clockwise; RGB565 as it is, or widened to XRGB8888.
void Display::flush(lv_display_t* d, const lv_area_t* area, uint8_t* pixels) {
    auto* self = static_cast<Display*>(lv_display_get_user_data(d));
    const auto* src = reinterpret_cast<const uint16_t*>(pixels);
    const int w = lv_area_get_width(area);
    for (int y = area->y1; y <= area->y2; ++y) {
        for (int x = area->x1; x <= area->x2; ++x) {
            const uint16_t c = src[(y - area->y1) * w + (x - area->x1)];
            int px, py;
            to_panel(x, y, self->width_, px, py);
            uint8_t* at = self->fb_ + static_cast<std::size_t>(py) * self->stride_ + static_cast<std::size_t>(px) * (self->bpp_ / 8);
            if (self->bpp_ == 16) {
                std::memcpy(at, &c, 2);
            } else {
                const uint32_t r = (c >> 11) & 0x1f, g = (c >> 5) & 0x3f, b = c & 0x1f;
                const uint32_t xrgb = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
                std::memcpy(at, &xrgb, 4);
            }
        }
    }
    lv_display_flush_ready(d);
}

}  // namespace coffee
