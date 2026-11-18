# Memory Management: goop::foundation::MemCentral* g_MemCentral

## Overview

`MemCentral* g_MemCentral` is the main object you use for memory allocation. It provides different Arenas each for different use-cases, and you're supposed to take one in game systems and always allocate in one rather than in the default heap.

Imporant features of `MemCentral`:
- **Single-time address reservation**: When you create an Arena, you reserve a contiguous address space and you can't grow it. It's ok to reserve far more address space than you'll need because this memory is uncommitted.
- **Async commit and prefault headroom**: You can specify a certainm amount of headroom for the Arenas. Since committing and prefaulting memory can take some time, a background thread eagerly grows committed and prefaulted memory in the background up to this headroom value, so that usable memory is always available instantly. Prefaulting is important because modern OSes won't actually give you committed memory pages unless we actually use it.

## Kinds of Arenas

- **Arena<BulkKind>**: This arena is a simple contiguous block of memory, it doesn't support decommitting the memory, but does support rewinding the whole pool. Main use cases are:
  - Frame-Bound: these are arenas that are cleared every simulation frame for temporary data.
  - Global Data: these are going to be alive the whole program run
  - Rendering Snapshots: handed over to a rendering thread, then discarded after consumed
  - Scratch: for quick ephemeral work
- **Arena<PoolKind>**: Holds homogeneous objects. Doesn't support decommitting the memory, but objects can be marked for reuse, and the arena will always try to reuse objects before committing more memory. Some example use cases are:
  - Component pools
  - Particles
- **Arena<RingKind>**: TODO
- **Arena<StackKind>**: Stacks heterogenous objects. Doesn't support decommitting the memory, but objects can be popped from the top of the stack, though the application needs to either know the type of object stored at the top to do so. Some example use cases are:
  - Scratch arenas for local processing
  - General-purpose memory like traditional heap memory

## User-Facing API

### Basic Example

```cpp
#include <foundation/memory.h>
#include <fmt/core.h>

int main() {
    using namespace goop;
    using namespace goop::foundation;

    // normally you'll use the global g_MemCentral, but this works too
    MemCentral mc{};

    // do stuff with mc, like mc.new_bulk_arena or mc.new_pool_arena
}
```

### Arena<BulkKind>

`BulkKind` arenas can only be fully rewound. use them for global data, per-frame buffers, triple-buffered rendering snapshots, or just scratch data that you can get rid of in bulk.

Note that since we don't decommit the memory, and don't even clean it up on a **rewind**, leaving the memory alive, it falls onto you to make sure that any objects that hold resources or have side-effects allocated into a BulkKind arena are done by the time **rewind** is called. As a general rule, the destructors of said objects won't be called.

```cpp
std::expected<std::unique_ptr<Arena<BulkKind>>, std::error_code> bulk_arena_result{
    g_MemCentral->new_bulk_arena(
        power_of_two(30), // 1 GiB reserved address space (not all committed)
        power_of_two(18)  // 256 KiB actually commmitted headroom memory
    )
};

fmt::print("Bulk arena created: {}\n", bulk_arena_result ? "success" : "failed");

Arena<BulkKind>& bulk_arena = *bulk_arena_result.value().get();

// allocate 10 contiguous instances of MyObject, calling the default constructor of MyObject
MyObject* my_objects{g_MemCentral->allocate<MyObject>(bulk_arena, arglist_rep<10>())};
// my_objects is guaranteed to be a valid pointer - if allocation failed, it would fatal_error out

// do stuff with i.e. my_objects[4]

// rewind completely. under the hood, this just sets a cursor to zero
bulk_arena.rewind(); // warning! all objects in my_objects's lifetimes end here!

// construct an object without a default constructor in the committed memory
MyObjectThatTakesABoolInItsConstructor* my_complex_object{
    g_MemCentral->allocate<MyObjectThatTakesABoolInItsConstructor>(bulk_arena, true)
};
// my_complex_object is similarly guaranteed to be a valid pointer
// note that my_complex_object will overwrite the first objects in my_objects!

// do stuff with my_complex_object
```

### Arena<PoolKind>

`PoolKind<T>` arenas can only hold homogeneous objects of type T, and can't be rewound. Instead, each object can be reused, and the arena allocates more memory only if not free slots for reuse are found.

```cpp
std::expected<std::unique_ptr<Arena<PoolKind<SomeObject>>>, std::error_code> pool_arena_result{
    g_MemCentral->new_pool_arena(
        1024, // reserve enough address space for 1024 SomeObject
        100, // keep enough headroom committed memory for 100 SomeObject
    )
};

fmt::print("Pool arena created: {}\n", pool_arena_result ? "success" : "failed");

Arena<PoolKind<SomeObject>>& pool_arena = *pool_arena_result.value().get();

// allocate a single object obj in the pool, using the default constructor
SomeObject* obj{g_MemCentral->allocate(pool_arena)};

g_MemCentral->free(*pool.value(), obj); // returns to freelist for reuse
```

## Thread Safety Notes

The allocator is **not** thread-safe.

Typically one thread will own an arena (via the `unique_ptr` provided by `MemCentral`), but in other cases you have to ensure your usage is thread-safe yourself.

## Destruction of Arena/Pool

When an arena is destroyed we always release its whole allocated and reserved memory immediately.

Arena<PoolKind<T>> is a special case that destroys each object it holds before the memory is released.

Always use `MemCentral::ensure_arena_unused(arena)` before destroying an arena you own, to avoid breaking the allocator thread:

```cpp
// ensure no async commits are pending, waiting for the allocator thread if needed
g_MemCentral->ensure_arena_unused(pool_arena);
```

The destructor of `MemCentral` guarantees its allocator thread has finished before destroying its elements.
