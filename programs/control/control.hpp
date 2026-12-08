// The control program's core: the one owner of the watchdog, the scale, the adjustment and the grind motor, so that
// a screen that stops never leaves a motor running. Everything else, the screen included, asks it over its socket,
// one JSON object a line each way:
//
//   {"get":"state"}              the weight, the trend, stable or not, the discs, what runs
//   {"do":"tare"}                the weight now taken as 0
//   {"do":"move","counts":N}     the discs to count N, within the stock's limits; the result comes in the state
//   {"do":"grind","recipe":N}    recipe N, the discs first driven to its distance; then by its mode, by weight, by time, or by hand until a stop; with no amount, the purge.
//                                By time with Grinding.AdjustTimeForCustomDd, its time adjusted to where the discs are
//   {"do":"grind","grams":G}     a grind by weight of G grams
//   {"do":"grind","seconds":S}   a grind by time of S seconds, within the stock's 0.2 to 60
//   {"do":"manual"}              a manual grind until a stop
//   {"do":"purge"}               the purge, as the top button's single click: Grinding.PurgeValueMs
//   {"do":"stop"}                the stock's stop: a manual grind ends, a grind by time ends early; between grinds,
//                                the routine's waits end, as the home button ends them
//   {"do":"abort"}               the stock's userAbort: the grind fails, UserAbort, and the routine ends
//   {"do":"button","name":B,"event":E}   what the screen reads of the buttons, as the stock's GrindingService takes
//                                them: top pressed, released, click, long; jog click, long; home click
//   {"do":"screen","grind_start":true|false}   whether a button or a portafilter may start a grind, as the stock's
//                                main screen allows it (grindStartEnabled); off until the screen says so
//   {"do":"select","recipe":N}   the selected recipe, Grinding.SelectedRecipeIndex; -1 none, the portafilter detection
//   {"do":"recipe","recipe":N,"field":F,"value":V[,"adjust_time":true]}   a recipe's field as the stock's recipe
//                                screens set it; a mode carries its amount over, a distance may adjust a time
//                                ("name", ours: text of at most 16 characters, "" none; {"get":"recipes"} gives it)
//   {"do":"recipe_dd_changed","recipe":N}   the stock's changeRecipeDd: the discs to the recipe's new distance when it
//                                is the one they were last sent to and Agsa.AgsaUponRecipeChange is on, held while a
//                                menu is open
//   {"do":"distance","um":U}     the disc distance screen's move, within the stock's limits
//   {"get":"grinds","n":N}       the last N rows of the grind log
//   {"get":"alert_history"}      every alert raised, grouped by type as the stock's AlertHistory groups them
//   {"do":"acknowledge","uuid":U}  the active alert U acknowledged; with no uuid, every one (Acknowledge All)
//   {"do":"dismiss","uuid":U}    the active alert U's pop-up dismissed, as its pop-up's buttons dismiss it
//   {"get":"recipes"}, {"get":"portafilters"}, {"get":"settings"}, {"get":"counters"}   from our database; a setting
//                                that holds a password or a sign-in says only "set"
//   {"do":"setting","key":K,"value":V}   a setting the screen changes, in the stock's range (settings.hpp)
//   {"get":"time_zones"}         the zones the board knows, sorted, with UTC (clock.hpp)
//   {"get":"clock"}              the time now, in UTC and in the zone, and whether NTP keeps it
//   {"do":"clock","datetime":"YYYY-MM-DDTHH:MM"}   the time a user sets, local, as the Date and Time rows set it
//   {"get":"info"}               the Info menu's: the grinder's serial number, the board's (HMI SN), our version and
//                                its release notes; and grinder_type, the stock's machine configuration's number
//   {"do":"portafilter_scan","on":true|false}   a teach-in, the scale only: its rise and result in the state's
//                                portafilter.scan
//   {"do":"portafilter","action":A,...}   the stock's PortafilterManager: "add" with weight_mg, "weight" with index
//                                and weight_mg, "tolerance" with index and tolerance_mg, "delete" with index; the
//                                answer's "result" is the stock's PortafilterEditResult, a RangeOverlap with its
//                                "overlap_mask"
//   {"do":"portafilter_mask","recipe":N,"mask":M}   the portafilters of recipe N, bit i the i-th
//   {"do":"update"}              the staged update installed (coffee-update install-staged), the grinder rebooted into
//                                it; refused while grinding, while the discs move, and with none staged. The state's
//                                "update" says the version staged and coffee-update's state; a staged version raises
//                                NewFirmwareUpdateAvailable
//   {"do":"factory_reset"}       the stock's factory reset (Database::factory_reset), the alerts, recipes and
//                                portafilters read again; refused while grinding or while the discs move
//
//   {"do":"light","action":A,...}   the nozzle light: adjust_start, adjust_color with color "#rrggbb", adjust_stop,
//                                test with on, standby_start, standby_stop (radio.hpp)
//   {"do":"loadcell_calibration","action":"start"|"stop"}   the load cell's calibration, its progress in the state's
//                                loadcell_calibration (calibration.hpp)
//   {"do":"disc_calibration","action":A,...}   start, step with close, stop, back, store, discard (devices.cpp)
//   {"get":"counters"}, {"do":"disc_usage_reset"}, {"get":"statistics","timeframe":T}, {"do":"statistics_reset"},
//   {"get":"shot_log"}, {"get":"service_log"}   the stock's MachineCounter and StatisticsManager (records.cpp)
//   {"do":"load_cell","disabled":B}   ServiceDiagLoadCellDisable: disabled, every recipe by weight made by time, the
//                                portafilters' recipes cleared; the answer's "converted" how many (control.cpp)
//   {"do":"special_recipe","mode":M,"weight_mg":W}, {"do":"special_recipe","clear":true}   DialInWizard's recipe,
//                                ground by a portafilter put in or the knob's long press (control.cpp)
//   {"get":"network"}, {"get":"network_diagnosis"}, {"do":"wifi_scan","on":B}, {"do":"wifi_enabled","on":B},
//   {"do":"wifi_connect","ssid":S,"password":P}, {"do":"wifi_reset"}   the panel's Wi-Fi (network.hpp)
// ../../research/parts.md, "The control program's devices", is the contract the menus use.
// The state says the stock's limits on a recipe's and a drive's distance ("dd_limits_um": agsaLimitLower, from Grinding.Agsa.
// LimitLower1um, and agsaLimitUpper).
//
// Each answer has "ok"; a refusal has "error" too. Every grind is a routine of the stock's grinding service
// (../grinding/routine.hpp): the discs driven first, the grind, then the purge's window and the dose timeout; the
// grind itself runs in the stock's own controller, stepped on every value of the scale. The portafilter is detected as
// the stock detects it (../grinding/portafilter.hpp), and a recognised one starts its grind when the screen allows.
// The state says where the routine is ("routine"), the grind ("grind"), how the last of each ended ("last_routine",
// "last_grind"), the portafilter and the alerts: their urgency, the pop-up ("popup", null when none; with its "flags")
// and how many may pop up ("popups"). The routine's "screen" is what the grind screen shows: grindingStarted and
// grindingFinished counted, "grinding", "succeeded" or "failed", the progress per mille, the value (ms or mg) and its
// unit. A recipe's routine is written to the grind log; every run of the
// motor is counted.
#pragma once

#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "../adjustment/adjustment.hpp"
#include "../database/database.hpp"
#include "alerts.hpp"
#include "calibration.hpp"
#include "network.hpp"
#include "radio.hpp"
#include "../grind/motor.hpp"
#include "../grinding/controller.hpp"
#include "../grinding/portafilter.hpp"
#include "../grinding/routine.hpp"
#include "../scale/scale.hpp"
#include "trace.hpp"

namespace coffee {

// RecipeMetrics.ddRange, a recipe's distance, 2 to 500 µm, before the limits narrow it [firmware].
constexpr int dd_range_least_um = 2, dd_range_most_um = 500;
// A recipe's name, ours [my decision, 2026-12-06]: at most this many characters, as fit under its icon on the main screen.
constexpr std::size_t recipe_name_most = 16;
// The name as stored: spaces at either end taken off; none when longer than recipe_name_most characters (UTF-8 code
// points), not UTF-8, or with a control character.
std::optional<std::string> recipe_name(const std::string& text);

// V to the nearest STEP.
inline double rounded(double v, double step) { return std::round(v / step) * step; }

struct Settings {
    std::string database = "/var/lib/coffee/coffee.db";
    // The stock's /db, mounted read-only by rcS: its data, taken once into ours, and the discs' stored distance,
    // lockedDdStore.json, which stays the stock's while the stock system is the one the grinder returns to.
    std::string stock = "/run/stock-db";
    std::string import_work = "/run/coffee-import";  // the copy of the stock's file that the import reads
    // The update (../../os/board/rootfs-overlay/usr/bin/coffee-update): its state and the version it has staged, both
    // in its folder of /run, and the command that installs the staged package.
    std::string update_run = "/run/coffee-update";
    std::string update_command = "/usr/bin/coffee-update";
    // The Wi-Fi's settings, ours as coffee-wifi reads them, and coffee-wifi (network.hpp); the stock's settings are in `stock`.
    std::string wifi_ours = "/var/lib/coffee/wifiConfig.json";
    std::string wifi_tool = "/usr/bin/coffee-wifi";
    // Ours keeps the discs' distance, once it has replaced the stock system (rcS with our data partition): its own
    // store beside the database, as the stock's lockedDdStore.json is kept (dd-store.hpp). Without it the stock's
    // store is the distance, and ours leaves the discs where it found them.
    bool keeps_distance = false;
    // Each grind's trace (trace.hpp): in RAM while ours is tried beside the stock (/var/log is /tmp), on our data
    // partition once it has replaced it.
    std::string traces = "/var/log/coffee/grinds";
};

class Control {
public:
    // Opens every part. Empty when all of them are there, else what is missing: the program does not run without
    // any of them.
    std::string open(const Settings& settings);
    ~Control();

    // The scale's file, for the caller's poll; read() takes what has come.
    int scale_fd() const;
    bool read_scale();
    // The radio module's line, for the caller's poll (-1 when it did not open); read_radio() takes what has come.
    int radio_fd() const { return radio_.fd(); }
    void read_radio() { radio_.read(); }
    // Every 20 ms: the grind motor's pulse moved on, the watchdog fed once a second.
    void tick();
    // One request, one answer. A change of a distance by a user (`distance`, `move`, a recipe's `coarseness`) that is
    // done also takes away the Wendougee machine's last adjustment, as answered.
    nlohmann::json handle(const nlohmann::json& request);
    // Both motors at rest, and the discs back at 0, where the stock left them.
    void finish();

    nlohmann::json state() const;
    // Whether this start took the stock's data.
    bool imported_now() const { return imported_now_; }

private:
    nlohmann::json handle_one(const nlohmann::json& request);
    // The Wendougee link (../ares/): {"do":"ares","link":L,"peer":P}, coffee-ares's word on it at least once a second;
    // {"do":"ares","adjustment":{"direction":D,"size":S,"counter":C}}, what the machine asked after a shot, applied
    // to the recipe of the last dose by the Wendougee.* settings (ares_offer); {"do":"ares","answer":ID,"apply":B},
    // the screen's answer to one that asks; the screen's or the web app's {"do":"ares","pair":true}, the machine
    // connected now paired (Wendougee.Peer), and {"do":"ares","forget":true}. An adjustment is refused when it is not from the paired
    // machine, or when no dose was ground since the last one taken: one adjustment a dose, as the machine itself
    // adjusts once a dose [firmware] MB-GRIND-01 (../../research/wendougee-link.md, "On the grinder's side").
    nlohmann::json ares(const nlohmann::json& request);
    // Grind by Sync with a Bookoo scale (bookoo.cpp, ../bookoo/): {"do":"bookoo","link":L,...} coffee-bookoo's word on
    // the scale, with its weight_g, timer_ms, flow_gs, battery and brewing while connected; {"do":"bookoo","found":[...]},
    // the scales a search heard; {"do":"bookoo","shot":{"brew_ms","weight_mg","end"}}, a shot, which moves the recipe
    // of the last dose by the stock's rule; the screen's {"do":"bookoo","search":true}, {"pair":{"address","type",
    // "name"}} and {"forget":true}. Every shot and what became of it is a line of bookoo-shots.jsonl beside the
    // database.
    nlohmann::json bookoo(const nlohmann::json& request);
    nlohmann::json bookoo_state() const;
    void bookoo_dose(int recipe);
    void bookoo_shot(long brew_ms, long weight_mg, const std::string& end);
    static bool recipe_gbs_on(const nlohmann::json& recipe);
    std::string bookoo_log_;
    void ares_offer();
    std::string ares_apply(const nlohmann::json& change);
    // Every request of the machine's and what became of it, a JSON object a line, in wendougee-requests.jsonl beside
    // the database, from which what one of the machine's steps should be is worked out. Past 1 MiB it becomes wendougee-requests.old.jsonl,
    // the one before it gone, so the two never hold more than 2 MiB. {"get":"ares_requests","n":N} gives the last N.
    void ares_record(nlohmann::json line) const { record(ares_log_, std::move(line)); }
    // One JSON object as a line of PATH; past 1 MiB the file becomes NAME.old.jsonl, the one before it gone.
    static void record(const std::string& path, const nlohmann::json& line);
    void ares_lapse(const std::string& why);
    static bool is_dose(const nlohmann::json& row);
    nlohmann::json ares_requests(int n) const;
    std::string ares_log_;
    long setting_whole(const std::string& key) const;
    std::string move(int counts);
    void start_mover(int counts, int tolerance, int timeout_ms);
    void on_sample(std::uint16_t counts);
    GrindConfig grind_config() const;
    RoutineConfig routine_config() const;
    void ended(const nlohmann::json& result);
    void routine_ended(const nlohmann::json& result);
    // The grind's trace (trace.hpp): begun when a routine, a grind or a move of the discs begins, a line every tick,
    // ended 3 s after they all have.
    void trace_tick();
    void trace(const std::string& text) { if (trace_) trace_->line(text); }
    // A recipe of the database as the routine takes it; none when it is not there or not active.
    std::optional<RoutineRecipe> recipe(int index) const;
    // A recipe's distance as counts from where the discs were at the boot.
    std::optional<int> recipe_counts(int index) const;
    // AgsaMotionScheduler::agsaLimitLower and agsaLimitUpper, µm (burr-distance-2.md 1.5) [firmware].
    int limit_lower_um() const;
    static constexpr int limit_upper_um = 391;
    int drive_discs(const RoutineRecipe& recipe);
    double main_time_s(const RoutineRecipe& recipe) const;
    void change_recipe_dd(int index, bool by_sync = false);
    void execute_pending_move();
    std::string start(Trigger trigger, std::optional<RoutineRecipe> recipe, bool detected = false);
    // startGrindIfAllowed @0x3914f4: the screen must allow it; the selected recipe, else the detected one.
    bool start_if_allowed(std::optional<int> detected, Trigger trigger);
    void portafilter_inserted(std::optional<int> recipe, bool unstable);
    void portafilter_swapped();
    void portafilter_removed();
    // The stored portafilters given to the detection again, after a change or at the start.
    void load_portafilters();
    nlohmann::json portafilter_edit(const nlohmann::json& request);
    nlohmann::json portafilter_mask(const nlohmann::json& request);
    nlohmann::json info() const;
    static std::string certificate_sha256();
    // timezoneId applied to the system, as the stock's ClockManager::setTimeZone does: /etc/localtime to its zone.
    void apply_time_zone() const;
    void weighed();
    std::string button(const std::string& name, const std::string& event);
    bool setting_on(const std::string& key) const;
    long now_ms() const;
    std::optional<double> distance_dum() const;
    // records.cpp: the counters, the statistics, the logs.
    nlohmann::json counters() const;
    nlohmann::json statistics(int timeframe) const;
    std::string disc_usage_reset();
    void count_power_on();
    // devices.cpp: the light's settings, the load cell's calibration and its reminder, the disc calibration, the
    // lower limit.
    void light_settings();
    nlohmann::json light(const nlohmann::json& request);
    std::string device_setting(const std::string& key, const nlohmann::json& value, bool& known);
    nlohmann::json loadcell_calibration(const nlohmann::json& request);
    void loadcell_calibrated(double c0, double c1);
    void check_reminder();
    nlohmann::json disc_calibration(const nlohmann::json& request);
    void disc_motor_ended();
    // After a disc calibration, stored or discarded: the discs to the selected recipe's distance [my decision, 2026-12-04].
    void drive_to_selected_recipe();
    // Whether the top button is held now, read from the button itself (gpio-keys' KEY_1, EVIOCGKEY), never from the
    // screen: the disc calibration's grind motor runs only while it is [my decision, 2026-12-04].
    bool top_held();
    int keys_fd_ = -1;
    std::optional<int> clipped_dum(int index) const;
    void ensure_within_limit();
    void devices_tick();
    // ServiceDiagLoadCellDisable (control.cpp): the load cell disabled, its recipes by weight made by time, or enabled.
    nlohmann::json load_cell(const nlohmann::json& request);
    // DialInWizardHelper's special recipe (control.cpp): set, or cleared with none.
    nlohmann::json special_recipe(const nlohmann::json& request);
    // The Wi-Fi's requests (network.hpp), and the clock's part of the diagnosis.
    nlohmann::json network_request(const std::string& get, const std::string& what, const nlohmann::json& request);

    Database database_;
    Scale scale_;
    GrindMotor motor_;
    std::unique_ptr<Adjustment> adjustment_;
    int watchdog_ = -1;
    long ticks_ = 0;
    int stored_dum_ = 0;  // the distance where the counter reads 0, in tenths of a µm
    // Ours, beside the database: the disc calibration's zero, once there is one; with keeps_distance, where the discs
    // are, locked while they move (dd-store.hpp).
    std::string dd_store_;
    bool keeps_distance_ = false;
    // The store was locked at the start, a drive cut short: where the discs are is not known until a drive ends, as
    // the stock's DiscCalibrationMissing says.
    std::atomic<bool> distance_unknown_{false};
    std::atomic<bool> distance_found_{false};  // a drive ended while it was unknown: its alert revoked by tick()
    // With keeps_distance: the store written, where the discs are and whether a drive is under way. Called from the
    // mover's thread too, which alone reads the counter while it drives.
    void store_distance(bool locked);
    Calibration calibration_;
    std::unique_ptr<GrindController> grind_;  // made at open(), from the grinder's own configuration
    std::unique_ptr<Routine> routine_;
    std::unique_ptr<GrindTrace> trace_;  // made at open(): /var/log/coffee/grinds
    int trace_idle_ticks_ = 0, trace_recipe_ = -2;
    PortafilterDetection detection_;
    std::string motor_error_;
    nlohmann::json start_failed_;  // a grind that could not start: its discs did not get to its distance
    bool motor_running_ = false;
    bool disc_move_ = false;       // a move the routine waits for
    bool grind_start_enabled_ = false;
    // AgsaMotionScheduler's last command (+0x4c, +0x50): the recipe whose distance the discs were last sent to, that
    // distance as counts, and a recipe's move held while a menu is open (motionPending).
    int last_recipe_ = -1;
    std::optional<int> last_counts_;
    bool recipe_move_pending_ = false;
    bool load_cell_disabled_ = false;  // Grinding.LoadCell.Disabled, read at the start: it is asked on every value
    bool was_busy_ = false, was_moving_ = false, was_stable_ = false, was_drop_ = false, was_raise_ = false, was_heavy_ = false;
    Alerts alerts_{database_};  // the stock's AlertManager: alerts.hpp
    nlohmann::json scan_ = {{"state", "Idle"}, {"weight_mg", 0}};  // the last teach-in, for the state
    nlohmann::json last_routine_;
    int ticks_since_value_ = 0;
    int samples_since_keep_ = 0;
    bool imported_now_ = false;
    // The update: where coffee-update keeps its state, its command, and the version it has staged, read once a second.
    void check_update();
    std::string update_run_, update_command_, update_available_;
    long update_ticks_ = 0;
    // The upload's watchdog (check_update): the state file as last read while an upload ran, and since when.
    static constexpr long upload_watchdog_ms = 10000;
    std::string upload_seen_;
    long upload_seen_ms_ = 0;
    std::atomic<bool> upload_timed_out_{false};

    // The radio module and the nozzle light (radio.hpp); the light follows the grind motor.
    Radio radio_;
    bool light_grinding_ = false;
    // The load cell's calibration (calibration.hpp), weighing with the stock's default pair while it runs.
    std::unique_ptr<LoadcellCalibration> loadcell_;
    long reminder_checked_ = 0;
    // The disc calibration's screen: its grind motor run, its steps, its result.
    struct DiscCalibration {
        // max_run_timeout: the grind motor stopped by its maximum run time, until it is started again
        bool open = false, motor = false, overcurrent = false, asked = false, max_run_timeout = false;
        int rotate_counter = 0;
        std::string message;
        // Once stored: how far the zero moved, in whole µm, the distance the discs touched at by the zero before; while
        // ask_shift, the screen asks whether every recipe moves by it [my decision, 2026-12-04].
        int shift_um = 0;
        bool ask_shift = false;
    } disc_;
    long started_ms_ = 0;  // MachineCounter's onTimeSecs, kept in memory as the stock's file shows it
    // DialInWizard's recipe (StateInterface's specialGrindRecipe): while set, a portafilter put in or the knob's long
    // press grinds it before the selected recipe (startGrindIfAllowed @0x3814f4), at the discs where they are; the
    // wizard's StateInterface, the active one while it is set, allows a grind.
    std::optional<RoutineRecipe> special_;
    // The Wi-Fi (network.hpp); whether the clock was last set by a user (ClockManager::isDateTimeFromUser).
    Network network_;
    bool clock_from_user_ = false;

    // A move of the discs runs on a thread of its own: it takes seconds, and the scale and the watchdog cannot wait.
    std::thread mover_;
    std::atomic<bool> moving_{false};
    // The Wendougee link: its state as coffee-ares last said it, when, and the machine's last adjustment, until a
    // user changes a distance. Off when coffee-ares has said nothing for ares_quiet_ms.
    static constexpr long ares_quiet_ms = 5000;
    std::string ares_link_ = "off", ares_peer_;
    long ares_said_ms_ = -1;
    nlohmann::json ares_adjustment_ = nullptr;
    // The doses, R451: the grind_id of the last recipe's routine that put out coffee, from the grind log at the start,
    // and its recipe; the change that waits for the screen's answer, and the number the next one takes.
    long doses_ = 0;
    int dose_recipe_ = 0;
    nlohmann::json ares_asking_ = nullptr;
    long ares_next_id_ = 1;
    // The doses_ of the last adjustment taken, -1 none: from the last request in wendougee-requests.jsonl at the start,
    // so that a restart gives no second adjustment for the same dose.
    long ares_dose_taken_ = -1;
    // The Bookoo scale: its link as coffee-bookoo last said it, when, and its values; off when it has said nothing for
    // bookoo_quiet_ms. When the screen last asked for a search, and what it found. The brew a recipe's dose waits for,
    // and the last shot and what became of it.
    static constexpr long bookoo_quiet_ms = 5000;
    std::string bookoo_link_ = "none";
    long bookoo_said_ms_ = -1, bookoo_search_ms_ = -1;
    nlohmann::json bookoo_values_ = nlohmann::json::object(), bookoo_found_ = nlohmann::json::array();
    nlohmann::json bookoo_pending_ = nullptr, bookoo_last_shot_ = nullptr;
    mutable std::mutex move_mutex_;
    std::string move_result_;
};

}  // namespace coffee
