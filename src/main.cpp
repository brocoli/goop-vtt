#include <foundation/memory.h>

using goop::foundation::MemCentral;

namespace goop {
namespace foundation {

MemCentral* g_MemCentral{nullptr};

} // namespace foundation

void create_globals()
{
    foundation::g_MemCentral = new foundation::MemCentral{};
}

void destroy_globals()
{
    delete foundation::g_MemCentral;
}

} // namespace goop

int main() {
    goop::create_globals();

    // TODO

    goop::destroy_globals();
    return 0;
}
