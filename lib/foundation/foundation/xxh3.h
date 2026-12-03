#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

#include <constexpr-xxh3.h>

using constexpr_xxh3::ByteType;
using constexpr_xxh3::BytesType;
using constexpr_xxh3::HashableObject;

using constexpr_xxh3::bytes_size;
using constexpr_xxh3::hashLong_64b_internal;
using constexpr_xxh3::readLE64;
using constexpr_xxh3::writeLE64;
using constexpr_xxh3::XXH3_64bits_internal;

using constexpr_xxh3::kSecret;
using constexpr_xxh3::SECRET_DEFAULT_SIZE;

namespace goop::foundation {

/// Literal Hashes

template<ByteType T>
constexpr std::uint64_t XXH3_64bits_const(const T* input, std::size_t len) noexcept; // NOLINT(readability-identifier-naming)

consteval uint64_t operator""_xxh3(const char* string_literal, std::size_t size) {
    // note: this excludes the terminator null char
    return XXH3_64bits_const(string_literal, size);
}

/// below are constexpr versions of the consteval functions from the constexpr-xxh3 lib
/// they should hold completely analogous code tot he library's consteval versions.

/// Basic interfaces

template<ByteType T>
constexpr std::uint64_t XXH3_64bits_const(const T* input, std::size_t len) noexcept { // NOLINT(readability-identifier-naming)
    return XXH3_64bits_internal(
        input,
        len,
        0,
        kSecret,
        sizeof(kSecret),
        [](const T* input, std::size_t len, std::uint64_t, const void*, std::size_t) constexpr noexcept {
            return hashLong_64b_internal(
                input,
                len,
                kSecret,
                sizeof(kSecret)
            );
        }
    );
}

template<ByteType T, ByteType S>
constexpr std::uint64_t XXH3_64bits_withSecret_const( // NOLINT(readability-identifier-naming)
    const T* input,
    std::size_t len,
    const S* secret,
    std::size_t secretSize
) noexcept {
    return XXH3_64bits_internal(
        input,
        len,
        0,
        secret,
        secretSize,
        [](const T* input, std::size_t len, std::uint64_t, const S* secret,
            std::size_t secretLen) constexpr noexcept {
            return hashLong_64b_internal(input, len, secret, secretLen);
        }
    );
}

template<ByteType T>
constexpr std::uint64_t XXH3_64bits_withSeed_const(const T* input, std::size_t len, std::uint64_t seed) noexcept { // NOLINT(readability-identifier-naming)
    if (seed == 0)
        return XXH3_64bits_const(input, len);

    return XXH3_64bits_internal(
        input,
        len,
        seed,
        kSecret,
        sizeof(kSecret),
        [](const T* input, std::size_t len, std::uint64_t seed, const void*, std::size_t) constexpr noexcept {
            uint8_t secret[SECRET_DEFAULT_SIZE];

            for (std::size_t i = 0; i < SECRET_DEFAULT_SIZE; i += 16) {
                writeLE64(secret + i, readLE64(kSecret + i) + seed);
                writeLE64(secret + i + 8, readLE64(kSecret + i + 8) - seed);
            }

            return hashLong_64b_internal(input, len, secret, sizeof(secret));
        });
}

/// Convenient interfaces

template<BytesType Bytes>
constexpr std::uint64_t XXH3_64bits_const(const Bytes& input) noexcept { // NOLINT(readability-identifier-naming)
    return XXH3_64bits_const(std::data(input), bytes_size(input));
}

template<BytesType Bytes, BytesType Secret>
constexpr std::uint64_t XXH3_64bits_withSecret_const(const Bytes& input, const Secret& secret) noexcept { // NOLINT(readability-identifier-naming)
    return XXH3_64bits_withSecret_const(
        std::data(input),
        bytes_size(input),
        std::data(secret),
        bytes_size(secret)
    );
}

template<BytesType Bytes>
constexpr std::uint64_t XXH3_64bits_withSeed_const(const Bytes& input, std::uint64_t seed) noexcept { // NOLINT(readability-identifier-naming)
    return XXH3_64bits_withSeed_const(std::data(input), bytes_size(input), seed);
}

/*
 *  For C++ object representations.
 * 
 *  To allow the hashing of structures and classes, define CONSTEXPR_XXH3_ALLOW_CLASS_REPR.
 */

template<HashableObject T>
constexpr std::uint64_t XXH3_64bits_const(const T& input) noexcept { // NOLINT(readability-identifier-naming)
    std::array<std::byte, sizeof(T)> bytes{
        std::bit_cast<std::array<std::byte, sizeof(T)>>(input)
    };
    return XXH3_64bits_const(bytes.data(), bytes.size());
}

template<HashableObject T, BytesType Secret>
constexpr std::uint64_t XXH3_64bits_withSecret_const( // NOLINT(readability-identifier-naming)
    const T& input,
    const Secret& secret
) noexcept {
    std::array<std::byte, sizeof(T)> bytes{
        std::bit_cast<std::array<std::byte, sizeof(T)>>(input)
    };
    return XXH3_64bits_withSecret_const(
        bytes.data(),
        bytes.size(),
        std::data(secret),
        bytes_size(secret)
    );
}

template<HashableObject T>
constexpr std::uint64_t XXH3_64bits_withSeed_const(const T& input, std::uint64_t seed) noexcept { // NOLINT(readability-identifier-naming)
    std::array<std::byte, sizeof(T)> bytes{
        std::bit_cast<std::array<std::byte, sizeof(T)>>(input)
    };
    return XXH3_64bits_withSeed_const(bytes.data(), bytes.size(), seed);
}

/*
 *  For arrays of those objects.
 */

template<HashableObject T, std::size_t N>
constexpr std::uint64_t XXH3_64bits_const(const T (&input)[N]) noexcept { // NOLINT(readability-identifier-naming)
    std::array<std::byte, (sizeof(T) * N)> bytes{
        std::bit_cast<std::array<std::byte, (sizeof(T) * N)>>(input)
    };
    return XXH3_64bits_const(bytes.data(), bytes.size());
}

template<HashableObject T, BytesType Secret, std::size_t N>
constexpr std::uint64_t XXH3_64bits_withSecret_const(const T (&input)[N], const Secret& secret) noexcept { // NOLINT(readability-identifier-naming)
    std::array<std::byte, (sizeof(T) * N)> bytes{
        std::bit_cast<std::array<std::byte, (sizeof(T) * N)>>(input)
    };
    return XXH3_64bits_withSecret_const(
        bytes.data(),
        bytes.size(),
        std::data(secret),
        bytes_size(secret)
    );
}

template<HashableObject T, std::size_t N>
constexpr std::uint64_t XXH3_64bits_withSeed_const(const T (&input)[N], std::uint64_t seed) noexcept { // NOLINT(readability-identifier-naming)
    std::array<std::byte, (sizeof(T) * N)> bytes{
        std::bit_cast<std::array<std::byte, (sizeof(T) * N)>>(input)
    };
    return XXH3_64bits_withSeed_const(bytes.data(), bytes.size(), seed);
}

} // namespace goop::foundation
