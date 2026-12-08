#include "dd-store.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <nlohmann/json.hpp>
#include <unistd.h>

#include "../board/board.hpp"

namespace coffee {

std::optional<DdStore> read_dd_store(const std::string& path, std::string& error) {
    std::ifstream in(at(path));
    if (!in) return std::nullopt;
    try {
        const auto j = nlohmann::json::parse(in);
        return DdStore{j.at("ddValue").get<int>(), j.at("locked").get<bool>()};
    } catch (const std::exception& e) {
        error = path + ": " + e.what();
        return std::nullopt;
    }
}

namespace {

bool write_all(int fd, const std::string& text) {
    std::size_t done = 0;
    while (done < text.size()) {
        const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += static_cast<std::size_t>(n);
    }
    return true;
}

}  // namespace

bool write_dd_store(const std::string& path, const DdStore& store) {
    // As the stock writes it, a JSON object with its two keys.
    const std::string text = nlohmann::json{{"ddValue", store.ddd}, {"locked", store.locked}}.dump(4) + "\n";
    const std::string file = at(path), next = file + ".new";
    const int fd = ::open(next.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    const bool written = write_all(fd, text) && ::fsync(fd) == 0;
    ::close(fd);
    if (!written || std::rename(next.c_str(), file.c_str()) != 0) return false;
    const std::string folder = file.substr(0, file.rfind('/') + 1);
    const int dir = ::open(folder.empty() ? "." : folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) return false;
    const bool synced = ::fsync(dir) == 0;
    ::close(dir);
    return synced;
}

}  // namespace coffee
