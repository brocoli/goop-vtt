#pragma once

#include <fstream>
#include <sstream>
#include <string>

namespace goop::foundation {

constexpr std::string deserialize_text_file(const std::string& filepath) {
    std::ifstream file{filepath};

    if (!file.is_open())
        return std::string();

    std::stringstream buffer;
    buffer << file.rdbuf();

    const std::string out{buffer.str()};
    file.close();

    return out;
}

} // namespace goop::foundation
