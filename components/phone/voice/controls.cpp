#include "controls.h"

#include <systemd/sd-bus.h>
#include <cstring>

namespace Voice {
namespace {
constexpr auto serviceName = "org.omarchy.PhoneVoice.Active";
constexpr auto path = "/org/omarchy/PhoneVoice";
constexpr auto interfaceName = "org.omarchy.PhoneVoice";
constexpr auto windowName = "org.omarchy.PhoneApp";
}

Controls::Controls(int call, const Mode &state, Update update)
    : id(call), mode(state), apply(std::move(update)) {}

Controls::~Controls() { sd_bus_close_unref(bus); }

// Follow the window's unique sender even if the user closes and reopens it.
// Never block the audio loop on a lookup while changing a control.
int Controls::window(sd_bus_message *msg, void *data, sd_bus_error *) {
    auto &self = *static_cast<Controls *>(data);
    const char *name, *old, *current;
    if (sd_bus_message_is_signal(msg, "org.freedesktop.DBus", "NameOwnerChanged")) {
        if (sd_bus_message_read(msg, "sss", &name, &old, &current) > 0 && !strcmp(name, windowName))
            self.owner = current;
    } else if (sd_bus_message_read(msg, "s", &current) > 0 && current[0] == ':') {
        self.owner = current;
    }
    return 0;
}

int Controls::command(sd_bus_message *msg, void *data, sd_bus_error *error) {
    auto &self = *static_cast<Controls *>(data);
    if (!sd_bus_message_is_method_call(msg, interfaceName, "State")) {
        const auto *sender = sd_bus_message_get_sender(msg);
        if (self.owner.empty() || !sender || self.owner != sender)
            return sd_bus_error_set_const(error, SD_BUS_ERROR_ACCESS_DENIED, "Phone window required");
        int call, value;
        if (sd_bus_message_read(msg, "ib", &call, &value) <= 0 || call != self.id)
            return sd_bus_error_set_const(error, SD_BUS_ERROR_INVALID_ARGS, "Call changed");
        auto next = self.mode;
        if (sd_bus_message_is_method_call(msg, interfaceName, "SetMuted"))
            next.muted = value;
        else
            next.speaker = value;
        if (!self.apply(next))
            return sd_bus_error_set_const(error, SD_BUS_ERROR_FAILED, "Audio unavailable");
    }
    return sd_bus_reply_method_return(msg, "ibb", self.id, int(self.mode.muted), int(self.mode.speaker));
}

bool Controls::open() {
    static const sd_bus_vtable table[] = {
        SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD("State", "", "ibb", command, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("SetMuted", "ib", "ibb", command, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("SetSpeaker", "ib", "ibb", command, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_VTABLE_END
    };
    owner.clear();
    return sd_bus_open_user(&bus) >= 0 &&
           sd_bus_set_method_call_timeout(bus, 150000) >= 0 &&
           sd_bus_add_object_vtable(bus, nullptr, path, interfaceName, table, this) >= 0 &&
           sd_bus_add_match(bus, nullptr, "type='signal',sender='org.freedesktop.DBus',"
                            "path='/org/freedesktop/DBus',interface='org.freedesktop.DBus',"
                            "member='NameOwnerChanged',arg0='org.omarchy.PhoneApp'", window, this) >= 0 &&
           sd_bus_call_method_async(bus, nullptr, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                    "org.freedesktop.DBus", "GetNameOwner", window, this, "s", windowName) >= 0 &&
           sd_bus_request_name(bus, serviceName, 0) >= 0;
}

void Controls::service() {
    using namespace std::chrono;
    if (!bus && steady_clock::now() < retry)
        return;
    if (bus || open()) {
        for (int i = 0; i < 8; ++i) {
            const int result = sd_bus_process(bus, nullptr);
            if (result < 0)
                break;
            if (result == 0 || i == 7)
                return;
        }
    }
    bus = sd_bus_close_unref(bus);
    retry = steady_clock::now() + milliseconds(750);
}
} // namespace Voice
