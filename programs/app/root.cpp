// coffee-app-root: the little the web app needs of root, asked for over a socket of its own, so that coffee-app itself
// runs as a user of its own holding nothing but port 443 [my decision, 2026-12-06].
//
//   coffee-app-root [--root DIR] [--socket PATH] [--user NAME|UID] [--update-tool PATH] [--reboot PATH]
//                   [--database FILE] [--avahi-service FILE] [--avahi-stock FILE] [--seconds N] [--check]
//
// Its socket, /run/coffee-app-root.sock, is the user's alone, mode 0600, and a peer of any other uid is refused
// besides, by the kernel's word for it (SO_PEERCRED). The user is coffee-app unless --user names another. One request a
// connection: one JSON line of at most 4 KiB, then the raw bytes its "bytes" says; one answer, a JSON line, then the raw
// bytes its "bytes" says. Each is served by a process of its own, four at most at once, each bounded in time.
//
//   {"do":"update","args":["status"]}                coffee-update's answer, as it gives it; also ["prepare"],
//                                                    ["install"] and ["failed", M], M at most 200 characters
//   {"do":"update","args":["chunk",P,T],"bytes":N}   N bytes, 1 B to 1 MiB, given to coffee-update chunk P T
//   {"do":"reboot"}                                  answered, then the reboot run a second later
//   {"do":"database"}                                a consistent copy of the database, every password in it emptied
//                                                    (system.hpp's snapshot), as its bytes
//   {"do":"mdns","name":N}                           the mDNS service written with the grinder's name N, and avahi
//                                                    told to read it again when it changed
//
// Nothing a request says names a file or a command: every path is this program's own. Anything else, a wrong argument
// or a line too long: {"ok":false,"message":...}. The update is /usr/bin/coffee-update, the reboot `reboot`, the
// database /var/lib/coffee/coffee.db, the mDNS service /run/coffee-avahi-https.service from the stock's
// /run/stock-db/avahi-https.service, unless their flags name others; "" for the service writes none. --root DIR puts DIR
// before each path but a given tool's. --check says what it would serve and touches nothing.
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <nlohmann/json.hpp>

#include "../board/board.hpp"
#include "../wifi/settings.hpp"
#include "system.hpp"

namespace {

volatile bool running = true;
void stop(int) { running = false; }

constexpr std::size_t line_most = 4096;
constexpr std::size_t chunk_most = 1u << 20;
constexpr int children_most = 4;

struct Options {
    std::string socket = "/run/coffee-app-root.sock";
    std::string user = "coffee-app";
    std::string update_tool = "/usr/bin/coffee-update";
    std::string reboot = "reboot";
    std::string database = "/var/lib/coffee/coffee.db";
    std::string avahi_service = "/run/coffee-avahi-https.service";
    std::string avahi_stock = "/run/stock-db/avahi-https.service";
    double seconds = 0;
};

bool send_all(int fd, const char* data, std::size_t size) {
    while (size > 0) {
        const ssize_t n = send(fd, data, size, MSG_NOSIGNAL);
        if (n <= 0) return false;
        data += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

bool receive_all(int fd, char* data, std::size_t size) {
    while (size > 0) {
        const ssize_t n = recv(fd, data, size, 0);
        if (n <= 0) return false;
        data += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

void answer(int fd, nlohmann::json reply, const std::string& bytes = "") {
    if (!bytes.empty()) reply["bytes"] = bytes.size();
    const std::string line = reply.dump() + "\n";
    if (send_all(fd, line.data(), line.size()) && !bytes.empty()) send_all(fd, bytes.data(), bytes.size());
}

nlohmann::json refused(const std::string& why) { return {{"ok", false}, {"message", why}}; }

// The request's line, read a byte at a time so that nothing after its newline is taken: those are its bytes.
bool read_line(int fd, std::string* line) {
    char ch;
    while (line->size() <= line_most) {
        if (recv(fd, &ch, 1, 0) != 1) return false;
        if (ch == '\n') return true;
        line->push_back(ch);
    }
    return false;
}

nlohmann::json run_update(const Options& o, const std::vector<std::string>& args, int seconds, const std::string& input = "") {
    std::vector<std::string> argv = {o.update_tool};
    argv.insert(argv.end(), args.begin(), args.end());
    std::string said;
    const int code = coffee::wifi::run(argv, seconds, &said, input);
    auto reply = nlohmann::json::parse(said, nullptr, false);
    if (!reply.is_object()) reply = refused(code == -1 ? "coffee-update did not end in time" : "coffee-update gave no answer");
    return reply;
}

// A count as a request gives it: a whole number of at least 0, written as JSON's integer.
bool count(const nlohmann::json& v, unsigned long long* out) {
    if (!v.is_number_unsigned()) return false;
    *out = v.get<unsigned long long>();
    return true;
}

void update(const Options& o, int fd, const nlohmann::json& request) {
    const auto& args = request.contains("args") ? request["args"] : nlohmann::json();
    if (!args.is_array() || args.empty() || !args[0].is_string()) return answer(fd, refused("update: args is [what, ...]"));
    const auto what = args[0].get<std::string>();
    if ((what == "status" || what == "prepare" || what == "install") && args.size() == 1)
        return answer(fd, run_update(o, {what}, what == "status" ? 10 : 30));
    if (what == "failed" && args.size() == 2 && args[1].is_string() && args[1].get<std::string>().size() <= 200)
        return answer(fd, run_update(o, {what, args[1].get<std::string>()}, 10));
    unsigned long long pos = 0, total = 0, bytes = 0;
    if (what != "chunk" || args.size() != 3 || !count(args[1], &pos) || !count(args[2], &total) || total == 0 ||
        !request.contains("bytes") || !count(request["bytes"], &bytes) || bytes == 0 || bytes > chunk_most)
        return answer(fd, refused("update: no such request"));
    std::string chunk(bytes, '\0');
    if (!receive_all(fd, chunk.data(), chunk.size())) return answer(fd, refused("update: the chunk did not all come"));
    // The chunk to coffee-update by a file of this program's own, never named twice, root's alone.
    char path[] = "/tmp/coffee-app-root-chunk-XXXXXX";
    const int file = mkstemp(path);
    const bool written = file >= 0 && write(file, chunk.data(), chunk.size()) == static_cast<ssize_t>(chunk.size());
    if (file >= 0) close(file);
    auto reply = written ? run_update(o, {"chunk", std::to_string(pos), std::to_string(total)}, 60, path)
                         : refused("Cannot concat binaray data!");
    if (file >= 0) unlink(path);
    answer(fd, reply);
}

void database(const Options& o, int fd) {
    char folder[] = "/tmp/coffee-app-root-db-XXXXXX";
    if (!mkdtemp(folder)) return answer(fd, refused("no room for the copy"));
    const std::string copy = std::string(folder) + "/copy.db";
    const auto why = coffee::app::snapshot(o.database, copy);
    const auto data = why.empty() ? coffee::app::file_text(copy) : std::nullopt;
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    if (!data) return answer(fd, refused(why.empty() ? "The copy could not be read" : why));
    answer(fd, {{"ok", true}}, *data);
}

void mdns(const Options& o, int fd, const nlohmann::json& request) {
    if (!request.contains("name") || !request["name"].is_string() || request["name"].get<std::string>().size() > 200)
        return answer(fd, refused("mdns: name is the grinder's name"));
    if (o.avahi_service.empty()) return answer(fd, {{"ok", true}, {"changed", false}});
    const bool changed = coffee::app::write_avahi_service(o.avahi_service, o.avahi_stock, request["name"].get<std::string>());
    answer(fd, {{"ok", true}, {"changed", changed}});
    if (changed) coffee::wifi::run({"avahi-daemon", "-r"}, 30);
}

// One connection's request, in a process of its own.
void serve(const Options& o, int fd) {
    timeval wait{10, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    wait.tv_sec = 30;
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
    std::string line;
    if (!read_line(fd, &line)) return answer(fd, refused("one JSON line of at most 4 KiB"));
    const auto request = nlohmann::json::parse(line, nullptr, false);
    if (!request.is_object() || !request.contains("do") || !request["do"].is_string()) return answer(fd, refused("{\"do\": ...}"));
    const auto what = request["do"].get<std::string>();
    if (what == "update") return update(o, fd, request);
    if (what == "database") return database(o, fd);
    if (what == "mdns") return mdns(o, fd, request);
    if (what == "reboot") {
        answer(fd, {{"ok", true}, {"message", "Restarting"}});
        close(fd);
        std::this_thread::sleep_for(std::chrono::seconds(1));
        coffee::wifi::run({o.reboot}, 30);
        return;
    }
    answer(fd, refused("no such request"));
}

// The uid of a name or a number; -1 for neither.
long long uid_of(const std::string& user) {
    if (const passwd* p = getpwnam(user.c_str())) return p->pw_uid;
    char* end = nullptr;
    const long long v = std::strtoll(user.c_str(), &end, 10);
    return !user.empty() && *end == 0 && v >= 0 ? v : -1;
}

}  // namespace

int main(int argc, char** argv) {
    using namespace coffee;
    Options o;
    bool check = false;
    std::string update_tool, reboot;
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        const bool value = i + 1 < argc;
        if (flag == "--check") check = true;
        else if (flag == "--root" && value) root = argv[++i];
        else if (flag == "--socket" && value) o.socket = argv[++i];
        else if (flag == "--user" && value) o.user = argv[++i];
        else if (flag == "--update-tool" && value) update_tool = argv[++i];
        else if (flag == "--reboot" && value) reboot = argv[++i];
        else if (flag == "--database" && value) o.database = argv[++i];
        else if (flag == "--avahi-service" && value) o.avahi_service = argv[++i];
        else if (flag == "--avahi-stock" && value) o.avahi_stock = argv[++i];
        else if (flag == "--seconds" && value) o.seconds = std::atof(argv[++i]);
        else {
            std::cerr << "usage: coffee-app-root [--root DIR] [--socket PATH] [--user NAME|UID] [--update-tool PATH] [--reboot PATH]\n"
                         "                       [--database FILE] [--avahi-service FILE] [--avahi-stock FILE] [--seconds N] [--check]\n";
            return 1;
        }
    }
    const long long uid = uid_of(o.user);
    if (uid < 0) {
        std::cerr << "coffee-app-root: no user " << o.user << "\n";
        return 1;
    }
    o.socket = at(o.socket);
    o.database = at(o.database);
    if (!o.avahi_service.empty()) o.avahi_service = at(o.avahi_service);
    o.avahi_stock = at(o.avahi_stock);
    o.update_tool = update_tool.empty() ? at(o.update_tool) : update_tool;
    if (!reboot.empty()) o.reboot = reboot;
    std::cout << "app-root = " << o.socket << " for uid " << uid << "\nupdate = " << o.update_tool << "\nreboot = " << o.reboot
              << "\ndatabase = " << o.database << "\nmdns = " << (o.avahi_service.empty() ? "none" : o.avahi_service) << std::endl;
    if (check) {
        std::cout << "check = nothing touched" << std::endl;
        return 0;
    }

    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (o.socket.size() >= sizeof address.sun_path) {
        std::cout << "app-root = FAILED: the socket's path is too long" << std::endl;
        return 1;
    }
    std::strcpy(address.sun_path, o.socket.c_str());
    const int listener = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    unlink(o.socket.c_str());
    const mode_t was = umask(077);
    const bool bound = listener >= 0 && bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0;
    umask(was);
    // The user's alone: theirs, and no one else's to open.
    if (!bound || chown(o.socket.c_str(), static_cast<uid_t>(uid), static_cast<gid_t>(-1)) != 0 || chmod(o.socket.c_str(), 0600) != 0 ||
        listen(listener, 8) != 0) {
        std::cout << "app-root = FAILED: " << o.socket << ": " << std::strerror(errno) << std::endl;
        return 1;
    }
    std::signal(SIGTERM, stop);
    std::signal(SIGINT, stop);
    std::signal(SIGPIPE, SIG_IGN);
    std::cout << "app-root = listening" << std::endl;

    const auto start = std::chrono::steady_clock::now();
    int children = 0;
    while (running) {
        while (children > 0 && waitpid(-1, nullptr, WNOHANG) > 0) --children;
        if (o.seconds > 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > o.seconds) break;
        pollfd p{listener, POLLIN, 0};
        if (poll(&p, 1, 200) <= 0) continue;
        const int fd = accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) continue;
        ucred peer{};
        socklen_t size = sizeof peer;
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0 || static_cast<long long>(peer.uid) != uid) {
            std::cout << "app-root = refused uid " << peer.uid << std::endl;
            answer(fd, refused("not yours to ask"));
            close(fd);
            continue;
        }
        if (children >= children_most) {
            answer(fd, refused("busy: four requests at once already"));
            close(fd);
            continue;
        }
        const pid_t pid = fork();
        if (pid == 0) {
            close(listener);
            std::signal(SIGTERM, SIG_DFL);
            std::signal(SIGINT, SIG_DFL);
            serve(o, fd);
            close(fd);
            _exit(0);
        }
        if (pid > 0) ++children;
        close(fd);
    }
    close(listener);
    unlink(o.socket.c_str());
    while (waitpid(-1, nullptr, WNOHANG) > 0) {}
    return 0;
}
