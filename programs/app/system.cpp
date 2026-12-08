#include "system.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <ctime>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <sqlite3.h>

namespace coffee::app {

namespace {

std::string escape(const std::string& text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default: out += c;
        }
    }
    return out;
}

}  // namespace

std::optional<std::string> file_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

Names own_names() {
    Names n;
    char host[256] = {};
    gethostname(host, sizeof host - 1);
    n.host = host;
    std::string lower = host;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!lower.empty()) n.dns = {lower, lower + ".local"};
    n.ips.insert("192.168.4.1");
    n.local = {"localhost", "127.0.0.1", "::1"};
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (ifaddrs* i = list; i; i = i->ifa_next) {
            if (!i->ifa_addr || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP)) continue;
            char text[INET6_ADDRSTRLEN] = {};
            if (i->ifa_addr->sa_family == AF_INET) {
                inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr, text, sizeof text);
            } else if (i->ifa_addr->sa_family == AF_INET6) {
                const auto* a = &reinterpret_cast<sockaddr_in6*>(i->ifa_addr)->sin6_addr;
                if (IN6_IS_ADDR_LINKLOCAL(a)) continue;  // fe80::, which needs its interface's name beside it
                inet_ntop(AF_INET6, a, text, sizeof text);
            }
            if (*text) n.ips.insert(text);
        }
        freeifaddrs(list);
    }
    return n;
}

namespace {

constexpr std::time_t clock_set = 1767225600;  // 2026-01-01: a clock before it has not been set
constexpr long valid_days = 825, renew_days = 30;

// The names a certificate gives: "DNS:name" and "IP:address", as the wanted ones are written.
std::set<std::string> names_in(X509* cert) {
    std::set<std::string> out;
    auto* names = static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(cert, NID_subject_alt_name, nullptr, nullptr));
    for (int i = 0; names && i < sk_GENERAL_NAME_num(names); ++i) {
        const GENERAL_NAME* g = sk_GENERAL_NAME_value(names, i);
        if (g->type == GEN_DNS) {
            out.insert("DNS:" + std::string(reinterpret_cast<const char*>(ASN1_STRING_get0_data(g->d.dNSName)), ASN1_STRING_length(g->d.dNSName)));
        } else if (g->type == GEN_IPADD) {
            const int len = ASN1_STRING_length(g->d.iPAddress);
            char text[INET6_ADDRSTRLEN] = {};
            if (len == 4 || len == 16) inet_ntop(len == 4 ? AF_INET : AF_INET6, ASN1_STRING_get0_data(g->d.iPAddress), text, sizeof text);
            out.insert(std::string("IP:") + text);
        }
    }
    GENERAL_NAMES_free(names);
    return out;
}

std::set<std::string> wanted(const Names& names) {
    std::set<std::string> out;
    for (const auto& d : names.dns) out.insert("DNS:" + d);
    for (const auto& a : names.ips) out.insert("IP:" + a);
    return out;
}

// The certificate's SHA-256 fingerprint beside it, FILE's name with .sha256: one line, the DER's digest as 32
// upper-case hex pairs joined by colons, as browsers show it, for the panel's Machine Info to show. Readable by all;
// nothing of the key. Written only when it differs, whole and then moved over the old.
std::string write_fingerprint(const std::string& file) {
    const auto text = file_text(file);
    if (!text) return "cannot read " + file;
    BIO* bio = BIO_new_mem_buf(text->data(), static_cast<int>(text->size()));
    X509* cert = nullptr;
    while (!cert) {
        if (X509* x = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) cert = x;
        else break;
    }
    BIO_free(bio);
    unsigned char digest[32];
    unsigned int n = 0;
    const bool ok = cert && X509_digest(cert, EVP_sha256(), digest, &n) == 1 && n == sizeof digest;
    X509_free(cert);
    if (!ok) return "no certificate in " + file;
    static const char digits[] = "0123456789ABCDEF";
    std::string line;
    for (unsigned i = 0; i < n; ++i) {
        if (i) line += ':';
        line += digits[digest[i] >> 4];
        line += digits[digest[i] & 15];
    }
    line += '\n';
    const std::string path = std::filesystem::path(file).replace_extension(".sha256").string();
    if (file_text(path).value_or("") == line) return "";
    const std::string temp = path + ".new";
    {
        std::ofstream out(temp, std::ios::trunc);
        out << line;
        if (!out.flush()) return "cannot write " + temp;
    }
    chmod(temp.c_str(), 0644);
    return rename(temp.c_str(), path.c_str()) == 0 ? "" : "cannot write " + path;
}

std::string make_certificate(const std::string& file, const Names& names, bool* renewed) {
    EVP_PKEY* key = nullptr;
    X509* old = nullptr;
    if (const auto text = file_text(file)) {
        BIO* bio = BIO_new_mem_buf(text->data(), static_cast<int>(text->size()));
        key = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
        old = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
        BIO_free(bio);
    }
    const std::time_t now = std::time(nullptr);
    if (key && old) {
        std::time_t soon = now + renew_days * 24 * 3600;
        const bool keep = now < clock_set ||  // the clock not set: nothing to date a new one by
                          (X509_cmp_time(X509_get0_notBefore(old), nullptr) < 0 && X509_cmp_time(X509_get0_notAfter(old), &soon) > 0 &&
                           names_in(old) == wanted(names));
        X509_free(old);
        if (keep) {
            EVP_PKEY_free(key);
            return "";
        }
    } else {
        X509_free(old);
    }
    if (!key) key = EVP_EC_gen("P-256");  // the key kept when there is one: a browser told to trust it once keeps doing so
    X509* cert = X509_new();
    std::string error;
    if (!key || !cert) error = "cannot make a key";
    if (error.empty()) {
        X509_set_version(cert, 2);
        unsigned char serial[15];
        RAND_bytes(serial, sizeof serial);
        serial[0] &= 0x7f;  // a positive number
        BIGNUM* bn = BN_bin2bn(serial, sizeof serial, nullptr);
        BN_to_ASN1_INTEGER(bn, X509_get_serialNumber(cert));
        BN_free(bn);
        X509_gmtime_adj(X509_getm_notBefore(cert), -24 * 3600);
        X509_gmtime_adj(X509_getm_notAfter(cert), valid_days * 24 * 3600);
        X509_set_pubkey(cert, key);
        X509_NAME* name = X509_get_subject_name(cert);
        const std::string cn = names.host.empty() ? "coffee" : names.host;
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_UTF8, reinterpret_cast<const unsigned char*>(cn.c_str()), -1, -1, 0);
        X509_set_issuer_name(cert, name);
        X509V3_CTX ctx;
        X509V3_set_ctx_nodb(&ctx);
        X509V3_set_ctx(&ctx, cert, cert, nullptr, nullptr, 0);
        std::string san;
        for (const auto& n : wanted(names)) san += (san.empty() ? "" : ",") + n;
        if (X509_EXTENSION* ext = X509V3_EXT_conf_nid(nullptr, &ctx, NID_subject_alt_name, san.c_str())) {
            X509_add_ext(cert, ext, -1);
            X509_EXTENSION_free(ext);
        }
        if (!X509_sign(cert, key, EVP_sha256())) error = "cannot sign the certificate";
    }
    if (error.empty()) {
        const std::string temp = file + ".new";
        const int fd = open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        FILE* out = fd >= 0 ? fdopen(fd, "w") : nullptr;
        if (!out) error = "cannot write " + temp;
        else {
            const bool ok = PEM_write_PrivateKey(out, key, nullptr, nullptr, 0, nullptr, nullptr) && PEM_write_X509(out, cert);
            if (fflush(out) != 0 || fsync(fileno(out)) != 0 || !ok) error = "cannot write " + temp;
            fclose(out);
            if (error.empty() && rename(temp.c_str(), file.c_str()) != 0) error = "cannot write " + file;
            if (error.empty() && renewed) *renewed = true;
        }
    }
    X509_free(cert);
    EVP_PKEY_free(key);
    return error;
}

}  // namespace

std::string ensure_certificate(const std::string& file, const Names& names, bool* renewed) {
    if (renewed) *renewed = false;
    if (auto error = make_certificate(file, names, renewed); !error.empty()) return error;
    return write_fingerprint(file);
}

bool write_avahi_service(const std::string& path, const std::string& stock_path, const std::string& grinder_name) {
    // The grinder's file was written by an earlier stock firmware, and differs from what initConfig writes now:
    // "Mahlkoenig grinder HSG (%h)", and a serialno beside grindername [live]. avahi puts the host name in for %h.
    // Its name is ours, E64 WS, the rest of it kept.
    std::string base = file_text(stock_path).value_or("");
    if (base.find("<service-group>") == std::string::npos || base.find("</service>") == std::string::npos)
        base = "<?xml version=\"1.0\" standalone=\"no\"?>\n"
               "<!DOCTYPE service-group SYSTEM \"avahi-service.dtd\">\n"
               "<service-group>\n"
               "    <name replace-wildcards=\"yes\">E64 WS (%h)</name>\n"
               "    <service>\n"
               "        <type>_https._tcp</type>\n"
               "        <port>443</port>\n"
               "    </service>\n"
               "</service-group>";
    const std::string record = "        <txt-record>grindername=" + escape(grinder_name) + "</txt-record>";
    std::vector<std::string> lines;
    for (std::size_t from = 0; from <= base.size();) {
        const auto to = base.find('\n', from);
        lines.push_back(base.substr(from, to == std::string::npos ? std::string::npos : to - from));
        if (to == std::string::npos) break;
        from = to + 1;
    }
    // The record where it is, else before the service's end.
    bool set = false;
    for (auto& line : lines) {
        if (line.find("<name") != std::string::npos) line = "    <name replace-wildcards=\"yes\">E64 WS (%h)</name>";
        if (line.find("<txt-record>grindername=") != std::string::npos) line = record, set = true;
    }
    if (!set) {
        for (auto it = lines.end(); it != lines.begin();) {
            --it;
            if (it->find("</service>") != std::string::npos) {
                lines.insert(it, record);
                break;
            }
        }
    }
    std::string text;
    for (const auto& line : lines) text += line + "\n";
    if (file_text(path).value_or("") == text) return false;
    std::ofstream out(path, std::ios::trunc);
    out << text;
    return static_cast<bool>(out.flush());
}

std::string snapshot(const std::string& database, const std::string& to) {
    sqlite3* from = nullptr;
    sqlite3* into = nullptr;
    std::string error;
    if (sqlite3_open_v2(database.c_str(), &from, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) error = "cannot open the database";
    else if (sqlite3_open_v2(to.c_str(), &into, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) error = "cannot write the copy";
    else {
        sqlite3_busy_timeout(from, 2000);
        sqlite3_backup* b = sqlite3_backup_init(into, "main", from, "main");
        if (!b) error = sqlite3_errmsg(into);
        else {
            for (int i = 0; i < 100; ++i) {
                const int rc = sqlite3_backup_step(b, -1);
                if (rc == SQLITE_DONE) break;
                if (rc != SQLITE_BUSY && rc != SQLITE_LOCKED && rc != SQLITE_OK) {
                    error = sqlite3_errstr(rc);
                    break;
                }
                sqlite3_sleep(50);
            }
            sqlite3_backup_finish(b);
        }
    }
    // Never a password handed out: the Wi-Fi's and the access point's, and every other key that names one or a login,
    // as ../database/database.cpp's secret() keeps them from its readings, emptied in the copy, and the copy rewritten
    // whole so that no page of it keeps the old text.
    if (error.empty()) {
        const char* blank =
            "PRAGMA secure_delete = ON;"
            "UPDATE settings SET value = '' WHERE key LIKE '%Password%' OR key LIKE '%LoginData%';"
            "UPDATE machine_config SET value = '' WHERE key LIKE '%Password%' OR key LIKE '%LoginData%';"
            "VACUUM;";
        char* why = nullptr;
        if (sqlite3_exec(into, blank, nullptr, nullptr, &why) != SQLITE_OK) error = std::string("cannot blank the passwords: ") + (why ? why : "");
        sqlite3_free(why);
    }
    sqlite3_close(from);
    sqlite3_close(into);
    return error;
}

}  // namespace coffee::app
