// The clock, as the stock's ClockManager and TimeZoneCollection give it to the screens [firmware]: the time zones the
// board knows, the time now, and the time a user sets. The board has no clock that keeps time when off [live]
// (the hardware map); ntpd sets it once the network is up (../../os), and the zone is the setting timezoneId,
// which the control program points /etc/localtime at.
#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace coffee::clock {

// QTimeZone::availableTimeZoneIds on Linux: the ids of the tz database's zone.tab under ROOT's
// /usr/share/zoneinfo, sorted, with "UTC": {"ok":true,"ids":[...]}; a refusal when there is no zone.tab.
nlohmann::json time_zones();
// The time now: {"ok":true,"utc":"YYYY-MM-DDTHH:MM:SS","local":"...","zone":Z,"synchronized":B}, B whether the
// kernel's clock is kept by NTP (adjtimex's STA_UNSYNC clear).
nlohmann::json now(const std::string& zone);
// ClockManager::setDateTime from the user: DATETIME "YYYY-MM-DDTHH:MM", local time in the zone /etc/localtime says.
// Empty when taken, else why not. With TOUCH false it is checked and nothing is set: the bench's made-up board,
// whose clock is the host's.
std::string set_local(const std::string& datetime, bool touch);

}  // namespace coffee::clock
