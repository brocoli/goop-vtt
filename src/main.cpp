#include <foundation/memory.h>

#include <iostream>

using goop_vtt::foundation::MemoryManager;
using goop_vtt::foundation::fatal_error;

int main() {
    MemoryManager memMan{};
    std::cout << "Hello, world!";
    fatal_error("oops {}", "test error");
    return 0;
}
