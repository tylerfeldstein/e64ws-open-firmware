// The screen's one connection to the control program's socket: a request a line, its answer a line
// (../control/control.hpp). A request that gets no answer within its time, or a connection that is gone, is answered
// here with {"ok":false}, and the next request connects again: the screen never waits long on the control program.
#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace coffee {

class Link {
public:
    explicit Link(std::string path) : path_(std::move(path)) {}
    ~Link();
    nlohmann::json ask(const nlohmann::json& request, int timeout_ms = 300);
    bool connected() const { return fd_ >= 0; }

private:
    bool connect();
    void drop();
    std::string path_;
    int fd_ = -1;
    std::string pending_;
};

}  // namespace coffee
