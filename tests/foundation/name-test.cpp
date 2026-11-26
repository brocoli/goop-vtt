#include <foundation/name.h>

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string_view>

using namespace goop;
using namespace goop::foundation;

namespace {

struct NameTestFixture {
    NameTestFixture() {
        std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> arena_result{
            mc.new_bulk_arena(pow2(10), pow2(6))
        };
        REQUIRE(arena_result.has_value());

        nc = new NameCentral(mc, std::move(arena_result.value()));
        REQUIRE(nc != nullptr);
    }

    ~NameTestFixture() {
        delete nc;
    }

    MemCentral mc{};
    NameCentral* nc{nullptr};
};

TEST_CASE(
    "NameCentral construction and teardown",
    "[name]"
) {
    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> arena_result{
        mc.new_bulk_arena(pow2(10), pow2(6))
    };
    REQUIRE(arena_result.has_value());

    NameCentral nc{mc, std::move(arena_result.value())};
}

TEST_CASE_METHOD(NameTestFixture,
    "NameCentral: Interning",
    "[name][usage_example]"
) {
    Name name1{nc->intern("hello")};
    Name name2{nc->intern("world")};
    Name name3{nc->intern("hello")};

    // Check values
    CHECK(name1.get_view() == "hello");
    CHECK(name2.get_view() == "world");
    CHECK(name3.get_view() == "hello");

    // Check c_str
    CHECK(std::strncmp(name1.c_str(), "hello", 8) == 0);

    // Check equality
    CHECK(name1 == name3);
    CHECK_FALSE(name1 == name2);

    // Check hash consistency
    CHECK(name1.get_hash() == XXH3_64bits_const("hello"));
    CHECK(name1.get_hash() == "hello"_xxh3);
    CHECK(name1.get_hash() == name3.get_hash());
}

TEST_CASE_METHOD(NameTestFixture,
    "Name: Empty string",
    "[name]"
) {
    Name empty{nc->intern("")};
    CHECK(empty.get_view().empty());
    CHECK(empty.c_str()[0] == '\0');
}

} // namespace <anonymous>
