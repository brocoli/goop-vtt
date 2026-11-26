#pragma once

#include <foundation/prelude.h>

#include <foundation/memory.h>
#include <foundation/xxh3.h>

#include <ankerl/unordered_dense.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>

namespace goop::foundation {

class NameCentral;

namespace {

struct UniqueName {
public:
    const char* c_str() const {
        return reinterpret_cast<const char*>(this) + sizeof(UniqueName);
    }

    std::uint64_t xxh3_;
    std::uint16_t size_;

private:
    friend class ::goop::foundation::NameCentral;

    char* c_str() {
        return const_cast<char*>(std::as_const(*this).c_str());
    }
};

struct AnkerlUniqueNameHash {
    using is_transparent = void;
    using is_avalanching = void;
    std::uint64_t operator()(const UniqueName* unique_name) const {
        return unique_name->xxh3_;
    }
    std::uint64_t operator()(std::string_view name_string) const {
        return XXH3_64bits_const(name_string);
    }
};

struct AnkerlUniqueNameEq {
    using is_transparent = void;
    bool operator()(const UniqueName* lhs, const UniqueName* rhs) const {
        return lhs == rhs;
    }
    bool operator()(const UniqueName* unique_name, std::string_view name_string) const {
        return
            unique_name->size_ == name_string.size() &&
            std::memcmp(unique_name->c_str(), name_string.data(), name_string.size()) == 0;
    }
    bool operator()(std::string_view name_string, const UniqueName* unique_name) const {
        return (*this)(unique_name, name_string);
    }
};

template<class T>
struct AnkerlNameArenaAllocator {
public:
    using value_type = T;
    using BulkArena = Arena<BulkKind>;

    explicit AnkerlNameArenaAllocator(MemCentral& mc, BulkArena& arena) : mc_(mc), arena_(arena) {}

    template<class U>
    AnkerlNameArenaAllocator(const AnkerlNameArenaAllocator<U>& other) :
        mc_(other.mc_),
        arena_(other.arena_)
    {}

    template<class U>
    bool operator==(const AnkerlNameArenaAllocator<U>& other) const {
        return arena_ == other.arena_;
    }

    T* allocate(std::size_t count) {
        return static_cast<T*>(mc_.allocate_many_count<T>(arena_, count));
    }

    void deallocate(T*, std::size_t) {}

private:
    template<typename U>
    friend struct AnkerlNameArenaAllocator;

    MemCentral& mc_;
    BulkArena& arena_;
};

} // namespace <anonymous>

class Name {
public:
    Name() = delete;
    Name& operator=(const Name&) = delete;

    std::uint64_t get_hash() const {
        return unique_name_->xxh3_;
    }

    std::string_view get_view() const {
        return {unique_name_->c_str(), unique_name_->size_};
    }

    const char* c_str() const {
        return unique_name_->c_str();
    }

    constexpr bool operator==(const Name& other) const {
        return unique_name_ == other.unique_name_;
    }

private:
    friend class NameCentral;

    explicit Name(const UniqueName* unique_name) : unique_name_(unique_name) {}

    const UniqueName* unique_name_{nullptr};
};

class NameCentral {
    using BulkArena = Arena<BulkKind>;

public:
    NameCentral(MemCentral& mc, std::unique_ptr<BulkArena>&& arena) :
        mc_(mc),
        arena_(std::move(arena)),
        unique_name_set_(AnkerlNameArenaAllocator<const UniqueName*>{
            mc_,
            *arena_.get()
        })
    {}

    ~NameCentral() {
        mc_.ensure_arena_unused(*arena_.get());
    }

    NameCentral(const NameCentral&) = delete;
    NameCentral& operator=(const NameCentral&) = delete;
    NameCentral(NameCentral&&) = delete;
    NameCentral& operator=(NameCentral&&) = delete;

    Name intern(std::string_view name_string) {
        auto it{unique_name_set_.find(name_string)};

        if (it != unique_name_set_.end())
            return Name{*it};

        const UniqueName* new_unique_name{make_unique_name(name_string)};
        unique_name_set_.insert(new_unique_name);

        return Name{new_unique_name};
    }

private:
    const UniqueName* make_unique_name(std::string_view name_string) {
        std::uint64_t hash{XXH3_64bits_const(name_string)};
        std::size_t size{name_string.size()};

        UniqueName* unique_name{mc_.allocate_flexible<UniqueName>(
            *arena_.get(),
            sizeof(UniqueName) + size + 1,
            alignof(UniqueName),
            hash,
            static_cast<uint16_t>(size)
        )};

        char* text{unique_name->c_str()};
        std::memcpy(text, name_string.data(), size);
        text[size] = '\0';

        return unique_name;
    }

    MemCentral& mc_;
    const std::unique_ptr<BulkArena> arena_; // owning
    ankerl::unordered_dense::set<
        const UniqueName*,
        AnkerlUniqueNameHash,
        AnkerlUniqueNameEq,
        AnkerlNameArenaAllocator<const UniqueName*>
    > unique_name_set_;
};

} // namespace goop::foundation
