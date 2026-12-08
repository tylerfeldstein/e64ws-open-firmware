// A grind's trace: one file a grind or a recipe's routine, what the controller saw and did every 20 ms and each event,
// for finding out on the bench what a grind on the grinder did. Ours, not the stock's: the stock keeps only its
// grind log's row and its debug blob (grinding.md 1.11).
//
// The files are dir/YYYYMMDD-HHMMSS-mmm.txt, in UTC, the newest `keep` kept and the older removed when a new one starts, each
// written up to `most_bytes` and then only its end line, so that the folder never holds more than keep × most_bytes.
#pragma once

#include <cstdio>
#include <string>

namespace coffee {

class GrindTrace {
public:
    static constexpr int keep = 30;
    static constexpr long most_bytes = 1024 * 1024;

    explicit GrindTrace(std::string dir) : dir_(std::move(dir)) {}
    ~GrindTrace() { end("the program ended"); }
    GrindTrace(const GrindTrace&) = delete;
    GrindTrace& operator=(const GrindTrace&) = delete;

    bool active() const { return file_ != nullptr; }
    // A new file, its first line `header`; one already open is ended first. Empty when started, else why not.
    std::string begin(const std::string& header);
    // A line, its time in ms since begin() before it. Nothing when none is open.
    void line(const std::string& text);
    // The last line, and the file closed.
    void end(const std::string& why);
    // The file being written, or the last one; empty before any.
    const std::string& path() const { return path_; }

private:
    void write(const std::string& text);

    std::string dir_, path_;
    std::FILE* file_ = nullptr;
    long bytes_ = 0, started_ms_ = 0;
    bool full_ = false;
};

}  // namespace coffee
