#pragma once

#include <cstddef>
#include <fstream>
#include <ios>
#include <optional>
#include <string_view>

#include <cwalk.h>

#include <foundation/memory.h>

namespace goop::foundation {

inline std::optional<std::string_view> deserialize_text_file(
    const char* filepath,
    MemCentral& mc,
    Arena<BulkKind>& arena
) {
    // we start at the end then seek back to get the real length
    std::ifstream file{filepath, std::ios::binary | std::ios::ate};
    if (!file.is_open())
        return std::nullopt;

    const std::streamoff file_size{file.tellg()};
    if (file_size < 0)
        return std::nullopt;
    file.seekg(0);

    char* buffer{mc.allocate_flexible<char>(
        arena,
        static_cast<std::size_t>(file_size) + 1
    )};

    file.read(buffer, file_size);
    if (file.gcount() != file_size)
        return std::nullopt;
    buffer[file_size] = '\0';

    return std::string_view{buffer, static_cast<std::size_t>(file_size)};
}

} // namespace goop::foundation
