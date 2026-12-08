#include "server.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <set>
#include <thread>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstring>

#include "../control/peers.hpp"
#include "mongoose.h"

namespace coffee::app {

namespace {

constexpr int tick_ms = 100;          // the state asked ten times a second while a WebSocket is open
constexpr char events_mark = 'E';     // c->data[0] of a connection that upgraded on /api/events
const char* json_headers = "Content-Type: application/json\r\nCache-Control: no-store\r\n";

bool is(mg_http_message* hm, const char* pattern) { return mg_match(hm->uri, mg_str(pattern), nullptr); }

void reply_json(mg_connection* c, int status, const nlohmann::json& body) {
    mg_http_reply(c, status, json_headers, "%s\n", body.dump().c_str());
}

constexpr std::size_t chunk_most = 1u << 20;  // an upload's chunk at most; Mongoose takes up to 3 MiB

// A query's number, -1 when it has none or it is not one.
long long number(mg_http_message* hm, const char* name) {
    char text[24] = {};
    if (mg_http_get_var(&hm->query, name, text, sizeof text) <= 0) return -1;
    char* end = nullptr;
    const long long v = std::strtoll(text, &end, 10);
    return *end == 0 && v >= 0 ? v : -1;
}

}  // namespace

// A request to coffee-app-root (root.cpp), the little that needs root: its JSON line, then BYTES when there are any; its
// answer's line, and its bytes into *DATA. Waits SECONDS at most for the answer. {"ok":false} when it cannot be asked.
nlohmann::json ask_root(const std::string& path, nlohmann::json request, int seconds, const std::string& bytes = "", std::string* data = nullptr) {
    const auto failed = [](const char* why) { return nlohmann::json{{"ok", false}, {"message", why}}; };
    if (path.empty()) return failed("Not on this grinder");
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof address.sun_path) return failed("coffee-app-root cannot be asked");
    std::strcpy(address.sun_path, path.c_str());
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return failed("coffee-app-root cannot be asked");
    timeval wait{seconds, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
    if (!bytes.empty()) request["bytes"] = bytes.size();
    const std::string line = request.dump() + "\n" + bytes;
    std::size_t sent = 0;
    bool ok = connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0;
    while (ok && sent < line.size()) {
        const ssize_t n = send(fd, line.data() + sent, line.size() - sent, MSG_NOSIGNAL);
        ok = n > 0;
        if (ok) sent += static_cast<std::size_t>(n);
    }
    std::string said;
    char ch;
    while (ok && said.size() < 65536) {
        if (recv(fd, &ch, 1, 0) != 1) ok = false;
        else if (ch == '\n') break;
        else said.push_back(ch);
    }
    auto answer = ok ? nlohmann::json::parse(said, nullptr, false) : nlohmann::json();
    if (ok && answer.is_object() && answer.contains("bytes") && answer["bytes"].is_number_unsigned() && data) {
        data->resize(answer["bytes"].get<std::size_t>());
        for (std::size_t got = 0; ok && got < data->size();) {
            const ssize_t n = recv(fd, data->data() + got, data->size() - got, 0);
            ok = n > 0;
            if (ok) got += static_cast<std::size_t>(n);
        }
        if (!ok) answer = nlohmann::json();
    }
    close(fd);
    if (!answer.is_object()) return failed("coffee-app-root did not answer");
    answer.erase("bytes");
    return answer;
}

void Server::update(mg_connection* c, mg_http_message* hm) {
    const auto method = [&](const char* m) { return mg_match(hm->method, mg_str(m), nullptr); };
    const auto& helper = options_.root_socket;
    const auto update_tool = [&](const std::vector<std::string>& args, int seconds, const std::string& bytes = "") {
        nlohmann::json list = nlohmann::json::array();
        for (const auto& a : args) list.push_back(a);
        if (args.size() == 3) list = {args[0], std::stoull(args[1]), std::stoull(args[2])};
        return ask_root(helper, {{"do", "update"}, {"args", list}}, seconds, bytes);
    };
    if (is(hm, "/api/update")) {
        if (!method("GET")) return reply_json(c, 405, {{"error", "GET only"}});
        auto answer = update_tool({"status"}, 15);
        return reply_json(c, answer.value("ok", false) ? 200 : 500, answer);
    }
    if (is(hm, "/api/update/upload")) {
        if (!method("PUT")) return reply_json(c, 405, {{"error", "PUT only"}});
        const long long pos = number(hm, "pos"), total = number(hm, "total");
        if (pos < 0 || total <= 0) return reply_json(c, 400, {{"ok", false}, {"message", "pos and total are numbers"}});
        if (hm->body.len == 0 || hm->body.len > chunk_most) return reply_json(c, 413, {{"ok", false}, {"message", "a chunk is 1 B to 1 MiB"}});
        // The chunk itself to coffee-app-root, which gives it to coffee-update.
        const auto answer = update_tool({"chunk", std::to_string(pos), std::to_string(total)}, 65, std::string(hm->body.buf, hm->body.len));
        return reply_json(c, answer.value("ok", false) ? 200 : 409, answer);
    }
    const bool prepare = is(hm, "/api/update/prepare"), install = is(hm, "/api/update/install"), cancel = is(hm, "/api/update/cancel");
    if (!prepare && !install && !cancel) return reply_json(c, 404, {{"error", "no such request"}});
    if (!method("POST")) return reply_json(c, 405, {{"error", "POST only"}});
    if (cancel) {
        const auto body = nlohmann::json::parse(std::string(hm->body.buf, hm->body.len), nullptr, false);
        std::string message = body.is_object() && body.contains("message") && body["message"].is_string() ? body["message"].get<std::string>() : "";
        if (message.empty()) message = "Upload cancelled";
        message.resize(std::min<std::size_t>(message.size(), 200));
        return reply_json(c, 200, update_tool({"failed", message}, 15));
    }
    // Neither an upload nor an install while the grinder grinds, as the control program refuses its update then.
    const auto state = ask({{"get", "state"}});
    if (!connected_) return reply_json(c, 503, {{"ok", false}, {"message", "the control program does not answer"}});
    if (state.value("grinding", false)) return reply_json(c, 409, {{"ok", false}, {"message", "The grinder is grinding"}});
    auto answer = update_tool({prepare ? "prepare" : "install"}, 35);
    return reply_json(c, answer.value("ok", false) ? 200 : 409, answer);
}

Server::Server(const Options& options) : options_(options), link_(options.socket), auth_(options.password_file) {}

namespace {

const char* cookie_name = "coffee-session";

std::string session_of(mg_http_message* hm) {
    const auto* h = mg_http_get_header(hm, "Cookie");
    if (!h) return "";
    const auto v = mg_http_get_header_var(*h, mg_str(cookie_name));
    return std::string(v.buf ? v.buf : "", v.len);
}

std::string address_of(mg_connection* c) {
    char text[64];
    mg_snprintf(text, sizeof text, "%M", mg_print_ip, &c->rem);
    return text;
}

// A Host's or an Origin's host: lower case, its port and an IPv6 address's brackets taken off, a last dot too.
std::string host_of(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!text.empty() && text[0] == '[') {
        const auto end = text.find(']');
        text = text.substr(1, end == std::string::npos ? std::string::npos : end - 1);
    } else if (std::count(text.begin(), text.end(), ':') == 1) {
        text = text.substr(0, text.find(':'));
    }
    if (!text.empty() && text.back() == '.') text.pop_back();
    return text;
}

std::string header(mg_http_message* hm, const char* name) {
    const auto* h = mg_http_get_header(hm, name);
    return h ? std::string(h->buf, h->len) : "";
}

// The session's cookie: Secure over HTTPS, where it is the only way it travels.
std::string cookie(mg_connection* c, const std::string& token, int max_age) {
    return std::string("Set-Cookie: ") + cookie_name + "=" + token + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" + std::to_string(max_age) +
           (c->is_tls ? "; Secure" : "") + "\r\n";
}

// The state as anyone may read it: without the Data S's and the Bookoo scale's parts, their Bluetooth addresses,
// requests and shots, which only the admin's pages show.
nlohmann::json surface(nlohmann::json state) {
    if (state.is_object()) {
        state.erase("ares");
        state.erase("bookoo");
    }
    return state;
}

bool json_body(mg_http_message* hm) {
    const auto* h = mg_http_get_header(hm, "Content-Type");
    return h && mg_match(*h, mg_str("application/json#"), nullptr);
}

std::string string_of(const nlohmann::json& j, const char* name) {
    return j.is_object() && j.contains(name) && j[name].is_string() ? j[name].get<std::string>() : "";
}

}  // namespace

// The serial number the default password is: the grinder's, as the control program gives it ("Invalid" when none).
std::string Server::serial() {
    const auto info = ask({{"get", "info"}});
    return info.is_object() && info.contains("grinder_sn") && info["grinder_sn"].is_string() ? info["grinder_sn"].get<std::string>() : "";
}

bool Server::admin(mg_http_message* hm) { return auth_.valid(session_of(hm)) || auth_.open(serial()); }

void Server::auth(mg_connection* c, mg_http_message* hm) {
    const auto method = [&](const char* m) { return mg_match(hm->method, mg_str(m), nullptr); };
    if (is(hm, "/api/auth")) {
        if (!method("GET")) return reply_json(c, 405, {{"error", "GET only"}});
        const auto sn = serial();
        const bool signed_in = auth_.valid(session_of(hm)) || auth_.open(sn);
        return reply_json(c, 200, {{"password", auth_.kind()}, {"signed_in", signed_in}, {"serial_known", !sn.empty() && sn != "Invalid"}});
    }
    if (!method("POST")) return reply_json(c, 405, {{"error", "POST only"}});
    const auto body = nlohmann::json::parse(std::string(hm->body.buf, hm->body.len), nullptr, false);
    const auto from = address_of(c);
    const auto held = [&]() {
        const int s = auth_.wait_s(from);
        if (s > 0) reply_json(c, 429, {{"ok", false}, {"wait_s", s}, {"message", "Too many wrong passwords. Try again in " + std::to_string(s) + " s"}});
        return s > 0;
    };
    if (is(hm, "/api/auth/sign-in")) {
        if (held()) return;
        const auto sn = serial();
        if (!auth_.matches(string_of(body, "password"), sn)) {
            auth_.wrong(from);
            return reply_json(c, 401, {{"ok", false}, {"message", "Wrong password"}});
        }
        auth_.right(from);
        const auto token = auth_.start();
        if (token.empty()) return reply_json(c, 500, {{"ok", false}, {"message", "No session could be made"}});
        const std::string headers = std::string(json_headers) + cookie(c, token, 43200);
        mg_http_reply(c, 200, headers.c_str(), "%s\n", nlohmann::json{{"ok", true}, {"message", "Signed in"}}.dump().c_str());
        return;
    }
    if (is(hm, "/api/auth/sign-out")) {
        auth_.end(session_of(hm));
        const std::string headers = std::string(json_headers) + cookie(c, "", 0);
        mg_http_reply(c, 200, headers.c_str(), "%s\n", nlohmann::json{{"ok", true}, {"message", "Signed out"}}.dump().c_str());
        return;
    }
    if (is(hm, "/api/auth/password")) {
        if (!admin(hm)) return reply_json(c, 401, {{"ok", false}, {"sign_in", true}, {"message", "Sign in first"}});
        if (held()) return;
        const auto sn = serial();
        // The password in force given again, unless there is none in force.
        if (!auth_.open(sn) && !auth_.matches(string_of(body, "current"), sn)) {
            auth_.wrong(from);
            return reply_json(c, 403, {{"ok", false}, {"message", "The current password is wrong"}});
        }
        auth_.right(from);
        const auto kind = string_of(body, "set");
        if (kind == "serial" && (sn.empty() || sn == "Invalid"))
            return reply_json(c, 409, {{"ok", false}, {"message", "The grinder has no serial number to be its password"}});
        if (const auto e = auth_.set(kind, string_of(body, "password")); !e.empty()) return reply_json(c, 400, {{"ok", false}, {"message", e}});
        auto token = session_of(hm);
        auth_.end_all_but(token);
        // One who changed it with no password in force has no session yet: given one, as a sign-in would.
        std::string headers = json_headers;
        if (!auth_.valid(token) && kind != "none") {
            token = auth_.start();
            headers += cookie(c, token, 43200);
        }
        mg_http_reply(c, 200, headers.c_str(), "%s\n", nlohmann::json{{"ok", true}, {"password", auth_.kind()}}.dump().c_str());
        return;
    }
    reply_json(c, 404, {{"error", "no such request"}});
}

nlohmann::json Server::ask(const nlohmann::json& request) {
    auto answer = link_.ask(request);
    // The link drops its connection on every failure of its own (no answer, none in time, gone): a refusal of the
    // control program's keeps it, and is passed on as it is.
    const bool ok = link_.connected();
    if (ok != connected_) {
        connected_ = ok;
        broadcast(nlohmann::json{{"type", "control"}, {"connected", ok}}.dump());
        if (!ok) last_state_.clear();  // the next state is sent whole, whatever it is
    }
    return answer;
}

void Server::broadcast(const std::string& text) {
    for (mg_connection* c = mgr_->conns; c; c = c->next)
        if (c->is_websocket && c->data[0] == events_mark) mg_ws_send(c, text.data(), text.size(), WEBSOCKET_OP_TEXT);
}

// The state to every WebSocket, or to ONLY: whole to one opened signed in, its surface to any other.
void Server::send_state(const nlohmann::json& state, mg_connection* only) {
    const bool open = auth_.open(serial_);
    std::string whole, outer;
    for (mg_connection* c = mgr_->conns; c; c = c->next) {
        if (!c->is_websocket || c->data[0] != events_mark || (only && c != only)) continue;
        std::string& text = admin_socket(c, open) ? whole : outer;
        if (text.empty()) text = nlohmann::json{{"type", "state"}, {"state", &text == &whole ? state : surface(state)}}.dump();
        mg_ws_send(c, text.data(), text.size(), WEBSOCKET_OP_TEXT);
    }
}

// Whether a WebSocket was opened by the admin, whose session still lives; OPEN, whether no password is in force.
bool Server::admin_socket(mg_connection* c, bool open) {
    if (open) return true;
    const auto at = sockets_.find(c->id);
    return at != sockets_.end() && auth_.live(at->second);
}

// Whether NAME is one of the grinder's own; when not, the names read again, an address gained since.
bool Server::own(const std::string& name) {
    if (names_.has(name)) return true;
    names_ = own_names();
    return names_.has(name);
}

// The certificate made again when the clock, the grinder's names or its end need it, and HTTPS given the new one.
void Server::renew_certificate() {
    if (!https_) return;
    bool renewed = false;
    if (const auto why = ensure_certificate(options_.certificate, names_, &renewed); !why.empty()) {
        std::cout << "certificate = FAILED: " << why << std::endl;
        return;
    }
    if (!renewed) return;
    if (auto text = file_text(options_.certificate)) tls_ = std::move(*text);
    std::cout << "certificate = made again for its names and the clock" << std::endl;
}

void Server::tick() {
    if (++ticks_ % 50 == 1) {  // every 5 s
        names_ = own_names();
        serial_ = serial();
        publish();
    }
    if (ticks_ % 600 == 2) renew_certificate();  // every minute
    bool listening = false;
    for (mg_connection* c = mgr_->conns; c && !listening; c = c->next) listening = c->is_websocket && c->data[0] == events_mark;
    if (!listening) {
        last_state_.clear();
        return;
    }
    const auto state = ask({{"get", "state"}});
    if (!connected_) return;
    std::string text = state.dump();
    if (text == last_state_) return;
    send_state(state);
    last_state_ = std::move(text);
}

namespace {

// The control program's readings and changes the web app may ask for are coffee-app's at the control program's socket
// (../control/peers.hpp): those of the panel's menus, never a grind, a purge, a stop, a button, the screen's own, the
// update's install (that is /api/update's), nor coffee-ares's or coffee-bookoo's words.
constexpr int control_ms = 5000;  // a change may take the control program a while: a Wi-Fi's, a factory reset

std::string query_text(mg_http_message* hm, const char* name) {
    char text[64] = {};
    return mg_http_get_var(&hm->query, name, text, sizeof text) > 0 ? text : "";
}

}  // namespace

void Server::control(mg_connection* c, mg_http_message* hm) {
    const bool get = mg_match(hm->method, mg_str("GET"), nullptr);
    nlohmann::json request;
    if (get) {
        const auto what = query_text(hm, "get");
        if (!peers::app_readings.contains(what)) return reply_json(c, 404, {{"ok", false}, {"message", "no such reading"}});
        request = {{"get", what}};
        if (const auto n = number(hm, "n"); n >= 0) request["n"] = n;
        if (const auto t = number(hm, "timeframe"); t >= 0) request["timeframe"] = t;  // the stock's timeframe, a number
    } else if (mg_match(hm->method, mg_str("POST"), nullptr)) {
        request = nlohmann::json::parse(std::string(hm->body.buf, hm->body.len), nullptr, false);
        if (!peers::app_change(request)) return reply_json(c, 400, {{"ok", false}, {"message", "not a change the web app makes"}});
    } else {
        return reply_json(c, 405, {{"ok", false}, {"message", "GET or POST"}});
    }
    auto answer = link_.ask(request, control_ms);
    ask({{"get", "state"}});  // the link's state said, as every other request does
    if (!connected_) return reply_json(c, 503, {{"ok", false}, {"message", "The grinder's control program does not answer"}});
    if (answer.is_object() && answer.contains("error") && !answer.contains("message")) answer["message"] = answer["error"];
    reply_json(c, 200, answer);
}

void Server::system(mg_connection* c, mg_http_message* hm) {
    if (is(hm, "/api/system/reboot")) {
        if (!mg_match(hm->method, mg_str("POST"), nullptr)) return reply_json(c, 405, {{"ok", false}, {"message", "POST only"}});
        const auto state = ask({{"get", "state"}});
        const bool busy = state.is_object() && (state.value("grinding", false) || state.value("moving", false));
        if (busy) return reply_json(c, 409, {{"ok", false}, {"message", "The grinder is grinding or its discs move. It can restart once they stop."}});
        // coffee-app-root answers, then reboots a second later: the answer goes before the reboot ends this program.
        const auto answer = ask_root(options_.root_socket, {{"do", "reboot"}}, 5);
        return reply_json(c, answer.value("ok", false) ? 200 : 500, answer);
    }
    if (is(hm, "/api/system/database")) {
        std::string data;
        const auto answer = ask_root(options_.root_socket, {{"do", "database"}}, 30, "", &data);
        if (!answer.value("ok", false) || data.empty()) return reply_json(c, 500, answer);
        char stamp[32];
        const std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_r(&t, &tm);
        std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
        const std::string headers = std::string("Content-Type: application/vnd.sqlite3\r\nCache-Control: no-store\r\nContent-Disposition: attachment; filename=\"coffee-") +
                                    stamp + ".db\"\r\n";
        mg_printf(c, "HTTP/1.1 200 OK\r\n%sContent-Length: %lu\r\n\r\n", headers.c_str(), static_cast<unsigned long>(data.size()));
        mg_send(c, data.data(), data.size());
        return;
    }
    reply_json(c, 404, {{"error", "no such request"}});
}

// The mDNS service with the grinder's name, as the stock keeps it: written by coffee-app-root, asked in a thread of
// its own, avahi being slow, and only when the name is not the one last given.
void Server::publish() {
    if (options_.root_socket.empty()) return;
    const auto settings = ask({{"get", "settings"}});
    if (!settings.is_object() || !settings.contains("settings") || !settings["settings"].is_object()) return;
    const auto name = settings["settings"].value("System.Name", std::string());
    if (name == published_) return;
    published_ = name;
    std::thread([helper = options_.root_socket, name] {
        const auto answer = ask_root(helper, {{"do", "mdns"}, {"name", name}}, 35);
        if (answer.value("changed", false)) std::cout << "mdns = service written" << std::endl;
        else if (!answer.value("ok", false)) std::cout << "mdns = FAILED: " << answer.value("message", "") << std::endl;
    }).detach();
}

void Server::request(mg_connection* c, mg_http_message* hm) {
    const bool get = mg_match(hm->method, mg_str("GET"), nullptr);
    const bool reads = get || mg_match(hm->method, mg_str("HEAD"), nullptr);
    // The grinder's own names alone, as Host and as Origin.
    const auto* host_header = mg_http_get_header(hm, "Host");
    const std::string host = host_header ? host_of(std::string(host_header->buf, host_header->len)) : "";
    if (host_header && !own(host)) return reply_json(c, 421, {{"ok", false}, {"message", "Not this grinder's name or address"}});
    const auto origin = header(hm, "Origin");
    if ((!reads || is(hm, "/api/events")) && !origin.empty()) {
        const auto scheme = origin.find("://");
        if (origin == "null" || scheme == std::string::npos || !own(host_of(origin.substr(scheme + 3))))
            return reply_json(c, 403, {{"ok", false}, {"message", "Not from this grinder's own pages"}});
    }
    // Over HTTP, while HTTPS listens: the same request over HTTPS.
    if (!c->is_tls && https_ && !options_.plain_http) {
        const std::string name = !host.empty() ? host : names_.dns.empty() ? "192.168.4.1" : *names_.dns.rbegin();  // host.local
        std::string to = "https://" + (name.find(':') != std::string::npos ? "[" + name + "]" : name);
        if (options_.https_port != 443) to += ":" + std::to_string(options_.https_port);
        to += std::string(hm->uri.buf, hm->uri.len);
        if (hm->query.len > 0) to += "?" + std::string(hm->query.buf, hm->query.len);
        mg_http_reply(c, 308, ("Location: " + to + "\r\nContent-Type: text/plain\r\n").c_str(), "Over HTTPS: %s\n", to.c_str());
        return;
    }
    if (mg_match(hm->method, mg_str("POST"), nullptr) && is(hm, "/api/#") && !json_body(hm))
        return reply_json(c, 415, {{"ok", false}, {"message", "POST with Content-Type: application/json"}});
    if (is(hm, "/api/auth") || is(hm, "/api/auth/#")) return auth(c, hm);
    if (is(hm, "/api/events")) {
        if (!get) return reply_json(c, 405, {{"error", "GET only"}});
        c->data[0] = events_mark;
        sockets_[c->id] = session_of(hm);
        mg_ws_upgrade(c, hm, nullptr);
        return;
    }
    if (is(hm, "/api/state") || is(hm, "/api/info")) {
        if (!get) return reply_json(c, 405, {{"error", "GET only"}});
        auto answer = ask({{"get", is(hm, "/api/state") ? "state" : "info"}});
        if (!connected_) return reply_json(c, 503, {{"error", "the control program does not answer"}});
        // The serial numbers for the admin alone: the grinder's is the password it came with; and the state's surface.
        if (is(hm, "/api/info") && answer.is_object() && !admin(hm)) {
            answer.erase("grinder_sn");
            answer.erase("hmi_sn");
        }
        if (is(hm, "/api/state") && !admin(hm)) answer = surface(std::move(answer));
        return reply_json(c, 200, answer);
    }
    if ((is(hm, "/api/control") || is(hm, "/api/system/#")) && !admin(hm))
        return reply_json(c, 401, {{"ok", false}, {"sign_in", true}, {"message", "Sign in first"}});
    if (is(hm, "/api/control")) return control(c, hm);
    if (is(hm, "/api/system/#")) return system(c, hm);
    if (is(hm, "/api/update/#") && !admin(hm)) return reply_json(c, 401, {{"ok", false}, {"sign_in", true}, {"message", "Sign in first"}});
    if (is(hm, "/api/update") || is(hm, "/api/update/#")) return update(c, hm);
    if (is(hm, "/api") || is(hm, "/api/#")) return reply_json(c, 404, {{"error", "no such request"}});
    serve_ui(c, hm);
}

void Server::serve_ui(mg_connection* c, mg_http_message* hm) {
    if (options_.ui.empty()) {
        mg_http_reply(c, 404, "Content-Type: text/plain\r\n", "The app is not installed here: in development, Vite serves it.\n");
        return;
    }
    // The app's own routes have no file extension: each is index.html, which the app routes itself.
    const std::string uri(hm->uri.buf, hm->uri.len);
    const auto last = uri.substr(uri.find_last_of('/') + 1);
    mg_http_serve_opts opts{};
    opts.root_dir = options_.ui.c_str();
    if (last.find('.') == std::string::npos) {
        opts.extra_headers = "Cache-Control: no-cache\r\n";
        mg_http_serve_file(c, hm, (options_.ui + "/index.html").c_str(), &opts);
        return;
    }
    // Vite names each built asset by its content, so it never changes under its name.
    if (uri.rfind("/assets/", 0) == 0) opts.extra_headers = "Cache-Control: max-age=31536000, immutable\r\n";
    mg_http_serve_dir(c, hm, &opts);
}

void Server::on_event(mg_connection* c, int ev, void* ev_data) {
    auto* self = static_cast<Server*>(c->fn_data);
    if (ev == MG_EV_HTTP_MSG) {
        self->request(c, static_cast<mg_http_message*>(ev_data));
    } else if (ev == MG_EV_WS_OPEN) {
        // A new client is sent the state at once. When it changed since the last tick, every client is sent it now;
        // when not, this one alone: the others have it.
        const auto state = self->ask({{"get", "state"}});
        if (!self->connected_) {
            const std::string text = nlohmann::json{{"type", "control"}, {"connected", false}}.dump();
            mg_ws_send(c, text.data(), text.size(), WEBSOCKET_OP_TEXT);
            return;
        }
        std::string text = state.dump();
        if (text != self->last_state_) {
            self->send_state(state);
            self->last_state_ = std::move(text);
        } else {
            self->send_state(state, c);
        }
    } else if (ev == MG_EV_CLOSE) {
        self->sockets_.erase(c->id);
    }
}

// HTTPS: each connection accepted is given TLS with the grinder's key and certificate, then served as HTTP's are.
void Server::on_secure(mg_connection* c, int ev, void* ev_data) {
    if (ev == MG_EV_ACCEPT) {
        auto* self = static_cast<Server*>(c->fn_data);
        mg_tls_opts opts{};
        opts.cert = mg_str_n(self->tls_.data(), self->tls_.size());
        opts.key = opts.cert;
        mg_tls_init(c, &opts);
        return;
    }
    on_event(c, ev, ev_data);
}

void Server::on_tick(void* self) { static_cast<Server*>(self)->tick(); }

bool Server::run(const volatile bool* running) {
    mg_log_set(MG_LL_ERROR);  // Mongoose's own lines only for its errors
    mg_mgr mgr;
    mg_mgr_init(&mgr);
    mgr_ = &mgr;
    names_ = own_names();
    const std::string url = "http://0.0.0.0:" + std::to_string(options_.http_port);
    if (!mg_http_listen(&mgr, url.c_str(), on_event, this)) {
        std::cout << "app = FAILED: cannot listen on " << url << std::endl;
        mg_mgr_free(&mgr);
        return false;
    }
    if (options_.https_port > 0) {
        tls_ = file_text(options_.certificate).value_or("");
        const std::string secure = "https://0.0.0.0:" + std::to_string(options_.https_port);
        https_ = !tls_.empty() && mg_http_listen(&mgr, secure.c_str(), on_secure, this);
        if (!https_)
            std::cout << "app = no https: " << (tls_.empty() ? "no certificate in " + options_.certificate : "cannot listen on " + secure) << std::endl;
        else
            std::cout << "app = listening on " << secure << (options_.plain_http ? "" : ", http sent on to it") << std::endl;
    }
    mg_timer_add(&mgr, tick_ms, MG_TIMER_REPEAT, on_tick, this);
    std::cout << "app = listening on " << url << std::endl;
    const uint64_t end = options_.seconds > 0 ? mg_millis() + static_cast<uint64_t>(options_.seconds * 1000) : 0;
    while (*running && (end == 0 || mg_millis() < end)) mg_mgr_poll(&mgr, 50);
    mg_mgr_free(&mgr);
    mgr_ = nullptr;
    return true;
}

}  // namespace coffee::app
