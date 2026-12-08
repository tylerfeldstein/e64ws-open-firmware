#include "settings.hpp"

#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/random.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#include "../board/board.hpp"

namespace coffee::wifi {

std::optional<nlohmann::json> read_settings(const std::string& ours, const std::string& stock) {
    for (const auto* path : {&ours, &stock}) {
        if (const auto text = read_text(*path)) {
            auto j = nlohmann::json::parse(*text, nullptr, false);
            if (j.is_object()) return j;
        }
    }
    return std::nullopt;
}

std::string write_settings(const std::string& ours, const nlohmann::json& config) {
    const std::string temp = ours + ".new";
    const int fd = open(at(temp).c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return "cannot write " + ours;
    const std::string out = config.dump(4) + "\n";
    const bool written = write(fd, out.data(), out.size()) == static_cast<ssize_t>(out.size()) && fsync(fd) == 0;
    close(fd);
    if (!written || std::rename(at(temp).c_str(), at(ours).c_str()) != 0) return "cannot write " + ours;
    return "";
}

namespace {
// Letters and digits, less those read as one another: 0 O o, 1 l I.
constexpr char ap_alphabet[] = "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
bool good_ap_password(const std::string& p) {
    return p.size() == ap_password_length && p.find_first_not_of(ap_alphabet) == std::string::npos;
}
}  // namespace

std::optional<std::string> read_ap_password() {
    auto p = read_text(ap_password_file);
    if (!p) return std::nullopt;
    while (!p->empty() && (p->back() == '\n' || p->back() == '\r')) p->pop_back();
    return good_ap_password(*p) ? p : std::nullopt;
}

std::string make_ap_password(std::string& why) {
    if (auto p = read_ap_password()) return *p;
    // Each character drawn uniformly: a byte at or past the largest multiple of the alphabet's size is drawn again.
    constexpr unsigned n = sizeof ap_alphabet - 1, limit = 256 - 256 % n;
    std::string p;
    while (p.size() < ap_password_length) {
        unsigned char b[32];
        if (getrandom(b, sizeof b, 0) != static_cast<ssize_t>(sizeof b)) return why = "no random numbers from the kernel", "";
        for (unsigned char c : b)
            if (c < limit && p.size() < ap_password_length) p += ap_alphabet[c % n];
    }
    const std::string path = ap_password_file, temp = path + ".new";
    const int fd = open(at(temp).c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return why = "cannot write " + path, "";
    const std::string out = p + "\n";
    const bool written = write(fd, out.data(), out.size()) == static_cast<ssize_t>(out.size()) && fsync(fd) == 0;
    close(fd);
    if (!written || std::rename(at(temp).c_str(), at(path).c_str()) != 0) return why = "cannot write " + path, "";
    return p;
}

Interface interface(const std::string& name) {
    Interface i;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return i;
    for (auto* a = list; a; a = a->ifa_next) {
        if (name != a->ifa_name) continue;
        if (a->ifa_flags & IFF_RUNNING) i.running = true;
        if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET && i.ip.empty()) {
            char text[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr, text, sizeof text);
            i.ip = text;
        }
    }
    freeifaddrs(list);
    i.mac = read_text("/sys/class/net/" + name + "/address").value_or("");
    return i;
}

int run(const std::vector<std::string>& argv, int seconds, std::string* output, const std::string& input) {
    int pipe_fds[2];
    if (pipe2(pipe_fds, O_CLOEXEC) != 0) return -1;
    const pid_t pid = fork();
    if (pid < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return -1;
    }
    if (pid == 0) {
        const int null = open("/dev/null", O_RDWR);
        const int in = input.empty() ? null : open(input.c_str(), O_RDONLY);
        if (in < 0) _exit(127);
        dup2(in, STDIN_FILENO);
        dup2(pipe_fds[1], STDOUT_FILENO);
        dup2(null, STDERR_FILENO);
        std::vector<char*> args;
        for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    close(pipe_fds[1]);
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    std::string out;
    char buffer[4096];
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count();
        if (left <= 0) break;
        pollfd p{pipe_fds[0], POLLIN, 0};
        if (poll(&p, 1, static_cast<int>(std::min<long long>(left, 1000))) > 0) {
            const ssize_t n = read(pipe_fds[0], buffer, sizeof buffer);
            if (n <= 0) break;
            if (out.size() < (16u << 20)) out.append(buffer, static_cast<std::size_t>(n));
        }
    }
    close(pipe_fds[0]);
    int status = 0;
    while (waitpid(pid, &status, WNOHANG) == 0) {
        if (std::chrono::steady_clock::now() > end) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            if (output) *output = out;
            return -1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (output) *output = out;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

}  // namespace coffee::wifi
