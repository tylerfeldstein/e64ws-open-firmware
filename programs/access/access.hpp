// Who may do what: the stock's AccessControlManager (libNgxUi.so; Ghidra addresses, the ELF's + 0x10000) [firmware],
// as one table, which the screen program reads to show each menu and row as the stock shows it to the Owner. It
// locks nothing: ours has no password, sign-in or role [my decision, 2026-12-03].
//
// Its roles (Access::Role, the QML's Access.Role): 0 Barista, 1 Owner, 2 DefaultHsg, 3 OwnerHsg, 4 Technician. The
// constructor (@0x252aac) starts the active role at the board's default, BoardConstants + 8, which NgxUiApp's
// hsgBoardConstants (.data.rel.ro 0x399c4) sets to 2: the E64 WS's panel runs as DefaultHsg. On the HSG board (its
// type 2) the constructor then calls login(""), which makes it OwnerHsg when the Owner's login data is there and empty
// (checkLogin below): a grinder with no Owner password runs as the Owner.
//
// Its privileges (Access::Privilege): the enum's keys in libNgxUi.so's metadata (.rodata 0x47f19f ff.), in order from
// 0; their numbers are the ones the constructor appends, 21 ChangeBreakFunction, 65 and 66 the portafilter ones, as the
// QML's uses confirm. The constructor fills five static QVector<Access::Privilege>, which isGranted (@0x250538) asks
// by role: m_baristaPrivileges for 0, m_ownerPrivileges for 1, m_hsgDefaultPrivileges for 2 (and for an unknown role
// on the HSG board), m_hsgOwnerPrivileges for 3 (the HSG default's and 13 more), m_technicianPrivileges for 4 (every
// key of the enum). Which vector is which: the GOT slots isGranted and the constructor load, by their relocations'
// symbols (0x6a8734, 0x6a6568, 0x6a7e4c, 0x6a8dc0, 0x6a81d4). For role 0, EditRecipes and SaveQuickEditCurrentDd
// are not in a table: isGranted returns !IAccessConfig's first method, ConfigManager::disallowBaristaRecipeEdit
// (Role.Barista.DisallowRecipeEdit), the one IAccessConfig method whose thunk ConfigManager has.
#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace coffee::access {

enum Role : int { Barista = 0, Owner = 1, DefaultHsg = 2, OwnerHsg = 3, Technician = 4 };

enum Privilege : int {
    EditRecipes, EnterMenu, EnterWizardsMenu, EnterSettingsMenu, EnterServiceMenu, EnterConnectivityMenu,
    EnterUserManagementMenu, EnterInfoMenu, SaveQuickEditCurrentDd, EnterQuickEditRecipe, EnterStatisticsMenu,
    ResetStatistics, EnterNotificationsMenu, ViewShotLog, ViewServiceLog, ChangeLanguage, ChangeDateTime,
    ChangeSystemName, RunSetupWizard, ChangeWelcomeName, ChangeDisallowBaristaRecipeEdit, ChangeBreakFunction,
    ChangeBreakBetweenShots, ChangeDoseTimeout, ChangePurgeValue, ChangeAdjustGrindTimeForCustomDD,
    ChangeGrindDisplaysWeightNotTime, ChangeGrindSnapWeightToTarget, ChangeGbwSensitivity, ChangeDisableLoadCell,
    ChangeDisablePortafilterSwitch, ChangeGbwResolution, ChangePrecisionDeviation, ChangeBrightness,
    ChangeShowTemperatureOnScreen, ChangeTemperatureUnit, ChangePermanentLedLighting, ChangeStandbyTime,
    ChangeStandbyLedColor, ChangeShiftTimes, ChangeAgsaUponRecipeChange, ChangeAgsaOnStartup,
    ChangeAgsaBlockageWarningThreshold, ChangeAgsaShowRecipeDd, ChangeGrinderSn, ChangeGrinderType,
    ChangeGrinderSubType, EnterWifiSettingsMenu, EnterCloudSettingsMenu, EnterM2mSettingsMenu, ExecuteManualUpdate,
    EnterConnectivityDiagnosisMenu, ExecuteWifiCertification, ChangePermitConnectivityChanges, ChangeEnableWifi,
    ChangeInternetAlertPopup, ViewNetwork, ChangeCloudConnection, ChangeCloudType, ChangePromptUserForNewUpdate,
    ChangeEnableUsbPort, ChangeEnableCoffeeMachine, EnterCoffeeMachineDiagnosis, EnterCoffeeMachineConfiguration,
    EnterCloudPublishedRecipesMenu, ChangeEnablePortaFilterDetectionMode, EnterPortaFilterManagementMenu,
    Change3PointCalibration, CalibrateLoadCell, CalibrateDiscDistance, SetAssemblyDate, ResetDiscUsageTime,
    FactoryReset, ExecuteFanTest, ExecuteEspChipReset, ExecuteEspChipFlash, ExecuteNozzleLightTest, ExecuteAgsaTest,
    ExecuteMotorTest, ChangeOwnerPasswordProtection, CanAcknowledgeAlert,
    PrivilegeCount
};

// The keys, by number, as the stock's metadata names them.
inline const char* name(Privilege p) {
    static const std::array<const char*, PrivilegeCount> names{
        "EditRecipes", "EnterMenu", "EnterWizardsMenu", "EnterSettingsMenu", "EnterServiceMenu", "EnterConnectivityMenu",
        "EnterUserManagementMenu", "EnterInfoMenu", "SaveQuickEditCurrentDd", "EnterQuickEditRecipe", "EnterStatisticsMenu",
        "ResetStatistics", "EnterNotificationsMenu", "ViewShotLog", "ViewServiceLog", "ChangeLanguage", "ChangeDateTime",
        "ChangeSystemName", "RunSetupWizard", "ChangeWelcomeName", "ChangeDisallowBaristaRecipeEdit", "ChangeBreakFunction",
        "ChangeBreakBetweenShots", "ChangeDoseTimeout", "ChangePurgeValue", "ChangeAdjustGrindTimeForCustomDD",
        "ChangeGrindDisplaysWeightNotTime", "ChangeGrindSnapWeightToTarget", "ChangeGbwSensitivity", "ChangeDisableLoadCell",
        "ChangeDisablePortafilterSwitch", "ChangeGbwResolution", "ChangePrecisionDeviation", "ChangeBrightness",
        "ChangeShowTemperatureOnScreen", "ChangeTemperatureUnit", "ChangePermanentLedLighting", "ChangeStandbyTime",
        "ChangeStandbyLedColor", "ChangeShiftTimes", "ChangeAgsaUponRecipeChange", "ChangeAgsaOnStartup",
        "ChangeAgsaBlockageWarningThreshold", "ChangeAgsaShowRecipeDd", "ChangeGrinderSn", "ChangeGrinderType",
        "ChangeGrinderSubType", "EnterWifiSettingsMenu", "EnterCloudSettingsMenu", "EnterM2mSettingsMenu", "ExecuteManualUpdate",
        "EnterConnectivityDiagnosisMenu", "ExecuteWifiCertification", "ChangePermitConnectivityChanges", "ChangeEnableWifi",
        "ChangeInternetAlertPopup", "ViewNetwork", "ChangeCloudConnection", "ChangeCloudType", "ChangePromptUserForNewUpdate",
        "ChangeEnableUsbPort", "ChangeEnableCoffeeMachine", "EnterCoffeeMachineDiagnosis", "EnterCoffeeMachineConfiguration",
        "EnterCloudPublishedRecipesMenu", "ChangeEnablePortaFilterDetectionMode", "EnterPortaFilterManagementMenu",
        "Change3PointCalibration", "CalibrateLoadCell", "CalibrateDiscDistance", "SetAssemblyDate", "ResetDiscUsageTime",
        "FactoryReset", "ExecuteFanTest", "ExecuteEspChipReset", "ExecuteEspChipFlash", "ExecuteNozzleLightTest",
        "ExecuteAgsaTest", "ExecuteMotorTest", "ChangeOwnerPasswordProtection", "CanAcknowledgeAlert"};
    return p >= 0 && p < PrivilegeCount ? names[static_cast<std::size_t>(p)] : "";
}

// The constructor's five tables, each in the order it appends them.
inline const std::vector<int>& barista_privileges() {
    static const std::vector<int> t{1, 0, 4, 7, 6, 2, 8, 9, 65, 66, 68, 12};
    return t;
}
inline const std::vector<int>& owner_privileges() {
    static const std::vector<int> t{1,  0,  3,  4,  5,  6,  7,  2,  8,  9,  64, 65, 66, 15, 16, 17, 19, 18, 20, 21, 22, 23,
                                    24, 25, 26, 27, 28, 29, 30, 33, 34, 36, 37, 38, 39, 40, 41, 42, 43, 47, 48, 49, 51, 54,
                                    55, 56, 57, 50, 59, 60, 61, 62, 63, 68, 69, 72, 73, 76, 77, 78, 10, 11, 12, 13, 14, 79, 80};
    return t;
}
inline const std::vector<int>& hsg_default_privileges() {
    static const std::vector<int> t{1,  6,  7,  2,  0,  64, 65, 66, 3,  15, 16, 35, 24, 28, 33, 34, 36, 37, 38, 19, 40, 4,
                                    29, 30, 68, 69, 73, 76, 77, 78, 72, 71, 44, 43, 25, 8,  9,  5,  18, 51, 62, 12, 80};
    return t;
}
inline const std::vector<int>& hsg_owner_privileges() {
    static const std::vector<int> t = [] {
        auto v = hsg_default_privileges();
        for (int p : {47, 48, 49, 52, 54, 63, 57, 50, 53, 61, 58, 74, 75}) v.push_back(p);
        return v;
    }();
    return t;
}

// AccessControlManager::isGranted(Role, Privilege) for the HSG board: DISALLOW_BARISTA_EDIT is
// Role.Barista.DisallowRecipeEdit.
inline bool is_granted(int role, Privilege p, bool disallow_barista_edit = false) {
    auto in = [p](const std::vector<int>& t) { return std::find(t.begin(), t.end(), static_cast<int>(p)) != t.end(); };
    switch (role) {
        case Barista:
            if (p == EditRecipes || p == SaveQuickEditCurrentDd) return !disallow_barista_edit;
            return in(barista_privileges());
        case Owner: return in(owner_privileges());
        case OwnerHsg: return in(hsg_owner_privileges());
        case Technician: return p >= 0 && p < PrivilegeCount;
        default: return in(hsg_default_privileges());  // 2, and any other on the HSG board
    }
}

// AccessControlManager::roleName (@0x250778): "Barista" for 0, "Owner" for 1 to 3, "Technician" for 4.
inline const char* role_name(int role) {
    if (role == Technician) return "Technician";
    if (role >= Owner && role <= OwnerHsg) return "Owner";
    return role == Barista ? "Barista" : "";
}

}  // namespace coffee::access
