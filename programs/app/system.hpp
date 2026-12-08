// What coffee-app does of the system beside the control program: its TLS key and certificate, the mDNS service avahi
// publishes, and a copy of the database to download.
#pragma once

#include <optional>
#include <set>
#include <string>

namespace coffee::app {

// The grinder's own names, as a request's Host or Origin may give them: its host name, that name in .local (mDNS), the
// address of each of its network interfaces, the access point's 192.168.4.1, and those of the loopback. The certificate
// names them all but the loopback's.
struct Names {
    std::string host;              // the host name, as gethostname gives it
    std::set<std::string> dns;     // host and host.local, lower case
    std::set<std::string> ips;     // each interface's address, as inet_ntop writes it, and 192.168.4.1
    std::set<std::string> local;   // localhost, 127.0.0.1, ::1
    bool has(const std::string& name) const { return dns.contains(name) || ips.contains(name) || local.contains(name); }
};
Names own_names();

// The key and the certificate of HTTPS, kept in one file, PEM, the key first: an ECDSA P-256 key made at the first
// start, the grinder's own, and a certificate signed by it for 825 days, its common name the host name, naming every
// name of NAMES but the loopback's. The stock's are one pair, the same on every grinder, its private key in the firmware
// for anyone to read (/usr/local/www/cert/webui.key) [firmware]. The certificate is made again, with the same key, once
// the clock is set (a date after 2026-01-01: one made before it was dated from 1970 [live]), when it is within 30 days
// of its end, or when the names it gives are not the grinder's: an address gained or changed. While the clock is not
// set, one there is kept as it is. RENEWED says whether the file was written. Each time, the certificate's SHA-256
// fingerprint is written beside it, its name with .sha256 (web.sha256), for the panel's Machine Info: one line, 32
// upper-case hex pairs joined by colons, as a browser shows it, mode 0644. An error's words, else empty.
std::string ensure_certificate(const std::string& path, const Names& names, bool* renewed = nullptr);

// The mDNS service avahi publishes the web app by, its "grindername" the grinder's name (System.Name), as the stock's
// AvahiDaemonManager::setTxtRecord keeps /db/avahi-https.service [firmware]: from the stock's own file when there is one,
// read-only, else the stock's initConfig's text. True when the file changed, so avahi is to read it again.
bool write_avahi_service(const std::string& path, const std::string& stock_path, const std::string& grinder_name);

// A file's whole text as it is, its path taken as given (board.hpp's read_text puts --root before it); none when it
// cannot be read.
std::optional<std::string> file_text(const std::string& path);

// A whole, consistent copy of the database at `to`, the control program writing on: SQLite's online backup, with every
// password in it emptied (the Wi-Fi's, the access point's): the copy is to download. An error's words, else empty.
std::string snapshot(const std::string& database, const std::string& to);

}  // namespace coffee::app
