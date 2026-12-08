#include "alerts.hpp"

#include <algorithm>
#include <map>

namespace coffee {

namespace {

std::string type_name(int id) {
    const AlertType t = alert_of(id);
    return *t.name ? t.name : std::to_string(id);
}

// AlertHistory::fetchMoreAlerts: a group takes an alert while it has fewer than 99.
constexpr std::size_t group_most = 99;

}  // namespace

void Alerts::load() {
    alerts_.clear();
    for (const auto& r : db_.active_alerts()) {
        // Alert::matches: the type and the details; ours never has details, and the stock wrote none [live].
        if (std::any_of(alerts_.begin(), alerts_.end(), [&](const Alert& a) { return a.type == r.type; })) continue;
        alerts_.push_back({r.type, type_name(r.type), r.uuid, r.time, r.id, false, (alert_of(r.type).flags & alert_flag::NoPopup) != 0});
    }
    update_popup(false);
}

bool Alerts::active(const std::string& type) const {
    return std::any_of(alerts_.begin(), alerts_.end(), [&](const Alert& a) { return a.name == type; });
}

std::string Alerts::raise(const std::string& type) { return set(type, true); }
std::string Alerts::revoke(const std::string& type) { return set(type, false); }

std::string Alerts::set(const std::string& type, bool active) {
    const AlertType* t = alert_type(type);
    if (!t) return "no alert type " + type;
    const auto it = std::find_if(alerts_.begin(), alerts_.end(), [&](const Alert& a) { return a.type == t->id; });
    if ((it != alerts_.end()) == active) return "";
    // A new uuid and the time now (IDateTimeProvider::currentDateTime, invalid while the stock's clock is not known,
    // which its log keeps as an empty time [live]; ours has no such state yet, so the time is always kept [open]).
    const std::string id = new_uuid();
    if (id.empty()) return "no random uuid";
    Alert a{t->id, t->name, "{" + id + "}", now_utc(), std::nullopt, false, (t->flags & alert_flag::NoPopup) != 0};
    if (!(t->flags & alert_flag::NoDatabaseLog)) {
        Database::AlertRow row;
        row.type = t->id;
        row.uuid = a.uuid;
        row.time = a.time;
        row.active = active;
        if (!active) row.related = it->id;
        if (const auto e = db_.log_alert(row); !e.empty()) return "alert log: " + e;
        a.id = row.id;
    }
    if (active) alerts_.insert(alerts_.begin(), a);
    else alerts_.erase(it);
    update_popup(false);
    return "";
}

std::string Alerts::acknowledge(const std::string& uuid) {
    const auto it = std::find_if(alerts_.begin(), alerts_.end(), [&](const Alert& a) { return a.uuid == uuid; });
    if (it == alerts_.end()) return "no active alert " + uuid;
    if (it->acknowledged) return "the alert " + uuid + " is acknowledged already";
    it->acknowledged = true;
    const std::string name = it->name;  // the revocation takes it out of the list
    update_popup(false);
    if (alert_of(it->type).flags & alert_flag::AutoRemove) return revoke(name);
    return "";
}

std::string Alerts::dismiss(const std::string& uuid) {
    const auto it = std::find_if(alerts_.begin(), alerts_.end(), [&](const Alert& a) { return a.uuid == uuid; });
    if (it == alerts_.end()) return "no active alert " + uuid;
    it->dismissed = true;
    const std::string name = it->name;
    const bool remove = alert_of(it->type).flags & alert_flag::AutoRemove;
    update_popup(false);
    return remove ? revoke(name) : "";
}

void Alerts::grind_attempt() {
    for (auto& a : alerts_)
        if (alert_of(a.type).flags & alert_flag::PopupOnGrindAttempt) a.dismissed = false;
    update_popup(true);
}

void Alerts::update_popup(bool grind_attempt) {
    popup_.reset();
    popups_ = 0;
    for (auto it = alerts_.rbegin(); it != alerts_.rend(); ++it) {
        const unsigned flags = alert_of(it->type).flags;
        if (it->dismissed || it->acknowledged) continue;
        if ((flags & alert_flag::NoPopup) && (!grind_attempt || !(flags & alert_flag::PopupOnGrindAttempt))) continue;
        if (flags & alert_flag::ConditionalPopup) {
            const auto c = conditional_.find(it->type);
            if (c == conditional_.end() || !c->second) continue;
        }
        ++popups_;
        if (!popup_ || alert_of(it->type).urgency > alert_of(popup_->type).urgency) popup_ = *it;
    }
}

nlohmann::json Alerts::popup() const {
    if (!popup_) return nullptr;
    return {{"type", popup_->name}, {"uuid", popup_->uuid}, {"time", popup_->time}, {"acknowledged", popup_->acknowledged},
            {"flags", alert_of(popup_->type).flags}};
}

void Alerts::acknowledge_all() {
    // The stock's acknowledgeAll marks a copy of its list, revokes the AutoRemove ones from the list itself, then puts
    // the copy back: those stay listed, acknowledged, and cannot be raised again until the next start. Here they are
    // revoked, as acknowledge revokes one [my decision, 2026-12-03].
    std::vector<std::string> removed;
    for (auto& a : alerts_) {
        a.acknowledged = true;
        if (alert_of(a.type).flags & alert_flag::AutoRemove) removed.push_back(a.name);
    }
    for (const auto& name : removed) revoke(name);
    update_popup(false);
}

Urgency Alerts::urgency() const {
    int u = 0;
    for (const auto& a : alerts_) {
        const AlertType t = alert_of(a.type);
        if (!a.acknowledged && !(t.flags & alert_flag::NoIcon)) u = std::max(u, static_cast<int>(t.urgency));
    }
    return static_cast<Urgency>(u);
}

nlohmann::json Alerts::list() const {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& a : alerts_) out.push_back({{"type", a.name}, {"uuid", a.uuid}, {"time", a.time}, {"acknowledged", a.acknowledged}});
    return out;
}

nlohmann::json Alerts::history() const {
    nlohmann::json groups = nlohmann::json::array();
    std::map<int, std::size_t> group_of;
    for (const auto& r : db_.raised_alerts()) {
        auto [g, made] = group_of.try_emplace(r.type, groups.size());
        if (made) groups.push_back({{"type", type_name(r.type)}, {"skipped", false}, {"alerts", nlohmann::json::array()}});
        auto& group = groups[g->second];
        if (group["alerts"].size() < group_most)
            group["alerts"].push_back({{"type", type_name(r.type)}, {"uuid", r.uuid}, {"time", r.time}});
        else
            group["skipped"] = true;
    }
    return groups;
}

}  // namespace coffee
