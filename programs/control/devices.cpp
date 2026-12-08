// The control program's devices beyond the grind (control.hpp): the nozzle light's settings and requests, the load
// cell's calibration and its reminder, the disc calibration and the discs' lower limit.

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iostream>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "../board/board.hpp"
#include "control.hpp"
#include "dd-store.hpp"

namespace coffee {

namespace {

void said(const std::string& error) {
    if (!error.empty()) std::cout << "control = " << error << std::endl;
}

// ConfigManager's settings of the light and their defaults (radio-module.md 2.4) [firmware].
std::uint32_t colour(const std::optional<std::string>& text) { return grb_of(text.value_or("#7F7F7F")).value_or(*grb_of("#7F7F7F")); }

// The reference weight (createUi's lambda @0x3bee60) [firmware]: the custom one when Gbw.CalibrationCustomWeightEnable
// is on, read within 400 to 1100 g, 1000 g when unset; else 1000 g. Its setter takes 400 g up to 1100 g less a mg.
constexpr long default_reference_mg = 1000000, least_reference_mg = 400000, most_reference_mg = 1100000;
// The disc calibration's grind motor: the grind motor's maximum runtime, 64464 ms; each knob step runs the
// adjustment's motor 25 ms at full speed (hsgBoardConstants + 0x24) [firmware].
constexpr double disc_motor_s = 64.464;
constexpr int disc_step_ms = 25;

// Today on the board's clock, its own time zone, "yyyy-mm-dd"; and the year.
std::string today(int* year = nullptr) {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    localtime_r(&now, &t);
    char out[16];
    std::strftime(out, sizeof out, "%Y-%m-%d", &t);
    if (year) *year = t.tm_year + 1900;
    return out;
}

}  // namespace

// NgxUi::createUi connects ConfigManager's changes to the light's setters; at the start, their stored values.
void Control::light_settings() {
    radio_.set_standby_color(colour(database_.setting("Standby.LedColorRgb")));
    radio_.set_standby_enabled(database_.setting("Standby.LedEnabled").value_or("true") == "true");
    radio_.set_permanent_color(colour(database_.setting("System.PermanentLedColorRgb")));
    radio_.set_permanent_fading(setting_on("System.PermanentLedColorFadingEnabled"));
    radio_.set_permanent_on(setting_on("System.PermanentLedLightingEnabled"));
}

nlohmann::json Control::light(const nlohmann::json& request) {
    auto refuse = [](const std::string& why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    const std::string action = request.value("action", "");
    if (action == "standby_start") radio_.start_standby();
    else if (action == "standby_stop") radio_.stop_standby();
    else if (action == "adjust_start") radio_.start_color_adjust();
    else if (action == "adjust_stop") radio_.stop_color_adjust();
    else if (action == "adjust_color") {
        const auto grb = request["color"].is_string() ? grb_of(request["color"].get<std::string>()) : std::nullopt;
        if (!grb) return refuse("adjust_color needs color, \"#rrggbb\"");
        radio_.set_adjust_color(*grb);
    } else if (action == "test") {
        if (!request["on"].is_boolean()) return refuse("test needs on, true or false");
        radio_.set_led_test(request["on"].get<bool>());
    } else {
        return refuse("light takes action standby_start, standby_stop, adjust_start, adjust_color, adjust_stop or test");
    }
    return {{"ok", true}, {"light", radio_.state()["light"]}};
}

// The settings of this file's devices, each in the stock's range [firmware]; `known` false for any other key.
std::string Control::device_setting(const std::string& key, const nlohmann::json& v, bool& known) {
    known = true;
    std::string text;
    if (key == "System.PermanentLedLightingEnabled" || key == "System.PermanentLedColorFadingEnabled" || key == "Standby.LedEnabled" ||
        key == "Gbw.CalibrationCustomWeightEnable") {
        if (!v.is_boolean()) return key + " takes true or false";
        text = v.get<bool>() ? "true" : "false";
    } else if (key == "System.PermanentLedColorRgb" || key == "Standby.LedColorRgb") {
        if (!v.is_string() || !grb_of(v.get<std::string>())) return key + " takes a colour, \"#rrggbb\"";
        text = v.get<std::string>();
    } else if (key == "Gbw.CalibrationCustomWeight") {
        if (!v.is_number_integer() || v.get<long>() < least_reference_mg || v.get<long>() >= most_reference_mg)
            return key + " takes a weight in mg from 400000 to 1099999";
        text = std::to_string(v.get<long>());
    } else if (key == "Gbw.CalibrationReminderInterval") {
        if (!v.is_number_integer() || v.get<int>() < 0 || v.get<int>() > 3) return key + " takes 0 never, 1 daily, 2 weekly or 3 monthly";
        text = std::to_string(v.get<int>());
    } else if (key == "Gbw.Sensitivity") {
        if (v != "Low" && v != "Medium" && v != "High") return key + " takes Low, Medium or High";
        text = v.get<std::string>();
    } else if (key == "Grinding.Agsa.LimitLower1um") {
        // The stock takes it within [5, 100) µm (ConfigManager::agsaLimitLower, burr-distance-2.md 1.5) [firmware].
        if (!v.is_number_integer() || v.get<int>() < 5 || v.get<int>() > 99) return key + " takes a whole number from 5 to 99";
        text = std::to_string(v.get<int>());
    } else {
        known = false;
        return "";
    }
    const std::string before = database_.setting(key).value_or("");
    const int lower_before = limit_lower_um();
    if (const auto e = database_.set_setting(key, text); !e.empty()) return e;
    if (key == "Gbw.Sensitivity" && text != before) {
        // The stock logs the change as the service event LoadcellGbwResolutionChange (14), and weighs with the new
        // slope limit at once.
        said(database_.log_event(14, nlohmann::json{{"@type", "LoadcellGbwResolutionChange"}, {"from", before.empty() ? "Low" : before}, {"to", text}}));
        grind_->set_stable_slope(grind_config().weigh.stable_slope);
    }
    if (key == "Grinding.Agsa.LimitLower1um" && limit_lower_um() != lower_before)
        said(database_.log_event(11, nlohmann::json{{"@type", "AgsaLowerLimitSet"}, {"fromAsIntUm", lower_before}, {"toAsIntUm", limit_lower_um()}}));
    if (key == "Gbw.CalibrationReminderInterval") check_reminder();
    light_settings();
    return "";
}

// --- The load cell's calibration -----------------------------------------------------------------------------------

nlohmann::json Control::loadcell_calibration(const nlohmann::json& request) {
    auto refuse = [](const std::string& why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    const std::string action = request.value("action", "");
    if (action == "start") {
        // startCalibration: refused while busy, and with no load cell to use (NoGbwFeature).
        if (load_cell_disabled_) return refuse("NoGbwFeature: the load cell is disabled");
        if (routine_->running() || grind_->busy() || moving_ || disc_.open) return refuse("busy");
        long reference = default_reference_mg;
        if (setting_on("Gbw.CalibrationCustomWeightEnable")) {
            try {
                reference = std::clamp(std::stol(database_.setting("Gbw.CalibrationCustomWeight").value_or("1000000")), least_reference_mg, most_reference_mg);
            } catch (const std::exception&) {
            }
        }
        // The screen weighs with the stock's default pair while it is open (setGbwAdcToWeightParamsToDefault).
        calibration_ = Calibration{default_c0, default_c1};
        scale_.set_calibration(calibration_);
        loadcell_->start(reference);
        return {{"ok", true}, {"reference_mg", reference}};
    }
    if (action == "stop") {
        // stopCalibration, and the screen's end: the stored pair again, a new one if it was found.
        loadcell_->stop();
        const auto c0 = database_.machine_config("gbwAdcToWeightC0"), c1 = database_.machine_config("gbwAdcToWeightC1");
        if (c0 && c1 && c0->is_number() && c1->is_number()) calibration_ = Calibration{c0->get<double>(), c1->get<double>()};
        scale_.set_calibration(calibration_);
        return {{"ok", true}};
    }
    return refuse("loadcell_calibration takes action start or stop");
}

void Control::loadcell_calibrated(double c0, double c1) {
    said(database_.set_machine_config("gbwAdcToWeightC0", c0));
    said(database_.set_machine_config("gbwAdcToWeightC1", c1));
    const bool custom = setting_on("Gbw.CalibrationCustomWeightEnable");
    const long reference = loadcell_->state().value("reference_mg", 0L);
    // As the stock's rows read [live]: {"@type":"LoadcellCalibration","customWeightMg":0,"customWeightUsed":0}.
    said(database_.log_event(12, nlohmann::json{{"@type", "LoadcellCalibration"}, {"customWeightUsed", custom ? 1 : 0}, {"customWeightMg", custom ? reference : 0}}));
    // CalibrationReminderService::calibrationCompleted: the date kept, when the clock is past 2020; the reminder off.
    int year = 0;
    const std::string date = today(&year);
    if (year > 2020) said(database_.set_setting("Gbw.LastGbwCalibrationDate", date));
    said(alerts_.revoke("LoadCellCalibrationReminder"));
    check_reminder();
    std::cout << "control = load cell calibrated: C0 " << c0 << ", C1 " << c1 << std::endl;
}

// CalibrationReminderService: due on its date, raised then unless a menu is open; looked at again on leaving one.
void Control::check_reminder() {
    reminder_checked_ = now_ms();
    int interval = 0;
    try {
        interval = std::stoi(database_.setting("Gbw.CalibrationReminderInterval").value_or("0"));
    } catch (const std::exception&) {
    }
    const auto due = reminder_due(database_.setting("Gbw.LastGbwCalibrationDate").value_or(""), interval);
    if (due && today() >= *due && grind_start_enabled_) said(alerts_.raise("LoadCellCalibrationReminder"));
}

// --- The disc calibration and the lower limit ----------------------------------------------------------------------

std::optional<int> Control::clipped_dum(int index) const {
    for (const auto& r : database_.recipes())
        if (r.value("recipe_index", 0) == index && r["coarseness_um"].is_number())
            return std::clamp(static_cast<int>(std::lround(r["coarseness_um"].get<double>() * 10)), limit_lower_um() * 10, limit_upper_um * 10);
    return std::nullopt;
}

// AgsaMotionScheduler::ensureAgsaIsWithinLimit: discs below the lower limit or above 391 µm are driven to it, or to
// the last recipe's clipped distance; a refused move says why in the state's "move".
void Control::ensure_within_limit() {
    if (!adjustment_ || moving_ || disc_.open || (routine_ && routine_->running()) || (grind_ && grind_->busy())) return;
    const auto dum = distance_dum();
    if (!dum) return;
    const int least = limit_lower_um() * 10;
    if (*dum >= least - 0.5 && *dum <= limit_upper_um * 10 + 0.5) return;
    double target = std::clamp(*dum, static_cast<double>(least), static_cast<double>(limit_upper_um * 10));
    if (last_recipe_ > 0)
        if (const auto r = clipped_dum(last_recipe_)) target = *r;
    const int counts = static_cast<int>(std::lround((target - stored_dum_) * counts_per_um / 10));
    std::string error = move(counts);
    if (error.empty()) {
        last_counts_ = counts;
        return;
    }
    std::lock_guard lock(move_mutex_);
    move_result_ = "the lower limit: " + error;
}

nlohmann::json Control::disc_calibration(const nlohmann::json& request) {
    auto refuse = [](const std::string& why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    const std::string action = request.value("action", "");
    const auto ok = [this] { return nlohmann::json{{"ok", true}, {"disc_calibration", state()["disc_calibration"]}}; };
    if (action == "start") {
        // The top button held: the grind motor on (startMotor), the AGSA's calibration started.
        if (!disc_.open && (routine_->running() || grind_->busy() || moving_ || loadcell_->running())) return refuse("busy");
        if (disc_.asked) return refuse("store or discard first");
        if (disc_.motor) return ok();
        // Only with the top button held, read from the button itself, whatever the screen says.
        if (!top_held()) return refuse("the top button is not held");
        disc_.overcurrent = false;  // an overcurrent holds until the calibration is started again
        disc_.max_run_timeout = false;
        {
            std::lock_guard lock(move_mutex_);
            move_result_.clear();
        }
        if (const auto e = motor_.start(disc_motor_s); !e.empty()) return refuse("grind motor: " + e);
        disc_.open = disc_.motor = true;
        disc_.message.clear();
        return ok();
    }
    if (action == "step") {
        // A knob event: refused with the motor off, after an overcurrent, or while a step runs. Closing is finer.
        if (!request["close"].is_boolean()) return refuse("step needs close, true or false");
        if (!disc_.motor) return refuse("the grind motor is off: hold the top button");
        if (disc_.overcurrent) return refuse("overcurrent: start again");
        if (moving_) return refuse("a step is running");
        ++disc_.rotate_counter;
        const Way way = request["close"].get<bool>() ? Way::finer : Way::coarser;
        if (mover_.joinable()) mover_.join();
        store_distance(true);
        moving_ = true;
        mover_ = std::thread([this, way] {
            // No limits but the counter's reach, no blockage detection, no timeout: the stock's driveCalibrateStep.
            const Pulse p = adjustment_->pulse(way, disc_step_ms, 2 * reach_counts);
            {
                std::lock_guard lock(move_mutex_);
                move_result_ = p.stopped_by == "time" || p.stopped_by == "counts" ? "stepped" : p.stopped_by;
            }
            store_distance(false);
            moving_ = false;
        });
        return ok();
    }
    if (action == "stop") {
        // The top button let go: the grind motor off, the calibration stopped.
        if (disc_.motor) disc_motor_ended();
        return ok();
    }
    if (action == "back") {
        // Back: with steps taken, the question "Store modified calibration value?"; else the screen goes.
        if (!disc_.open) return refuse("no disc calibration open");
        if (disc_.motor) disc_motor_ended();
        if (disc_.rotate_counter != 0) disc_.asked = true;
        else disc_ = DiscCalibration{};
        return ok();
    }
    if (action == "store" || action == "discard") {
        if (!disc_.asked) return refuse("nothing to store: no step was taken");
        if (moving_) return refuse("a step is running");
        if (action == "discard") {
            disc_ = DiscCalibration{};
            disc_.message = "Calibration aborted and left unchanged!";
            drive_to_selected_recipe();
            return ok();
        }
        // calibrateDdSensor: the distance here is 0. Ours keeps the counter and moves its zero: the distance at the
        // count where the program started (and where finish() leaves the discs), into our store.
        const auto c = adjustment_->count();
        if (!c) return refuse("the discs' counter does not read");
        // Where the discs touch, by the zero before: how far the zero moves. Not known when the distance was not.
        const bool known = !distance_unknown_;
        const int shift = static_cast<int>(std::lround((stored_dum_ + *c * 10.0 / counts_per_um) / 10));
        stored_dum_ = static_cast<int>(std::lround(-*c * 10.0 / counts_per_um));
        // Ours keeps where the discs are, 0 here; while the stock does, the distance where the counter reads 0.
        if (!write_dd_store(dd_store_, DdStore{keeps_distance_ ? 0 : stored_dum_, false})) return refuse(dd_store_ + ": cannot be written");
        distance_unknown_ = false;
        last_counts_.reset();
        last_recipe_ = -1;
        said(database_.log_event(10, std::nullopt));
        said(alerts_.revoke("DiscCalibrationMissing"));
        disc_ = DiscCalibration{};
        disc_.message = "Disc distance calibration done!";
        // The zero moved: the screen asks first whether the recipes move with it; the discs go to the selected
        // recipe's distance once it is answered. Not moved, or not known: at once.
        if (known && shift != 0 && !database_.recipes().empty()) {
            disc_.shift_um = shift;
            disc_.ask_shift = true;
        } else {
            drive_to_selected_recipe();
        }
        return ok();
    }
    if (action == "shift_recipes" || action == "keep_recipes") {
        // After a store that moved the zero [my decision, 2026-12-04]: every recipe's distance less the zero's shift, so that
        // each grinds where it did, within the stock's range as an edit of it is (RecipeSettingsScreen's ddRange); or
        // the recipes left as they are. Either way the discs then go to the selected recipe's distance.
        if (!disc_.ask_shift) return refuse("nothing to ask: no calibration moved the zero");
        if (moving_) return refuse("the discs are moving");
        int moved = 0;
        if (action == "shift_recipes") {
            const int least = std::max(dd_range_least_um, limit_lower_um()), most = std::min(dd_range_most_um, limit_upper_um);
            for (const auto& r : database_.recipes()) {
                if (!r["recipe_index"].is_number_integer() || !r["coarseness_um"].is_number()) continue;
                const long was = std::lround(r["coarseness_um"].get<double>());
                const long now = std::clamp(was - disc_.shift_um, static_cast<long>(least), static_cast<long>(most));
                if (now == was) continue;
                if (const auto e = database_.set_recipe(r["recipe_index"].get<int>(), "coarseness", now); !e.empty()) return refuse(e);
                ++moved;
            }
            std::cout << "control = every recipe moved " << -disc_.shift_um << " µm with the zero: " << moved << " changed" << std::endl;
        }
        disc_.ask_shift = false;
        drive_to_selected_recipe();
        auto a = ok();
        a["recipes_moved"] = moved;
        return a;
    }
    return refuse("disc_calibration takes action start, step, stop, back, store, discard, shift_recipes or keep_recipes");
}

bool Control::top_held() {
    if (keys_fd_ < 0) {
        const auto keys = input_device("gpio-keys");
        if (!keys) return false;
        keys_fd_ = ::open(at(*keys).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (keys_fd_ < 0) return false;
    }
    unsigned char bits[KEY_MAX / 8 + 1] = {};
    // EVIOCGKEY answers the bytes it copied, -1 on failure.
    if (ioctl(keys_fd_, EVIOCGKEY(sizeof bits), bits) >= 0) return (bits[KEY_1 / 8] >> (KEY_1 % 8)) & 1;
    // A made-up board's device is a plain file (../trees.sh): its first character, 1 while the button is held.
    char c = 0;
    return pread(keys_fd_, &c, 1, 0) == 1 && c == '1';
}

void Control::disc_motor_ended() {
    const double s = motor_.elapsed();
    // ServiceDiagDiscCalibration.qml's MaxMotorRunTimeout: the motor stopped by its own end, not by the button.
    if (!motor_.keep()) disc_.max_run_timeout = true;
    motor_.stop();
    disc_.motor = false;
    if (s > 0) said(database_.count_motor_run(s));
}

// Every tick: the radio's timers, the light following the grind motor, the disc calibration's motor and steps, the
// reminder once a minute.
void Control::devices_tick() {
    radio_.tick();
    const bool grinding = motor_running_ || disc_.motor;
    if (grinding != light_grinding_) grinding ? radio_.start_grinding() : radio_.stop_grinding();
    light_grinding_ = grinding;
    if (disc_.motor && !motor_.keep()) disc_motor_ended();
    // The top button let go, read from the button itself every tick (20 ms): the motor stops, whatever the screen
    // sent or failed to send.
    if (disc_.motor && !top_held()) {
        std::cout << "control = the top button let go: the disc calibration's motor stopped" << std::endl;
        disc_motor_ended();
    }
    if (disc_.open && !moving_) {
        std::lock_guard lock(move_mutex_);
        if (move_result_ == "current") disc_.overcurrent = true;
    }
    if (now_ms() - reminder_checked_ >= 60000) check_reminder();
}

}  // namespace coffee
