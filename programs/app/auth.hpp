// The web app's admin password and its sign-ins [my decision, 2026-12-05]: what changes the grinder, or reads more than its
// surface, needs a signed-in admin. The panel never asks for it: a person at the grinder is never asked for a password.
//
// The password is one of three, kept in one file of our data partition, the web app's own (/data/coffee-app/password):
// - "serial", the file absent: the grinder's serial number, grinderSn of the stock's HsgConfig.json, the number on the
//   grinder's type plate and in the panel's Machine Info. It is not the board's serial number, which mDNS and the
//   Wi-Fi access point's name give away [live].
// - "own", the file one line, "pbkdf2-sha256$ITERATIONS$SALT$HASH" (hex): a password of the admin's own choosing.
// - "none", the file "none": the admin took the password away; every request is the admin's.
// With "serial" and no serial number known, there is nothing to sign in with: every request is the admin's then too,
// and the app says so.
//
// A sign-in is a session: a random token of 32 bytes in the cookie coffee-session (HttpOnly, SameSite=Strict), ended
// after 12 hours unused, by signing out, or by a change of the password (but the changer's own); over HTTPS it is
// Secure too. Five wrong passwords in a row from one address hold that address back, 30 s and then twice as long each
// time, at most 15 minutes. Above that, ten wrong in a row from any addresses at all hold every address back the same
// way, so that guesses spread over many addresses are no faster than from one; a right password ends both holds for its
// address and the one for all. At most 256 addresses are remembered, the one longest untouched forgotten first, never
// all at once. The serial number as the password the grinder comes with is my decision [2026-12-05].
#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <string>

namespace coffee::app {

class Auth {
public:
    explicit Auth(std::string file) : file_(std::move(file)) {}

    // "serial", "own" or "none", as the file says.
    std::string kind() const;
    // Whether a request needs no sign-in: the password taken away, or the serial number it would be unknown.
    bool open(const std::string& serial) const;
    // Whether this password is the one in force: the serial number, or the admin's own. Never true with "none".
    bool matches(const std::string& password, const std::string& serial) const;
    // The password set: "own" with its text (at least 8 characters), "serial", or "none". An error's words, else empty.
    std::string set(const std::string& kind, const std::string& password);

    // Sessions. start gives a new token; valid says whether a token is a live session, and keeps it alive.
    std::string start();
    bool valid(const std::string& token);
    // Whether a token is a live session, without keeping it alive: for a WebSocket left open.
    bool live(const std::string& token) const;
    void end(const std::string& token);
    void end_all_but(const std::string& token);

    // Wrong passwords: seconds an address must wait before its next try, its own hold or the one for all, 0 when none.
    int wait_s(const std::string& address);
    void wrong(const std::string& address);
    void right(const std::string& address);

    static constexpr std::size_t least = 8;  // an own password's least length

private:
    using clock = std::chrono::steady_clock;
    std::string file_;
    std::map<std::string, clock::time_point> sessions_;  // token: when it was last used
    struct Tries {
        int wrong = 0;
        int held = 0;  // how many times the address was held back
        clock::time_point until{};
        clock::time_point last{};  // its last wrong password
    };
    std::map<std::string, Tries> tries_;
    Tries all_;  // the wrong passwords in a row from any address, and the hold for all
public:
    static constexpr std::size_t most_addresses = 256;
    static constexpr int free_tries = 5, free_tries_all = 10;
};

}  // namespace coffee::app
