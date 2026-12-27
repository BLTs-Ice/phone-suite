#pragma once

#include <array>
#include <cstdint>

namespace Recording {

// One moment of a call: the other side on the left, the user on the right.
using Frame = std::array<int16_t, 2>;
} // namespace Recording
