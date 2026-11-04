#pragma once

#include <fmt/core.h>

#include <cstdlib>
#include <utility>

namespace goop_vtt {
namespace foundation {

} // namespace foundation

template <typename... Args>
[[noreturn]] inline void fatal_error(fmt::format_string<Args...> format, Args&&... args) {
    fmt::print(stderr, format, std::forward<Args>(args)...);
    fmt::print(stderr, "\n");
    std::abort();
}

} // namespace goop_vtt
