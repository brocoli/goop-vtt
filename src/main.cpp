#include <foundation/memory.h>

using goop_vtt::foundation::MemCentral;

namespace goop_vtt {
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

} // namespace goop_vtt

int main() {
    goop_vtt::create_globals();



    
    
    goop_vtt::destroy_globals();
    return 0;
}
