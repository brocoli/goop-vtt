#include <foundation/prelude.h>

#include <goop/app/application.h>

#include <foundation/memory.h>
#include <foundation/name.h>

#include <cwalk.h>

namespace goop::app {

foundation::MemCentral* g_MemCentral{nullptr};
foundation::NameCentral* g_NameCentral{nullptr};

void create_globals() {
    using BulkArena = foundation::Arena<foundation::BulkKind>;

    // MemCentral

    g_MemCentral = new foundation::MemCentral{};

    // NameCentral

    std::expected<std::unique_ptr<BulkArena>, std::error_code> name_arena_result{
        g_MemCentral->new_bulk_arena(pow2(30), pow2(10))
    };
    if (!name_arena_result.has_value()) {
        die("Failed to create arena for NameCentral");
    }

    g_NameCentral = new foundation::NameCentral(
        *g_MemCentral,
        std::move(name_arena_result.value())
    );
}

void destroy_globals() {
    delete g_NameCentral;
    delete g_MemCentral;
}

} // namespace goop

int main() {
    cwk_path_set_style(CWK_STYLE_UNIX);

    goop::app::create_globals();

    { goop::app::Application app{};
        app.run();
    }

    goop::app::destroy_globals();
    return 0;
}
