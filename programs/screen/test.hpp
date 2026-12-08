// What the screen program's checks share (test.cpp), so that each area of the menus keeps its checks in a file of its
// own, test-<area>.cpp, beside the area's screens.
#pragma once

#include <functional>
#include <string>

#include <nlohmann/json.hpp>

#include "ui.hpp"

namespace coffee::bench {

void check(bool good, const std::string& what);
// The picture as it is now, as a PPM file.
void snapshot(const std::string& path);
bool has(const std::string& text, const std::string& part);
// A knob's press and release on the same screen, as a click of it opens or confirms there.
void knob(Ui& ui);
// The main menu opened (the bottom button's press, when no menu is open) and ENTRY clicked there, by its title.
void open_entry(Ui& ui, const std::string& entry);
// A made-up state of the control program, as its {"get":"state"} answers.
nlohmann::json state(int selected, const nlohmann::json& grind, const nlohmann::json& routine, const nlohmann::json& last = nullptr);
extern const nlohmann::json idle_grind, no_routine;
extern long clock_ms;         // the time LVGL and the menus are given
extern bool refuse_setting;   // the made-up control program refuses a setting's change
// The made-up control program's answer to a request, when it gives one (not null); else it answers ok.
extern std::function<nlohmann::json(const nlohmann::json&)> answer;

// Each area's checks, run in this order after the others; each leaves the menus closed, and the settings, the
// answer and the state as it found them.
void editor_screens(Ui& ui, const std::string& out);      // test-editors.cpp
void settings_menus(Ui& ui, const std::string& out);      // test-settings.cpp
void service_menus(Ui& ui, const std::string& out);       // test-service.cpp
void connectivity_menus(Ui& ui, const std::string& out);  // test-connectivity.cpp
void wizard_menus(Ui& ui, const std::string& out);        // test-wizards.cpp

}  // namespace coffee::bench
