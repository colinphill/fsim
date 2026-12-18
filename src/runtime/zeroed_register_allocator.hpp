// SPDX-License-Identifier: Apache-2.0
// The zeroed allocator of the static kernel's register files
// (simir_static_kernel_ir.hpp: RegisterFile, RegisterWidths).
#pragma once

#include "fsim/support/zero_pages.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <type_traits>
#include <utility>

namespace fsim::runtime::simir::static_kernel_detail {

/// A type whose value-initialized form (`U()`) is all zero bytes.
template <typename U>
inline constexpr bool zero_value_initialized = [] {
    if constexpr (std::is_arithmetic_v<U> || std::is_enum_v<U>) {
        return true;
    } else if constexpr (std::is_class_v<U> && std::is_trivially_copyable_v<U>
        && std::is_default_constructible_v<U>) {
        const auto bytes = std::bit_cast<std::array<unsigned char, sizeof(U)>>(U());
        for (const auto byte : bytes) {
            if (byte != 0U) {
                return false;
            }
        }
        return true;
    } else {
        return false;
    }
}();

/// The allocator of a compiled register file (C2 "register files on first
/// run"): its storage comes zeroed (calloc, or whole fresh pages from
/// support::allocate_zero_pages), and a zero value constructed in a fresh
/// block is neither written nor compared. A register file is mostly zero (a
/// wide register's chunks, a program no process has invoked yet), so its
/// pages are touched, and count toward the process's resident memory, only
/// where a register is given a value. No read touches them either (Q-C2-5:
/// reading a fresh page commits it on Windows, as writing does everywhere).
///
/// "Fresh": the block (pages or calloc's) this allocator instance (its
/// vector's) last allocated, until an element in it is destroyed (a
/// shrink, a clear) or it is freed; an element there that was never
/// constructed still holds zero. The state moves and swaps with the vector's storage; a copied
/// allocator starts without a block.
template <typename T>
struct ZeroedRegisterAllocator {
    static_assert(std::is_trivially_copyable_v<T>);
    using value_type = T;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;
    using propagate_on_container_copy_assignment = std::false_type;
    using is_always_equal = std::true_type;

    ZeroedRegisterAllocator() noexcept = default;
    ZeroedRegisterAllocator(const ZeroedRegisterAllocator&) noexcept { }
    ZeroedRegisterAllocator(ZeroedRegisterAllocator&& other) noexcept
        : fresh_begin_ { std::exchange(other.fresh_begin_, nullptr) }
        , fresh_end_ { std::exchange(other.fresh_end_, nullptr) }
    {
    }
    ZeroedRegisterAllocator& operator=(const ZeroedRegisterAllocator&) noexcept
    {
        return *this;
    }
    ZeroedRegisterAllocator& operator=(ZeroedRegisterAllocator&& other) noexcept
    {
        if (this != &other) {
            fresh_begin_ = std::exchange(other.fresh_begin_, nullptr);
            fresh_end_ = std::exchange(other.fresh_end_, nullptr);
        }
        return *this;
    }
    template <typename U>
    ZeroedRegisterAllocator(const ZeroedRegisterAllocator<U>&) noexcept { }
    ~ZeroedRegisterAllocator() = default;
    friend void swap(ZeroedRegisterAllocator& left, ZeroedRegisterAllocator& right) noexcept
    {
        std::swap(left.fresh_begin_, right.fresh_begin_);
        std::swap(left.fresh_end_, right.fresh_end_);
    }

    // From this size whole fresh pages (support::allocate_zero_pages): a
    // reused heap block calloc must clear, touching its pages.
    static constexpr std::size_t page_bytes = 65536U;

    [[nodiscard]] T* allocate(const std::size_t count)
    {
        if (count == 0U) {
            return nullptr;
        }
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_alloc { };
        }
        const bool pages = count * sizeof(T) >= page_bytes;
        void* storage = pages ? support::allocate_zero_pages(count * sizeof(T))
                              : std::calloc(count, sizeof(T));
        if (storage == nullptr) {
            throw std::bad_alloc { };
        }
        // Either way the block holds zeros (calloc's too: a zero value
        // written there again would only touch its pages).
        fresh_begin_ = static_cast<std::byte*>(storage);
        fresh_end_ = fresh_begin_ + count * sizeof(T);
        return static_cast<T*>(storage);
    }

    void deallocate(T* storage, const std::size_t count) noexcept
    {
        if (static_cast<void*>(storage) == fresh_begin_) {
            fresh_begin_ = nullptr;
            fresh_end_ = nullptr;
        }
        if (count * sizeof(T) >= page_bytes) {
            support::free_zero_pages(storage, count * sizeof(T));
        } else {
            std::free(storage);
        }
    }

    // A value-initialized element (a vector's resize) of a type whose
    // value-initialized form is all zero bytes: in a fresh block it is
    // already there, unwritten and unread (a register file's resize runs
    // this per element: 34 M elements set up cached cr_fc).
    template <typename U>
        requires zero_value_initialized<U>
    void construct(U* at) noexcept
    {
        if (!fresh(at)) {
            ::new (static_cast<void*>(at)) U();
        }
    }

    // A zero value in a fresh block is already there; anything else is
    // written (its page is touched either way).
    template <typename U, typename... Args>
    void construct(U* at, Args&&... args)
    {
        const U value(std::forward<Args>(args)...);
        if (fresh(at)) {
            static constexpr std::array<std::byte, sizeof(U)> zero { };
            if (std::memcmp(&value, zero.data(), sizeof(U)) == 0) {
                return;
            }
        }
        ::new (static_cast<void*>(at)) U(value);
    }

    // The element's storage may hold a value from now on.
    template <typename U>
    void destroy(U* at) noexcept
    {
        if (fresh(at)) {
            fresh_begin_ = nullptr;
            fresh_end_ = nullptr;
        }
    }

    template <typename U>
    friend bool operator==(const ZeroedRegisterAllocator&, const ZeroedRegisterAllocator<U>&) noexcept
    {
        return true;
    }

private:
    template <typename U>
    [[nodiscard]] bool fresh(const U* at) const noexcept
    {
        const auto address = reinterpret_cast<std::uintptr_t>(at);
        return address >= reinterpret_cast<std::uintptr_t>(fresh_begin_)
            && address < reinterpret_cast<std::uintptr_t>(fresh_end_);
    }

    std::byte* fresh_begin_ { };
    std::byte* fresh_end_ { };
};

} // namespace fsim::runtime::simir::static_kernel_detail
