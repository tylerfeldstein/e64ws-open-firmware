// coffee-app: the web app's server (server.hpp says what it serves).
//
//   coffee-app [--root DIR] [--socket PATH] [--ui DIR] [--root-socket PATH] [--password-file PATH] [--http-port P]
//              [--https-port P] [--certificate FILE] [--seconds N] [--plain-http] [--check]
//
// It serves until a signal, or for N seconds. The control program's socket is /run/coffee-control.sock unless PATH
// is given; the built app is served from /usr/share/coffee-app/ui unless DIR is, and when that holds no index.html
// there is none, as in development, where Vite serves it and sends the API on to here. What needs root, the update, a
// reboot, the database's copy and the mDNS service, is asked of coffee-app-root (root.cpp) on
// /run/coffee-app-root.sock unless --root-socket names another, "" for none. --root DIR puts DIR before every path, for
// a made-up tree. The admin's password is kept in /data/coffee-app/password unless --password-file names another
// (auth.hpp). HTTPS is on port 443, 0 for none, with the key and certificate kept in /data/coffee-app/web.pem unless
// FILE is given, made at the first start (system.hpp). The grinder runs it as the user coffee-app, holding port 443 and
// nothing more (../../os/board/rootfs-overlay/etc/init.d/rcS). HTTP sends every request on to
// HTTPS while HTTPS listens; --plain-http serves it as it is, for the virtual grinder. --check says what it would serve
// and from where, and touches nothing: no key made, no port taken.
#include <csignal>
#include <filesystem>
#include <iostream>
#include <string>
#include <unistd.h>

#include "../board/board.hpp"
#include "server.hpp"

namespace {
volatile bool running = true;
void stop(int) { running = false; }
}  // namespace

int main(int argc, char** argv) {
    using namespace coffee;
    app::Options options;
    bool check = false;
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        const bool value = i + 1 < argc;
        if (flag == "--check") check = true;
        else if (flag == "--root" && value) root = argv[++i];
        else if (flag == "--socket" && value) options.socket = argv[++i];
        else if (flag == "--ui" && value) options.ui = argv[++i];
        else if (flag == "--root-socket" && value) options.root_socket = argv[++i];
        else if (flag == "--password-file" && value) options.password_file = argv[++i];
        else if (flag == "--http-port" && value) options.http_port = std::atoi(argv[++i]);
        else if (flag == "--https-port" && value) options.https_port = std::atoi(argv[++i]);
        else if (flag == "--certificate" && value) options.certificate = argv[++i];
        else if (flag == "--seconds" && value) options.seconds = std::atof(argv[++i]);
        else if (flag == "--plain-http") options.plain_http = true;
        else {
            std::cerr << "usage: coffee-app [--root DIR] [--socket PATH] [--ui DIR] [--root-socket PATH] [--password-file PATH] [--http-port P]\n"
                         "                  [--https-port P] [--certificate FILE] [--seconds N] [--plain-http] [--check]\n";
            return 1;
        }
    }
    if (options.http_port <= 0 || options.http_port > 65535 || options.https_port < 0 || options.https_port > 65535) {
        std::cerr << "coffee-app: --http-port is 1 to 65535, --https-port 0 to 65535\n";
        return 1;
    }
    options.socket = at(options.socket);
    options.ui = at(options.ui);
    options.password_file = at(options.password_file);
    options.certificate = at(options.certificate);
    if (!options.root_socket.empty()) options.root_socket = at(options.root_socket);
    if (!std::filesystem::exists(options.ui + "/index.html")) options.ui.clear();
    std::cout << "app = http on " << options.http_port << "\nui = " << (options.ui.empty() ? "none" : options.ui)
              << "\ncontrol = " << options.socket << "\nroot = " << (options.root_socket.empty() ? "none" : options.root_socket)
              << "\npassword = " << options.password_file << "\nhttps = " << options.https_port << " with " << options.certificate
              << std::endl;
    if (check) {
        std::cout << "check = nothing touched" << std::endl;
        return 0;
    }
    if (options.https_port > 0) {
        if (const auto why = app::ensure_certificate(options.certificate, app::own_names()); !why.empty()) {
            std::cout << "certificate = FAILED: " << why << "; no https" << std::endl;
            options.https_port = 0;
        }
    }
    std::signal(SIGTERM, stop);
    std::signal(SIGINT, stop);
    std::signal(SIGPIPE, SIG_IGN);
    app::Server server(options);
    return server.run(&running) ? 0 : 1;
}
