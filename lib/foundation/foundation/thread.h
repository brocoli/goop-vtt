#pragma once

#if defined(_WIN32)
    #include <algorithm>
    #include <cwchar>
    #include <windows.h>
#elif defined(__linux__) || defined(__APPLE__)
    #include <cstdio>
    #include <pthread.h>
#endif

namespace goop {

inline void thread_name(const char* s) {
#if defined(_WIN32)
    wchar_t name_buffer[16] = L"goop:";

    const std::size_t prefix_size{std::wcslen(name_buffer)};
    const int copied_size{static_cast<int>(strnlen(s, 15 - prefix_size))};

    int result{MultiByteToWideChar(
        CP_UTF8,
        0,
        s,
        copied_size,
        name_buffer + prefix_size,
        copied_size
    )};

    if (result <= 0) {
        fmt::print(
            stderr,
            "Failed to convert thread name to wchar_t format: {}\n",
            s
        );
        return;
    }

    SetThreadDescription(GetCurrentThread(), name_buffer);

#elif defined(__linux__)
    char name_buffer[16];
    std::snprintf(name_buffer, 16, "goop:%s", s);
    pthread_setname_np(pthread_self(), name_buffer);

#elif defined(__APPLE__)
    char name_buffer[16];
    std::snprintf(name_buffer, 16, "goop:%s", s);
    pthread_setname_np(name_buffer);

#else
    fmt::print(
        stderr,
        "Unsupported platform when setting a thread's name to {}\n",
        s
    );

#endif
}

} // namespace goop
