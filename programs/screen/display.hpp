// The panel: its framebuffer, found by its name, and LVGL's picture of 480 × 320 drawn into it turned a quarter
// clockwise, as the stock turns its main item (`rotation: 90` in its QML, the decompiled stock's application/qml)
// for the panel's 320 × 480 [firmware], at 16 or 32 bits a pixel (the hardware map, "The display").
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <lvgl.h>

namespace coffee {

constexpr int screen_width = 480, screen_height = 320;

class Display {
public:
    ~Display();
    // The framebuffer whose name is `fb_name` (/sys/class/graphics/fb*/name), under `root` for a made-up tree.
    std::string open(const std::string& fb_name = "stmdrmfb");
    lv_display_t* display() const { return display_; }

    // The quarter turn of one pixel of the picture to the panel's place, for the checks.
    static void to_panel(int x, int y, int panel_width, int& px, int& py) { px = panel_width - 1 - y, py = x; }

private:
    static void flush(lv_display_t* d, const lv_area_t* area, uint8_t* pixels);
    int fd_ = -1;
    int tty_ = -1;  // the console, in graphics mode while this draws
    uint8_t* fb_ = nullptr;
    std::size_t size_ = 0;
    int width_ = 0, height_ = 0, bpp_ = 0, stride_ = 0;
    std::vector<uint8_t> buffer_;
    lv_display_t* display_ = nullptr;
};

}  // namespace coffee
