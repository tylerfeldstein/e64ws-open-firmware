#include "clock.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <vector>

#include <sys/timex.h>

#include "../board/board.hpp"

namespace coffee::clock {

namespace {

std::string stamp(const std::tm& tm) {
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%S", &tm);
    return b;
}

}  // namespace

nlohmann::json time_zones() {
    std::ifstream in(at("/usr/share/zoneinfo/zone.tab"));
    if (!in) return {{"ok", false}, {"error", "no zone.tab in /usr/share/zoneinfo"}};
    std::vector<std::string> ids{"UTC"};
    // A line: country code, coordinates, the zone's id, a comment; # starts a comment line.
    for (std::string line; std::getline(in, line);) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::string code, place, id;
        if (std::getline(fields, code, '\t') && std::getline(fields, place, '\t') && std::getline(fields, id, '\t') && !id.empty())
            ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return {{"ok", true}, {"ids", ids}};
}

nlohmann::json now(const std::string& zone) {
    const std::time_t t = std::time(nullptr);
    std::tm utc{}, local{};
    gmtime_r(&t, &utc);
    tzset();
    localtime_r(&t, &local);
    timex tx{};
    const int state = adjtimex(&tx);
    const bool synchronized = state != -1 && state != TIME_ERROR && !(tx.status & STA_UNSYNC);
    return {{"ok", true}, {"utc", stamp(utc)}, {"local", stamp(local)}, {"zone", zone}, {"synchronized", synchronized}};
}

std::string set_local(const std::string& datetime, bool touch) {
    std::tm tm{};
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    char rest = 0;
    if (std::sscanf(datetime.c_str(), "%4d-%2d-%2dT%2d:%2d%c", &y, &mo, &d, &h, &mi, &rest) != 5 || datetime.size() != 16)
        return "clock takes datetime as YYYY-MM-DDTHH:MM";
    // EditDate's and EditTime's ranges: the years 2000 to 2099 (DateUtils), the months, days and hours as they are.
    if (y < 2000 || y > 2099 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59)
        return "clock: " + datetime + " is not a date and time";
    tm.tm_year = y - 1900, tm.tm_mon = mo - 1, tm.tm_mday = d, tm.tm_hour = h, tm.tm_min = mi, tm.tm_isdst = -1;
    tzset();
    const std::tm asked = tm;
    const std::time_t t = std::mktime(&tm);
    if (t == static_cast<std::time_t>(-1) || tm.tm_mday != asked.tm_mday || tm.tm_mon != asked.tm_mon)
        return "clock: " + datetime + " is not a date and time";
    if (!touch) return "";
    const timespec ts{t, 0};
    if (clock_settime(CLOCK_REALTIME, &ts) != 0) return std::string("clock: ") + std::strerror(errno);
    return "";
}

}  // namespace coffee::clock
