// The stock's AlertManager and AlertHistory, as ours (the decompiled stock's application/by-namespace/AlertManager.c,
// AlertHistory.c, AlertLogSql.c) [firmware]: the active alerts, one of each type (and details), the newest first; each
// raise and revocation written to alert_log unless its type says NoDatabaseLog; an acknowledgement kept in memory only,
// so that every active alert is unacknowledged again after a start; the urgency the menu's icon shows; the history,
// grouped by type; the pop-up, the alert the screen shows over everything (updatePopupAlert @0x261734). The types and
// their flags are alert-types.hpp's.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "../database/database.hpp"
#include "alert-types.hpp"

namespace coffee {

class Alerts {
public:
    explicit Alerts(Database& db) : db_(db) {}

    // AlertManager::load @0x2640a4: the active alerts of the log (AlertLogSql::getActiveAlerts), none acknowledged.
    void load();
    // raiseAlert, revokeAlert, both setAlertReal @0x264760: nothing when the alert is already so; a raise goes first
    // in the list. Empty when done or nothing to do, else what went wrong (an alert whose row could not be written is
    // not raised or revoked, as the stock's is not).
    std::string raise(const std::string& type);
    std::string revoke(const std::string& type);
    bool active(const std::string& type) const;
    // acknowledge @0x265908: the alert of this uuid acknowledged, and revoked when its type is AutoRemove. Refused
    // when canAcknowledge @0x25fad0 is false: no such active alert, or acknowledged already.
    std::string acknowledge(const std::string& uuid);
    // acknowledgeAll @0x26618c: every one that can be acknowledged; every AutoRemove one revoked.
    void acknowledge_all();
    // updateUrgency @0x260118: the highest urgency of the alerts not acknowledged, NoIcon ones left out.
    Urgency urgency() const;
    // dismiss @0x265b3c: the alert of this uuid dismissed, its pop-up gone, and revoked when its type is AutoRemove.
    std::string dismiss(const std::string& uuid);
    // grindAttempt @0x263fac: every PopupOnGrindAttempt alert not dismissed any more, and the pop-up chosen as for a
    // grind attempt, which lets those of them that are NoPopup pop up.
    void grind_attempt();
    // setConditionalPopup @0x2681b0: whether a ConditionalPopup type may pop up; none may until said so.
    void set_conditional_popup(int type, bool on) { conditional_[type] = on; }
    // popupAlert, as list() gives each, with its "flags"; null when there is none. activePopupsCount.
    nlohmann::json popup() const;
    int popups_count() const { return popups_; }
    // The list as the state gives it: [{"type", "uuid", "time", "acknowledged"}], newest first.
    nlohmann::json list() const;
    // AlertHistory @0x25efa4 with fetchMoreAlerts @0x25e3ec: every raise in the log, newest first, grouped by type,
    // the groups in the order of their newest; a group keeps its 99 newest, and says when it had more.
    nlohmann::json history() const;

private:
    struct Alert {
        int type = 0;
        std::string name, uuid, time;
        std::optional<long long> id;  // its raise's row, when logged
        bool acknowledged = false;
        bool dismissed = false;  // Alert::Alert @0x2fa358: a NoPopup alert is made dismissed
    };
    std::string set(const std::string& type, bool active);
    // updatePopupAlert @0x261734: from the oldest, every alert not dismissed, not acknowledged, not NoPopup (unless a
    // grind attempt and PopupOnGrindAttempt) and, when ConditionalPopup, allowed counts; the pop-up is the one of the
    // highest urgency, the oldest of those.
    void update_popup(bool grind_attempt);
    Database& db_;
    std::vector<Alert> alerts_;
    std::map<int, bool> conditional_;
    std::optional<Alert> popup_;
    int popups_ = 0;
};

}  // namespace coffee
