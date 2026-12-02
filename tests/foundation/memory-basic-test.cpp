#include <foundation/memory.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <math.h>
#include <memory>
#include <system_error>

using namespace goop;
using namespace goop::foundation;

namespace {

TEST_CASE(
    "MemCentral construction and teardown",
    "[memory]"
) {
    MemCentral mc{};
}

TEST_CASE(
    "Arena<BulkKind>: Allocate one",
    "[BulkKind][Arena][memory][usage_example]"
) {
    static constexpr std::size_t CONTENT_VALUE{3};

    struct PoD {
        std::size_t contents_{CONTENT_VALUE};
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> result{
        mc.new_bulk_arena(pow2(10), pow2(6))
    };
    REQUIRE(result.has_value());

    Arena<BulkKind>& bulk_arena = *result.value().get();

    PoD* pod{mc.allocate<PoD>(bulk_arena)};

    REQUIRE(pod != nullptr);

    CHECK(pod->contents_ == CONTENT_VALUE);
}

TEST_CASE(
    "Arena<BulkKind>: Allocate many at once",
    "[BulkKind][Arena][memory][usage_example]"
) {
    struct PoD {
        PoD(std::size_t contents, char some_char = 'b') :
            contents_(contents),
            some_char_(some_char)
        {}

        std::size_t contents_;
        char some_char_;
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> result{
        mc.new_bulk_arena(pow2(11), pow2(9))
    };
    REQUIRE(result.has_value());

    Arena<BulkKind>& bulk_arena = *result.value().get();

    PoD* pods{mc.allocate_many_contiguous<PoD>(
        bulk_arena,
        2,
        arglist_rep<3>(7),
        arglist(0, 'a'),
        9,
        arglist(5),
        arglist_rep<2>(1, 'z')
    )};

    REQUIRE(pods != nullptr);

    CHECK(pods[0].contents_ == 2);
    CHECK(pods[0].some_char_ == 'b');
    CHECK(pods[1].contents_ == 7);
    CHECK(pods[1].some_char_ == 'b');
    CHECK(pods[2].contents_ == 7);
    CHECK(pods[2].some_char_ == 'b');
    CHECK(pods[3].contents_ == 7);
    CHECK(pods[3].some_char_ == 'b');
    CHECK(pods[4].contents_ == 0);
    CHECK(pods[4].some_char_ == 'a');
    CHECK(pods[5].contents_ == 9);
    CHECK(pods[5].some_char_ == 'b');
    CHECK(pods[6].contents_ == 5);
    CHECK(pods[5].some_char_ == 'b');
    CHECK(pods[7].contents_ == 1);
    CHECK(pods[7].some_char_ == 'z');
    CHECK(pods[8].contents_ == 1);
    CHECK(pods[8].some_char_ == 'z');
}

TEST_CASE(
    "Arena<BulkKind>: Sequential allocations are contiguous",
    "[BulkKind][Arena][memory]"
) {
    static constexpr std::size_t COUNT{7};

    struct PoD {
        PoD(std::size_t contents) : contents_(contents) {}
        std::size_t contents_;
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> result{
        mc.new_bulk_arena(pow2(11), pow2(9))
    };
    REQUIRE(result.has_value());

    Arena<BulkKind>& bulk_arena = *result.value().get();

    PoD* pods{nullptr};

    for (std::size_t i{0} ; i < COUNT ; ++i) {
        PoD* pod{mc.allocate<PoD>(bulk_arena, i)};

        REQUIRE(pod != nullptr);

        CHECK(pod->contents_ == i);

        if (pods != nullptr)
            continue;

        pods = pod;
    }

    for (std::size_t i{0} ; i < COUNT ; ++i) {
        CHECK(pods[i].contents_ == i);
    }
}

TEST_CASE(
    "Arena<BulkKind>: \"Flexible buffer\" allocation",
    "[BulkKind][Arena][memory][usage_example]"
) {
    static constexpr std::size_t ALIGN{64};

    struct Header {
        std::size_t size_;
        char dummy_{'f'};
    };
    std::size_t total_size{sizeof(Header) + pow2(4)};

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> result{
        mc.new_bulk_arena(pow2(10), pow2(6))
    };
    REQUIRE(result.has_value());

    Arena<BulkKind>& bulk_arena = *result.value().get();

    Header* flexible_buffer_header{mc.allocate_flexible<Header>(
        bulk_arena,
        total_size,
        ALIGN,
        total_size
    )};

    REQUIRE(flexible_buffer_header != nullptr);
    CHECK(flexible_buffer_header->size_ == total_size);
    CHECK(flexible_buffer_header->dummy_ == 'f');
}

TEST_CASE(
    "Arena<BulkKind>: Allocate many with dynamic count",
    "[BulkKind][Arena][memory][usage_example]"
) {
    struct PoD {
        std::uint32_t x_;
        std::uint32_t y_;
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> result{
        mc.new_bulk_arena(pow2(10), pow2(6))
    };
    REQUIRE(result.has_value());

    Arena<BulkKind>& bulk_arena = *result.value().get();

    PoD* pods{mc.allocate_many_count<PoD>(bulk_arena, 5)};

    REQUIRE(pods != nullptr);

    for (std::size_t i{0} ; i < 5 ; ++i) {
        CHECK(pods[i].x_ == 0);
        CHECK(pods[i].y_ == 0);

        pods[i].x_ = i;
        pods[i].y_ = i;
    }

    PoD* other_pods{mc.allocate_many_count<PoD>(bulk_arena, 3)};

    for (std::size_t i{0} ; i < 3 ; ++i) {
        CHECK(other_pods[i].x_ == 0);
        CHECK(other_pods[i].y_ == 0);

        other_pods[i].x_ = 5+i;
        other_pods[i].y_ = 5+i;
    }

    for (std::size_t i{0} ; i < 8 ; ++i) {
        CHECK(pods[i].x_ == i);
        CHECK(pods[i].y_ == i);
    }
}

TEST_CASE(
    "Arena<BulkKind>: Rewind doesn't clear memory, but allows allocating on top of old memory",
    "[BulkKind][Arena][memory][usage_example]"
) {
    static constexpr std::size_t COUNT_BEFORE{7};
    static constexpr std::size_t COUNT_AFTER{4};
    static constexpr std::size_t CONTENT_VALUE_BEFORE{3};
    static constexpr std::size_t CONTENT_VALUE_AFTER{9};

    struct PoD {
        PoD(std::size_t contents) : contents_(contents) {}
        std::size_t contents_;
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> result{
        mc.new_bulk_arena(pow2(10), pow2(6))
    };
    REQUIRE(result.has_value());

    Arena<BulkKind>& bulk_arena = *result.value().get();

    PoD* pods{mc.allocate_many_contiguous<PoD>(
        bulk_arena,
        arglist_rep<COUNT_BEFORE>(CONTENT_VALUE_BEFORE)
    )};
    REQUIRE(pods != nullptr);

    std::size_t i{0};
    for (; i < COUNT_BEFORE; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_BEFORE);
    }

    mc.rewind(bulk_arena);

    for (i = 0; i < COUNT_BEFORE; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_BEFORE);
    }

    pods = mc.allocate_many_contiguous<PoD>(
        bulk_arena,
        arglist_rep<COUNT_AFTER>(CONTENT_VALUE_AFTER)
    );

    for (i = 0; i < COUNT_AFTER; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_AFTER);
    }

    for (; i < COUNT_BEFORE; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_BEFORE);
    }
}

TEST_CASE(
    "Arena<BulkKind>: Rewind to a specific address, otherwise same semantics as fullRewind",
    "[BulkKind][Arena][memory]"
) {
    static constexpr std::size_t COUNT_BEFORE{7};
    static constexpr std::size_t COUNT_AFTER{3};
    static constexpr std::size_t CONTENT_VALUE_BEFORE{3};
    static constexpr std::size_t CONTENT_VALUE_AFTER{9};
    static constexpr std::size_t INDEX_OF_REWIND{2};

    struct PoD {
        PoD(std::size_t contents) : contents_(contents) {}
        std::size_t contents_;
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> result{
        mc.new_bulk_arena(pow2(10), pow2(6))
    };
    REQUIRE(result.has_value());

    Arena<BulkKind>& bulk_arena = *result.value().get();

    PoD* pods{mc.allocate_many_contiguous<PoD>(
        bulk_arena,
        arglist_rep<COUNT_BEFORE>(CONTENT_VALUE_BEFORE)
    )};
    REQUIRE(pods != nullptr);

    std::size_t i{0};
    for (; i < COUNT_BEFORE; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_BEFORE);
    }

    mc.rewind_to(
        bulk_arena,
        reinterpret_cast<std::byte*>(pods + INDEX_OF_REWIND)
    );

    for (i = 0; i < COUNT_BEFORE; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_BEFORE);
    }

    PoD* new_pods{mc.allocate_many_contiguous<PoD>(
        bulk_arena,
        arglist_rep<COUNT_AFTER>(CONTENT_VALUE_AFTER)
    )};
    CHECK(new_pods == pods + INDEX_OF_REWIND);

    for (i = 0; i < INDEX_OF_REWIND; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_BEFORE);
    }

    for (; i < INDEX_OF_REWIND + COUNT_AFTER; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_AFTER);
    }

    REQUIRE(i < COUNT_BEFORE);
    for (; i < COUNT_BEFORE; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE_BEFORE);
    }
}

TEST_CASE(
    "Arena<PoolKind<T>>: Allocate one",
    "[PoolKind][Arena][memory][usage_example]"
) {
    static constexpr std::size_t CONTENT_VALUE{3};

    struct PoD {
        std::size_t contents_{CONTENT_VALUE};
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<PoolKind<PoD>>>, std::error_code> result{
        mc.new_pool_arena<PoD>(128, 4)
    };
    REQUIRE(result.has_value());

    Arena<PoolKind<PoD>>& pool_arena = *result.value().get();

    PoD* pod{mc.allocate(pool_arena)};

    REQUIRE(pod != nullptr);

    CHECK(pod->contents_ == CONTENT_VALUE);
}

TEST_CASE(
    "Arena<PoolKind<T>>: Allocate many at once",
    "[PoolKind][Arena][memory][usage_example]"
) {
    struct PoD {
        PoD(std::size_t contents, char some_char = 'b') :
            contents_(contents),
            some_char_(some_char)
        {}

        std::size_t contents_;
        char some_char_;
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<PoolKind<PoD>>>, std::error_code> result{
        mc.new_pool_arena<PoD>(128, 16)
    };
    REQUIRE(result.has_value());

    Arena<PoolKind<PoD>>& pool_arena = *result.value().get();

    ContentSpan<PoD> pods{mc.allocate_many_contiguous<PoD>(
        pool_arena,
        2,
        arglist_rep<3>(7),
        arglist(0, 'a'),
        9,
        arglist(5),
        arglist_rep<2>(1, 'z')
    )};

    REQUIRE(pods.size() == 9);

    CHECK(pods[0].contents_ == 2);
    CHECK(pods[0].some_char_ == 'b');
    CHECK(pods[1].contents_ == 7);
    CHECK(pods[1].some_char_ == 'b');
    CHECK(pods[2].contents_ == 7);
    CHECK(pods[2].some_char_ == 'b');
    CHECK(pods[3].contents_ == 7);
    CHECK(pods[3].some_char_ == 'b');
    CHECK(pods[4].contents_ == 0);
    CHECK(pods[4].some_char_ == 'a');
    CHECK(pods[5].contents_ == 9);
    CHECK(pods[5].some_char_ == 'b');
    CHECK(pods[6].contents_ == 5);
    CHECK(pods[5].some_char_ == 'b');
    CHECK(pods[7].contents_ == 1);
    CHECK(pods[7].some_char_ == 'z');
    CHECK(pods[8].contents_ == 1);
    CHECK(pods[8].some_char_ == 'z');
}

TEST_CASE(
    "Arena<PoolKind<T>>: Free and allocate memory reuse",
    "[PoolKind][Arena][memory][usage_example]"
) {
    static constexpr std::size_t COUNT{7};
    static constexpr std::size_t CONTENT_VALUE{3};
    static constexpr std::size_t OTHER_CONTENT_VALUE{9};

    struct PoD {
        PoD(std::size_t contents) : contents_(contents) {}
        std::size_t contents_;
    };

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<PoolKind<PoD>>>, std::error_code> result{
        mc.new_pool_arena<PoD>(128, 8)
    };
    REQUIRE(result.has_value());

    Arena<PoolKind<PoD>>& pool_arena = *result.value().get();

    ContentSpan<PoD> pods{mc.allocate_many_contiguous<PoD>(
        pool_arena,
        arglist_rep<COUNT>(CONTENT_VALUE)
    )};

    for (std::size_t i{0} ; i < COUNT ; ++i) {
        CHECK(pods[i].contents_ == CONTENT_VALUE);
    }

    mc.free(pool_arena, pods[2]);
    mc.free(pool_arena, pods[5]);

    PoD* other1{mc.allocate(pool_arena, OTHER_CONTENT_VALUE)};
    PoD* other2{mc.allocate(pool_arena, OTHER_CONTENT_VALUE)};

    CHECK(other1->contents_ == OTHER_CONTENT_VALUE);
    CHECK(other2->contents_ == OTHER_CONTENT_VALUE);

    CHECK(pods[0].contents_ == CONTENT_VALUE);
    CHECK(pods[1].contents_ == CONTENT_VALUE);
    CHECK(pods[2].contents_ == OTHER_CONTENT_VALUE);
    CHECK(pods[3].contents_ == CONTENT_VALUE);
    CHECK(pods[4].contents_ == CONTENT_VALUE);
    CHECK(pods[5].contents_ == OTHER_CONTENT_VALUE);
    CHECK(pods[6].contents_ == CONTENT_VALUE);
}

TEST_CASE(
    "Arena<StackKind<>>: Allocate one",
    "[StackKind][Arena][memory][usage_example]"
) {
    static constexpr std::size_t CONTENT_VALUE{3};

    struct PoD {
        std::size_t contents_{CONTENT_VALUE};
    };
    constexpr std::size_t align = alignof(PoD);

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<StackKind<align>>>, std::error_code> result{
        mc.new_stack_arena<align>(pow2(10), pow2(6))
    };
    REQUIRE(result.has_value());

    Arena<StackKind<align>>& stack_arena = *result.value().get();

    PoD* pod{mc.allocate<PoD>(stack_arena)};

    REQUIRE(pod != nullptr);

    CHECK(pod->contents_ == CONTENT_VALUE);
}

TEST_CASE(
    "Arena<StackKind<>>: Allocate many at once",
    "[StackKind][Arena][memory][usage_example]"
) {
    struct PoD {
        PoD(std::size_t contents, char some_char = 'b') :
            contents_(contents),
            some_char_(some_char)
        {}

        std::size_t contents_;
        char some_char_;
    };
    constexpr std::size_t align = alignof(PoD);

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<StackKind<align>>>, std::error_code> result{
        mc.new_stack_arena<align>(pow2(11), pow2(9))
    };
    REQUIRE(result.has_value());

    Arena<StackKind<align>>& stack_arena = *result.value().get();

    ContentSpan<PoD> pods{mc.allocate_many_contiguous<PoD>(
        stack_arena,
        2,
        arglist_rep<3>(7),
        arglist(0, 'a'),
        9,
        arglist(5),
        arglist_rep<2>(1, 'z')
    )};

    REQUIRE(pods.size() == 9);

    CHECK(pods[0].contents_ == 2);
    CHECK(pods[0].some_char_ == 'b');
    CHECK(pods[1].contents_ == 7);
    CHECK(pods[1].some_char_ == 'b');
    CHECK(pods[2].contents_ == 7);
    CHECK(pods[2].some_char_ == 'b');
    CHECK(pods[3].contents_ == 7);
    CHECK(pods[3].some_char_ == 'b');
    CHECK(pods[4].contents_ == 0);
    CHECK(pods[4].some_char_ == 'a');
    CHECK(pods[5].contents_ == 9);
    CHECK(pods[5].some_char_ == 'b');
    CHECK(pods[6].contents_ == 5);
    CHECK(pods[5].some_char_ == 'b');
    CHECK(pods[7].contents_ == 1);
    CHECK(pods[7].some_char_ == 'z');
    CHECK(pods[8].contents_ == 1);
    CHECK(pods[8].some_char_ == 'z');
}

TEST_CASE(
    "Arena<StackKind<>>: Free and allocate memory reuse",
    "[StackKind][Arena][memory][usage_example]"
) {
    struct PoDOne {
        PoDOne() {
            std::ranges::fill(big_one_, std::byte{0xFA});
        }

        std::byte big_one_[128];
    };

    struct PoDTwo {
        PoDTwo(std::size_t contents, char some_char = 'b') :
            contents_(contents),
            some_char_(some_char)
        {}

        std::size_t contents_;
        char some_char_;
    };

    constexpr std::size_t align = std::max(alignof(PoDOne), alignof(PoDTwo));

    MemCentral mc{};

    std::expected<std::unique_ptr<Arena<StackKind<align>>>, std::error_code> result{
        mc.new_stack_arena<align>(pow2(11), pow2(9))
    };
    REQUIRE(result.has_value());

    Arena<StackKind<align>>& stack_arena = *result.value().get();

    ContentSpan<PoDTwo> pods_two{mc.allocate_many_contiguous<PoDTwo>(
        stack_arena,
        2,
        arglist_rep<3>(7),
        arglist(0, 'a'),
        9,
        arglist(5),
        arglist_rep<2>(1, 'z')
    )};

    REQUIRE(pods_two.size() == 9);

    CHECK(pods_two[0].contents_ == 2);
    CHECK(pods_two[1].contents_ == 7);
    CHECK(pods_two[2].contents_ == 7);
    CHECK(pods_two[3].contents_ == 7);
    CHECK(pods_two[4].contents_ == 0);
    CHECK(pods_two[5].contents_ == 9);
    CHECK(pods_two[6].contents_ == 5);
    CHECK(pods_two[7].contents_ == 1);
    CHECK(pods_two[8].contents_ == 1);

    mc.free_homogeneous_to(stack_arena, pods_two[2]);

    CHECK(pods_two[0].contents_ == 2);
    CHECK(pods_two[0].some_char_ == 'b');
    CHECK(pods_two[1].contents_ == 7);
    CHECK(pods_two[1].some_char_ == 'b');
    CHECK(pods_two[2].contents_ == 7);
    CHECK(pods_two[2].some_char_ == 'b');

    PoDOne* pod_one{mc.allocate<PoDOne>(stack_arena)};

    CHECK(pod_one->big_one_[0] == std::byte{0xFA});
    CHECK(pod_one->big_one_[12] == std::byte{0xFA});
    CHECK(pod_one->big_one_[39] == std::byte{0xFA});
    CHECK(pod_one->big_one_[64] == std::byte{0xFA});
    CHECK(pod_one->big_one_[110] == std::byte{0xFA});
    CHECK(pod_one->big_one_[127] == std::byte{0xFA});

    mc.free_one<PoDOne>(stack_arena);

    ContentSpan<PoDTwo> pods_two_again{mc.allocate_many_contiguous<PoDTwo>(
        stack_arena,
        arglist_rep<2>(8, 'y')
    )};

    CHECK(pods_two_again[0].contents_ == 8);
    CHECK(pods_two_again[0].some_char_ == 'y');
    CHECK(pods_two_again[1].contents_ == 8);
    CHECK(pods_two_again[1].some_char_ == 'y');

    CHECK(&pods_two_again[0] == &pods_two[3]);
    CHECK(&pods_two_again[1] == &pods_two[4]);

    CHECK(pods_two[0].contents_ == 2);
    CHECK(pods_two[0].some_char_ == 'b');
    CHECK(pods_two[1].contents_ == 7);
    CHECK(pods_two[1].some_char_ == 'b');
    CHECK(pods_two[2].contents_ == 7);
    CHECK(pods_two[2].some_char_ == 'b');
    CHECK(pods_two[3].contents_ == 8);
    CHECK(pods_two[3].some_char_ == 'y');
    CHECK(pods_two[4].contents_ == 8);
    CHECK(pods_two[4].some_char_ == 'y');
}

} // namespace <anonymous>
