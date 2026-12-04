#pragma once

#include <concepts>
#include <cstddef>
#include <cstdlib>
#include <tuple>
#include <type_traits>

#include <fmt/core.h>
#include <fmt/format.h> 

namespace goop {

#define goop_concat_inner(a, b) a##b
#define goop_concat(a, b) goop_concat_inner(a, b)

// Easy Defer until end of scope

namespace detail {

template<std::invocable Invocable>
struct DeferImpl {
    constexpr DeferImpl(Invocable&& deferred) : deferred_(std::move(deferred)) {}

    ~DeferImpl() {
        deferred_();
    }

    DeferImpl(const DeferImpl&) = delete;
    DeferImpl& operator=(const DeferImpl&) = delete;

    Invocable deferred_;
};

template<std::invocable Invocable>
DeferImpl(Invocable) -> DeferImpl<Invocable>;

} // namespace detail

#define goop_defer detail::DeferImpl goop_concat(goop_scope_exit_backing, __COUNTER__) = [&]

// Math

[[nodiscard]] constexpr std::size_t pow2(std::size_t n) {
    return std::size_t{1} << n;
}

[[nodiscard]] constexpr std::size_t ceil_to_mult(std::size_t size, std::size_t multiple) {
    return ((size + multiple - 1) / multiple) * multiple;
}

// Error Handling

template<typename... Args>
[[noreturn]] constexpr void die(fmt::format_string<Args...> format, Args&&... args) {
    fmt::print(stderr, format, std::forward<Args>(args)...);
    fmt::print(stderr, "\n");
    std::abort();
}

// Literal C-style strings with a terminator and length accessible
//   don't use CStrImpl explicitly, instead do i.e. `const auto [tag, len] = "my string literal"_csl`

struct CStrImpl {
    const char* buffer_;
    std::size_t size_;
};

consteval CStrImpl operator""_csl(const char* buffer, std::size_t size) {
    return {
        .buffer_ = buffer,
        .size_ = size,
    };
}

// Variadic Template and Constructor Utilities

template<std::size_t repeat_count, typename... Args>
struct ArgsRepPack {
    std::tuple<Args&&...> tuple_;
};

template<typename... Args>
constexpr ArgsRepPack<1, Args...> arglist(Args&&... args) {
    return {std::forward_as_tuple(std::forward<Args>(args)...)};
}

template<std::size_t repeat_count, typename... Args>
constexpr ArgsRepPack<repeat_count, Args...> arglist_rep(Args&&... args) {
    return {std::forward_as_tuple(std::forward<Args>(args)...)};
}

namespace detail {

template<typename>
inline constexpr bool is_args_pack_v{false}; // NOLINT(readability-identifier-naming)

template<std::size_t repeat_count, typename... Args>
inline constexpr bool is_args_pack_v<ArgsRepPack<repeat_count, Args...>>{true}; // NOLINT(readability-identifier-naming)

template<typename T, typename>
inline constexpr bool is_pack_constructible_v{false}; // NOLINT(readability-identifier-naming)

template<typename T, std::size_t repeat_count, typename... Args>
inline constexpr bool is_pack_constructible_v<T, ArgsRepPack<repeat_count, Args...>>{ // NOLINT(readability-identifier-naming)
    std::conditional_t<
        repeat_count == 1,
        std::is_constructible<T, Args&&...>,
        std::is_constructible<T, Args&...>
    >::value
};

template<typename T, typename U>
inline constexpr bool is_constructible_from_arg_or_args_pack_v{ // NOLINT(readability-identifier-naming)
    is_args_pack_v<std::decay_t<U>>
        ? is_pack_constructible_v<T, std::decay_t<U>>
        : std::is_constructible_v<T, U>
};

} // namespace detail

template<typename T, typename... Args>
concept constructible_from_arg_or_args_pack
    = (detail::is_constructible_from_arg_or_args_pack_v<T, Args> && ...);

template<typename>
inline constexpr std::size_t repeat_count_v{1}; // NOLINT(readability-identifier-naming)

template<std::size_t repeat_count, typename... Args>
inline constexpr std::size_t repeat_count_v<ArgsRepPack<repeat_count, Args...>>{repeat_count}; // NOLINT(readability-identifier-naming)

template<typename... ArgsRepPacks>
inline constexpr std::size_t args_packs_count_v{ // NOLINT(readability-identifier-naming)
    (... + repeat_count_v<std::decay_t<ArgsRepPacks>>)
};

template<std::size_t flat_index, std::size_t... nested_index_counts>
constexpr std::size_t find_nested_index_from_flat_index() {
    constexpr std::size_t NESTED_COUNTS[] = {nested_index_counts...};

    std::size_t flat_i{flat_index};
    std::size_t nested_i{0};

    for (std::size_t nested_count : NESTED_COUNTS) {
        if (flat_i < nested_count)
            break;

        flat_i -= nested_count;
        ++nested_i;
    }

    return nested_i;
}

template<typename T, typename U>
T ctor_from_arg_or_args_pack(U&& u) {
    using DecayedU = std::decay_t<U>;

    if constexpr (detail::is_args_pack_v<DecayedU>) {
        if constexpr (!detail::is_pack_constructible_v<T, DecayedU>) {
            static_assert(false, "Bad arguments received in an arglist or arglist_rep.");
        } else if constexpr (repeat_count_v<DecayedU> == 1) {
            return std::make_from_tuple<T>(std::move(u.tuple_));
        } else {
            return std::make_from_tuple<T>(u.tuple_);
        }
    } else {
        static_assert(std::is_constructible_v<T, U>, "Bad argument received.");
        return T(std::forward<U>(u));
    }
}

// Misc

template<typename T, typename U>
constexpr T* launder_cast(U* p) {
    return std::launder(reinterpret_cast<T*>(p));
}

constexpr std::byte* invalid_pointer_backing() {
    static std::byte s_invalid_content_;
    return &s_invalid_content_;
}

} // namespace goop
