#include <array>
#include <cstring>
#include <expected>
#include <memory>
#include <string_view>
#include <system_error>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include <foundation/memory.h>
#include <foundation/xxh3.h>

#include <foundation/name.h>

using namespace goop;
using namespace goop::foundation;

namespace {

struct NameTestFixture {
    NameTestFixture() {
        std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> arena_result{
            mc_.new_bulk_arena(pow2(10), pow2(6))
        };
        REQUIRE(arena_result.has_value());

        nc_ = new NameCentral(mc_, std::move(arena_result.value()));
        REQUIRE(nc_ != nullptr);
    }

    ~NameTestFixture() {
        delete nc_;
    }

    MemCentral mc_{};
    NameCentral* nc_{nullptr};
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
    Name name1{nc_->intern("hello")};
    Name name2{nc_->intern("world")};

    std::array<char, 5> name3_raw{'h', 'e', 'l', 'l', 'o'};
    Name name3{nc_->intern(std::string_view{name3_raw.data(), 5})};

    CHECK(name1.get_view() == "hello");
    CHECK(name2.get_view() == "world");
    CHECK(name3.get_view() == "hello");

    CHECK(std::strncmp(name1.c_str(), "hello", 8) == 0);
    CHECK(std::strncmp(name3.c_str(), "hello", 8) == 0);

    CHECK(name1 == name3);
    CHECK_FALSE(name1 == name2);

    CHECK(name1.get_hash() == XXH3_64bits_const("hello"));
    CHECK(name1.get_hash() == "hello"_xxh3);
    CHECK(name1.get_hash() == name3.get_hash());
    CHECK(name3.get_hash() == "hello"_xxh3);

    CHECK(name1.c_str()[name1.get_view().size()] == '\0');
    CHECK(name2.c_str()[name2.get_view().size()] == '\0');
    CHECK(name3.c_str()[name3.get_view().size()] == '\0');
}

TEST_CASE_METHOD(NameTestFixture,
    "Name: Empty string",
    "[name]"
) {
    Name empty{nc_->intern("")};
    CHECK(empty.get_view().empty());
    CHECK(empty.c_str()[0] == '\0');
}

} // namespace <anonymous>
