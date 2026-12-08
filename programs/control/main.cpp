// coffee-control: the control program (control.hpp), and the way to ask it by hand.
//
//   coffee-control [--root DIR] [--database FILE] [--stock DIR] [--keeps-distance] [--traces DIR] [--socket PATH]
//                  [--seconds N]
//   coffee-control [--root DIR] [--socket PATH] ask 'JSON'
//
// The first runs it until a signal, or for N seconds; at its end both motors are at rest and the discs back at 0, or,
// with --keeps-distance, where they are, their distance in its own store beside the database (dd-store.hpp).
// It exits 1 when a part is missing or the scale stops. The second sends one request and prints the answer. The
// socket is /run/coffee-control.sock unless PATH is given; the database /var/lib/coffee/coffee.db unless FILE is; the
// stock's data is read from DIR, /run/stock-db unless it is given, and taken into the database at its first start. --root DIR puts DIR before every path, for a made-up tree.

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <unistd.h>

#include "../board/board.hpp"
#include "control.hpp"
#include "peers.hpp"

using namespace coffee;

namespace {

constexpr int most_clients = 8;
constexpr size_t longest_line = 4096;

int usage() {
    std::cerr << "usage: coffee-control [--root DIR] [--database FILE] [--stock DIR] [--keeps-distance] [--traces DIR] [--socket PATH] [--seconds N]\n"
                 "       coffee-control [--root DIR] [--socket PATH] ask 'JSON'\n";
    return 2;
}

bool address(const std::string& path, sockaddr_un& a) {
    a = {};
    a.sun_family = AF_UNIX;
    if (path.size() >= sizeof a.sun_path) return false;
    std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    return true;
}

int ask(const std::string& path, const std::string& request) {
    sockaddr_un a;
    if (!address(path, a)) return std::cerr << path << ": too long\n", 1;
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        std::cerr << path << ": " << std::strerror(errno) << "\n";
        return 1;
    }
    const std::string line = request + "\n";
    if (write(fd, line.data(), line.size()) != static_cast<ssize_t>(line.size())) return std::cerr << "cannot send\n", 1;
    std::string answer;
    char buffer[1024];
    pollfd p{fd, POLLIN, 0};
    while (answer.find('\n') == std::string::npos && poll(&p, 1, 5000) == 1) {
        const ssize_t n = read(fd, buffer, sizeof buffer);
        if (n <= 0) break;
        answer.append(buffer, static_cast<size_t>(n));
    }
    close(fd);
    if (answer.find('\n') == std::string::npos) return std::cerr << "no answer within 5 s\n", 1;
    std::cout << answer;
    return answer.find("\"ok\":true") != std::string::npos ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    Settings settings;
    std::string socket_path = "/run/coffee-control.sock";
    double seconds = 0;
    int i = 1;
    for (; i < argc && argv[i][0] == '-'; i += 2) {
        const std::string flag = argv[i];
        if (flag == "--keeps-distance") {
            settings.keeps_distance = true;
            --i;
            continue;
        }
        if (i + 1 >= argc) return usage();
        if (flag == "--root") root = argv[i + 1];
        else if (flag == "--database") settings.database = argv[i + 1];
        else if (flag == "--stock") settings.stock = argv[i + 1];
        else if (flag == "--traces") settings.traces = argv[i + 1];
        else if (flag == "--socket") socket_path = argv[i + 1];
        else if (flag == "--seconds") seconds = std::atof(argv[i + 1]);
        else return usage();
    }
    socket_path = at(socket_path);
    if (i < argc) {
        if (std::string(argv[i]) == "ask" && i + 2 == argc) return ask(socket_path, argv[i + 1]);
        return usage();
    }

    // Signals come as a file to poll, like everything else.
    sigset_t signals;
    sigemptyset(&signals);
    for (int s : {SIGHUP, SIGINT, SIGTERM}) sigaddset(&signals, s);
    sigprocmask(SIG_BLOCK, &signals, nullptr);
    std::signal(SIGPIPE, SIG_IGN);
    const int signal_fd = signalfd(-1, &signals, SFD_CLOEXEC);

    Control control;
    if (const auto error = control.open(settings); !error.empty()) {
        std::cout << "control = FAILED: " << error << std::endl;
        return 1;
    }

    sockaddr_un a;
    const int listener = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    unlink(socket_path.c_str());
    if (!address(socket_path, a) || bind(listener, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(listener, most_clients) != 0) {
        std::cout << "control = FAILED: " << socket_path << ": " << std::strerror(errno) << std::endl;
        return 1;
    }
    // The programs that run as users of their own, never root, ask it as members of the group coffee
    // (../../os/board/users.table): the socket root:coffee 0660, no one else's, and each user held to its own requests
    // (peers.hpp), by the uid the kernel gives for it. Without that group (a made-up tree) it
    // stays root's alone, as bind made it.
    if (const group* g = getgrnam("coffee")) {
        if (chown(socket_path.c_str(), 0, g->gr_gid) != 0 || chmod(socket_path.c_str(), 0660) != 0) {
            std::cout << "control = FAILED: " << socket_path << " for the group coffee: " << std::strerror(errno) << std::endl;
            return 1;
        }
    }
    const int timer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    const itimerspec every{{0, 20'000'000}, {0, 20'000'000}};
    timerfd_settime(timer, 0, &every, nullptr);
    if (control.imported_now()) std::cout << "control = took the stock's data into the database" << std::endl;
    std::cout << "control = listening on " << socket_path << std::endl;

    const auto started = std::chrono::steady_clock::now();
    std::map<int, std::string> clients;  // each client's unfinished line
    std::map<int, std::string> users;    // each client's user, as the kernel says its uid (peers.hpp)
    auto last_turn = started;
    bool timed = false;
    int status = 0;
    for (bool running = true; running;) {
        std::vector<pollfd> fds{{signal_fd, POLLIN, 0}, {timer, POLLIN, 0}, {control.scale_fd(), POLLIN, 0}, {listener, POLLIN, 0}, {control.radio_fd(), POLLIN, 0}};
        for (const auto& [fd, line] : clients) fds.push_back({fd, POLLIN, 0});
        if (poll(fds.data(), fds.size(), 1000) < 0 && errno != EINTR) break;
        // A turn of this loop holds up the grind motor's pulse (grind/motor.hpp): one over 100 ms is said, with what,
        // and so is a turn that comes over 100 ms after the last, the program not run in time.
        const auto turn = std::chrono::steady_clock::now();
        if (const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(turn - last_turn).count(); ms > 100 && timed)
            std::cerr << "control = a late turn, " << ms << " ms after the last" << std::endl;
        std::string did;

        if (fds[0].revents) {
            signalfd_siginfo info;
            if (read(signal_fd, &info, sizeof info) > 0) std::cout << "control = stopped by signal " << info.ssi_signo << std::endl;
            running = false;
        }
        if (fds[1].revents) {
            std::uint64_t expired;
            if (read(timer, &expired, sizeof expired) > 0) control.tick(), did += " tick";
            if (seconds > 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() >= seconds) running = false;
        }
        if (fds[2].revents) did += " scale";
        if (fds[2].revents && !control.read_scale()) {
            std::cout << "control = FAILED: the scale stopped" << std::endl;
            status = 1;
            running = false;
        }
        if (fds[3].revents) {
            const int fd = accept4(listener, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
            ucred peer{};
            socklen_t size = sizeof peer;
            const bool known = fd >= 0 && getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0;
            if (known && static_cast<int>(clients.size()) < most_clients) {
                clients[fd] = "";
                const passwd* p = peer.uid == 0 ? nullptr : getpwuid(peer.uid);
                users[fd] = peer.uid == 0 ? "root" : p ? p->pw_name : "";
            } else if (fd >= 0) close(fd);
        }
        if (fds[4].revents) control.read_radio(), did += " radio";
        for (size_t k = 5; k < fds.size(); ++k) {
            if (!fds[k].revents) continue;
            const int fd = fds[k].fd;
            char buffer[1024];
            const ssize_t n = read(fd, buffer, sizeof buffer);
            if (n <= 0) {
                if (n < 0 && errno == EAGAIN) continue;
                close(fd);
                clients.erase(fd);
                users.erase(fd);
                continue;
            }
            std::string& line = clients[fd];
            line.append(buffer, static_cast<size_t>(n));
            for (size_t end; (end = line.find('\n')) != std::string::npos; line.erase(0, end + 1)) {
                const auto request = nlohmann::json::parse(line.substr(0, end), nullptr, false);
                did += " " + line.substr(0, std::min<size_t>(end, 40));
                // Each user its own requests alone (peers.hpp): what it may not ask is never handled.
                const nlohmann::json answer = request.is_discarded()                ? nlohmann::json{{"ok", false}, {"error", "not JSON"}}
                                              : !peers::allowed(users[fd], request) ? nlohmann::json{{"ok", false}, {"error", "not yours to ask"}}
                                                                                    : control.handle(request);
                const std::string out = answer.dump() + "\n";
                if (write(fd, out.data(), out.size()) != static_cast<ssize_t>(out.size())) break;
            }
            if (line.size() > longest_line) {
                close(fd);
                clients.erase(fd);
                users.erase(fd);
            }
        }
        if (const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - turn).count(); ms > 100)
            std::cerr << "control = a slow turn, " << ms << " ms:" << did << std::endl;
        last_turn = std::chrono::steady_clock::now();
        timed = true;
    }
    for (const auto& [fd, line] : clients) close(fd);
    close(listener);
    unlink(socket_path.c_str());
    control.finish();
    std::cout << "control = at rest" << std::endl;
    return status;
}
