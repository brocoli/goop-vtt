#include <foundation/prelude.h>

#include <expected>
#include <memory>
#include <system_error>
#include <utility>

#include <cwalk.h>

#include <foundation/memory.h>
#include <foundation/name.h>

#include <goop/app/application.h>

#include <goop/config.h>

namespace goop::app {

extern foundation::MemCentral* g_MemCentral;
extern foundation::NameCentral* g_NameCentral;

foundation::MemCentral* g_MemCentral{nullptr};
foundation::NameCentral* g_NameCentral{nullptr};

namespace {

void create_globals() {
    using BulkArena = foundation::Arena<foundation::BulkKind>;

    // MemCentral

    g_MemCentral = new foundation::MemCentral{};

    // NameCentral

    std::expected<std::unique_ptr<BulkArena>, std::error_code> name_arena_result{
        g_MemCentral->new_bulk_arena(
            CONFIG_EMBEDDED.MEMORY_BUDGET.NAMES_BULK_RESERVED,
            CONFIG_EMBEDDED.MEMORY_BUDGET.NAMES_BULK_HEADROOM
        )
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

} // namespace <anonymous>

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
