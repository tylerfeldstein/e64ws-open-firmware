#include "link.hpp"

#include <chrono>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace coffee {

Link::~Link() { drop(); }

void Link::drop() {
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    pending_.clear();
}

bool Link::connect() {
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path_.size() >= sizeof a.sun_path) return false;
    std::memcpy(a.sun_path, path_.c_str(), path_.size() + 1);
    fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd_ < 0) return false;
    if (::connect(fd_, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        drop();
        return false;
    }
    return true;
}

nlohmann::json Link::ask(const nlohmann::json& request, int timeout_ms) {
    const auto refuse = [](const char* why) { return nlohmann::json{{"ok", false}, {"error", why}}; };
    if (fd_ < 0 && !connect()) return refuse("the control program does not answer");
    const std::string line = request.dump() + "\n";
    if (send(fd_, line.data(), line.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(line.size())) {
        drop();
        return refuse("the control program's connection is gone");
    }
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    char buffer[4096];
    for (;;) {
        if (const auto nl = pending_.find('\n'); nl != std::string::npos) {
            const std::string answer = pending_.substr(0, nl);
            pending_.erase(0, nl + 1);
            auto j = nlohmann::json::parse(answer, nullptr, false);
            return j.is_discarded() ? refuse("not JSON") : j;
        }
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count();
        pollfd p{fd_, POLLIN, 0};
        if (left <= 0 || poll(&p, 1, static_cast<int>(left)) != 1) {
            drop();  // a late answer would be taken for the next request's
            return refuse("no answer in time");
        }
        const ssize_t n = read(fd_, buffer, sizeof buffer);
        if (n <= 0) {
            drop();
            return refuse("the control program's connection is gone");
        }
        pending_.append(buffer, static_cast<std::size_t>(n));
    }
}

}  // namespace coffee
