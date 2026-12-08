#include "auth.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <sys/stat.h>

namespace coffee::app {

namespace {

constexpr int iterations = 60000;         // PBKDF2's: about half a second on the grinder's Cortex-A7 [open]
constexpr auto idle = std::chrono::hours(12);
constexpr std::size_t most_sessions = 32;
constexpr int first_hold_s = 30, last_hold_s = 15 * 60;

std::string hex(const unsigned char* data, std::size_t n) {
    static const char digits[] = "0123456789abcdef";
    std::string s;
    for (std::size_t i = 0; i < n; ++i) {
        s += digits[data[i] >> 4];
        s += digits[data[i] & 15];
    }
    return s;
}

std::string random_hex(std::size_t bytes) {
    std::vector<unsigned char> b(bytes);
    if (RAND_bytes(b.data(), static_cast<int>(bytes)) != 1) return "";
    return hex(b.data(), bytes);
}

std::string pbkdf2(const std::string& password, const std::string& salt, int rounds) {
    unsigned char out[32];
    if (PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()), reinterpret_cast<const unsigned char*>(salt.data()),
                          static_cast<int>(salt.size()), rounds, EVP_sha256(), sizeof out, out) != 1)
        return "";
    return hex(out, sizeof out);
}

bool same(const std::string& a, const std::string& b) {
    return a.size() == b.size() && CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
}

std::string first_line(const std::string& path) {
    std::ifstream in(path);
    std::string line;
    if (in) std::getline(in, line);
    return line;
}

bool serial_known(const std::string& serial) { return !serial.empty() && serial != "Invalid"; }

}  // namespace

std::string Auth::kind() const {
    if (!std::filesystem::exists(file_)) return "serial";
    const auto line = first_line(file_);
    if (line == "none") return "none";
    if (line.rfind("pbkdf2-sha256$", 0) == 0) return "own";
    return "serial";  // a file not understood: the password the grinder came with
}

bool Auth::open(const std::string& serial) const {
    const auto k = kind();
    return k == "none" || (k == "serial" && !serial_known(serial));
}

bool Auth::matches(const std::string& password, const std::string& serial) const {
    const auto k = kind();
    if (k == "serial") return serial_known(serial) && same(password, serial);
    if (k != "own") return false;
    std::stringstream parts(first_line(file_));
    std::string name, rounds, salt, hash;
    std::getline(parts, name, '$');
    std::getline(parts, rounds, '$');
    std::getline(parts, salt, '$');
    std::getline(parts, hash, '$');
    const int n = std::atoi(rounds.c_str());
    return n > 0 && !salt.empty() && same(pbkdf2(password, salt, n), hash);
}

std::string Auth::set(const std::string& kind, const std::string& password) {
    std::string line;
    if (kind == "own") {
        if (password.size() < least) return "A password is at least " + std::to_string(least) + " characters";
        if (password.size() > 256) return "A password is at most 256 characters";
        const auto salt = random_hex(16);
        const auto hash = pbkdf2(password, salt, iterations);
        if (salt.empty() || hash.empty()) return "The password could not be hashed";
        line = "pbkdf2-sha256$" + std::to_string(iterations) + "$" + salt + "$" + hash;
    } else if (kind == "none") {
        line = "none";
    } else if (kind != "serial") {
        return "set is own, serial or none";
    }
    std::error_code e;
    std::filesystem::create_directories(std::filesystem::path(file_).parent_path(), e);
    if (kind == "serial") {
        std::filesystem::remove(file_, e);
        return e ? "The password file could not be removed: " + e.message() : "";
    }
    // Written beside it, readable by root alone, then put in its place: never half a password.
    const auto part = file_ + ".part";
    {
        const auto old = umask(077);
        std::ofstream out(part, std::ios::trunc);
        umask(old);
        out << line << "\n";
        out.flush();
        if (!out) return "The password could not be written";
    }
    std::filesystem::rename(part, file_, e);
    return e ? "The password could not be written: " + e.message() : "";
}

std::string Auth::start() {
    const auto now = clock::now();
    std::erase_if(sessions_, [&](const auto& s) { return now - s.second > idle; });
    while (sessions_.size() >= most_sessions)
        sessions_.erase(std::min_element(sessions_.begin(), sessions_.end(), [](const auto& a, const auto& b) { return a.second < b.second; }));
    auto token = random_hex(32);
    if (!token.empty()) sessions_[token] = now;
    return token;
}

bool Auth::live(const std::string& token) const {
    const auto at = sessions_.find(token);
    return !token.empty() && at != sessions_.end() && clock::now() - at->second <= idle;
}

bool Auth::valid(const std::string& token) {
    const auto at = sessions_.find(token);
    if (token.empty() || at == sessions_.end()) return false;
    const auto now = clock::now();
    if (now - at->second > idle) {
        sessions_.erase(at);
        return false;
    }
    at->second = now;
    return true;
}

void Auth::end(const std::string& token) { sessions_.erase(token); }

void Auth::end_all_but(const std::string& token) {
    std::erase_if(sessions_, [&](const auto& s) { return s.first != token; });
}

namespace {

int left_s(std::chrono::steady_clock::time_point until) {
    const auto left = std::chrono::duration_cast<std::chrono::seconds>(until - std::chrono::steady_clock::now()).count();
    return left > 0 ? static_cast<int>(left) + 1 : 0;
}

}  // namespace

int Auth::wait_s(const std::string& address) {
    const auto at = tries_.find(address);
    return std::max(at == tries_.end() ? 0 : left_s(at->second.until), left_s(all_.until));
}

// One more wrong password in a row for T; past FREE of them, a hold, 30 s and twice as long each time, 15 min at most.
static void count_wrong(auto& t, int free) {
    t.last = std::chrono::steady_clock::now();
    if (++t.wrong < free) return;
    const int hold = std::min(last_hold_s, first_hold_s << std::min(t.held, 10));
    t.held++;
    t.wrong = 0;
    t.until = t.last + std::chrono::seconds(hold);
}

void Auth::wrong(const std::string& address) {
    // Never a list without end, and never every hold forgotten at once: the address longest untouched goes.
    if (!tries_.contains(address) && tries_.size() >= most_addresses)
        tries_.erase(std::min_element(tries_.begin(), tries_.end(), [](const auto& a, const auto& b) { return a.second.last < b.second.last; }));
    count_wrong(tries_[address], free_tries);
    count_wrong(all_, free_tries_all);
}

void Auth::right(const std::string& address) {
    tries_.erase(address);
    all_ = {};
}

}  // namespace coffee::app
