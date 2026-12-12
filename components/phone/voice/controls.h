#pragma once

#include "callpath.h"

#include <chrono>
#include <functional>
#include <string>

struct sd_bus;
struct sd_bus_error;
struct sd_bus_message;

namespace Voice {
// A fresh, unique bus connection per audio worker. Nothing listening or
// polling between calls. The UI addresses that connection, never a successor.
class Controls {
public:
    using Update = std::function<bool(Mode)>;
    Controls(int id, const Mode &state, Update apply);
    ~Controls();
    Controls(const Controls &) = delete;
    void service();

private:
    bool open();
    static int command(sd_bus_message *, void *, sd_bus_error *);
    static int window(sd_bus_message *, void *, sd_bus_error *);
    sd_bus *bus = nullptr;
    const int id;
    const Mode &mode;
    Update apply;
    std::string owner;
    std::chrono::steady_clock::time_point retry{};
};
} // namespace Voice
