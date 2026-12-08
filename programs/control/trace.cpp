#include "trace.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <system_error>
#include <vector>

namespace coffee {

namespace {

long now_ms() {
    return static_cast<long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

}  // namespace

std::string GrindTrace::begin(const std::string& header) {
    end("a new trace began");
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(dir_, ec);
    if (ec) return "trace: " + dir_ + ": " + ec.message();
    // The oldest removed, so that with this one there are `keep` at most.
    std::vector<fs::path> old;
    for (const auto& e : fs::directory_iterator(dir_, ec))
        if (e.is_regular_file() && e.path().extension() == ".txt") old.push_back(e.path());
    std::sort(old.begin(), old.end());
    for (size_t i = 0; i + keep <= old.size(); ++i) fs::remove(old[i], ec);

    // Named by the time to the millisecond, so that the names sort as the files were made.
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    const long ms = static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    std::tm utc{};
    gmtime_r(&t, &utc);
    char name[40];
    const size_t n = std::strftime(name, sizeof name, "%Y%m%d-%H%M%S", &utc);
    std::snprintf(name + n, sizeof name - n, "-%03ld", ms);
    const std::string path = dir_ + "/" + name + ".txt";
    if (fs::exists(path, ec)) return "trace: " + path + " is there already";
    file_ = std::fopen(path.c_str(), "w");
    if (!file_) return "trace: " + path + " does not open";
    path_ = path;
    bytes_ = 0;
    full_ = false;
    started_ms_ = now_ms();
    write(std::string("# ") + name + " UTC " + header + "\n");
    return "";
}

void GrindTrace::line(const std::string& text) {
    if (!file_ || full_) return;
    if (bytes_ + static_cast<long>(text.size()) + 16 > most_bytes) {
        write("# full: nothing more until its end\n");
        full_ = true;
        return;
    }
    write(std::to_string(now_ms() - started_ms_) + " " + text + "\n");
}

void GrindTrace::end(const std::string& why) {
    if (!file_) return;
    write(std::to_string(now_ms() - started_ms_) + " # end: " + why + "\n");
    std::fclose(file_);
    file_ = nullptr;
}

void GrindTrace::write(const std::string& text) {
    std::fputs(text.c_str(), file_);
    // Each line on its way at once: a reset in the middle of a grind keeps what came before it.
    std::fflush(file_);
    bytes_ += static_cast<long>(text.size());
}

}  // namespace coffee
