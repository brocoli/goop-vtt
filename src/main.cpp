#include <foundation/prelude.h>

#include <goop/app/application.h>

#include <foundation/memory.h>

namespace goop {

foundation::MemCentral* g_MemCentral{nullptr};

void create_globals() {
    g_MemCentral = new foundation::MemCentral{};
}

void destroy_globals() {
    delete g_MemCentral;
}

} // namespace goop

int main() {
    goop::create_globals();

    { goop::app::Application app{};
        app.run();
    }

    goop::destroy_globals();
    return 0;
}
