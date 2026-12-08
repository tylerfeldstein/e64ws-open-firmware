// The stock's editors and popups that several menus open, each ported from its QML file
// (the decompiled stock's application/resources/Qml/NgxUi/Components/, SimpleInfoScreen.qml one folder up)
// [firmware]: EditStringScreen, ColorDialogSpecial, EditTimeScreen, EditDateScreen, SuccessPopUp, WaitingScreen and
// SimpleInfoScreen. Each is a Menus::Page made here and pushed by the screen that opens it.
//
// Who leaves: in the stock an editor's textEdited / timeEdited / dateEdited / dialogAccepted handlers call
// leaveScreen() (or replace the subscreen) themselves. Here every editor leaves itself first, then calls its
// callback, so that the callback may push the next screen or an ErrorPopup; a callback must not leave the screen it
// came from. The same holds for the popups' DONE, CONFIRMED and LEFT callbacks.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "menu.hpp"

namespace coffee {

// EditStringScreen.qml's properties, as a screen sets them.
struct EditString {
    enum Layout { Full = 0, DigitsOnly = 1, Ip4Address = 2, Hostname = 3, DigitsAndUpperCase = 4 };
    std::string title;
    std::string text;                     // the text it opens with
    bool with_headline = false;
    const char* title_icon = nullptr;     // titleIcon, an icon's name (style.hpp's icons)
    bool password_mode = false;
    Layout layout = Full;
    std::string regex = ".*";             // regexPattern
    bool allow_non_matching_write = false;
    bool allow_non_matching_confirm = true;
    int size_max = -1;                    // stringSizeMax, -1 none: the UTF-8 bytes allowed
    int chars_max = -1;                   // ours, -1 none: the characters (code points) allowed, refused as stringSizeMax is
    std::function<void(const std::string&, long)> edited;  // textEdited, when confirmed
    std::function<void(long)> left;       // onLeaveScreen: its top button left it, nothing confirmed
};
std::unique_ptr<Menus::Page> edit_string(Menus& m, EditString e);

// ColorDialogSpecial.qml: the colour edited as its hue and brightness, previewed as it changes.
struct ColorDialog {
    std::string title = "Color";
    uint32_t config_color = 0xFFFFFF;                 // configColor, 0xRRGGBB
    std::function<void(uint32_t)> preview;            // previewColorChanged
    std::function<void()> entered;                    // dialogEntered
    std::function<void(uint32_t, long)> accepted;     // dialogAccepted
    std::function<void(long)> canceled;               // dialogCanceled: its top button
    std::function<void()> about_to_leave;             // onAboutToLeaveScreen: gone otherwise (the menus left)
};
std::unique_ptr<Menus::Page> color_dialog_special(Menus& m, ColorDialog d);

// EditTimeScreen.qml: hours and minutes; timeEdited with the new ones.
std::unique_ptr<Menus::Page> edit_time(Menus& m, int hours, int minutes, bool use_am_pm,
                                       std::function<void(int hours, int minutes, long now)> edited);
// EditDateScreen.qml: a day from 2024 (its firstYear 1970, a year before 2024 opens as 2024) to 2078; dateEdited.
std::unique_ptr<Menus::Page> edit_date(Menus& m, int year, int month, int day,
                                       std::function<void(int year, int month, int day, long now)> edited);
// SuccessPopUp.qml: MESSAGE, shown at NOW, gone by itself Style.successPopUpTimeout later; DONE then. Its input is
// off: no button and no knob does anything on it.
std::unique_ptr<Menus::Page> success_popup(Menus& m, std::string message, bool show_buttons, long now,
                                           std::function<void(long)> done = nullptr);
// SimpleInfoScreen.qml (../NgxUi/): INFO, word-wrapped and centred between x 55 and 425; with SHOW_ROTARY_CHECKMARK the
// knob's check icon; the knob's single click confirms (screenConfirmed: it leaves, then CONFIRMED).
std::unique_ptr<Menus::Page> simple_info(Menus& m, std::string info, bool show_rotary_checkmark,
                                         std::function<void(long)> confirmed);
// SimpleInfoScreen.qml with every property: the knob's single click confirms when confirmOnJogDialClick (leaves, then
// CONFIRMED); the top button leaves (then LEFT); the bottom button leaves the menus; with auto_close it leaves by
// itself after auto_close_ms (then LEFT).
struct SimpleInfo {
    std::string info;
    bool show_rotary_checkmark = false;
    bool confirm_on_jog_dial_click = true;
    bool auto_close = false;
    int auto_close_ms = 10000;
    std::function<void(long)> confirmed;
    std::function<void(long)> left;
};
std::unique_ptr<Menus::Page> simple_info(Menus& m, SimpleInfo i);
// WaitingScreen.qml: MESSAGE until READY says so; then DONE (screenConfirmed), once. It does not leave by itself: DONE
// leaves or replaces it. Its top button leaves it, its bottom button the menus.
std::unique_ptr<Menus::Page> waiting_screen(Menus& m, std::string message, std::function<bool()> ready,
                                            std::function<void(long)> done);

// QmlHelpers::regexFullMatch and regexPartialOrFullMatch (libNgxUi.so @0x3e9688, @0x3e95a0) [firmware]:
// QRegularExpression::match, unanchored, NormalMatch and PartialPreferCompleteMatch; 2 a match, 1 a partial match
// only (the text ends where the pattern could go on), 0 none. Exposed for the checks.
int regex_match(const std::string& pattern, const std::string& text);

}  // namespace coffee
