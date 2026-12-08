// The stock's alert types, as its C++ table gives them: display(NgxSqliteTypes::AlertType) @0x2f8f40 in libNgxUi.so
// (Ghidra's address; the ELF's is 0x10000 lower), a linear search of 36 records of 44 bytes at 0x6a9484 in its
// .data.rel.ro (file offset 0x699484), each {type, urgency, title, its kind, subTitle, description, helpfulAction,
// flags} [firmware]. Alert::title, subTitle, helpfulAction, urgency and flags read it. The numbers of
// NgxSqliteTypes::AlertType, of Alert::Urgency and of Alert::Flag are their moc's (qt_meta_data_NgxSqliteTypes
// @0x475524, qt_meta_data_Alert @0x477d50) [firmware], and agree with the records and, name for name, with the
// stock's alert_types table (HsgSqlite.db [live] 2026-12-03). Every helpfulAction is empty; the descriptions are left
// out, as no screen shows them. Used by the control program (alerts.cpp) and the screen (../screen/alerts.cpp).
#pragma once

#include <string_view>

namespace coffee {

// Alert::Urgency [firmware]: System configuration missing is the one record with Highest.
enum class Urgency { NoUrgency = 0, Low = 1, Normal = 2, High = 3, Highest = 4 };

// Alert::Flag, by its moc's names, and what the stock's AlertManager does with each [firmware]:
namespace alert_flag {
constexpr unsigned NoDatabaseLog = 0x01;        // setAlertReal @0x264760: not written to alert_log, kept in memory only
constexpr unsigned NoPopup = 0x04;              // Alert::Alert @0x2fa358: dismissed when made, so no pop-up
constexpr unsigned NoIcon = 0x08;               // updateUrgency @0x260118: not counted in the menu icon's urgency
constexpr unsigned PopupOnGrindAttempt = 0x10;  // grindAttempt @0x263fac: a grind attempt shows its pop-up again
constexpr unsigned AutoRemove = 0x20;           // acknowledge @0x265908, dismiss @0x265b3c, acknowledgeAll @0x26618c: revoked
constexpr unsigned ConditionalPopup = 0x40;     // its pop-up only when setConditionalPopup allows it
constexpr unsigned AllowsGrindTrigger = 0x80;   // Alert::allowsGrindTrigger @0x2fa42c: its pop-up lets the buttons grind
}  // namespace alert_flag

struct AlertType {
    int id;
    const char* name;  // NgxSqliteTypes::AlertType's key, as alert_types names it
    Urgency urgency;
    unsigned flags;
    const char* title;
    const char* sub_title;
};

// The table, in the stock's order.
constexpr AlertType alert_types[] = {
    {1, "HopperNotMounted", Urgency::Low, 0x15, "Hopper dismounted", "Mount bean hopper to start grinding."},
    {3, "SecurityDataMissing", Urgency::Normal, 0x00, "Security data missing", "No cloud connection possible."},
    {4, "SystemConfigurationMissing", Urgency::Highest, 0x00, "System configuration missing",
     "Configuration data not existing or cannot be read. Grinder cannot be operated."},
    {5, "AgsaBlockage", Urgency::Normal, 0x00, "AGSA blocked (Hall sensor)",
     "Consider purging before continuing with AGSA adjustment. If purging does not resolve, contact support."},
    {18, "AgsaOvercurrent", Urgency::Normal, 0x00, "AGSA blocked (overcurrent)",
     "Consider purging before continuing with AGSA adjustment. If purging does not resolve, contact support."},
    {19, "AgsaBlockedByHopper", Urgency::Normal, 0x21, "Hopper dismounted", "Please mount the hopper before adjusting AGSA."},
    {6, "AgsaTimeout", Urgency::Normal, 0x00, "AGSA timed out",
     "AGSA target value not reached within timeout. Retry movement or remove blockage."},
    {7, "AgsaFaultPin", Urgency::High, 0x00, "AGSA fault pin", "Internal AGSA driver signals fault condition."},
    {8, "DiscCalibrationMissing", Urgency::High, 0x00, "Disc calibration",
     "Disc calibration missing. Perform disc calibration in service menu first."},
    {9, "LoadcellCalibrationMissing", Urgency::High, 0x00, "Loadcell calibration",
     "Loadcell calibration missing. Perform loadcell calibration in service menu first."},
    {10, "DddFailed", Urgency::High, 0x00, "DDD failed", "DDD sensor doesn't deliver valid signals. No AGSA possible!"},
    {11, "Ntc1Failed", Urgency::Normal, 0x04, "NTC1 failed", "NTC1 sensor doesn't deliver valid signals. No cooling control possible!"},
    {12, "Ntc2Failed", Urgency::NoUrgency, 0x04, "NTC2 failed", "NTC2 sensor doesn't deliver valid signals."},
    {24, "InternetConnectionFailed", Urgency::Normal, 0x40, "Internet connection failed",
     "No cloud or GbS function possible. Recheck your router configuration or local internet availability."},
    {13, "WifiConnectionFailed", Urgency::Normal, 0x00, "WiFi connection failed",
     "After Acknowledge, if the grinder takes more than\n2 min to re-connect, please check your router, network, or "
     "Wifi credentials."},
    {14, "WifiDisconnectionFailed", Urgency::Normal, 0x04, "WiFi disconnection failed", "WiFi cannot be disconnected."},
    {15, "DateTimeInvalid", Urgency::Low, 0x01, "Date and time invalid", "Adjust or connect to the internet."},
    {16, "NewFirmwareUpdateAvailable", Urgency::Low, 0x05, "New firmware available", "Use connectivity / cloud menu to perform manual update."},
    {17, "AgsaBlockagePrediction", Urgency::Low, 0xa1, "Possible AGSA blocking",
     "Consider purging with large AGSA adjustments towards finer setting."},
    {20, "EspUartFailed", Urgency::High, 0x00, "Chip #2 failed", "UART communication to chip #2 failed. Try to restart grinder!"},
    {21, "EspAliveFailed", Urgency::High, 0x00, "Chip #2 failed", "Communication to chip #2 failed. Try to restart grinder!"},
    {22, "EspSdioFailed", Urgency::High, 0x00, "WiFi module failed", "SDIO status invalid. Try to restart grinder!"},
    {23, "EspFuseFailed", Urgency::High, 0x00, "WiFi module failed", "Fuse status invalid. Try to restart grinder!"},
    {25, "Fan1Failure", Urgency::Normal, 0x00, "Fan 1 Failure", "Fan is blocked or failed. Please contact service."},
    {26, "Fan2Failure", Urgency::Normal, 0x00, "Fan 2 Failure", "Fan is blocked or failed. Please contact service."},
    {27, "AgsaLimitLowerHit", Urgency::Low, 0xa1, "AGSA limit reached",
     "DD lower limit is reached. To enable finer AGSA change this setting in service menu. Note that finer limit may "
     "lead to grinding chamber blockage"},
    {28, "PfHolderTouchedAtPurgeGrindStart", Urgency::Low, 0x21, "Touch detected",
     "Ensure that Portafilter holder is not touched or switch to different recipe mode"},
    {29, "LoadCellDisabled", Urgency::Low, 0x21, "Load Cell disabled", "Rotary knob long-press will grind time based recipes."},
    {30, "PortafilterSwitchDisabled", Urgency::Low, 0x21, "Portafilter Switch disabled", "Rotary knob long-press will grind time based recipes."},
    {31, "LoadCellCalibrationReminder", Urgency::Low, 0x01, "Loadcell calibration needed", "This is the regular calibration reminder"},
    {32, "UnreliableGbwOperation", Urgency::Low, 0x21, "Unreliable GbW operation",
     "The GbW function is currently unreliable due to an unstable or shaky worktops."},
    {33, "NotInProductionCloud", Urgency::Normal, 0x00, "Change Cloud Type",
     "Set cloud type to 'Production', otherwise you will face connectivity issues."},
    {34, "ConnectivityDiagnosisProblem", Urgency::Normal, 0x01, "Connectivity Problem", "Please see the connectivity diagnosis menu"},
    {35, "FastPortafilterSwapDetected", Urgency::Low, 0x21, "Fast Portafilter Swap Detected",
     "Please wait a moment before inserting the next portafilter to ensure proper detection in Portafilter Detection Mode."},
    {36, "BrewEventIgnoredForGbs", Urgency::NoUrgency, 0x21, "Brew ignored", "Brew duration was too short.\nPlease manually adjust DD finer."},
};
// The table's 36th record, {1, "Grinder start-up"}, is never reached: display() finds type 1's first.

constexpr const AlertType* alert_type(std::string_view name) {
    for (const auto& a : alert_types)
        if (name == a.name) return &a;
    return nullptr;
}

constexpr const AlertType* alert_type(int id) {
    for (const auto& a : alert_types)
        if (id == a.id) return &a;
    return nullptr;
}

// A type with no record (FanFailure, 2, alone; or a number not known): Alert::urgency gives it Normal, Alert::flags
// none, Alert::title its key (QMetaEnum::valueToKey, after "Alert: Unhandled alert type"), Alert::subTitle nothing.
constexpr AlertType unlisted_alert(int id, const char* name) { return {id, name, Urgency::Normal, 0, name, ""}; }
constexpr const char* fan_failure_name = "FanFailure";  // NgxSqliteTypes::AlertType 2

// The type of a number, a record or not.
inline AlertType alert_of(int id) {
    if (const auto* a = alert_type(id)) return *a;
    return unlisted_alert(id, id == 2 ? fan_failure_name : "");
}

}  // namespace coffee
