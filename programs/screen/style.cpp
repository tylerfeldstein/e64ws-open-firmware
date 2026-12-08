#include "style.hpp"

#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>

// lv_image_decoder_dsc_t, which LVGL 9 keeps out of its public header.
#include <src/image/lv_image_decoder_private.h>

namespace coffee {

namespace {

// Each font file's bytes, read once and kept: LVGL's TrueType renderer draws from them.
const std::vector<unsigned char>* font_file(const std::string& path) {
    static std::map<std::string, std::unique_ptr<std::vector<unsigned char>>> files;
    auto& f = files[path];
    if (!f) {
        std::ifstream in(path, std::ios::binary);
        f = std::make_unique<std::vector<unsigned char>>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    return f->empty() ? nullptr : f.get();
}

// The stock's Mono_Numbers cut gives every figure the zero's width, so a value that changes holds still. The open
// D-DIN has proportional figures, so the same is done here: a face over the plain one whose digits each advance by
// the zero's width, the glyph centred in it. Everything else, and every bitmap, is the plain face's.
struct Tabular {
    lv_font_t font;
    const lv_font_t* plain;
    int32_t zero;
};

bool tabular_glyph(const lv_font_t* font, lv_font_glyph_dsc_t* dsc, uint32_t letter, uint32_t next) {
    const auto* t = static_cast<const Tabular*>(font->user_data);
    if (!t->plain->get_glyph_dsc(t->plain, dsc, letter, next)) return false;
    if (letter >= '0' && letter <= '9') {
        dsc->ofs_x = static_cast<int16_t>(dsc->ofs_x + (t->zero - static_cast<int32_t>(dsc->adv_w)) / 2);
        dsc->adv_w = static_cast<uint16_t>(t->zero);
    }
    return true;
}

const lv_font_t* tabular(const lv_font_t* plain) {
    auto* t = new Tabular{*plain, plain, static_cast<int32_t>(lv_font_get_glyph_width(plain, '0', 0))};
    t->font.get_glyph_dsc = tabular_glyph;
    t->font.fallback = nullptr;
    t->font.user_data = t;
    return &t->font;  // kept for as long as the program runs, as the face is
}

}  // namespace

bool load_style(const std::string& art, Style& s, std::string& error) {
    s.art = art;
    // Qt.font( { family: the stock's cut of D-DIN Condensed, styleName, pixelSize, letterSpacing } ), as Style.qml gives each, in
    // Datto's open D-DIN Condensed (art/README.md): Regular and Bold as the stock's, its Light_Numbers in Regular, as
    // the open face has no light weight, and its Regular_Mono_Numbers as Regular with figures of one width.
    auto font = [&](const char* style_name, int px, double spacing) -> Font {
        const std::string name = style_name;
        const bool mono = name == "Regular_Mono_Numbers";
        const std::string path = art + "/fonts/D-DINCondensed" + (name == "Bold" ? "-Bold" : "") + ".ttf";
        const auto* bytes = font_file(path);
        if (!bytes) {
            if (error.empty()) error = "no " + path;
            return {};
        }
        lv_font_t* f = lv_tiny_ttf_create_data(bytes->data(), bytes->size(), px);
        if (!f) {
            if (error.empty()) error = path + " does not open as a font";
            return {};
        }
        return {mono ? tabular(f) : f, static_cast<int>(std::lround(spacing))};
    };
    s.mainHeaderFooterValueFont = font("Regular", 35, 0);
    s.mainHeaderFooterUnitFont = font("Regular", 23, 0);
    s.mainValueBigSize1Font = font("Regular", 200, 0);
    s.mainValueSmallSize1Font = font("Light_Numbers", 100, -5);
    s.mainValueUnitSize1Font = font("Regular", 60, 1.89);
    s.mainValueBigSize2Font = font("Regular", 145, 0);
    s.mainValueSmallSize2Font = font("Light_Numbers", 72, -3.63);
    s.mainValueUnitSize2Font = s.mainValueUnitSize1Font;
    s.mainBigPortafilterFont = font("Bold", 80, 1.4);
    s.mainMenuBigFont = font("Regular", 40, 0.71);
    s.mainMenuSmallFont = font("Regular", 30, 1);
    s.recipeSettingFont = s.mainMenuBigFont;
    s.recipeSettingUnitFont = font("Regular", 29, 0.51);
    s.recipeSettingBigValueFont = font("Regular", 78, 0);
    s.recipeSettingBigUnitFont = font("Regular", 40, 0.71);
    s.subMenuFont = font("Regular", 29, 0.48);
    s.settingsHeadlineFont = font("Regular", 29, 0.87);  // capitalization: Font.AllUppercase, done where it is drawn
    s.settingsEntryFont = font("Regular", 29, 0.48);
    s.settingsEntrySmallFont = font("Regular", 22, 0.48);
    s.settingsNumberFont = font("Regular_Mono_Numbers", 29, 0.48);
    s.portafilterIconFont = font("Bold", 20, 1);
    s.settingsDiscCalibrationFont = font("Regular", 27, 0.48);
    return error.empty();
}

const lv_draw_buf_t* tinted(const Style& s, const char* name, uint32_t tint) {
    static std::map<std::pair<std::string, uint32_t>, lv_draw_buf_t*> made;
    if (!name || !*name) return nullptr;
    const std::string src = "A:" + s.art + "/icons/" + name + ".png";
    auto& d = made[{src, tint}];
    if (d) return d;
    lv_image_decoder_dsc_t dsc{};
    if (lv_image_decoder_open(&dsc, src.c_str(), nullptr) != LV_RESULT_OK) return nullptr;
    const lv_draw_buf_t* in = dsc.decoded;
    const auto cf = in ? static_cast<lv_color_format_t>(in->header.cf) : LV_COLOR_FORMAT_UNKNOWN;
    if (cf == LV_COLOR_FORMAT_ARGB8888 || cf == LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED || cf == LV_COLOR_FORMAT_XRGB8888)
        d = lv_draw_buf_dup(in);
    lv_image_decoder_close(&dsc);
    if (!d) return nullptr;
    const unsigned r = (tint >> 16) & 0xFF, g = (tint >> 8) & 0xFF, b = tint & 0xFF;
    // The stock leaves the image as it is when the colour is white.
    if (r == 0xFF && g == 0xFF && b == 0xFF) return d;
    for (uint32_t y = 0; y < d->header.h; ++y) {
        uint8_t* p = d->data + y * d->header.stride;
        for (uint32_t x = 0; x < d->header.w; ++x, p += 4) {  // B, G, R, A
            p[0] = static_cast<uint8_t>((p[0] * b) >> 8);
            p[1] = static_cast<uint8_t>((p[1] * g) >> 8);
            p[2] = static_cast<uint8_t>((p[2] * r) >> 8);
        }
    }
    return d;
}

lv_obj_t* image(lv_obj_t* parent, const Style& s, const char* name, int x, int y, lv_opa_t opa, uint32_t tint) {
    lv_obj_t* img = lv_image_create(parent);
    set_image(img, s, name);
    lv_obj_set_pos(img, x, y);
    lv_obj_set_style_opa(img, opa, 0);
    if (tint != style::activeColor && name && *name) {
        if (const auto* t = tinted(s, name, tint)) {
            lv_image_set_src(img, t);
        } else {  // not 32-bit pixels: LVGL's recolouring, every pixel the colour
            lv_obj_set_style_image_recolor(img, lv_color_hex(tint), 0);
            lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
        }
    }
    return img;
}

void set_image(lv_obj_t* img, const Style& s, const char* name) {
    if (!name || !*name) {
        lv_obj_set_hidden(img, true);
        return;
    }
    // "A:" is LVGL's POSIX file system (lv_conf.h); the path is copied by LVGL.
    const std::string src = "A:" + s.art + "/icons/" + name + ".png";
    lv_image_set_src(img, src.c_str());
    lv_obj_set_hidden(img, false);
}

lv_obj_t* text(lv_obj_t* parent, const Font& font, const std::string& t, uint32_t colour) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font.face, 0);
    lv_obj_set_style_text_letter_space(l, font.spacing, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(colour), 0);
    lv_label_set_text(l, t.c_str());
    return l;
}

void place_by_baseline(lv_obj_t* label, const Font& font, int x, int baseline, int line) {
    // LVGL puts a label's first baseline at its top + line height − base line; Qt's fixed line height spreads the
    // lines LINE apart, which in LVGL is the line space LINE − the face's own line height.
    const int above = font.face->line_height - font.face->base_line;
    if (line > 0) lv_obj_set_style_text_line_space(label, line - font.face->line_height, 0);
    lv_obj_set_pos(label, x, baseline - above);
}

int advance_width(const Font& font, const std::string& t) {
    lv_point_t p;
    lv_text_get_size(&p, t.c_str(), font.face, font.spacing, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

int line_count(const Font& font, const std::string& t, int width) {
    if (t.empty()) return 0;
    lv_point_t p;
    lv_text_get_size(&p, t.c_str(), font.face, font.spacing, 0, width, LV_TEXT_FLAG_NONE);
    return std::max(1, static_cast<int>((p.y + font.face->line_height / 2) / font.face->line_height));
}

std::string elide_left(const Font& font, const std::string& t, int width) {
    if (advance_width(font, t) <= width) return t;
    const std::string dots = "…";
    for (std::size_t i = 1; i < t.size(); ++i) {
        if ((static_cast<unsigned char>(t[i]) & 0xC0) == 0x80) continue;  // not inside a UTF-8 character
        const std::string s = dots + t.substr(i);
        if (advance_width(font, s) <= width) return s;
    }
    return dots;
}

}  // namespace coffee
