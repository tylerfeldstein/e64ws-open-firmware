#include "control.hpp"

#include <cctype>
#include <cerrno>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <fstream>
#include <unistd.h>

#include "../board/board.hpp"
#include "../grinding/time-adjustment.hpp"
#include "../wifi/settings.hpp"
#include "clock.hpp"
#include "dd-store.hpp"
#include "settings.hpp"

namespace coffee {

std::optional<std::string> recipe_name(const std::string& text) {
    std::size_t a = 0, b = text.size();
    while (a < b && text[a] == ' ') ++a;
    while (b > a && text[b - 1] == ' ') --b;
    const std::string name = text.substr(a, b - a);
    std::size_t chars = 0;
    for (std::size_t i = 0; i < name.size(); ++chars) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (c < 0x20 || c == 0x7f) return std::nullopt;
        const std::size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xe ? 3 : (c >> 3) == 0x1e ? 4 : 0;
        if (n == 0 || i + n > name.size()) return std::nullopt;
        for (std::size_t k = 1; k < n; ++k)
            if ((static_cast<unsigned char>(name[i + k]) & 0xc0) != 0x80) return std::nullopt;
        if (n == 2 && c == 0xc2 && static_cast<unsigned char>(name[i + 1]) < 0xa0) return std::nullopt;  // C1 controls
        i += n;
    }
    if (chars > recipe_name_most) return std::nullopt;
    return name;
}

namespace {

constexpr int tick_ms = 20;
// The stock writes 1 to the watchdog every second; it resets the board after 32 s unfed (research/hardware.md) [firmware].
constexpr int watchdog_every = 1000 / tick_ms;
// isTargetReached: within the E64 WS's target tolerance, 0.4 µm [firmware] burr-distance-2.md 1.4.
constexpr int reached_counts = 2 * counts_per_um / 5;
// Grinding.PurgeValueMs and Grinding.DoseTimeout1ms, read clamped, the dose timeout 1000 ms when unset [firmware]
// grinding-2.md 5.3, ConfigManager::doseTimeout @0x2e1974; Grinding.BreakDuringShot1ms under a minute.
constexpr int dose_default_ms = 1000;
using settings::purge_least_ms, settings::purge_most_ms, settings::a_minute_ms;
// The stock's limits on a distance, µm [firmware] (burr-distance-2.md 1.3 and 1.5, the E64 WS's variant e64ws @0x4a5eb0
// of libNgxUi.so): agsaLimitUpper, min(its range's top 421 − its swing-back 30, its cap 400), 391; agsaLimitLower, the
// setting Grinding.Agsa.LimitLower1um, 5 when unset (as on this grinder [live]) or outside [5, 100). A recipe's
// distance is RecipeMetrics.ddRange, 2 to 500 µm, narrowed by both (withNewLimitsIfSmaller, QuantityRangeVariant
// @0x304ae8): 5 to 391 µm here.
constexpr int limit_lower_default_um = 5, limit_lower_least_um = 5, limit_lower_past_um = 100;

// An alert that could not be raised or revoked: its row could not be written.
void said(const std::string& error) {
    if (!error.empty()) std::cout << "control = alert: " << error << std::endl;
}

// qRound(double), as Qt 5 inlines it: half away from 0 above 0, its own way below.
long q_round(double d) {
    if (d >= 0.0) return static_cast<long>(d + 0.5);
    const long i = static_cast<long>(d - 1.0);
    return static_cast<long>(d - static_cast<double>(i) + 0.5) + i;
}

// RecipeManager::convertWeightToTime @0x3ec278 of libNgxUi.so [firmware]: a fixed polynomial of the weight in mg, its
// coefficients the doubles at 0x3ec680 ff., multiplied and fused in the binary's order, then qRound: the time in ms.
long weight_to_time_ms(long mg) {
    const double x = static_cast<double>(mg), x2 = x * x;
    double d = x * x2 * -6.59974928e-10;
    d = std::fma(x2 * x2, 8.68136028e-15, d);
    d = std::fma(x2, 1.53906372e-05, d);
    d = std::fma(x, 0.229721946, d);
    return q_round(d + 331.648107);
}

// RecipeManager::convertTimeToWeight @0x3eca64 [firmware]: 30000 mg (c_recipeConversionMaxWeight, 0x49d0a8) for a
// time longer than that weight's; else a fixed polynomial of the time in ms (0x3ece80 ff.), qRound: the weight in mg.
long time_to_weight_mg(long ms) {
    constexpr long conversion_max_mg = 30000;
    if (ms > weight_to_time_ms(conversion_max_mg)) return conversion_max_mg;
    const double x = static_cast<double>(ms), x2 = x * x;
    double d = x * x2 * 4.13583103e-08;
    d = std::fma(x2 * x2, -1.46947193e-12, d);
    d = std::fma(x2, -0.000352317749, d);
    d = std::fma(x, 3.8640033, d);
    return q_round(d - 1008.76257);
}

}  // namespace

std::string Control::open(const Settings& settings) {
    update_run_ = settings.update_run;
    update_command_ = at(settings.update_command);  // --root puts the made-up tree before it too
    // The watchdog first: from here on, a program that stops answering resets the board, and the next boot is the
    // stock system's (rcS sets it first).
    watchdog_ = ::open(at("/dev/watchdog").c_str(), O_WRONLY | O_CLOEXEC);
    if (watchdog_ < 0) return std::string("/dev/watchdog: ") + std::strerror(errno);
    tick();

    started_ms_ = now_ms();
    network_.open({settings.wifi_ours, settings.stock + "/wifiConfig.json", at(settings.wifi_tool)}, !root.empty());
    dd_store_ = settings.database.substr(0, settings.database.rfind('/') + 1) + "dd-store.json";
    ares_log_ = at(settings.database.substr(0, settings.database.rfind('/') + 1) + "wendougee-requests.jsonl");
    {
        const auto taken = ares_requests(50)["requests"];
        for (auto i = taken.rbegin(); i != taken.rend(); ++i)
            if (i->contains("counter") && (*i)["doses"].is_number_integer()) { ares_dose_taken_ = (*i)["doses"].get<long>(); break; }
    }
    bookoo_log_ = at(settings.database.substr(0, settings.database.rfind('/') + 1) + "bookoo-shots.jsonl");
    keeps_distance_ = settings.keeps_distance;
    // The stock's store, always: the distance while the stock system keeps it, and a locked one stops the start.
    {
        std::string why;
        const auto stock = read_dd_store(settings.stock + "/lockedDdStore.json", why);
        if (!stock) return why.empty() ? settings.stock + "/lockedDdStore.json: not there" : why;
        if (stock->locked) return settings.stock + "/lockedDdStore.json: locked: where the discs are is not known";
        stored_dum_ = stock->ddd;
    }
    // Then ours. While the stock keeps the distance, only a disc calibration writes it, and a locked one stops the
    // start. Once ours keeps it, it is where the discs were last;
    // locked, a drive was cut short, and the program starts with the distance not known, as the stock's does.
    {
        std::string why;
        const auto ours = read_dd_store(dd_store_, why);
        if (!why.empty()) return why;
        if (ours && ours->locked && !keeps_distance_) return dd_store_ + ": locked: where the discs are is not known";
        if (ours) stored_dum_ = ours->ddd, distance_unknown_ = ours->locked;
    }

    std::string error = database_.open(settings.database);
    if (!error.empty()) return "database: " + error;
    if (!database_.imported()) {
        if (error = database_.import_stock(settings.stock, settings.import_work); !error.empty()) return "the stock's data: " + error;
        imported_now_ = true;
    }
    // The doses go on from the grind log's last dose, its grind_id and its recipe, so that R451 never repeats a number
    // the machine has already adjusted for and a shot pulled after a restart still moves the recipe it was ground with:
    // counted from 0 at each start, a dose after a restart took the last one's number, and the machine, seeing no
    // change, adjusted nothing `[live]` (2026-12-05).
    if (const auto rows = database_.grind_log(100); rows.is_array())
        for (const auto& row : rows)
            if (is_dose(row)) {
                doses_ = row["grind_id"].get<long>();
                dose_recipe_ = row.value("recipe_index", 0);
                break;
            }
    alerts_.load();
    if (distance_unknown_) said(alerts_.raise("DiscCalibrationMissing"));
    count_power_on();
    apply_time_zone();
    // The scale's calibration, the stock's pair, from our copy of its machine configuration.
    const auto c0 = database_.machine_config("gbwAdcToWeightC0"), c1 = database_.machine_config("gbwAdcToWeightC1");
    if (!c0 || !c1 || !c0->is_number() || !c1->is_number() || c1->get<double>() == 0) return "scale: no calibration in the database";
    calibration_ = Calibration{c0->get<double>(), c1->get<double>()};
    if (error = scale_.open(calibration_); !error.empty()) return "scale: " + error;
    // The controller's motor, its starts and stops given to the routine as the stock's MotorStarted and MotorStopped.
    grind_ = std::make_unique<GrindController>(
        grind_config(), MotorHooks{[this](double s) {
                                       trace("# motor run " + std::to_string(s) + " s");
                                       if (!(motor_error_ = motor_.start(s)).empty()) return trace("# motor refused: " + motor_error_), false;
                                       motor_running_ = true;
                                       routine_->post(event::motor_started);
                                       return true;
                                   },
                                   [this] {
                                       trace("# motor stop");
                                       motor_.stop();
                                       if (motor_running_) routine_->post(event::motor_stopped);
                                       motor_running_ = false;
                                   },
                                   [this](double s) {
                                       trace("# motor end_at " + std::to_string(s) + " s");
                                       motor_.end_at(s);
                                   }});
    routine_ = std::make_unique<Routine>(
        routine_config(),
        RoutineHooks{[this](double s, bool purge) { return grind_->start_gbt(s, purge ? "Purge" : "GbT"); },
                     [this](double g) { return grind_->start_gbw(g); }, [this] { return grind_->start_manual(); },
                     [this] { grind_->stop(); }, [this] { return !grind_->busy(); },
                     [this] {
                         const nlohmann::json j = grind_->busy() ? grind_->progress() : grind_->result();
                         return GrindResult{Outcome::Unknown, j.value("motor_s", j.value("process_s", 0.0)),
                                            std::max(0.0, j.value("grinded_g", j.value("process_weight_g", 0.0)))};
                     },
                     [this](const RoutineRecipe& r) { return drive_discs(r); },
                     [this] {
                         std::lock_guard lock(move_mutex_);
                         return move_result_ == "there";
                     },
                     [this](const RoutineRecipe& r) { return main_time_s(r); }, [this] { return grind_->live(); }});
    routine_->on_finished = [this](const nlohmann::json& result) { routine_ended(result); };
    // The portafilters, and the detection's signals to the routine, as GrindingService's handlers take them.
    {
        load_portafilters();
        // NgxUi::createUi sets the detection on or off from the configuration's portafilterDetectionModeEnabled, the
        // setting Grinding.Portafilter.DetectionEnabled, and connects its change to setEnabled [firmware] (libNgxUi.so
        // 0x3b70b4 to 0x3b70cc); a change of the setting does the same here (handle()).
        detection_.set_enabled(setting_on("Grinding.Portafilter.DetectionEnabled"));
        load_cell_disabled_ = setting_on("Grinding.LoadCell.Disabled");
        detection_.on_inserted = [this](std::optional<int> r, bool unstable) { portafilter_inserted(r, unstable); };
        detection_.on_fast_swap = [this] { portafilter_swapped(); };
        detection_.on_removed = [this] { portafilter_removed(); };
        detection_.on_scan_progress = [this](double g) { scan_ = {{"state", "Scanning"}, {"weight_mg", std::lround(g * 1000)}}; };
        detection_.on_scan = [this](bool ok, double g) { scan_ = {{"state", ok ? "Succeeded" : "Failed"}, {"weight_mg", std::lround(g * 1000)}}; };
    }
    if (const auto v = database_.setting("Grinding.OvershootWeight")) {
        try {
            grind_->set_overshoot_ug(std::stol(*v));
        } catch (const std::exception&) {
        }
    }
    trace_ = std::make_unique<GrindTrace>(at(settings.traces));
    grind_->on_result = [this](const nlohmann::json& result) { ended(result); };
    grind_->on_overshoot = [this](long ug) {
        if (const auto e = database_.set_setting("Grinding.OvershootWeight", std::to_string(ug)); !e.empty())
            std::cout << "control = overshoot: " << e << std::endl;
    };
    scale_.on_sample = [this](std::uint16_t counts) { on_sample(counts); };
    if (error = motor_.open(); !error.empty()) return "grind motor: " + error;
    adjustment_ = std::make_unique<Adjustment>();
    if (error = adjustment_->open(); !error.empty()) return "adjustment: " + error;
    if (keeps_distance_) {
        // The store is where the discs are now; the counter starts at 0 only at a boot, so a program started again
        // within one reads where it is, and the distance where it reads 0 is taken from there.
        const auto c = adjustment_->count();
        if (!c) return "adjustment: the counter does not read";
        stored_dum_ -= static_cast<int>(std::lround(*c * 10.0 / counts_per_um));
        std::cout << "control = ours keeps the discs' distance: " << (stored_dum_ + *c * 10.0 / counts_per_um) / 10
                  << " µm" << (distance_unknown_ ? ", not known: its store was locked" : "") << std::endl;
    }

    // The radio module's line: without it the program runs, EspUartFailed raised, as the stock's.
    radio_.on_alert = [this](const std::string& type, bool active) { said(active ? alerts_.raise(type) : alerts_.revoke(type)); };
    if (const auto e = radio_.open(setting_on("EspDisableInitialCommunicationCheck")); !e.empty()) std::cout << "control = radio: " << e << std::endl;
    light_settings();
    // The load cell's calibration, with this grinder's configuration.
    {
        LoadcellCalibrationConfig c;
        c.rate_hz = Scale::sampling_hz;
        auto number = [this](const char* key, double& to) {
            if (const auto v = database_.machine_config(key); v && v->is_number()) to = v->get<double>();
        };
        number("loadCellCalibrationAverageDurationSec", c.average_s);
        number("loadCellCalibrationMinStableWeightRatio", c.min_stable_ratio);
        number("calibrationWaitTaraTimeoutSec", c.tara_timeout_s);
        number("calibrationWaitReferenceTimeoutSec", c.reference_timeout_s);
        loadcell_ = std::make_unique<LoadcellCalibration>(c);
        loadcell_->on_done = [this](double c0, double c1) { loadcell_calibrated(c0, c1); };
    }
    // AgsaMotionScheduler::ensureAgsaIsWithinLimit at the start.
    ensure_within_limit();
    return "";
}

Control::~Control() { finish(); }

int Control::scale_fd() const { return scale_.fd(); }

bool Control::read_scale() { return scale_.read(0); }

// This grinder's HsgConfig.json, as our database holds it, over the stock's defaults (grinding.md 8); the slope
// limit of "stable" by the setting Gbw.Sensitivity, Low, Medium or High, anything else Low (grinding.md 1.3).
GrindConfig Control::grind_config() const {
    GrindConfig c;
    auto number = [this](const char* key, double& to) {
        if (const auto v = database_.machine_config(key); v && v->is_number()) to = v->get<double>();
    };
    c.weigh.rate_hz = Scale::sampling_hz;
    number("arithAverageDurationSec", c.weigh.arith_average_s);
    number("linearApproxDurationSec", c.weigh.linear_approx_s);
    number("discriminatorValidDurationSec", c.weigh.stable_valid_s);
    double samples = c.weigh.stable_samples;
    number("discriminatorAverageSampleNum", samples);
    c.weigh.stable_samples = stock_stable_samples(static_cast<int>(samples), c.weigh.rate_hz);
    const std::string sensitivity = database_.setting("Gbw.Sensitivity").value_or("");
    c.weigh.stable_slope = 0.8;
    number("discriminatorSlopeLimitLow", c.weigh.stable_slope);
    if (sensitivity == "Medium") c.weigh.stable_slope = 0.2, number("discriminatorSlopeLimitMedium", c.weigh.stable_slope);
    if (sensitivity == "High") c.weigh.stable_slope = 0.1, number("discriminatorSlopeLimitHigh", c.weigh.stable_slope);
    number("noneGbwPostGrindDurationSec", c.post_grind_s);
    double ms = c.adc_timeout_s * 1000;
    number("adcTimeoutMs", ms);
    c.adc_timeout_s = ms / 1000;
    number("grindSlopeLimit", c.grind_slope_limit);
    number("noWeightIncreaseThresholdSec", c.no_increase_s);
    number("maxWaitTimeStablePostWeightSec", c.post_weight_wait_s);
    number("motorTimerUpdateSec", c.motor_timer_update_s);
    number("oversamplingSlidingAvrFactor", c.overshoot_factor);
    return c;
}

void Control::on_sample(std::uint16_t counts) {
    ticks_since_value_ = 0;
    grind_->step(calibration_.c0 + calibration_.c1 * counts);
    if (loadcell_ && loadcell_->running()) loadcell_->step(counts, grind_->weigh().stable());
    // The pulse moved on every 20 ms of values too, not only by the timer: a long burst of values, each weighed,
    // would otherwise hold the timer off past the pulse's end.
    if (++samples_since_keep_ >= Scale::sampling_hz * tick_ms / 1000) {
        samples_since_keep_ = 0;
        if (grind_->motor_on() && !motor_.keep()) {
            if (motor_running_) routine_->post(event::motor_stopped);
            motor_running_ = false;
            grind_->motor_ended(motor_.ran_out());
        }
    }
    weighed();
    routine_->pump();
}

// What the stock's weighing tells the routine and the detection, as it changes: the controller free again, a new
// stable weight, the quick drop and raise, and the weight of a portafilter that has not settled.
void Control::weighed() {
    const bool busy = grind_->busy();
    if (was_busy_ && !busy) routine_->post(event::grind_available);
    was_busy_ = busy;
    const auto& w = grind_->weigh();
    const long now = now_ms();
    detection_.set_reliable(!busy && !moving_);
    // A weight that settled while the discs moved was not taken, and no new settling follows it: taken as the drive
    // ends, so that a portafilter put on during the drive is found then, not only when it is touched again.
    const bool drive_ended = was_moving_ && !moving_ && !busy;
    if (w.stable() && (!was_stable_ || drive_ended)) detection_.stable_weight(w.stable_weight(), now);
    was_stable_ = w.stable();
    was_moving_ = moving_;
    // handleQuickWeightRaise/Drop: ignored with the load cell off [firmware] grinding.md 1.8.
    if (!load_cell_disabled_) {
        if (w.quick_drop() && !was_drop_) detection_.quick_drop(now), routine_->set_portafilter_assumed(false);
        if (w.quick_raise() && !was_raise_) detection_.quick_raise(now), routine_->set_portafilter_assumed(true);
    }
    was_drop_ = w.quick_drop();
    was_raise_ = w.quick_raise();
    if (w.heavy() != was_heavy_) detection_.unstable_assumed(w.heavy(), now);
    was_heavy_ = w.heavy();
}

void Control::tick() {
    if (distance_found_.exchange(false)) {
        distance_unknown_ = false;
        said(alerts_.revoke("DiscCalibrationMissing"));
    }
    if (grind_) {
        if (grind_->motor_on() && !motor_.keep()) {
            if (motor_running_) routine_->post(event::motor_stopped);
            motor_running_ = false;
            trace(std::string("# motor ended ") + (motor_.ran_out() ? "ran out" : "at its end"));
            grind_->motor_ended(motor_.ran_out());
        }
        if (ticks_since_value_ < 1000) ++ticks_since_value_;
        grind_->check_values(ticks_since_value_ * tick_ms / 1000.0);
        weighed();
        if (recipe_move_pending_ && grind_start_enabled_) execute_pending_move();
        if (disc_move_ && !moving_) {
            disc_move_ = false;
            std::lock_guard lock(move_mutex_);
            if (move_result_ != "there")
                start_failed_ = {{"recipe", routine_->recipe_index()}, {"ok", false}, {"failed", "AgsaNotReached"}, {"error", move_result_}};
            routine_->post(event::agsa_finished);
        }
        const long now = now_ms();
        detection_.tick(now);
        routine_->tick(now);
        devices_tick();
        trace_tick();
    }
    if (watchdog_ >= 0 && ticks_++ % watchdog_every == 0 && write(watchdog_, "1", 1) != 1) {
        // Nothing to do but go on: an unfed watchdog resets the board, which is the stop that is wanted.
    }
    if (routine_ && update_ticks_++ % (1000 / tick_ms) == 0) check_update();
    network_.watch();
}

void Control::trace_tick() {
    if (!trace_) return;
    const bool busy = grind_->busy() || routine_->running() || moving_;
    if (busy && !trace_->active()) {
        const auto d = moving_ ? std::nullopt : distance_dum();  // not read while a move reads it
        const nlohmann::json header = {{"version", COFFEE_VERSION},
                                       {"recipe", routine_->running() ? nlohmann::json(routine_->recipe_index()) : nlohmann::json(nullptr)},
                                       {"distance_um", d ? nlohmann::json(*d / 10.0) : nlohmann::json(nullptr)},
                                       {"overshoot_ug", grind_->overshoot_ug()},
                                       {"routine", routine_->screen()}};
        if (const auto e = trace_->begin(header.dump()); !e.empty()) {
            std::cout << "control = " << e << std::endl;
            trace_.reset();  // once refused, not asked again every tick
            return;
        }
        std::cout << "control = trace " << trace_->path() << std::endl;
        trace("# ms state scale_g line_g centre_g slope_gs stable motor motor_s permille process_mg routine portafilter jump_g");
        trace_idle_ticks_ = 0;
        trace_recipe_ = -2;
    }
    if (!trace_->active()) return;
    if (busy) {
        trace_idle_ticks_ = 0;
    } else if (++trace_idle_ticks_ > 3000 / tick_ms) {
        trace_->end("all idle 3 s");
        return;
    }
    // The recipe, when a routine runs, each time it changes: a move of the discs comes before its routine.
    if (const int r = routine_->running() ? routine_->recipe_index() : -1; r != trace_recipe_) {
        if (r >= 0) trace("# recipe " + std::to_string(r));
        trace_recipe_ = r;
    }
    // The discs' counter is not read here: a move reads it on a thread of its own.
    const auto& w = grind_->weigh();
    const auto live = grind_->live();
    char text[256];
    std::snprintf(text, sizeof text, "%s %.3f %.3f %.3f %.3f %d %d %.3f %d %ld %s %s %.1f", name(grind_->state()),
                  scale_.grams(), w.current(), w.centre(), w.slope(), w.stable() ? 1 : 0, grind_->motor_on() ? 1 : 0,
                  motor_.elapsed(), live.permille, live.weight_mg, routine_->screen().value("state", "-").c_str(),
                  name(detection_.state()), detection_.jump_g());
    trace(text);
}

// The stock's FirmwareUpdateManager, less its cloud [firmware]: an update it knows of raises NewFirmwareUpdateAvailable,
// whose details screen offers "Manual Firmware Update to" its version. Ours knows of one when coffee-update has staged
// a package that verified, newer than ours (available.version); the alert is revoked when there is none.
void Control::check_update() {
    std::string v = read_text(update_run_ + "/available.version").value_or("");
    if (v == COFFEE_VERSION) v.clear();
    update_available_ = v;
    if (!v.empty() && !alerts_.active("NewFirmwareUpdateAvailable")) said(alerts_.raise("NewFirmwareUpdateAvailable"));
    if (v.empty() && alerts_.active("NewFirmwareUpdateAvailable")) said(alerts_.revoke("NewFirmwareUpdateAvailable"));
    // The stock's watchdog of a web interface's upload (FirmwareUpdateManager::processTimeoutWebUiDownloadWatchdog
    // @0x32d774 [firmware]): started when the state becomes UPLOAD_STARTED or UPLOAD_IN_PROGRESS, it removes the state
    // file after 10 s and sets TIMEOUT with "Timeout during upload!" (machines-network-cloud-update.md 6). Ours starts
    // again at every change of the file, so an upload that goes on is never cut; one that stops, its page closed, leaves
    // no "Download in progress" on the panel, which has no button out of it.
    const std::string file = at(update_run_ + "/state.json");
    const std::string text = read_text(update_run_ + "/state.json").value_or("");
    if (!text.empty()) upload_timed_out_ = false;
    const auto j = nlohmann::json::parse(text, nullptr, false);
    const std::string st = j.is_object() ? j.value("state", "") : "";
    const long now = now_ms();
    if (st != "UPLOAD_STARTED" && st != "UPLOAD_IN_PROGRESS") {
        upload_seen_.clear();
    } else if (text != upload_seen_) {
        upload_seen_ = text, upload_seen_ms_ = now;
    } else if (now - upload_seen_ms_ >= upload_watchdog_ms) {
        std::remove(file.c_str());
        upload_seen_.clear();
        upload_timed_out_ = true;
        trace("# the upload stopped for 10 s: TIMEOUT");
    }
}

std::string Control::move(int counts) {
    if (moving_) return "the discs are moving";
    if (routine_->running() || grind_->busy()) return "grinding";
    // The stock's limits (clipAtAgsaLimits): the discs never driven past them.
    const double dum = stored_dum_ + counts * 10.0 / counts_per_um;
    if (dum < limit_lower_um() * 10 || dum > limit_upper_um * 10) {
        char why[96];
        std::snprintf(why, sizeof why, "%g µm is outside the stock's limits of %d to %d µm", std::round(dum) / 10, limit_lower_um(), limit_upper_um);
        return why;
    }
    start_mover(counts, 3, 0);
    return "";
}

void Control::start_mover(int counts, int tolerance, int timeout_ms) {
    if (mover_.joinable()) mover_.join();
    // processControllerBusyChanged: the store locked while the discs move.
    store_distance(true);
    moving_ = true;
    mover_ = std::thread([this, counts, tolerance, timeout_ms] {
        const auto error = adjustment_->go_to(counts, tolerance, timeout_ms);
        {
            std::lock_guard lock(move_mutex_);
            move_result_ = error.empty() ? "there" : error;
        }
        store_distance(false);
        moving_ = false;
    });
}

void Control::store_distance(bool locked) {
    if (!keeps_distance_ || !adjustment_) return;
    const auto c = adjustment_->count();
    // A counter that does not read leaves the store locked: where the discs are is not known.
    DdStore s{c ? static_cast<int>(std::lround(stored_dum_ + *c * 10.0 / counts_per_um)) : 0, locked || !c};
    if (!c) {
        std::string why;
        if (const auto old = read_dd_store(dd_store_, why)) s.ddd = old->ddd;
    }
    if (!write_dd_store(dd_store_, s)) std::cout << "control = " << dd_store_ << ": not written" << std::endl;
    // A drive ended: the distance is known again, as the stock's setLockedDdStoreValid.
    else if (!s.locked && distance_unknown_) distance_found_ = true;
}

std::optional<double> Control::distance_dum() const {
    const auto c = adjustment_ ? adjustment_->count() : std::nullopt;
    if (!c) return std::nullopt;
    return stored_dum_ + *c * 10.0 / counts_per_um;
}

// The controller's end of a grind: its run of the motor counted, and the stock's GrindStopped or GrindFailed.
void Control::ended(const nlohmann::json& result) {
    const double motor_s = result.value("motor_s", 0.0);
    if (motor_s > 0) {
        if (const auto e = database_.count_motor_run(motor_s); !e.empty()) std::cout << "control = counters: " << e << std::endl;
    }
    routine_->post(result.value("ok", false) ? event::grind_stopped : event::grind_failed);
    trace("# grind " + result.dump());
    std::cout << "control = grind " << result.dump() << std::endl;
}

// runGrinding's grindResult: one row of the grind log for a recipe's routine, its purges included (grinding.md 1.11).
void Control::routine_ended(const nlohmann::json& result) {
    last_routine_ = result;
    trace("# routine " + result.dump());
    for (const auto& a : routine_->take_alerts()) said(alerts_.raise(a));
    const int index = result.value("recipe", 0);
    if (index > 0 && result.value("outcome", "") != "NotStarted") {
        Database::GrindRow row;
        row.recipe_index = index;
        row.ddd = static_cast<int>(std::lround(distance_dum().value_or(stored_dum_)));
        row.duration_ms = static_cast<int>(std::lround(result.value("time_s", 0.0) * 1000));
        row.weight_mg = static_cast<int>(std::lround(std::max(0.0, result.value("weight_g", 0.0)) * 1000));
        row.successful = result.value("successful", false);
        if (const auto e = database_.log_grind(row); !e.empty()) std::cout << "control = grind log: " << e << std::endl;
        // A dose for the Wendougee machine, R451, is a recipe's routine that put out coffee, never a purge nor a grind
        // by hand: R451 takes its grind_id. A routine that failed with nothing in the cup (a 2.8 s Failure of 0 g
        // between two good doses `[live]`, 2026-12-05) is logged and is no dose, so the recipe and the number stay
        // the last real dose's. A new dose lapses a change still asking: its shot is past, and the next shot's asks.
        if (const auto last = database_.grind_log(1); last.is_array() && !last.empty() && is_dose(last[0])) {
            doses_ = last[0]["grind_id"].get<long>();
            dose_recipe_ = index;
            ares_lapse("a new dose was ground");
            bookoo_dose(index);
        }
    }
    std::cout << "control = routine " << result.dump() << std::endl;
}

bool Control::setting_on(const std::string& key) const { return database_.setting(key).value_or("") == "true"; }

long Control::setting_whole(const std::string& key) const {
    const auto t = database_.setting(key) ? database_.setting(key) : settings::default_of(key);
    try {
        return t ? std::stol(*t) : 0;
    } catch (const std::exception&) {
        return 0;
    }
}

long Control::now_ms() const {
    return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

RoutineConfig Control::routine_config() const {
    auto ms = [this](const char* key, int fallback, int least, int most) {
        int v = fallback;
        if (const auto t = database_.setting(key)) {
            try {
                v = std::stoi(*t);
            } catch (const std::exception&) {
            }
        }
        return std::clamp(v, least, most);
    };
    RoutineConfig c;
    c.dose_timeout_ms = ms("Grinding.DoseTimeout1ms", dose_default_ms, 0, a_minute_ms);
    c.purge_s = ms("Grinding.PurgeValueMs", purge_least_ms, purge_least_ms, purge_most_ms) / 1000.0;
    c.break_enabled = setting_on("Grinding.BreakFunctionEnabled");
    c.break_ms = ms("Grinding.BreakDuringShot1ms", 0, 0, a_minute_ms - 1);
    // ConfigManager::manualGrindDisplaysWeightNotTime, "weight" alone [inferred: anything else, and none, a time], and
    // setProgressState's test of the load cell; snapWeightToTarget, true unless set false [firmware].
    c.manual_shows_weight = database_.setting("Grinding.ManualGrind.DisplayedVariable").value_or("") == "weight" &&
                            !setting_on("Grinding.LoadCell.Disabled");
    c.snap_weight = database_.setting("Grinding.Gbw.SnapWeightToTarget").value_or("") != "false";
    return c;
}

std::optional<RoutineRecipe> Control::recipe(int index) const {
    for (const auto& r : database_.recipes()) {
        if (r.value("recipe_index", 0) != index || r.value("active", 0) == 0) continue;
        RoutineRecipe out{index, r.value("mode", ""), std::nullopt};
        if (r["amount"].is_number()) out.amount = r["amount"].get<double>() / 1000;  // mg to g, ms to s
        return out;
    }
    return std::nullopt;
}

int Control::limit_lower_um() const {
    if (const auto v = database_.setting("Grinding.Agsa.LimitLower1um")) {
        try {
            const int um = std::stoi(*v);
            if (um >= limit_lower_least_um && um < limit_lower_past_um) return um;
        } catch (const std::exception&) {
        }
    }
    return limit_lower_default_um;
}

// AgsaMotionScheduler::ddForRecipe: the recipe's distance clipped to the stock's limits (clipAtAgsaLimits), as counts.
std::optional<int> Control::recipe_counts(int index) const {
    for (const auto& r : database_.recipes()) {
        if (r.value("recipe_index", 0) != index || !r["coarseness_um"].is_number()) continue;
        const double um = std::clamp(r["coarseness_um"].get<double>(), static_cast<double>(limit_lower_um()), static_cast<double>(limit_upper_um));
        return static_cast<int>(std::lround((um * 10 - stored_dum_) * counts_per_um / 10));
    }
    return std::nullopt;
}

// ensureAgsaCompleted: the discs to the recipe's distance, within the stock's 0.4 µm and its timeout.
int Control::drive_discs(const RoutineRecipe& r) {
    if (r.index <= 0) return 0;
    const auto counts = recipe_counts(r.index);
    if (!counts) return 0;
    if (moving_) return -1;
    const auto c = adjustment_->count();
    if (!c) {
        start_failed_ = {{"recipe", r.index}, {"ok", false}, {"failed", "AgsaNotReached"}, {"error", "the discs' counter does not read"}};
        return -1;
    }
    last_recipe_ = r.index, last_counts_ = *counts;
    if (std::abs(*c - *counts) <= reached_counts) return 0;
    start_mover(*counts, reached_counts, Adjustment::stock_timeout_ms(*counts - *c));
    disc_move_ = true;
    return 1;
}

// GrindingService::recipeMainGrind (its coroutine's body @0x3781c0 to 0x378218, and 0x378a68) [firmware]:
// by time, Recipe::getTime; then, when ConfigManager::adjustGrindTimeForCustomDd (Grinding.AdjustTimeForCustomDd,
// false when unset, @0x2e0784) or GbsService::recipeHasAnyGbs of the recipe (GbS, grinding to a coffee machine's
// shots, is not ported: never), and AgsaDdSensorConfig::isDdSensorValid (here the discs' counter reads), the time
// GrindTimeAdjustmentService::adjustTime gives for the sensor's ddValue, the distance the discs are at in tenths of a
// µm, taken when valid, which it is by time. It is read when the main grind begins, after the discs' drive. A grind
// with no recipe behind it (ours, Api) has no time to adjust.
double Control::main_time_s(const RoutineRecipe& r) const {
    const double time_s = r.amount.value_or(0);
    if (r.index <= 0 || !setting_on("Grinding.AdjustTimeForCustomDd")) return time_s;
    const auto dum = distance_dum();
    if (!dum) return time_s;
    for (const auto& x : database_.recipes())
        if (x.value("recipe_index", 0) == r.index && x["amount"].is_number() && x["coarseness_um"].is_number())
            return static_cast<double>(adjusted_time_ms(std::lround(x["amount"].get<double>()), std::lround(x["coarseness_um"].get<double>()),
                                                        std::lround(*dum))) /
                   1000;
    return time_s;
}

// AgsaMotionScheduler::changeRecipeDd @0x259230 [firmware], after a recipe's distance is edited: the distance given is
// only logged ("newDd(unused)"), the recipe's own re-read; skipped unless the recipe is the one the discs were last
// sent to ("not last executed recipe"), unless that distance differs from the last command ("unchanged data"), and
// unless Agsa.AgsaUponRecipeChange is on ("user config"; ConfigManager::agsaUponRecipeChange @0x2e06a4: false when
// unset). Then the move is held while a menu is open (motionPending) and made when it is left, else at once. Here the
// discs are sent to a recipe's distance only by its grind, so that is the last executed recipe.
// `by_sync`, a distance Grind by Sync gave: moved whatever Agsa.AgsaUponRecipeChange says, as the stock's
// processRecipeChangeTimeout moves for a distance its GbS gave (burr-distance-2.md 4.3), and to that recipe, the one
// of the last dose, even when the discs were last sent elsewhere: the shot after is ground at it, not first driven.
void Control::change_recipe_dd(int index, bool by_sync) {
    const auto counts = recipe_counts(index);
    if (!counts || (index != last_recipe_ && !by_sync)) return;
    if (index == last_recipe_ && last_counts_ && *last_counts_ == *counts) return;
    if (!by_sync && !setting_on("Agsa.AgsaUponRecipeChange")) return;
    last_recipe_ = index;
    recipe_move_pending_ = true;
    if (grind_start_enabled_) execute_pending_move();
}

// executePendingMotion @0x25bfd4 by way of executeDirectMotion: the recipe's distance read again, then the drive. Only
// a drive that starts becomes the last command; a refused one says why in the state's "move".
void Control::execute_pending_move() {
    // Held, not refused, while a grind's routine runs or the discs already move: made once they are free (tick).
    if (!recipe_move_pending_ || routine_->running() || grind_->busy() || moving_) return;
    recipe_move_pending_ = false;
    const auto counts = recipe_counts(last_recipe_);
    if (!counts) return;
    // A grind that came first drove there already.
    if (const auto c = adjustment_->count(); c && std::abs(*c - *counts) <= reached_counts) {
        last_counts_ = *counts;
        return;
    }
    const std::string error = move(*counts);
    if (error.empty()) {
        last_counts_ = *counts;
        return;
    }
    std::lock_guard lock(move_mutex_);
    move_result_ = error;
}

std::string Control::start(Trigger trigger, std::optional<RoutineRecipe> r, bool detected) {
    if (routine_->running() || grind_->busy()) return "already grinding";
    if (moving_) return "the discs are moving";
    if (loadcell_ && loadcell_->running()) return "the load cell is being calibrated";
    if (disc_.open) return "the discs are being calibrated";
    start_failed_ = nullptr;
    return routine_->start(trigger, std::move(r), detected, now_ms()) ? "" : "already grinding";
}

static std::optional<int> selected(const Database& db) {
    if (const auto v = db.setting("Grinding.SelectedRecipeIndex")) {
        try {
            return std::stoi(*v);
        } catch (const std::exception&) {
        }
    }
    return std::nullopt;
}

// Where the stock leaves the discs after a calibration, at the lower limit when they are under it (ensureAgsaIsWithinLimit
// as the menu is left), ours sends them to the selected recipe's distance at once, within the stock's limits as every
// drive is [my decision, 2026-12-04]. The drive is that recipe's, as its grind's would be: the last command.
void Control::drive_to_selected_recipe() {
    const auto index = selected(database_);
    if (!index || moving_) return;
    const auto counts = recipe_counts(*index);
    const auto c = adjustment_->count();
    if (!counts || !c) return;
    last_recipe_ = *index, last_counts_ = *counts;
    if (std::abs(*c - *counts) <= reached_counts) return;
    std::cout << "control = after the disc calibration: to recipe " << *index << "'s distance" << std::endl;
    // No time limit, as {"do":"distance"}'s: a drive of ours, not a grind's, bounded by go_to's 40 pulses of at most
    // 2 s; the stock's grind timeout leaves no room for the swing-back on a long way up.
    start_mover(*counts, reached_counts, 0);
}


bool Control::start_if_allowed(std::optional<int> detected, Trigger trigger) {
    if (!grind_start_enabled_ && !special_) return false;
    // The special recipe before every other (startGrindIfAllowed @0x3814f4).
    if (special_) return alerts_.grind_attempt(), start(trigger, special_).empty();
    // AlertManager::grindAttempt once a recipe is there to grind (startGrindIfAllowed @0x381660).
    if (const auto index = selected(database_); index && recipe(*index))
        return alerts_.grind_attempt(), start(trigger, recipe(*index)).empty();
    if (detected && recipe(*detected))
        return alerts_.grind_attempt(), start(trigger, recipe(*detected), true).empty();
    return false;
}

// handlePortafilterDetectionInsert @0x391c54.
void Control::portafilter_inserted(std::optional<int> r, bool unstable) {
    if (load_cell_disabled_) return;
    if (unstable) {
        const auto index = selected(database_);
        const auto sel = index ? recipe(*index) : std::nullopt;
        if (!sel || sel->mode == "ByWeight") {
            said(alerts_.raise("UnreliableGbwOperation"));
            return;
        }
    }
    if (routine_->running()) {
        routine_->post(event::pf_insert);
        return;
    }
    start_if_allowed(r, Trigger::PortafilterDetection);
}

// handlePortafilterFastSwap @0x392220.
void Control::portafilter_swapped() {
    if (load_cell_disabled_) return;
    if (routine_->running()) {
        routine_->post(event::pf_insert);
        return;
    }
    if (!start_if_allowed(std::nullopt, Trigger::PortafilterDetection)) said(alerts_.raise("FastPortafilterSwapDetected"));
}

// handlePortafilterDetectionRemove @0x373ecc.
void Control::portafilter_removed() {
    said(alerts_.revoke("FastPortafilterSwapDetected"));
    routine_->post(event::pf_remove);
}

// The buttons as GrindingService's handlers take them: while a routine runs each only queues its event; else a click
// or long press starts one (handleTopButtonSingleClicked @0x380ec0, handleTopButtonLongPressed @0x3811dc,
// handleJogDialLongPressed @0x381954), with a recipe selected and the screen allowing it.
std::string Control::button(const std::string& name, const std::string& ev) {
    const bool running = routine_->running();
    auto queue = [&](unsigned e) {
        if (running) routine_->post(e);
        return std::string();
    };
    // handleTopButtonSingleClicked and handleTopButtonLongPressed tell the alerts of a grind attempt first of all;
    // handleJogDialLongPressed by way of startGrindIfAllowed, once a grind may start (below).
    if (name == "top" && (ev == "click" || ev == "long")) alerts_.grind_attempt();
    auto begin_with = [&](Trigger t) -> std::string {
        if (running) return "";
        if (special_ && t == Trigger::JogLongPress) return alerts_.grind_attempt(), start(t, special_);
        if (!grind_start_enabled_) return "the screen does not allow a grind";
        const auto index = selected(database_);
        if (!index || !recipe(*index)) return "no recipe selected";
        if (t == Trigger::JogLongPress) alerts_.grind_attempt();
        return start(t, recipe(*index));
    };
    if (name == "top" && ev == "pressed") return queue(event::top_pressed);
    if (name == "top" && ev == "released") return queue(event::top_released);
    if (name == "top" && ev == "click") return begin_with(Trigger::TopClick);
    if (name == "top" && ev == "long") return begin_with(Trigger::TopLongPress);
    if (name == "jog" && ev == "click") return queue(event::pause);
    if (name == "jog" && ev == "long") return begin_with(Trigger::JogLongPress);
    if (name == "home" && ev == "click") return queue(event::home);
    return "no such button or event";
}

void Control::load_portafilters() {
    std::vector<Portafilter> pfs;
    for (const auto& row : database_.portafilters())
        pfs.push_back({row.value("portafilter_id", 0), row.value("weight_mg", 0L), row.value("weight_tolerance_mg", 2000L),
                       row["recipe_index"].is_number_integer() ? row["recipe_index"].get<int>() : -1});
    detection_.set_portafilters(std::move(pfs), [this](int index) { return recipe(index).has_value(); });
}

namespace {

// PortafilterManager [firmware] (by-namespace/PortafilterManager.c): at most 6 portafilters (portafiltersExhausted
// @0x3e1000: more than 5); a new one's tolerance 2 g (addNewPortafilter @0x3e19c0); the tolerance within
// RecipeMetrics.portafilterWeightToleranceRange, 0.5 to 10.0 g (RecipeMetrics.c, its property 12), the range its
// screen gives.
constexpr std::size_t most_portafilters = 6;
constexpr long new_tolerance_mg = 2000, least_tolerance_mg = 500, most_tolerance_mg = 10000;

struct Stored {
    long id, weight_mg, tolerance_mg;
};

// checkOverlap @0x3e1148: bit i for each stored portafilter, SKIP left out, whose weight is nearer the given one than
// their two tolerances together.
unsigned overlap(const std::vector<Stored>& pfs, long weight_mg, long tolerance_mg, int skip) {
    unsigned mask = 0;
    for (std::size_t i = 0; i < pfs.size(); ++i)
        if (static_cast<int>(i) != skip && std::labs(pfs[i].weight_mg - weight_mg) < pfs[i].tolerance_mg + tolerance_mg) mask |= 1u << i;
    return mask;
}

// addNewPortafilter's weight in mg @0x3e1b00: rounded to whole grams, half away from 0.
long whole_grams_mg(long mg) { return (mg < 0 ? (mg - 500) / 1000 : (mg + 500) / 1000) * 1000; }

}  // namespace

// The stock's PortafilterManager edits, each answered with its PortafilterEditResult: Success, UnspecifiedError,
// PortafiltersExhausted, or RangeOverlap with the overlap's mask. setPortafilterWeight @0x3e233c and
// setPortafilterWeightTolerance @0x3e1ff8 keep the weight in mg as it is given; only a new one's is rounded.
nlohmann::json Control::portafilter_edit(const nlohmann::json& request) {
    auto result = [](const std::string& r, unsigned mask = 0, const std::string& why = "") {
        nlohmann::json a = {{"ok", r == "Success"}, {"result", r}};
        if (r == "RangeOverlap") a["overlap_mask"] = mask;
        if (r != "Success") a["error"] = why.empty() ? r : why;
        return a;
    };
    std::vector<Stored> pfs;
    for (const auto& row : database_.portafilters())
        pfs.push_back({row.value("portafilter_id", 0L), row.value("weight_mg", 0L), row.value("weight_tolerance_mg", 0L)});
    const std::string action = request.value("action", "");
    auto number = [&](const char* key, long& to) {
        if (!request.contains(key) || !request[key].is_number_integer()) return false;
        to = request[key].get<long>();
        return true;
    };
    long weight = 0, tolerance = 0, index = -1;
    if (action == "add") {
        if (!number("weight_mg", weight)) return result("UnspecifiedError", 0, "add needs weight_mg, a whole number");
        if (pfs.size() >= most_portafilters) return result("PortafiltersExhausted");
        weight = whole_grams_mg(weight);
        if (const unsigned m = overlap(pfs, weight, new_tolerance_mg, -1)) return result("RangeOverlap", m);
        if (!database_.add_portafilter(weight, new_tolerance_mg)) return result("UnspecifiedError", 0, "the database did not take it");
    } else if (action == "weight" || action == "tolerance" || action == "delete") {
        // An index outside the list: UnspecifiedError.
        if (!number("index", index) || index < 0 || index >= static_cast<long>(pfs.size())) return result("UnspecifiedError", 0, "no such portafilter");
        Stored pf = pfs[static_cast<std::size_t>(index)];
        if (action == "delete") {
            if (const auto e = database_.remove_portafilter(pf.id); !e.empty()) return result("UnspecifiedError", 0, e);
        } else {
            if (action == "weight" && !number("weight_mg", weight)) return result("UnspecifiedError", 0, "weight needs weight_mg, a whole number");
            if (action == "tolerance" && (!number("tolerance_mg", tolerance) || tolerance < least_tolerance_mg || tolerance > most_tolerance_mg))
                return result("UnspecifiedError", 0, "a tolerance from 0.5 to 10.0 g");
            long& field = action == "weight" ? pf.weight_mg : pf.tolerance_mg;
            const long to = action == "weight" ? weight : tolerance;
            // The same value: nothing written, Success.
            if (to == field) return result("Success");
            field = to;
            if (const unsigned m = overlap(pfs, pf.weight_mg, pf.tolerance_mg, static_cast<int>(index))) return result("RangeOverlap", m);
            if (const auto e = database_.update_portafilter(pf.id, pf.weight_mg, pf.tolerance_mg); !e.empty()) return result("UnspecifiedError", 0, e);
        }
    } else {
        return result("UnspecifiedError", 0, "portafilter needs action: add, weight, tolerance or delete");
    }
    load_portafilters();
    return result("Success");
}

// RecipeManager::setPortafilterMask @0x3ebd54 on PortafilterManager::setMaskForRecipe @0x3e1e0c [firmware]: each
// portafilter of the recipe whose bit is clear loses it; each other one whose bit is set takes it (the screen offers
// only those of no other recipe).
nlohmann::json Control::portafilter_mask(const nlohmann::json& request) {
    if (!request["recipe"].is_number_integer() || !request["mask"].is_number_unsigned())
        return {{"ok", false}, {"error", "portafilter_mask needs recipe and mask, whole numbers"}};
    const int recipe_index = request["recipe"].get<int>();
    const auto mask = request["mask"].get<unsigned long>();
    bool there = false;
    for (const auto& r : database_.recipes()) there = there || r.value("recipe_index", 0) == recipe_index;
    if (!there) return {{"ok", false}, {"error", "no recipe " + std::to_string(recipe_index)}};
    const auto rows = database_.portafilters();
    std::string e;
    for (std::size_t i = 0; i < rows.size() && e.empty(); ++i) {
        const auto& row = rows[i];
        const bool of_recipe = row["recipe_index"].is_number_integer() && row["recipe_index"].get<int>() == recipe_index;
        const bool bit = i < 32 && (mask >> i & 1u);
        if (of_recipe && !bit) e = database_.set_portafilter_recipe(row.value("portafilter_id", 0L), std::nullopt);
        else if (!of_recipe && bit) e = database_.set_portafilter_recipe(row.value("portafilter_id", 0L), recipe_index);
    }
    load_portafilters();
    return e.empty() ? nlohmann::json{{"ok", true}} : nlohmann::json{{"ok", false}, {"error", e}};
}

namespace {

std::string trimmed(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

}  // namespace

// InfoMenu.qml's Machine Info and Release Notes [firmware]:
// - Grinder SN: machineConfig.grinderSn, "Invalid" when there is none;
// - HMI SN: At24c16Driver::serialNo, the board's serial number as U-Boot reads it from the board and leaves it in the
//   device tree, /proc/device-tree/hde/sernr: read up to its first NUL and trimmed, its colons removed
//   (readEepromData @0x222864, QString::replace(":", "")); "35:65:9A" there [live] is "35659A";
// - Software Version: PackageVersionReader::fullVersion, "V%1-%2" of VERSION_NO and BUILD_NO ("V01.16-24" [live]);
//   ours is this program's, COFFEE_VERSION, in the same form (CMakeLists.txt);
// - Release Notes: ReleaseNotesManager::releaseNotes, /db/releaseNotes/releaseNotes-<comparableVersion>.txt of the
//   running version (FirmwareUpdateManager::create @0x31b510), written when the cloud announced it; the row only when
//   they are not empty. Ours come with the image, in release-notes.txt.
nlohmann::json Control::info() const {
    const auto sn = database_.machine_config("grinderSn");
    std::string hmi = read_text("/proc/device-tree/hde/sernr").value_or("");
    hmi = hmi.substr(0, hmi.find('\0'));
    std::erase(hmi, ':');
    return {{"ok", true},
            {"grinder_sn", sn && sn->is_string() && !sn->get<std::string>().empty() ? *sn : nlohmann::json("Invalid")},
            {"hmi_sn", trimmed(hmi)},
            // HsgConfig.json's grinderType, which the stock's web pages name (systemInfo.php): 5 E64 WS, 6 E64 TS.
            {"grinder_type", [&] { const auto t = database_.machine_config("grinderType"); return t && t->is_number_integer() ? t->get<int>() : 0; }()},
            {"software_version", COFFEE_VERSION},
            {"release_notes", trimmed(read_text(COFFEE_RELEASE_NOTES).value_or(""))},
            {"certificate_sha256", certificate_sha256()}};
}

// The web app's HTTPS certificate's SHA-256 fingerprint, as coffee-app writes it beside the certificate
// (../app/system.hpp, web.sha256): 32 upper-case hex pairs joined by colons, as browsers show it; "" when there is none
// or it is not that.
std::string Control::certificate_sha256() {
    const std::string f = trimmed(read_text("/data/coffee-app/web.sha256").value_or(""));
    if (f.size() != 32 * 3 - 1) return "";
    for (size_t i = 0; i < f.size(); ++i)
        if (i % 3 == 2 ? f[i] != ':' : !std::isxdigit(static_cast<unsigned char>(f[i])) || std::islower(static_cast<unsigned char>(f[i])))
            return "";
    return f;
}

void Control::finish() {
    motor_.stop();
    if (mover_.joinable()) mover_.join();
    if (keeps_distance_) {
        // Ours keeps the distance: the discs stay, and the store says where, still locked if it was not known.
        store_distance(distance_unknown_);
    } else if (adjustment_ && adjustment_->count() && *adjustment_->count() != 0) {
        // Where the stock left the discs: it carries their distance forward from a counter that starts at 0.
        adjustment_->go_to(0);
    }
    adjustment_.reset();
    // The watchdog is left open and unfed, never closed with its magic 'V': rcS reboots within seconds, and should it
    // not, the board resets by itself.
}

void Control::apply_time_zone() const {
    // The zone's file of the tz database (Buildroot's tzdata); none there, the system's stays as it is.
    const std::string zone = database_.setting("timezoneId").value_or(settings::default_of("timezoneId").value_or("UTC"));
    const std::string file = "/usr/share/zoneinfo/" + zone;
    if (::access((root + file).c_str(), R_OK) != 0) {
        std::cout << "control = time zone " << zone << ": no " << file << std::endl;
        return;
    }
    // /etc/localtime is a link to /run/localtime in our image (../../os/board/post-build.sh): the zone is set there, so
    // that it is set with the root filesystem read-only, and again at each start from the setting.
    const std::string link = root + "/run/localtime", fresh = link + ".coffee";
    unlink(fresh.c_str());
    if (symlink(file.c_str(), fresh.c_str()) != 0 || rename(fresh.c_str(), link.c_str()) != 0)
        std::cout << "control = time zone " << zone << ": " << std::strerror(errno) << std::endl;
}

nlohmann::json Control::state() const {
    nlohmann::json s;
    s["ok"] = true;
    s["weight_g"] = rounded(scale_.grams(), 0.01);
    s["trend_gs"] = rounded(scale_.filter().slope(), 0.01);
    s["stable"] = scale_.filter().stable();
    s["values"] = scale_.filter().samples();
    const auto c = adjustment_ ? adjustment_->count() : std::nullopt;
    if (c) {
        s["counts"] = *c;
        s["distance_um"] = rounded(*distance_dum() / 10.0, 0.01);
    } else {
        s["counts"] = nullptr;
    }
    s["stored_um"] = stored_dum_ / 10.0;
    // Where the discs were last sent, a recipe's distance or one of the disc distance screen: the sensor's targeted
    // distance, which fakeTargetedDdValue snaps to; null before any.
    s["target_um"] = last_counts_ ? nlohmann::json(rounded((stored_dum_ + *last_counts_ * 10.0 / counts_per_um) / 10, 0.01)) : nlohmann::json(nullptr);
    // Whether ours keeps the discs' distance (the replacement), and whether it is known.
    s["keeps_distance"] = keeps_distance_;
    s["distance_known"] = !distance_unknown_;
    s["dd_limits_um"] = {limit_lower_um(), limit_upper_um};
    s["moving"] = moving_.load();
    {
        std::lock_guard lock(move_mutex_);
        s["move"] = move_result_;
    }
    s["grinding"] = routine_->running() || grind_->busy();
    s["grind"] = grind_->progress();
    if (routine_->running() && moving_) s["grind"]["state"] = "WaitForDiscs";
    s["routine"] = {{"running", routine_->running()}, {"trigger", routine_->running() ? name(routine_->trigger()) : ""},
                    {"recipe", routine_->recipe_index()}, {"pause", name(routine_->pause_state())},
                    {"uses_top_button", routine_->uses_top_button()}, {"screen", routine_->screen()}};
    s["last_routine"] = last_routine_;
    s["start_failed"] = start_failed_;
    s["last_grind"] = grind_->result();
    s["portafilter"] = {{"state", name(detection_.state())}, {"jump_g", rounded(detection_.jump_g(), 0.1)}};
    s["portafilter"]["recipe"] = detection_.recipe() ? nlohmann::json(*detection_.recipe()) : nlohmann::json(nullptr);
    s["portafilter"]["id"] = detection_.id() ? nlohmann::json(*detection_.id()) : nlohmann::json(nullptr);
    s["alerts"] = alerts_.list();
    s["alert_urgency"] = static_cast<int>(alerts_.urgency());
    s["popup"] = alerts_.popup();  // AlertManager::popupAlert, and activePopupsCount
    s["popups"] = alerts_.popups_count();
    s["portafilter"]["index"] = detection_.index().value_or(-1);  // detectedPortafilterIndex, -1 none
    s["portafilter"]["scan"] = scan_;
    s["grind_start_enabled"] = grind_start_enabled_;
    s["selected_recipe"] = selected(database_) ? nlohmann::json(*selected(database_)) : nlohmann::json(nullptr);
    // The stock's own weighing, as the grinding sees it: its weight before any tare, and its "stable".
    s["grind_weight_g"] = rounded(grind_->weigh().current(), 0.01);
    s["grind_stable"] = grind_->weigh().stable();
    s["overshoot_ug"] = grind_->overshoot_ug();
    s["imported"] = database_.imported().value_or("");
    s["radio"] = radio_.state();
    // The Wendougee link: off once coffee-ares has been quiet for ares_quiet_ms, the adjustment kept regardless.
    const bool ares_heard = ares_said_ms_ >= 0 && now_ms() - ares_said_ms_ <= ares_quiet_ms;
    s["ares"] = {{"link", ares_heard ? ares_link_ : "off"}, {"peer", ares_heard ? ares_peer_ : ""}, {"adjustment", ares_adjustment_},
                 {"asking", ares_asking_}, {"doses", doses_}, {"dose_recipe", dose_recipe_},
                 {"paired", database_.setting("Wendougee.Peer").value_or("")}};
    s["bookoo"] = bookoo_state();
    s["loadcell_calibration"] = loadcell_ ? loadcell_->state() : nlohmann::json(nullptr);
    s["disc_calibration"] = {{"open", disc_.open}, {"motor", disc_.motor}, {"overcurrent", disc_.overcurrent},
                             {"rotate_counter", disc_.rotate_counter}, {"ask_store", disc_.asked}, {"message", disc_.message},
                             {"ask_shift", disc_.ask_shift}, {"shift_um", disc_.shift_um},
                             {"max_run_timeout", disc_.max_run_timeout}};
    s["special_recipe"] = special_ ? nlohmann::json{{"mode", special_->mode}, {"amount", special_->amount.value_or(0)}} : nlohmann::json(nullptr);
    s["lower_limit_um"] = limit_lower_um();
    // The update: the version staged, none when there is none; and coffee-update's state, the stock's
    // FirmwareUpdateState.json, which the firmware update screen follows.
    s["update"] = {{"available", update_available_.empty() ? nlohmann::json(nullptr) : nlohmann::json(update_available_)}, {"state", nullptr}};
    if (std::ifstream in(at(update_run_ + "/state.json")); in) {
        auto j = nlohmann::json::parse(in, nullptr, false);
        if (j.is_object()) s["update"]["state"] = j;
    } else if (upload_timed_out_) {
        s["update"]["state"] = {{"state", "TIMEOUT"}, {"progress", 0}, {"errorReason", "Timeout during upload!"}, {"timeout", 0}};
    }
    return s;
}

nlohmann::json Control::handle(const nlohmann::json& request) {
    auto answer = handle_one(request);
    if (request.is_object() && answer.value("ok", false)) {
        const std::string what = request.value("do", "");
        if (what == "distance" || what == "move" || (what == "recipe" && request.value("field", "") == "coarseness")) {
            // A distance set by hand lapses a change still asking: it was reckoned from the distance before.
            ares_lapse("a distance was changed by hand");
            ares_adjustment_ = nullptr;
        }
    }
    return answer;
}

nlohmann::json Control::ares(const nlohmann::json& request) {
    auto refuse = [](const std::string& why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    if (request.contains("adjustment")) {
        const auto& a = request["adjustment"];
        for (const char* k : {"direction", "size", "counter"})
            if (!a.is_object() || !a.contains(k) || !a[k].is_number_integer() || a[k].get<long>() < 0 || a[k].get<long>() > 65535)
                return refuse("an adjustment needs direction, size and counter, each 0 to 65535");
        if (a["direction"].get<long>() > 2) return refuse("an adjustment's direction is 0 finer, 1 coarser or 2 none");
        // Only the paired machine's, and one a dose ground (../../research/wendougee-link.md, "On the grinder's side").
        const std::string paired = database_.setting("Wendougee.Peer").value_or("");
        if (paired.empty()) return refuse("no Data S is paired");
        if (ares_peer_ != paired) return refuse("not from the paired Data S, " + paired);
        if (ares_dose_taken_ >= 0 && doses_ == ares_dose_taken_) return refuse("no dose ground since the last adjustment");
        ares_dose_taken_ = doses_;
        ares_adjustment_ = {{"direction", a["direction"]}, {"size", a["size"]}, {"counter", a["counter"]}, {"at", now_utc()}};
        ares_asking_ = nullptr;
        ares_offer();
        nlohmann::json line = ares_adjustment_;
        line["recipe"] = dose_recipe_;
        line["doses"] = doses_;
        if (const auto d = distance_dum()) line["distance_um"] = rounded(*d / 10.0, 0.1);
        ares_record(line);
        return {{"ok", true}, {"adjustment", ares_adjustment_}};
    }
    if (request.contains("answer")) {
        if (!ares_asking_.is_object() || !request["answer"].is_number_integer() || request["answer"].get<long>() != ares_asking_.value("id", 0L))
            return refuse("no such change asks");
        if (!request.contains("apply") || !request["apply"].is_boolean()) return refuse("an answer needs apply, true or false");
        const auto change = ares_asking_;
        ares_asking_ = nullptr;
        if (!request["apply"].get<bool>()) {
            ares_adjustment_["state"] = "declined";
            ares_record({{"at", now_utc()}, {"answer", change["id"]}, {"state", "declined"}});
            return {{"ok", true}};
        }
        if (const auto e = ares_apply(change); !e.empty()) {
            ares_adjustment_["state"] = "failed";
            ares_adjustment_["why"] = e;
            ares_record({{"at", now_utc()}, {"answer", change["id"]}, {"state", "failed"}, {"why", e}});
            return refuse(e);
        }
        ares_record({{"at", now_utc()}, {"answer", change["id"]}, {"state", "applied"}});
        return {{"ok", true}};
    }
    if (request.value("pair", false)) {
        if (ares_peer_.empty() || ares_said_ms_ < 0 || now_ms() - ares_said_ms_ > ares_quiet_ms) return refuse("no Data S is connected");
        std::string text;
        if (const auto wrong = settings::check("Wendougee.Peer", ares_peer_, text); !wrong.empty()) return refuse(wrong);
        if (const auto e = database_.set_setting("Wendougee.Peer", text); !e.empty()) return refuse(e);
        return {{"ok", true}, {"paired", text}};
    }
    if (request.value("forget", false)) {
        if (const auto e = database_.set_setting("Wendougee.Peer", ""); !e.empty()) return refuse(e);
        return {{"ok", true}};
    }
    const std::string link = request.value("link", "");
    if (link != "advertising" && link != "connected" && link != "linked" && link != "disabled")
        return refuse("ares needs link: advertising, connected, linked or disabled; an adjustment; or an answer");
    ares_link_ = link;
    ares_peer_ = request.contains("peer") && request["peer"].is_string() ? request["peer"].get<std::string>() : "";
    ares_said_ms_ = now_ms();
    return {{"ok", true}};
}

// What becomes of the machine's adjustment, said in its "state": "shown" with Wendougee.ApplyAdjustments off, or with
// nothing to change (direction none, no recipe ground yet, the distance the same); else the recipe of the last dose
// moved by size × Wendougee.StepTenthsUm, finer smaller, cut to Wendougee.MaxChangeUm, in whole µm within the stock's
// range: "applied" at once when the change is at most Wendougee.AskAboveUm and the machine's size is not its most; else
// "asking", until the screen's answer. The machine
// decides the direction and the size from its own shot; the grinder only turns its steps into µm.
void Control::ares_offer() {
    auto& a = ares_adjustment_;
    a["state"] = "shown";
    if (!setting_on("Wendougee.ApplyAdjustments")) return;
    const long direction = a["direction"], size = a["size"];
    if (direction == 2 || size == 0) return;
    if (dose_recipe_ <= 0) return void(a["why"] = "no recipe ground since the start");
    long from = -1;
    for (const auto& r : database_.recipes())
        if (r.value("recipe_index", 0) == dose_recipe_ && r["coarseness_um"].is_number()) from = std::lround(r["coarseness_um"].get<double>());
    if (from < 0) return void(a["why"] = "recipe " + std::to_string(dose_recipe_) + " has no distance");
    // The machine's size is its shot's error in 0.1 s, cut at 16: 16 says only "far off", not how far, and always
    // asks. The change is cut to Wendougee.MaxChangeUm.
    const bool maxed = size >= 16;
    const long wanted = std::lround(static_cast<double>(size) * setting_whole("Wendougee.StepTenthsUm") / 10.0);
    const long by = std::min(wanted, setting_whole("Wendougee.MaxChangeUm"));
    const long least = std::max<long>(dd_range_least_um, limit_lower_um()), most = std::min<long>(dd_range_most_um, limit_upper_um);
    const long to = std::clamp(direction == 0 ? from - by : from + by, least, most);
    if (to == from) return void(a["why"] = "the same distance");
    nlohmann::json change{{"id", ares_next_id_++}, {"recipe", dose_recipe_}, {"from_um", from}, {"to_um", to},
                          {"direction", direction}, {"size", size}};
    if (maxed) change["maxed"] = true;
    if (by < wanted) change["cut_from_um"] = wanted;
    a["change"] = change;
    if (maxed || std::labs(to - from) > setting_whole("Wendougee.AskAboveUm")) {
        a["state"] = "asking";
        ares_asking_ = change;
        return;
    }
    if (const auto e = ares_apply(change); !e.empty()) a["state"] = "failed", a["why"] = e;
}

// The change made: the recipe's distance set, its time scaled with it when Grinding.AdjustTimeForCustomDd asks it
// (setRecipeDdWithTimeAdjustment's), then changeRecipeDd, as a user's change of it on the recipe's screen.
std::string Control::ares_apply(const nlohmann::json& change) {
    const int recipe = change["recipe"];
    auto r = handle_one({{"do", "recipe"}, {"recipe", recipe}, {"field", "coarseness"}, {"value", change["to_um"]},
                         {"adjust_time", setting_on("Grinding.AdjustTimeForCustomDd")}});
    if (!r.value("ok", false)) return r.value("error", "the recipe's distance was refused");
    change_recipe_dd(recipe, true);
    ares_adjustment_["state"] = "applied";
    std::cout << "control = the Wendougee machine's adjustment applied: " << change.dump() << std::endl;
    return "";
}

// A grind log row that is a dose: completed, or a gram or more in the cup.
bool Control::is_dose(const nlohmann::json& row) {
    if (!row.is_object() || !row["grind_id"].is_number_integer()) return false;
    const auto& ok = row["successful"];
    return (ok.is_number() && ok.get<double>() != 0) || (ok.is_boolean() && ok.get<bool>()) ||
           (row["weight_mg"].is_number() && row["weight_mg"].get<double>() >= 1000);
}

// The change still asking, if there is one, taken back unanswered and recorded "lapsed", with why.
void Control::ares_lapse(const std::string& why) {
    if (!ares_asking_.is_object()) return;
    const auto id = ares_asking_["id"];
    ares_asking_ = nullptr;
    if (ares_adjustment_.is_object()) ares_adjustment_["state"] = "lapsed", ares_adjustment_["why"] = why;
    ares_record({{"at", now_utc()}, {"answer", id}, {"state", "lapsed"}, {"why", why}});
}

void Control::record(const std::string& path, const nlohmann::json& line) {
    if (path.empty()) return;
    struct stat st{};
    if (::stat(path.c_str(), &st) == 0 && st.st_size > 1024 * 1024) {
        const std::string old = path.substr(0, path.size() - 6) + ".old.jsonl";
        std::rename(path.c_str(), old.c_str());
    }
    std::ofstream out(path, std::ios::app);
    out << line.dump() << "\n";
    if (!out) std::cout << "control = " << path << ": not written" << std::endl;
}

nlohmann::json Control::ares_requests(int n) const {
    std::vector<nlohmann::json> lines;
    std::ifstream in(ares_log_);
    for (std::string l; std::getline(in, l);) {
        auto j = nlohmann::json::parse(l, nullptr, false);
        if (!j.is_discarded()) lines.push_back(std::move(j));
    }
    nlohmann::json out = nlohmann::json::array();
    for (std::size_t i = lines.size() > static_cast<std::size_t>(n) ? lines.size() - n : 0; i < lines.size(); ++i) out.push_back(lines[i]);
    return {{"ok", true}, {"requests", out}};
}

nlohmann::json Control::handle_one(const nlohmann::json& request) {
    auto refuse = [](const std::string& why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    if (!request.is_object()) return refuse("not a JSON object");
    const std::string get = request.value("get", "");
    if (get == "state") return state();
    if (get == "recipes") {
        // Each with "gbs", the stock's GbsService::recipeHasStandardGbs: its Grind by Sync on and the scale's too, the
        // only source of brew times for it here (../../research/bookoo-link.md).
        auto recipes = database_.recipes();
        const bool scale = setting_on("Bookoo.GbsEnabled");
        for (auto& r : recipes) r["gbs"] = scale && recipe_gbs_on(r);
        return {{"ok", true}, {"recipes", recipes}};
    }
    if (get == "portafilters") return {{"ok", true}, {"portafilters", database_.portafilters()}};
    if (get == "settings") return {{"ok", true}, {"settings", settings::with_defaults(database_.settings())}};
    if (get == "counters") return counters();
    if (get == "statistics") {
        const int t = request.contains("timeframe") && request["timeframe"].is_number_integer() ? request["timeframe"].get<int>() : 0;
        if (t < 0 || t > 3) return refuse("timeframe is 0 since the reset, 1 today, 2 this week or 3 this month");
        return statistics(t);
    }
    if (get == "service_log") return {{"ok", true}, {"events", database_.events()}};
    if (get == "shot_log") return {{"ok", true}, {"grinds", database_.grind_log(200)}};
    if (get == "info") return info();
    if (get == "grinds") {
        const int n = request.contains("n") && request["n"].is_number_integer() ? request["n"].get<int>() : 10;
        return {{"ok", true}, {"grinds", database_.grind_log(std::clamp(n, 1, 100))}};
    }
    if (get == "alert_history") return {{"ok", true}, {"groups", alerts_.history()}};
    if (get == "ares_requests") {
        const int n = request.contains("n") && request["n"].is_number_integer() ? request["n"].get<int>() : 20;
        return ares_requests(std::clamp(n, 1, 500));
    }
    if (get == "network" || get == "network_diagnosis") return network_request(get, "", request);
    // The access point's own password, for the panel alone, physical access being trusted; the web app's readings
    // leave it out (../app/server.cpp).
    if (get == "ap_password") return {{"ok", true}, {"password", wifi::read_ap_password().value_or("")}};
    if (get == "time_zones") return clock::time_zones();
    if (get == "clock")
        return clock::now(database_.setting("timezoneId").value_or(settings::default_of("timezoneId").value_or("UTC")));
    const std::string what = request.value("do", "");
    if (what == "light") return light(request);
    if (what == "ares") return ares(request);
    if (what == "bookoo") return bookoo(request);
    if (what == "loadcell_calibration") return loadcell_calibration(request);
    if (what == "disc_calibration") return disc_calibration(request);
    if (what == "statistics_reset") {
        // resetStatistics: now kept as the reset's time; nothing deleted.
        if (const auto e = database_.set_setting("Statistics.Reset.TimeStamp", now_utc()); !e.empty()) return refuse(e);
        return {{"ok", true}};
    }
    if (what == "disc_usage_reset") {
        const auto error = disc_usage_reset();
        return error.empty() ? nlohmann::json{{"ok", true}} : refuse(error);
    }
    if (what == "tare") {
        scale_.tare();
        return {{"ok", true}};
    }
    if (what == "move") {
        if (!request.contains("counts") || !request["counts"].is_number_integer()) return refuse("move needs counts, a whole number");
        const auto error = move(request["counts"].get<int>());
        return error.empty() ? nlohmann::json{{"ok", true}} : refuse(error);
    }
    if (what == "grind") {
        std::string error;
        if (request.contains("recipe")) {
            if (!request["recipe"].is_number_integer()) return refuse("grind needs recipe, a whole number");
            const int n = request["recipe"].get<int>();
            bool there = false;
            for (const auto& r : database_.recipes()) there = there || r.value("recipe_index", 0) == n;
            if (!there) return refuse("no recipe " + std::to_string(n));
            const auto r = recipe(n);
            if (!r) return refuse("recipe " + std::to_string(n) + " is not active");
            if (r->mode != "ByWeight" && r->mode != "ByTime" && r->mode != "Manually") return refuse("recipe " + std::to_string(n) + " has an unknown mode");
            error = start(Trigger::Api, r);
        } else if (request.contains("grams") && request["grams"].is_number()) {
            error = start(Trigger::Api, RoutineRecipe{0, "ByWeight", request["grams"].get<double>()});
        } else if (request.contains("seconds") && request["seconds"].is_number()) {
            error = start(Trigger::Api, RoutineRecipe{0, "ByTime", request["seconds"].get<double>()});
        } else {
            return refuse("grind needs recipe, grams or seconds");
        }
        return error.empty() ? nlohmann::json{{"ok", true}} : refuse(error);
    }
    if (what == "manual" || what == "purge") {
        const auto error = what == "manual" ? start(Trigger::Api, RoutineRecipe{0, "Manually", std::nullopt})
                                            : start(Trigger::TopClick, std::nullopt);
        return error.empty() ? nlohmann::json{{"ok", true}} : refuse(error);
    }
    if (what == "stop") {
        if (grind_->busy()) grind_->stop();
        else if (routine_->running()) routine_->post(event::home);
        routine_->pump();
        return {{"ok", true}};
    }
    if (what == "abort") {
        if (grind_->busy()) grind_->user_abort();
        routine_->post(event::externally_aborted);
        routine_->pump();
        return {{"ok", true}};
    }
    if (what == "button") {
        if (!request["name"].is_string() || !request["event"].is_string()) return refuse("button needs name and event");
        const auto error = button(request["name"].get<std::string>(), request["event"].get<std::string>());
        routine_->pump();
        return error.empty() ? nlohmann::json{{"ok", true}} : refuse(error);
    }
    if (what == "screen") {
        if (!request.contains("grind_start") || !request["grind_start"].is_boolean()) return refuse("screen needs grind_start, true or false");
        grind_start_enabled_ = request["grind_start"].get<bool>();
        // The main screen again: the stock's menuExited, which makes a held move.
        if (grind_start_enabled_) {
            execute_pending_move();
            ensure_within_limit();
            check_reminder();
        }
        return {{"ok", true}};
    }
    if (what == "setting") {
        // The settings the screen changes, each in the stock's range (settings-calibration-storage.md 2b) [firmware].
        if (!request["key"].is_string() || !request.contains("value")) return refuse("setting needs key and value");
        const std::string key = request["key"];
        std::string text;
        bool known = false;
        if (const auto e = device_setting(key, request["value"], known); known) return e.empty() ? nlohmann::json{{"ok", true}} : refuse(e);
        // The Data S is paired with the machine connected, on the panel or in the web app: {"do":"ares","pair":true}.
        if (key == "Wendougee.Peer") return refuse("the Data S is paired with it connected: {\"do\":\"ares\",\"pair\":true}");
        if (const auto wrong = settings::check(key, request["value"], text); !wrong.empty()) return refuse(wrong);
        if (const auto e = database_.set_setting(key, text); !e.empty()) return refuse(e);
        // Grind by Sync is the Data S's or the scale's, never both [my decision, 2026-12-05]: either turned on turns the
        // other off (../../guide/04-grind-by-sync.md).
        if (text == "true" && (key == "Bookoo.GbsEnabled" || key == "Wendougee.ApplyAdjustments")) {
            const std::string other = key == "Bookoo.GbsEnabled" ? "Wendougee.ApplyAdjustments" : "Bookoo.GbsEnabled";
            if (setting_on(other)) {
                if (const auto e = database_.set_setting(other, "false"); !e.empty()) return refuse(e);
                if (other == "Bookoo.GbsEnabled") bookoo_pending_ = nullptr;
            }
        }
        routine_->set_config(routine_config());
        detection_.set_enabled(setting_on("Grinding.Portafilter.DetectionEnabled"));
        if (key == "timezoneId") apply_time_zone();
        return {{"ok", true}};
    }
    if (what == "wifi_scan" || what == "wifi_enabled" || what == "wifi_connect" || what == "wifi_reset") return network_request("", what, request);
    if (what == "load_cell") return load_cell(request);
    if (what == "special_recipe") return special_recipe(request);
    if (what == "clock") {
        // The Date and Time rows' (SettingsMenu.qml) and the connectivity wizard's; on a made-up board (--root) checked
        // only, its clock being the host's.
        if (!request["datetime"].is_string()) return refuse("clock needs datetime, YYYY-MM-DDTHH:MM");
        if (const auto e = clock::set_local(request["datetime"], root.empty()); !e.empty()) return refuse(e);
        clock_from_user_ = true;
        return {{"ok", true}};
    }
    if (what == "portafilter_scan") {
        if (!request["on"].is_boolean()) return refuse("portafilter_scan needs on, true or false");
        if (!request["on"].get<bool>()) {
            detection_.stop_scan();
            scan_["state"] = "Idle";
            return {{"ok", true}};
        }
        // PortafilterMenu.qml and PortafilterSettings.qml open the scan only with the load cell in use.
        if (load_cell_disabled_) return refuse("Scan for PF not possible while GbW is disabled");
        if (routine_->running() || grind_->busy()) return refuse("grinding");
        detection_.start_scan(now_ms());
        return {{"ok", true}};
    }
    if (what == "portafilter") return portafilter_edit(request);
    if (what == "portafilter_mask") return portafilter_mask(request);
    if (what == "recipe") {
        // A recipe's field, as the stock's recipe screens set it: the amount in mg or ms within what the grinding
        // controller takes, the distance in whole µm within the stock's range.
        if (!request["recipe"].is_number_integer() || !request["field"].is_string() || !request.contains("value"))
            return refuse("recipe needs recipe, field and value");
        const int n = request["recipe"].get<int>();
        const std::string field = request["field"];
        const auto& v = request["value"];
        bool there = false;
        std::string mode;
        long amount = 0, dd_um = 0;
        for (const auto& r : database_.recipes())
            if (r.value("recipe_index", 0) == n) {
                there = true, mode = r.value("mode", "");
                if (r["amount"].is_number()) amount = std::lround(r["amount"].get<double>());
                if (r["coarseness_um"].is_number()) dd_um = std::lround(r["coarseness_um"].get<double>());
            }
        if (!there) return refuse("no recipe " + std::to_string(n));
        if (field == "active" && !v.is_boolean()) return refuse("active takes true or false");
        if (field == "mode") {
            if (!v.is_string() || (v != "ByWeight" && v != "ByTime" && v != "Manually")) return refuse("mode takes ByWeight, ByTime or Manually");
            // RecipeManager::setRecipeMode @0x3f1fe0 [firmware]: by hand only when BoardConstants + 0x14 allows it,
            // which the HSG board's (NgxUiApp's hsgBoardConstants, 0x399c4) does not; by weight only when
            // modeWeightAllowed (a load cell, not disabled).
            if (v == "Manually") return refuse("Manual based is not allowed on the E64 WS's board");
            if (v == "ByWeight" && setting_on("Grinding.LoadCell.Disabled")) return refuse("Weight based is not allowed with the load cell disabled");
            if (v == mode) return {{"ok", true}};
            // The amount carried over: from a time, the weight convertTimeToWeight gives, clipped to 5.0 to 30.0 g;
            // from a weight, the time convertWeightToTime gives, clipped to 0.2 to 60.0 s; from by hand, 5.0 g or 0.2 s.
            long to = 0;
            if (v == "ByWeight") to = mode == "ByTime" ? std::clamp(time_to_weight_mg(amount), 5000L, 30000L) : 5000;
            else to = mode == "ByWeight" ? std::clamp(weight_to_time_ms(amount), 200L, 60000L) : 200;
            if (const auto e = database_.set_recipe(n, "amount", to); !e.empty()) return refuse(e);
        }
        if (field == "amount") {
            if (!v.is_number_integer()) return refuse("amount takes a whole number, mg or ms");
            const long a = v.get<long>();
            // RecipeMetrics::valueRangeForRecipe [firmware] (by-namespace/RecipeMetrics.c): by weight 5.0 to 30.0 g, by time
            // and by hand 0.2 to 60.0 s.
            if (mode == "ByWeight" && (a < 5000 || a > 30000)) return refuse("a weight from 5.0 to 30.0 g");
            if (mode != "ByWeight" && (a < 200 || a > 60000)) return refuse("a time from 0.2 to 60.0 s");
        }
        // RecipeMetrics.ddRange.withNewLimitsIfSmaller(agsaLimitLower, agsaLimitUpper), as RecipeSettingsScreen.qml
        // gives it.
        const int dd_least = std::max(dd_range_least_um, limit_lower_um()), dd_most = std::min(dd_range_most_um, limit_upper_um);
        if (field == "coarseness" && (!v.is_number_integer() || v.get<int>() < dd_least || v.get<int>() > dd_most))
            return refuse("a distance from " + std::to_string(dd_least) + " to " + std::to_string(dd_most) + " µm, the stock's range");
        if (field == "coarseness" && request.value("adjust_time", false)) {
            // RecipeManager::setRecipeDdWithTimeAdjustment @0x3f0d10 [firmware]: nothing when the distance is the
            // same; else, by time, the time GrindTimeAdjustmentService::adjustTime gives for the new distance × 10, not
            // clipped, with it. Grinding.AdjustTimeForCustomDd has no part in it: the screen asks.
            if (v.get<long>() == dd_um) return {{"ok", true}};
            if (mode == "ByTime")
                if (const auto e = database_.set_recipe(n, "amount", adjusted_time_ms(amount, dd_um, v.get<long>() * 10)); !e.empty())
                    return refuse(e);
        }
        // NgxSqliteTypes::RecipeType and RecipeIcon by their names in recipe_types and recipe_icons [firmware]; the
        // database refuses a name not there.
        if ((field == "type" || field == "icon") && !v.is_string()) return refuse(field + " takes a name");
        // Recipe::brewWeightRange [firmware] (by-namespace/Recipe.c 0x309400): 10.0 to 80.0 g whatever the type.
        if (field == "brew_weight" && (!v.is_number_integer() || v.get<long>() < 10000 || v.get<long>() > 80000))
            return refuse("a brew weight from 10 to 80 g");
        // RecipeMetrics.brewTimeRange, as BrewTimeScreen.qml takes it: 15 to 50 s [firmware].
        if (field == "brew_time" && (!v.is_number_integer() || v.get<long>() < 15000 || v.get<long>() > 50000))
            return refuse("a brew time from 15 to 50 s");
        if (field == "name") {
            // Ours [my decision, 2026-12-06]: at most recipe_name_most characters, spaces at either end taken off, none a
            // control character; empty is none, the recipe "Recipe N" again.
            if (!v.is_string()) return refuse("name takes text");
            const auto name = recipe_name(v.get<std::string>());
            if (!name) return refuse("a name of at most " + std::to_string(recipe_name_most) + " characters, none a control character");
            if (const auto e = database_.set_recipe(n, field, *name); !e.empty()) return refuse(e);
            return {{"ok", true}};
        }
        // The stock's Enable GbS (recipes.gbsDisable, and its enabling): StandardGbs on, or off and what the rule
        // learnt of the recipe gone, as the stock's removeRecipe of its algorithm's state.
        // On, its start value (GbsEnableScreen.qml, "Select Start Value", recipes.gbsEnable's ddInitType) kept as the
        // stock's initializationValueMym is (grinding.md 5): "recipe" (Recipe DD, the default) the recipe's distance,
        // "current" (Current DD) the discs' distance now, which becomes the recipe's too.
        if (field == "gbs") {
            if (!v.is_boolean()) return refuse("gbs takes true or false");
            const std::string start = request.value("start", "recipe");
            if (start != "recipe" && start != "current") return refuse("start takes recipe or current");
            long start_um = dd_um;
            if (v.get<bool>() && start == "current") {
                const auto d = distance_dum();
                if (!d) return refuse("the discs' distance is not known");
                start_um = std::clamp<long>(std::lround(*d / 10.0), dd_least, dd_most);
                if (const auto e = database_.set_recipe(n, "coarseness", start_um); !e.empty()) return refuse(e);
            }
            const auto e = database_.set_recipe(n, "gbs", v.get<bool>() ? nlohmann::json{{"gbsMode", 1}, {"start_um", start_um}}.dump() : std::string());
            if (!e.empty()) return refuse(e);
            if (!v.get<bool>() && bookoo_pending_.is_object() && bookoo_pending_["recipe"] == n) bookoo_pending_ = nullptr;
            return {{"ok", true}};
        }
        if (const auto e = database_.set_recipe(n, field, v); !e.empty()) return refuse(e);
        return {{"ok", true}};
    }
    if (what == "recipe_dd_changed") {
        // agsaMotionScheduler.changeRecipeDd, as RecipeSettingsScreen calls it after setting a recipe's distance.
        if (!request.contains("recipe") || !request["recipe"].is_number_integer()) return refuse("recipe_dd_changed needs recipe, a whole number");
        change_recipe_dd(request["recipe"].get<int>());
        return {{"ok", true}};
    }
    if (what == "dismiss") {
        // An alert's pop-up's buttons: AlertManager::dismissVariant, by its uuid.
        if (!request["uuid"].is_string()) return refuse("dismiss needs uuid, a string");
        const auto error = alerts_.dismiss(request["uuid"].get<std::string>());
        return error.empty() ? nlohmann::json{{"ok", true}} : refuse(error);
    }
    if (what == "acknowledge") {
        // AlertDetailsScreen's Acknowledge, one alert by its uuid; ActiveAlertsMenu's Acknowledge All with none.
        if (!request.contains("uuid")) {
            alerts_.acknowledge_all();
            return {{"ok", true}};
        }
        if (!request["uuid"].is_string()) return refuse("acknowledge takes uuid, a string");
        const auto error = alerts_.acknowledge(request["uuid"].get<std::string>());
        return error.empty() ? nlohmann::json{{"ok", true}} : refuse(error);
    }
    if (what == "distance") {
        // DirectAgsaScreen: the discs to a distance in µm, within the stock's limits, as `move` takes it.
        if (!request["um"].is_number()) return refuse("distance needs um");
        const int counts = static_cast<int>(std::lround((request["um"].get<double>() * 10 - stored_dum_) * counts_per_um / 10));
        const auto error = move(counts);
        if (error.empty()) {
            last_counts_ = counts;  // moveToCustomDd: the last command, its recipe kept
            return {{"ok", true}};
        }
        return refuse(error);
    }
    if (what == "factory_reset") {
        // FactoryResetService::resetToFactoryState [firmware]: the storage reset (Database::factory_reset), then
        // AlertManager::resetCache (its load), and the recipes, the portafilters and the settings read again. Refused
        // while grinding or while the discs move: the stock's wizard is reached only from its menus, between grinds.
        // Not done as the stock does it: ConnectivityManager::resetWifi, which takes the grinder off its network. Ours
        // keeps the Wi-Fi while it is mine; a release for others forgets it, password and all [my decision, 2026-12-03]. The Owner's password the stock forgets with its settings (its reset inserts no
        // Role.*.LoginData, and the HSG board's BoardConstants default none) [firmware]; ours has none [my decision, 2026-12-03].
        if (routine_->running() || grind_->busy()) return refuse("grinding");
        if (moving_) return refuse("the discs are moving");
        if (const auto e = database_.factory_reset(); !e.empty()) return refuse(e);
        alerts_.load();
        load_portafilters();
        light_settings();  // the nozzle light's settings, as NgxUi::createUi's connections follow ConfigManager
        routine_->set_config(routine_config());
        detection_.set_enabled(setting_on("Grinding.Portafilter.DetectionEnabled"));
        return {{"ok", true}};
    }
    if (what == "update") {
        // FirmwareUpdateManager::doManualUpdate [firmware]: the update it knows of installed, here the staged package,
        // by coffee-update install-staged, which verifies it again and installs it by a process of its own, then
        // reboots. Refused while grinding or while the discs move, and when none is staged.
        if (routine_->running() || grind_->busy()) return refuse("grinding");
        if (moving_) return refuse("the discs are moving");
        if (update_available_.empty()) return refuse("no update is staged");
        std::string out;
        if (FILE* p = popen((update_command_ + " install-staged 2>&1").c_str(), "r")) {
            char buffer[512];
            while (fgets(buffer, sizeof buffer, p)) out += buffer;
            if (pclose(p) != 0) return refuse(out.empty() ? "coffee-update failed" : out);
        } else {
            return refuse(update_command_ + ": " + std::strerror(errno));
        }
        auto answer = nlohmann::json::parse(out, nullptr, false);
        return {{"ok", true}, {"update", answer.is_discarded() ? nlohmann::json(out) : answer}};
    }
    if (what == "select") {
        if (!request.contains("recipe") || !request["recipe"].is_number_integer()) return refuse("select needs recipe, a whole number");
        const int n = request["recipe"].get<int>();
        // -1: none, the carousel's "Portafilter Detection" entry [firmware] application-and-screens.md 4.3.
        if (n != -1 && !recipe(n)) return refuse("no active recipe " + std::to_string(n));
        if (const auto e = database_.set_setting("Grinding.SelectedRecipeIndex", std::to_string(n)); !e.empty()) return refuse(e);
        return {{"ok", true}};
    }
    return refuse("unknown request");
}


// --- The load cell disabled (ServiceDiagLoadCellDisable.qml) -------------------------------------------------------

// Disabling: RecipeManager::convertRecipesToGbt (@0x3f3428) makes every recipe by weight one by time, its time
// convertWeightToTime of its weight within 200 ms to 60 s; the setting set; clearPortafilterMaskForAllRecipes
// (@0x3ebed8) takes every portafilter's recipe away; raiseServiceEvent_loadcellEnable (@0x411930) logs LoadcellEnable
// (13), enabled false and the recipes converted. Enabling: the setting cleared and the event, enabled true and 0.
nlohmann::json Control::load_cell(const nlohmann::json& request) {
    auto refuse = [](const std::string& why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    if (!request["disabled"].is_boolean()) return refuse("load_cell needs disabled, true or false");
    if (routine_->running() || grind_->busy()) return refuse("already grinding");
    const bool disable = request["disabled"].get<bool>();
    int converted = 0;
    if (disable) {
        for (const auto& r : database_.recipes()) {
            if (r.value("mode", "") != "ByWeight") continue;
            const int index = r.value("recipe_index", 0);
            const long mg = r["amount"].is_number() ? r["amount"].get<long>() : 0;
            const long ms = std::clamp(weight_to_time_ms(mg), 200L, 60000L);
            if (const auto e = database_.set_recipe(index, "mode", "ByTime"); !e.empty()) return refuse(e);
            if (const auto e = database_.set_recipe(index, "amount", ms); !e.empty()) return refuse(e);
            ++converted;
        }
    }
    if (const auto e = database_.set_setting("Grinding.LoadCell.Disabled", disable ? "true" : "false"); !e.empty()) return refuse(e);
    load_cell_disabled_ = disable;
    if (disable) {
        for (const auto& row : database_.portafilters())
            if (!row["recipe_index"].is_null()) said(database_.set_portafilter_recipe(row.value("portafilter_id", 0L), std::nullopt));
        load_portafilters();
    }
    said(database_.log_event(13, nlohmann::json{{"@type", "LoadcellEnable"}, {"enabled", !disable}, {"numOfConvertedRecipes", converted}}));
    return {{"ok", true}, {"converted", converted}};
}

// --- The Dial-In wizard's special recipe ---------------------------------------------------------------------------

// DialInWizardHelper::initRecipeAndGbs and StateInterface::setSpecialGrindRecipe: a recipe of index 0, by weight its
// weight, by time the time convertWeightToTime gives for it within 200 ms to 60 s (as convertRecipesToGbt) [open:
// the stock's timeFromGta not read]. Index 0 drives no disc: the discs stay where the wizard's {"do":"distance"} put
// them. Cleared by specialGbsReset, the wizard's end.
nlohmann::json Control::special_recipe(const nlohmann::json& request) {
    auto refuse = [](const std::string& why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    if (request.value("clear", false)) {
        special_.reset();
        return {{"ok", true}};
    }
    const std::string mode = request.value("mode", "");
    if (mode != "ByWeight" && mode != "ByTime") return refuse("special_recipe needs mode, ByWeight or ByTime");
    if (!request["weight_mg"].is_number_integer() || request["weight_mg"].get<long>() < 1000 || request["weight_mg"].get<long>() > 30000)
        return refuse("special_recipe needs weight_mg, 1000 to 30000");
    if (mode == "ByWeight" && load_cell_disabled_) return refuse("Weight based is not allowed with the load cell disabled");
    const long mg = request["weight_mg"].get<long>();
    special_ = RoutineRecipe{0, mode, mode == "ByWeight" ? mg / 1000.0 : std::clamp(weight_to_time_ms(mg), 200L, 60000L) / 1000.0};
    return {{"ok", true}};
}

// --- The Wi-Fi (network.hpp) ---------------------------------------------------------------------------------------

// Wifi.Mode, the stock's setting of the mode the Wi-Fi is on in: 0 Off, 1 Ap, 2 Sta, 3 ApSta; Wifi.Enabled whether it
// is on (ConfigManager, wifiModeString @0x2deef4) [firmware].
nlohmann::json Control::network_request(const std::string& get, const std::string& what, const nlohmann::json& request) {
    auto answer = [](const std::string& e) { return e.empty() ? nlohmann::json{{"ok", true}} : nlohmann::json{{"ok", false}, {"error", e}}; };
    static const std::vector<std::string> modes{"Off", "Ap", "Sta", "ApSta"};
    auto remember = [this](const std::string& mode, bool enabled) {
        const auto at = std::find(modes.begin(), modes.end(), mode);
        if (at != modes.end() && mode != "Off") said(database_.set_setting("Wifi.Mode", std::to_string(at - modes.begin())));
        said(database_.set_setting("Wifi.Enabled", enabled ? "true" : "false"));
    };
    if (get == "network") return network_.status(radio_.state());
    if (get == "network_diagnosis") {
        // ClockManager's: the clock known (isDateTimeKnown: the board keeps no time when off, so set by NTP or a user),
        // the time, ntpState (Success once the kernel's clock is kept by NTP, else Unknown [open: when the stock says
        // Ongoing or Failed]), whether a user set it.
        const auto c = clock::now("UTC");
        const bool ntp = c.value("synchronized", false);
        return network_.diagnosis({{"known", ntp || clock_from_user_}, {"utc", c.value("utc", "")}, {"ntp", ntp ? "Success" : "Unknown"},
                                   {"from_user", clock_from_user_}});
    }
    if (what == "wifi_scan") {
        if (!request["on"].is_boolean()) return answer("wifi_scan needs on, true or false");
        return answer(network_.scan(request["on"].get<bool>()));
    }
    if (what == "wifi_enabled") {
        if (!request["on"].is_boolean()) return answer("wifi_enabled needs on, true or false");
        if (!request["on"].get<bool>()) {
            const std::string before = network_.mode();
            if (const auto e = network_.set_mode("Off"); !e.empty()) return answer(e);
            remember(before, false);
            return answer("");
        }
        std::string mode = "Ap";
        if (const auto v = database_.setting("Wifi.Mode")) {
            try {
                const int i = std::stoi(*v);
                if (i >= 1 && i <= 3) mode = modes[static_cast<std::size_t>(i)];
            } catch (const std::exception&) {
            }
        }
        if (const auto e = network_.set_mode(mode); !e.empty()) return answer(e);
        remember(mode, true);
        return answer("");
    }
    if (what == "wifi_connect") {
        if (!request["ssid"].is_string() || !request["password"].is_string()) return answer("wifi_connect needs ssid and password, texts");
        if (const auto e = network_.station(request["ssid"].get<std::string>(), request["password"].get<std::string>()); !e.empty()) return answer(e);
        remember("Sta", true);
        return answer("");
    }
    // wifi_reset: resetWifi (@0x2f3ca4).
    if (const auto e = network_.reset(); !e.empty()) return answer(e);
    remember("Ap", false);
    return answer("");
}

}  // namespace coffee
