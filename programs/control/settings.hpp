// The settings the screen (and the local API) may change, each with the stock's type, default and range, from its
// ConfigManager (libNgxUi.so; Ghidra addresses, the ELF's + 0x10000) [firmware]: one table, in settings.cpp. A
// setting is a row of our database's settings table, its value as text, as the stock keeps it in HsgSqlite.db's.
#pragma once

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace coffee::settings {

// Grinding.PurgeValueMs's range and the dose timeout's, read clamped by the grinding too (control.cpp): grinding-2.md
// 5.3 [firmware].
constexpr int purge_least_ms = 200, purge_most_ms = 4999, a_minute_ms = 60000;

// VALUE for KEY as the text stored, in TEXT; empty when taken, else why not: a key not in the table, or a value
// outside its range.
std::string check(const std::string& key, const nlohmann::json& value, std::string& text);
// What the stock reads for KEY while it is not stored; none when the table gives no default.
std::optional<std::string> default_of(const std::string& key);
// The settings as stored, with the table's defaults for those not stored: what {"get":"settings"} answers.
nlohmann::json with_defaults(nlohmann::json stored);

}  // namespace coffee::settings
