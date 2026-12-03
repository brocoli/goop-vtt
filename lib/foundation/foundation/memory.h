#pragma once

#include <foundation/prelude.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <new>
#include <stop_token>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>

#include <foundation/thread.h>

#ifdef _WIN32
    #include <windows.h>
#else // _WIN32
    #include <sys/mman.h>
    #include <unistd.h>
#endif // _WIN32 else

namespace goop::foundation {

[[nodiscard]] constexpr std::size_t mem_page_size() {
#ifdef _WIN32
    SYSTEM_INFO system_info;
    GetSystemInfo(&system_info);
    return system_info.dwPageSize;
#else // _WIN32
    return static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
#endif // _WIN32 else
}

namespace detail {

inline std::unexpected<std::error_code> last_error() {
#ifdef _WIN32
    return std::unexpected{std::error_code{
        static_cast<int>(GetLastError()),
        std::system_category()
    }};
#else
    return std::unexpected{std::error_code{errno, std::system_category()}};
#endif // _WIN32 else
}

inline void prefault(std::byte* data_ptr, std::size_t total_size) {
    // touch each page by writing a 0 byte in each, forcing the OS to provide them immediately
    // note: in linux, a read is not enough
    const std::size_t step_bytes{mem_page_size()};
    for (std::size_t offset_bytes{0}; offset_bytes < total_size; offset_bytes += step_bytes)
    {
        *launder_cast<volatile std::byte>(data_ptr + offset_bytes) = std::byte{0};
    }
}

} // namespace detail

[[nodiscard]] inline std::expected<std::byte*, std::error_code> mem_reserve(std::size_t size) {
#ifdef _WIN32
    void* reserved_mem{VirtualAlloc(nullptr, size, MEM_RESERVE, PAGE_NOACCESS)};
    if (reserved_mem == nullptr)
        return detail::last_error();
    return static_cast<std::byte*>(reserved_mem);
#else // _WIN32
    void* reserved_mem{mmap(
        nullptr,
        size,
        PROT_NONE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
        -1,
        0
    )};
    if (reserved_mem == MAP_FAILED)
        return detail::last_error();
    return static_cast<std::byte*>(reserved_mem);
#endif // _WIN32 else
}

[[nodiscard]] inline std::expected<void, std::error_code> mem_commit(
    std::byte* data_ptr, std::size_t size) {
#ifdef _WIN32
    if (VirtualAlloc(data_ptr, size, MEM_COMMIT, PAGE_READWRITE) == nullptr)
        return detail::last_error();
    return {};
#else // _WIN32
    if (mprotect(data_ptr, size, PROT_READ | PROT_WRITE) != 0)
        return detail::last_error();
    return {};
#endif // _WIN32 else
}

[[nodiscard]] inline std::expected<void, std::error_code> mem_commit_with_prefault(
    std::byte* data_ptr, std::size_t size) {

    std::expected<void, std::error_code> commit_result{mem_commit(data_ptr, size)};
    if (!commit_result.has_value())
        return commit_result;

#ifdef _WIN32
    detail::prefault(data_ptr, size);
    return {};
#else // _WIN32
#ifdef MADV_POPULATE_WRITE
    if (madvise(data_ptr, size, MADV_POPULATE_WRITE) == 0)
        return {};

    if (errno != EINVAL) // edge case: old kernel (<5.14) with manually defined MADV_POPULATE_WRITE
        return detail::last_error();
#endif // MADV_POPULATE_WRITE
    detail::prefault(data_ptr, size);
    return {};
#endif // _WIN32 else
}

[[nodiscard]] inline std::expected<void, std::error_code> mem_decommit(
    std::byte* data_ptr, std::size_t size) {
#ifdef _WIN32
    if (!VirtualFree(data_ptr, size, MEM_DECOMMIT))
        return detail::last_error();

    return {};
#else // _WIN32
    if (madvise(data_ptr, size, MADV_DONTNEED) != 0)
        return detail::last_error();

    if (mprotect(data_ptr, size, PROT_NONE) != 0)
        return detail::last_error();

    return {};
#endif // _WIN32 else
}

inline void mem_release(std::byte* data_ptr, std::size_t total_size) {
#ifdef _WIN32
    (void)total_size;
    VirtualFree(data_ptr, 0, MEM_RELEASE);
#else // _WIN32
    munmap(data_ptr, total_size);
#endif // _WIN32 else
}

template<typename... ArgsRepPacks>
constexpr std::size_t validate_and_get_total_ctor_calls() {
    static_assert(sizeof...(ArgsRepPacks) > 0);

    constexpr std::size_t TOTAL_CTOR_CALLS{args_packs_count_v<ArgsRepPacks...>};

    static_assert(TOTAL_CTOR_CALLS > 0);

    return TOTAL_CTOR_CALLS;
}

template<typename T, std::size_t total_ctors, typename... ArgsRepPacks>
requires
    constructible_from_arg_or_args_pack<T, ArgsRepPacks...> &&
    std::is_trivially_destructible_v<T> // prevent placement new[] from allocating a cookie
T* allocate_many_construct_contiguous(std::byte* data_ptr, ArgsRepPacks&&... args_packs) {
    std::tuple<ArgsRepPacks&&...> tup{std::forward_as_tuple(
        std::forward<ArgsRepPacks>(args_packs)...
    )};

    return [data_ptr, &tup]<std::size_t... flat_index>(std::index_sequence<flat_index...>) {
        return new(data_ptr) T[total_ctors]{
            ctor_from_arg_or_args_pack<T>(std::get<
                find_nested_index_from_flat_index<
                    flat_index,
                    repeat_count_v<std::decay_t<ArgsRepPacks>>...
                >()
            >(std::move(tup)))...
        };
    }(std::make_index_sequence<total_ctors>{});
}

template<typename T>
inline constexpr std::size_t CHUNK_CONTENTS_SIZE_V = sizeof(T);

template<>
inline constexpr std::size_t CHUNK_CONTENTS_SIZE_V<void> = 0;

template<typename T>
constexpr std::size_t chunk_align() {
    if constexpr (std::is_same_v<T, void>)
        return alignof(void*);
    else
        return std::max(alignof(T), alignof(void*));
}

template<typename T, std::size_t align = chunk_align<T>()>
requires (align >= chunk_align<T>())
struct alignas(align) ContentChunk {
    template<typename... Args>
    explicit ContentChunk<T, align>(Args... args) {
        std::construct_at(reinterpret_cast<T*>(contents_), std::forward<Args>(args)...);
    }

    // semantics of p_ vary per kind of arena
    // don't dereference without laundering into a valid type first
    ContentChunk<void, align>* p_{nullptr};
    std::byte contents_[CHUNK_CONTENTS_SIZE_V<T>];
};

template<typename T, std::size_t align = chunk_align<T>()>
T* contents_from_chunk(ContentChunk<T, align>* chunk) {
    return launder_cast<T>(chunk->contents_);
}

template<typename T, std::size_t align = chunk_align<T>()>
ContentChunk<T, align>* chunk_from_contents(T* chunk_contents) {
    using ChunkT = ContentChunk<T, align>;
    return launder_cast<ContentChunk<T, align>>(
        reinterpret_cast<std::byte*>(chunk_contents) - offsetof(ChunkT, contents_)
    );
}

template<typename T, std::size_t align = chunk_align<T>()>
constexpr ContentChunk<T, align>* get_invalid_chunk() {
    // no launder, you can't dereference an invalid chunk
    return reinterpret_cast<ContentChunk<T, align>*>(invalid_pointer_backing());
}

class ArenaCore {
public:
    ArenaCore(const ArenaCore&) = delete;
    ArenaCore& operator=(const ArenaCore&) = delete;

    ArenaCore(ArenaCore&& other) = delete;
    ArenaCore& operator=(ArenaCore&& other) = delete;

    ~ArenaCore() {
        if (data_ptr_ != nullptr) {
            mem_release(data_ptr_, RESERVED_SPACE);
        }
    }

private:
    friend class MemCentral;

protected:
    explicit ArenaCore(
        std::byte* data_ptr,
        std::size_t reserved_space,
        std::size_t headroom
    ) :
        RESERVED_SPACE(reserved_space),
        HEADROOM(ceil_to_mult(headroom, mem_page_size())),
        data_ptr_(data_ptr) {
    }

    void rewind_to(std::size_t new_allocator_cursor) {
        allocator_cursor_.store(new_allocator_cursor, std::memory_order_relaxed);

        // re-allow the allocator thread to be woken up
        // might not be needed in practice but it doesn't hurt
        allocator_committed_at_last_request_ = 0;
    }

    const std::size_t RESERVED_SPACE;
    const std::size_t HEADROOM;

    std::size_t allocator_committed_at_last_request_{0};
    alignas(std::hardware_destructive_interference_size)
    std::atomic<std::size_t> allocator_cursor_{0};
    alignas(std::hardware_destructive_interference_size)
    std::atomic<std::size_t> allocator_committed_{0};

    std::byte*const data_ptr_; // NOLINT(readability-identifier-naming)
};

struct BulkKind {};

template<typename T, std::size_t align = std::max(alignof(T), alignof(void*))>
struct PoolKind {};

// fixed-size at reservation size. supports arbitrary-size allocs in a ring strcture.
// for event queues and other fast producer/consumer patterns where data becomes stale quickly
struct RingKind {};

template<std::size_t align = alignof(std::max_align_t)>
struct StackKind {};

template<typename ArenaKind>
class Arena final : public ArenaCore {};

// BulkKind: supports arbitrary-size allocs, growing commits, and rewinding fully without release.
// for per-frame arenas, triple-buffered snapshots handed through threads, and bulk temp memory
template<>
class Arena<BulkKind> final : public ArenaCore {
    using super = ArenaCore;

public:
    Arena<BulkKind>(const Arena<BulkKind>&) = delete;
    Arena<BulkKind>& operator=(const Arena<BulkKind>&) = delete;

    Arena<BulkKind>(Arena<BulkKind>&& other) = delete;
    Arena<BulkKind>& operator=(Arena<BulkKind>&& other) = delete;

private:
    friend class MemCentral;

    explicit Arena<BulkKind>(
        std::byte* data_ptr,
        std::size_t reserved_space,
        std::size_t headroom
    ) : super(data_ptr, reserved_space, headroom) {}
};

// PoolKind: allocation size is fixed, and supports a freelist for block reuse.
// for component arrays, particles, etc...
template<typename T, std::size_t align>
class Arena<PoolKind<T, align>> final : public ArenaCore {
    using super = ArenaCore;

public:
    Arena<PoolKind<T, align>>(const Arena<PoolKind<T, align>>&) = delete;
    Arena<PoolKind<T, align>>& operator=(const Arena<PoolKind<T, align>>&) = delete;

    Arena<PoolKind<T, align>>(Arena<PoolKind<T, align>>&& other) = delete;
    Arena<PoolKind<T, align>>& operator=(Arena<PoolKind<T, align>>&& other) = delete;

    ~Arena<PoolKind<T, align>>() {
        using ChunkT = ContentChunk<T, align>;
        ChunkT* pool_chunks{launder_cast<ChunkT>(data_ptr_)};

        for (std::size_t i{0}; i < current_count_; ++i) {
            ChunkT& chunk = pool_chunks[i];

            if (reinterpret_cast<ChunkT*>(chunk.p_) != get_invalid_chunk<T, align>()) {
                std::destroy_at(&chunk.contents_);
            }
        }
    }

private:
    friend class MemCentral;

    explicit Arena<PoolKind<T, align>>(
        std::byte* data_ptr,
        std::size_t reserved_space,
        std::size_t headroom,
        std::size_t chunk_size
    ) : super(data_ptr, reserved_space, headroom), CHUNK_SIZE(chunk_size) {}

    const std::size_t CHUNK_SIZE;
    std::size_t current_count_{0};

    ContentChunk<T, align>* freelist_{get_invalid_chunk<T, align>()};
};

template<typename T, std::size_t align = std::max(alignof(T), alignof(void*))>
class ContentSpan {
public:
    ContentSpan(ContentChunk<T, align>* first_chunk, std::size_t span_size) :
        base_(first_chunk),
        size_(span_size) {
    }

    T& operator[](std::size_t i) const {
        return *contents_from_chunk(&base_[i]);
    }

    std::size_t size() const {
        return size_;
    }

private:
    ContentChunk<T, align>*const base_; // NOLINT(readability-identifier-naming)
    std::size_t size_{0};
};

// StackKind: supports arbitrary-size allocationss, growing commits, and per-chunk stack rewind.
// for general-purpose data and scratch arenas that span deep calls
template<std::size_t align>
class Arena<StackKind<align>> final : public ArenaCore {
    using super = ArenaCore;

public:
    Arena<StackKind<align>>(const Arena<StackKind<align>>&) = delete;
    Arena<StackKind<align>>& operator=(const Arena<StackKind<align>>&) = delete;

    Arena<StackKind<align>>(Arena<StackKind<align>>&& other) = delete;
    Arena<StackKind<align>>& operator=(Arena<StackKind<align>>&& other) = delete;

private:
    friend class MemCentral;

    explicit Arena<StackKind<align>>(
        std::byte* data_ptr,
        std::size_t reserved_space,
        std::size_t headroom
    ) : super(data_ptr, reserved_space, headroom) {}

    // only used to access p_ so T doesn't matter
    ContentChunk<void, align>* top_{nullptr};
};

// MemCentral : main object that does operations on Arenas of all kinds.
class MemCentral final {
public:
    explicit MemCentral() : allocator_(std::bind_front(&MemCentral::allocator_run, this)) {}

    MemCentral(const MemCentral&) = delete;
    MemCentral& operator=(const MemCentral&) = delete;

    MemCentral(MemCentral&& other) = delete;
    MemCentral& operator=(MemCentral&& other) = delete;

    ~MemCentral() {
        allocator_.request_stop();

        ArenaCore* expected{nullptr};
        allocating_arena_.compare_exchange_strong(
            expected, // black magic: &allocator_stop_tag_ is never dereferenced
            reinterpret_cast<ArenaCore*>(&allocator_stop_tag_),
            std::memory_order_acq_rel
        );

        allocating_arena_.notify_all();
        allocator_.join();
    }

    // call ensure_arena_unused before destroying an arena to avoid breaking the allocator thread
    template<typename ArenaKind>
    void ensure_arena_unused(Arena<ArenaKind>& arena) {
        ArenaCore* arena_core{static_cast<ArenaCore*>(&arena)};

        ArenaCore* current;
        do {
            current = allocating_arena_.load(std::memory_order_acquire);

            if (current != arena_core)
                break;

            allocating_arena_.wait(current);
        } while(true);
    }

    // Arena<BulkKind>
    [[nodiscard]] std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code>
    new_bulk_arena(std::size_t reserved_address_space, std::size_t headroom) { // NOLINT(readability-convert-member-functions-to-static)
        headroom = ceil_to_mult(headroom, mem_page_size());
        reserved_address_space = ceil_to_mult(reserved_address_space, headroom);

        std::expected<std::byte*, std::error_code> data_ptr{mem_reserve(
            reserved_address_space
        )};
        if (!data_ptr.has_value())
            return std::unexpected(data_ptr.error());

        // eagerly handle the first commit
        const std::size_t initial_commit_size{std::min(reserved_address_space, 2 * headroom)};
        std::expected<void, std::error_code> initial_commit_result{mem_commit_with_prefault(
            data_ptr.value(),
            initial_commit_size
        )};

        if (!initial_commit_result.has_value()) {
            mem_release(data_ptr.value(), reserved_address_space);
            return std::unexpected(initial_commit_result.error());
        }

        std::unique_ptr<Arena<BulkKind>> arena{new Arena<BulkKind>(
            data_ptr.value(),
            reserved_address_space,
            headroom
        )};

        arena->allocator_committed_.store(initial_commit_size, std::memory_order_relaxed);

        return arena;
    }

    template<typename T, typename... Args>
    [[nodiscard]] T* allocate_flexible(
        Arena<BulkKind>& arena,
        std::size_t size,
        std::size_t align = alignof(T),
        Args... args
    ) {
        std::expected<std::byte*, std::error_code> grow_allocate_result{
            grow_allocate(arena, size, align)
        };
        if (!grow_allocate_result.has_value()) {
            die("Allocation error");
        }

        return new(grow_allocate_result.value()) T(args...);
    }

    template<typename T, typename... Args>
    [[nodiscard]] T* allocate(Arena<BulkKind>& arena, Args... args) {
        std::expected<std::byte*, std::error_code> grow_allocate_result{
            grow_allocate(arena, sizeof(T), alignof(T))
        };
        if (!grow_allocate_result.has_value()) {
            die("Allocation error");
        }

        return new(grow_allocate_result.value()) T(args...);
    }

    template<typename T>
    requires
        std::is_trivially_destructible_v<T> // prevent placement new[] from allocating a cookie
    [[nodiscard]] T* allocate_many_count(Arena<BulkKind>& arena, size_t count) {
        std::expected<std::byte*, std::error_code> grow_allocate_result{
            grow_allocate(arena, sizeof(T)*count, alignof(T))
        };
        if (!grow_allocate_result.has_value()) {
            die("Allocation error");
        }

        return new(grow_allocate_result.value()) T[count];
    }

    template<typename T, typename... ArgsRepPacks>
    requires
        constructible_from_arg_or_args_pack<T, ArgsRepPacks...> &&
        std::is_trivially_destructible_v<T> // prevent placement new[] from allocating a cookie
    [[nodiscard]] T* allocate_many_contiguous(Arena<BulkKind>& arena, ArgsRepPacks&&... args_packs) {
        constexpr std::size_t TOTAL_CTOR_CALLS{validate_and_get_total_ctor_calls<ArgsRepPacks...>()};

        std::expected<std::byte*, std::error_code> grow_allocate_result{
            grow_allocate(arena, sizeof(T)*TOTAL_CTOR_CALLS, alignof(T))
        };
        if (!grow_allocate_result.has_value()) {
            die("Allocation error");
        }

        return allocate_many_construct_contiguous<T, TOTAL_CTOR_CALLS>(
            grow_allocate_result.value(),
            args_packs...
        );
    }

    void rewind(Arena<BulkKind>& arena) { // NOLINT(readability-convert-member-functions-to-static)
        arena.rewind_to(0);
    }

    void rewind_to(Arena<BulkKind>& arena, std::byte* target) { // NOLINT(readability-convert-member-functions-to-static)
        arena.rewind_to(static_cast<std::size_t>(target - arena.data_ptr_));
    }

    // Arena<PoolKind<T>>
    template<typename T, std::size_t align = std::max(alignof(T), alignof(void*))>
    [[nodiscard]] std::expected<std::unique_ptr<Arena<PoolKind<T, align>>>, std::error_code>
    new_pool_arena(
        const std::size_t RESERVED_COUNT,
        std::size_t headroom_count
    ) {
        headroom_count = std::min(headroom_count, RESERVED_COUNT);

        const std::size_t chunk_size{sizeof(ContentChunk<T, align>)};
        const std::size_t reserved_address_space{chunk_size * RESERVED_COUNT};

        std::expected<std::byte*, std::error_code> data_ptr{mem_reserve(
            reserved_address_space
        )};
        if (!data_ptr.has_value())
            return std::unexpected(data_ptr.error());

        std::size_t initial_commit_size{chunk_size * headroom_count};
        std::expected<void, std::error_code> initial_commit_result{mem_commit_with_prefault(
            data_ptr.value(),
            initial_commit_size
        )};

        if (!initial_commit_result.has_value()) {
            mem_release(data_ptr.value(), reserved_address_space);
            return std::unexpected(initial_commit_result.error());
        }

        std::unique_ptr<Arena<PoolKind<T, align>>> arena{new Arena<PoolKind<T, align>>(
            data_ptr.value(),
            reserved_address_space,
            initial_commit_size,
            chunk_size
        )};

        arena->allocator_committed_.store(initial_commit_size, std::memory_order_relaxed);

        return arena;
    }

    template<typename T, std::size_t align, typename... Args>
    [[nodiscard]] T* allocate(Arena<PoolKind<T, align>>& arena, Args... args) {
        ContentChunk<T, align>* suspected_free{arena.freelist_};

        if (suspected_free != get_invalid_chunk<T, align>()) {
            arena.freelist_ = launder_cast<ContentChunk<T, align>>(suspected_free->p_);

            suspected_free->p_ = nullptr;

            return new(suspected_free->contents_) T(args...);
        }

        const std::size_t arena_current_count_bytes = (arena.current_count_ * arena.CHUNK_SIZE);
        if (arena_current_count_bytes >= arena.RESERVED_SPACE) {
            die("Pool exhausted");
        }

        std::expected<std::byte*, std::error_code> grow_allocate_result{
            grow_allocate(arena, arena.CHUNK_SIZE, align)
        };
        if (!grow_allocate_result.has_value()) {
            die("Failed to grow Pool.");
        }

        ContentChunk<T, align>* chunk{
            new(grow_allocate_result.value()) ContentChunk<T, align>(args...)
        };
        arena.current_count_++;

        return contents_from_chunk(chunk);
    }

    // note: allocate_many_contiguous never reuses chunks from the freelist
    // as a result, this function is most useful right after creating the arena,
    // to populate it with initial objects in bulk
    template<typename T, std::size_t align, typename... ArgsRepPacks>
    requires
        constructible_from_arg_or_args_pack<T, ArgsRepPacks...> &&
        std::is_trivially_destructible_v<T> // prevent placement new[] from allocating a cookie
    [[nodiscard]] ContentSpan<T, align> allocate_many_contiguous(
        Arena<PoolKind<T, align>>& arena,
        ArgsRepPacks&&... args_packs
    ) {
        using ChunkT = ContentChunk<T, align>;
        constexpr std::size_t TOTAL_CTOR_CALLS{validate_and_get_total_ctor_calls<ArgsRepPacks...>()};

        std::expected<std::byte*, std::error_code> grow_allocate_result{
            grow_allocate(
                arena,
                sizeof(ChunkT)*TOTAL_CTOR_CALLS,
                alignof(ChunkT)
            )
        };
        if (!grow_allocate_result.has_value()) {
            die("Allocation error");
        }

        arena.current_count_ += TOTAL_CTOR_CALLS;

        return ContentSpan(allocate_many_construct_contiguous<ChunkT, TOTAL_CTOR_CALLS>(
            grow_allocate_result.value(),
            args_packs...
        ), TOTAL_CTOR_CALLS);
    }

    template<typename T, std::size_t align>
    void free(Arena<PoolKind<T, align>>& arena, T& pool_object) {
        ContentChunk<T, align>* pool_chunk{chunk_from_contents(&pool_object)};

        const std::byte* base{arena.data_ptr_};
        const std::byte* object_bytes{reinterpret_cast<std::byte*>(pool_chunk)};
        if(object_bytes < base || base + (arena.CHUNK_SIZE * arena.current_count_) <= object_bytes) {
            die("Trying to free a ContentChunk outside of the pool's constructed range");
        }

        std::destroy_at(&pool_object);

        pool_chunk->p_ = reinterpret_cast<ContentChunk<void, align>*>(arena.freelist_);
        arena.freelist_ = pool_chunk;
    }

    // Arena<StackKind>
    template<std::size_t align = alignof(std::max_align_t)>
    [[nodiscard]] std::expected<std::unique_ptr<Arena<StackKind<align>>>, std::error_code>
    new_stack_arena(std::size_t reserved_address_space, std::size_t headroom) {
        headroom = ceil_to_mult(headroom, mem_page_size());
        reserved_address_space = ceil_to_mult(reserved_address_space, headroom);

        std::expected<std::byte*, std::error_code> data_ptr{mem_reserve(
            reserved_address_space
        )};
        if (!data_ptr.has_value())
            return std::unexpected(data_ptr.error());

        // eagerly handle the first commit
        const std::size_t initial_commit_size{std::min(reserved_address_space, 2 * headroom)};
        std::expected<void, std::error_code> initial_commit_result{mem_commit_with_prefault(
            data_ptr.value(),
            initial_commit_size
        )};

        if (!initial_commit_result.has_value()) {
            mem_release(data_ptr.value(), reserved_address_space);
            return std::unexpected(initial_commit_result.error());
        }

        std::unique_ptr<Arena<StackKind<align>>> arena{new Arena<StackKind<align>>(
            data_ptr.value(),
            reserved_address_space,
            headroom
        )};

        arena->allocator_committed_.store(initial_commit_size, std::memory_order_relaxed);

        return arena;
    }

    template<typename T, std::size_t align, typename... Args>
    [[nodiscard]] T* allocate(Arena<StackKind<align>>& arena, Args... args) {
        std::expected<std::byte*, std::error_code> grow_allocate_result{
            grow_allocate(arena, sizeof(T), alignof(T))
        };
        if (!grow_allocate_result.has_value()) {
            die("Allocation error");
        }

        ContentChunk<T, align>* chunk{
            new(grow_allocate_result.value()) ContentChunk<T, align>(args...)
        };

        chunk->p_ = arena.top_;
        arena.top_ = reinterpret_cast<ContentChunk<void, align>*>(chunk);

        return contents_from_chunk(chunk);
    }

    template<typename T, std::size_t align, typename... ArgsRepPacks>
    requires
        constructible_from_arg_or_args_pack<T, ArgsRepPacks...> &&
        std::is_trivially_destructible_v<T> // prevent placement new[] from allocating a cookie
    [[nodiscard]] ContentSpan<T, align> allocate_many_contiguous(
        Arena<StackKind<align>>& arena,
        ArgsRepPacks&&... args_packs
    ) {
        using ChunkT = ContentChunk<T, align>;
        constexpr std::size_t TOTAL_CTOR_CALLS{validate_and_get_total_ctor_calls<ArgsRepPacks...>()};
        static_assert(TOTAL_CTOR_CALLS > 0);

        std::expected<std::byte*, std::error_code> grow_allocate_result{grow_allocate(
            arena,
            sizeof(ChunkT)*TOTAL_CTOR_CALLS,
            align
        )};
        if (!grow_allocate_result.has_value()) {
            die("Allocation error");
        }

        ChunkT* chunks{allocate_many_construct_contiguous<ChunkT, TOTAL_CTOR_CALLS>(
            grow_allocate_result.value(),
            args_packs...
        )};

        chunks[0].p_ = arena.top_;

        for (std::size_t i{1}; i < TOTAL_CTOR_CALLS; ++i) {
            chunks[i].p_ = reinterpret_cast<ContentChunk<void, align>*>(&chunks[i-1]);
        }

        arena.top_ = reinterpret_cast<ContentChunk<void, align>*>(&chunks[TOTAL_CTOR_CALLS-1]);

        return ContentSpan(chunks, TOTAL_CTOR_CALLS);
    }

    // note that you need to know the type T to rewind the stack 
    template<typename T, std::size_t align>
    void free_one(Arena<StackKind<align>>& arena) {
        ContentChunk<T, align>* top_chunk{launder_cast<ContentChunk<T, align>>(arena.top_)};

        std::destroy_at(top_chunk->contents_);

        arena.top_ = top_chunk->p_;

        arena.rewind_to(static_cast<std::size_t>(
            reinterpret_cast<std::byte*>(top_chunk) - arena.data_ptr_
        ));
    }

    // note that you need to know all objects on top of the stack are of type T
    template<typename T, std::size_t align>
    void free_homogeneous_to(Arena<StackKind<align>>& arena, T& stack_object) {
        ContentChunk<T, align>* stack_chunk{chunk_from_contents(&stack_object)};

        if(reinterpret_cast<std::byte*>(stack_chunk) < arena.data_ptr_) {
            die("Trying to free a ContentChunk before the stack's start range");
        }

        ContentChunk<T, align>* last_top_chunk{nullptr};
        for (
            ContentChunk<T, align>* top_chunk{launder_cast<ContentChunk<T, align>>(arena.top_)};
            top_chunk > stack_chunk;
            top_chunk = launder_cast<ContentChunk<T, align>>(top_chunk->p_)
        ) {
            last_top_chunk = top_chunk;
            std::destroy_at(top_chunk->contents_);
        }

        arena.top_ = reinterpret_cast<ContentChunk<void, align>*>(stack_chunk);

        if (last_top_chunk != nullptr) {
            arena.rewind_to(static_cast<std::size_t>(
                reinterpret_cast<std::byte*>(last_top_chunk) - arena.data_ptr_
            ));
        }
    }

private:
    std::expected<std::byte*, std::error_code> grow_allocate(
        ArenaCore& arena,
        std::size_t size_bytes,
        std::size_t align
    ) {
        const std::size_t reserved_space{arena.RESERVED_SPACE};
        const std::size_t cursor_old{arena.allocator_cursor_.load(std::memory_order_relaxed)};
        const std::size_t padded_cursor{(cursor_old + align - 1) & ~(align - 1)};

        if (reserved_space < padded_cursor || reserved_space - padded_cursor < size_bytes)
            return std::unexpected(std::make_error_code(std::errc::not_enough_memory));

        const std::size_t cursor_new{padded_cursor + size_bytes};

        arena.allocator_cursor_.store(cursor_new, std::memory_order_relaxed);

        std::size_t allocator_committed{arena.allocator_committed_.load(std::memory_order_acquire)};
        if (allocator_committed < cursor_new) { // sad: the allocator is behind on his work
            std::expected<void, std::error_code> wait_result{
                wait_for_commit(arena, cursor_new)
            };
            if (!wait_result.has_value()) {
                arena.allocator_cursor_.store(cursor_old, std::memory_order_relaxed);
                return std::unexpected(wait_result.error());
            }
        } else if (
            allocator_committed < reserved_space
            && allocator_committed - cursor_new < arena.HEADROOM
            && allocator_committed != arena.allocator_committed_at_last_request_) {

            if (try_prepare_arena_for_commit_and_wake_allocator(arena)) {
                arena.allocator_committed_at_last_request_ = allocator_committed;
            }
        }

        return arena.data_ptr_ + padded_cursor;
    }

    bool try_prepare_arena_for_commit_and_wake_allocator(ArenaCore& arena) {
        if (allocating_arena_.load(std::memory_order_relaxed) != nullptr)
            return false; // allocator is busy (quick check)

        ArenaCore* expected{nullptr};
        if (!allocating_arena_.compare_exchange_strong(
            expected,
            &arena,
            std::memory_order_acq_rel
        )) {
            return false; // allocator is busy (slow check - needed for proper parallel sync)
        }

        allocating_arena_.notify_one();
        return true;
    }

    std::expected<void, std::error_code> wait_for_commit(ArenaCore& arena, std::size_t needed) { do {
        if (arena.allocator_committed_.load(std::memory_order_acquire) >= needed)
            return {};

        if (allocator_failed_.load(std::memory_order_acquire))
            return std::unexpected(error_if_allocator_failed_);

        ArenaCore* allocating_arena{allocating_arena_.load(std::memory_order_acquire)};
        if (allocating_arena != nullptr) {
            allocating_arena_.wait(allocating_arena); // allocator is in use, wait
        } else {
            try_prepare_arena_for_commit_and_wake_allocator(arena); // allocator is free
        }
    } while(true); }

    void allocator_grow(ArenaCore& arena) { do {
        const std::size_t committed_memory{
            arena.allocator_committed_.load(std::memory_order_relaxed)
        };
        const std::size_t allocator_cursor{
            arena.allocator_cursor_.load(std::memory_order_relaxed)
        };
        const std::size_t commit_target{std::min(
            allocator_cursor + arena.HEADROOM,
            arena.RESERVED_SPACE 
        )};

        if (committed_memory >= commit_target)
            return;

        const std::size_t extra_size{std::min(
            arena.HEADROOM,
            arena.RESERVED_SPACE - committed_memory
        )};

        std::expected<void, std::error_code> commit_result{mem_commit_with_prefault(
            arena.data_ptr_ + committed_memory,
            extra_size
        )};

        if (!commit_result.has_value()) {
            error_if_allocator_failed_ = commit_result.error();
            allocator_failed_.store(true, std::memory_order_release);
            return;
        }

        arena.allocator_committed_.store(
            committed_memory + extra_size,
            std::memory_order_release
        );

        // no return: evaluate again in case the cursor moved
    } while(true); }

    void allocator_run(std::stop_token stop_token) { thread_name("allocator"); do {
        ArenaCore* allocating_arena{allocating_arena_.load(std::memory_order_acquire)};
        if (stop_token.stop_requested())
            return;

        if (allocating_arena == nullptr) {
            allocating_arena_.wait(nullptr);
            continue;
        }

        allocator_grow(*allocating_arena);

        allocating_arena_.store(nullptr, std::memory_order_release);
        allocating_arena_.notify_all();
    } while(true); }

    alignas(std::hardware_destructive_interference_size)
    std::atomic<ArenaCore*> allocating_arena_{0};

    std::atomic<bool> allocator_failed_{false};
    std::error_code error_if_allocator_failed_;

    struct alignas(ArenaCore*) {
        std::byte padding_[sizeof(void*)];
    } allocator_stop_tag_{}; // black magic to wake the allocator_ in the destructor

    std::jthread allocator_; // keep this as the last attribute
};

} // namespace goop::foundation
