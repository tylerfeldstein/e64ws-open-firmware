// coffee-app's server on Mongoose: one event loop in one thread. It holds no logic of the grinder's: every answer is
// the control program's, asked over its socket (../control/control.hpp) by one Link (../screen/link.hpp).
//
//   GET /api/state      the control program's state, as {"get":"state"} gives it
//   GET /api/info       its information: the serial numbers, the versions, as {"get":"info"} gives it
//   GET /api/events     a WebSocket: {"type":"state","state":{...}} each time the state changes, asked ten times a
//                       second while one is open, and {"type":"control","connected":false} while the control program
//                       does not answer, true again when it does. The state whole to a WebSocket opened signed in, its
//                       surface alone to any other, as /api/state gives it
//   GET /api/auth       the password in force, "serial", "own" or "none", whether this request is signed in, and whether
//                       the grinder's serial number is known (auth.hpp)
//   POST /api/auth/sign-in    {"password": P}: a session's cookie; 401 for a wrong one, 429 while held back
//   POST /api/auth/sign-out   the session ended
//   POST /api/auth/password   {"current": P, "set": "own"|"serial"|"none", "password": Q}: the password changed, by a
//                       signed-in admin who gives the one in force again; every other session ended
//   GET /api/update     the firmware's update: coffee-update status, the slot running, the other, U-Boot's update
//                       state, our version, a staged one, and the update's state
//   POST /api/update/prepare           a new upload: an update under way stopped, the upload emptied
//   PUT /api/update/upload?pos=P&total=T   the body, at most 1 MiB, appended to the upload at byte P of T; the answer's
//                       requestPos is where the next chunk starts
//   POST /api/update/install           the upload checked and installed into the other slot by coffee-update's own
//                       process; this answers at once, and the state's "update" says how it goes, to its reboot
//   POST /api/update/cancel            {"message": M}: the upload given up, said in the update's state
//                       Each is coffee-update's own (../../os/board/rootfs-overlay/usr/bin/coffee-update), as the stock's
//                       upload_swu.php is [firmware], run by coffee-app-root (root.cpp), which this asks. prepare and
//                       install are refused, 409, while the grinder grinds.
//
//   GET /api/control?get=G[&n=N][&timeframe=T]   one of the control program's readings, as {"get":G} gives it:
//                       grinds, alert_history, recipes, portafilters, settings, counters, time_zones, clock,
//                       statistics, shot_log, service_log, network, network_diagnosis, ares_requests
//   POST /api/control   {"do":D,...}: one of the control program's changes, as it takes it (../control/control.hpp),
//                       those of the panel's menus alone: never a grind, a purge, a button or the screen's
//   POST /api/system/reboot   the grinder restarted, by coffee-app-root; refused, 409, while it grinds or its discs move
//   GET /api/system/database  a consistent copy of the database, to download, every password in it emptied, as
//                       coffee-app-root makes it
//
// Served over HTTPS on 443 with the grinder's own certificate (system.hpp), made again as its names or the clock need
// it, looked at every minute. HTTP on port 80 answers every request with a redirect to the same over HTTPS, 308, so
// that no password or session ever travels in clear [my decision, 2026-12-06], unless there is
// no HTTPS (no certificate) or --plain-http says otherwise, as the virtual grinder's does. The session's cookie is
// Secure over HTTPS. Every 5 s the grinder's name is read, and coffee-app-root asked to write the mDNS service when it changed.
//
// Only the grinder's own names (system.hpp's Names): a request whose Host is another is refused, 421, so that a name of
// another's that comes to point at the grinder (DNS rebinding) reaches nothing; and one that changes something, or a
// WebSocket's upgrade, whose Origin is present and not one of them, or "null", is refused, 403. A Host or Origin
// the names do not have makes them read again at once, an address gained.
//
// Signed in: every request but GET /api/state, /api/info, /api/events, /api/auth, /api/update and the sign-in needs
// a signed-in admin (401 otherwise), unless no password is in force; /api/info leaves the serial numbers out for one
// who is not, and /api/state and /api/events the Data S's and the Bookoo scale's parts, "ares" and "bookoo": their
// Bluetooth addresses, requests and shots. Every POST under /api must say Content-Type: application/json, which a page of another site cannot send
// without asking first.
//   anything else       the app's files from the UI folder, each one's .gz when the browser takes gzip; a path with
//                       no file extension is the app's own route, given index.html
//
// The web app may drive the discs and never starts a grind [my decision, 2026-12-05]: no request of the API asks for one.
#pragma once

#include <map>
#include <string>

#include <nlohmann/json.hpp>

#include "../screen/link.hpp"
#include "auth.hpp"
#include "system.hpp"

struct mg_connection;
struct mg_http_message;
struct mg_mgr;

namespace coffee::app {

struct Options {
    std::string socket = "/run/coffee-control.sock";
    std::string ui = "/usr/share/coffee-app/ui";  // the built app; none in development, where Vite serves it
    int http_port = 80;
    int https_port = 443;  // 0: none
    std::string certificate = "/data/coffee-app/web.pem";   // its key made at the first start, its certificate as needed (system.hpp)
    std::string root_socket = "/run/coffee-app-root.sock";  // coffee-app-root's (root.cpp); empty: none, no update,
                                                             // reboot, database copy or mDNS service
    double seconds = 0;  // how long it serves; 0 until a signal
    std::string password_file = "/data/coffee-app/password";
    bool plain_http = false;  // HTTP served as it is, not sent on to HTTPS: the virtual grinder's
};

class Server {
public:
    explicit Server(const Options& options);
    // Listens and serves until *running is false or its seconds are up, polling every 50 ms. False when it cannot
    // listen.
    bool run(const volatile bool* running);

private:
    static void on_event(mg_connection* c, int ev, void* ev_data);
    static void on_secure(mg_connection* c, int ev, void* ev_data);
    static void on_tick(void* self);
    void request(mg_connection* c, mg_http_message* hm);
    void serve_ui(mg_connection* c, mg_http_message* hm);
    void update(mg_connection* c, mg_http_message* hm);
    void auth(mg_connection* c, mg_http_message* hm);
    void control(mg_connection* c, mg_http_message* hm);
    void system(mg_connection* c, mg_http_message* hm);
    void publish();
    bool admin(mg_http_message* hm);
    std::string serial();
    void tick();
    void broadcast(const std::string& text);
    void send_state(const nlohmann::json& state, mg_connection* only = nullptr);
    bool admin_socket(mg_connection* c, bool open);
    bool own(const std::string& name);
    void renew_certificate();
    nlohmann::json ask(const nlohmann::json& request);

    Options options_;
    Link link_;
    Auth auth_;
    mg_mgr* mgr_ = nullptr;
    std::string last_state_;     // the state as last sent to the WebSocket's clients
    bool connected_ = true;      // whether the control program answered last time
    std::string tls_;            // the key and the certificate, PEM, for HTTPS
    bool https_ = false;         // whether HTTPS listens
    Names names_;                // the grinder's own names, read every 5 s
    std::string serial_;         // the grinder's serial number, read every 5 s: whether a password is in force
    std::string published_ = "\x01";  // the grinder's name last given for mDNS; none at the start
    std::map<unsigned long, std::string> sockets_;  // each WebSocket's session token, as it was opened
    int ticks_ = 0;
};

}  // namespace coffee::app
