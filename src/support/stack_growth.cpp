// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/stack_growth.hpp"

#include <new>
#include <utility>

#if defined(_WIN32)
// GetCurrentThreadStackLimits is declared for Windows 8 (0x0602) and later.
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0602
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#include <windows.h>
#else
#include <pthread.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#if defined(__linux__)
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#endif
#endif

namespace fsim::support::stack_growth_detail {

thread_local StackBounds current_bounds;

bool has_room() noexcept
{
    if (!current_bounds.known) {
        discover_bounds();
    }
    char marker;
    const auto here = reinterpret_cast<std::uintptr_t>(&marker);
    return here - current_bounds.low >= kStackRedZone;
}

#if defined(_WIN32)

void discover_bounds() noexcept
{
    ULONG_PTR low = 0;
    ULONG_PTR high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    current_bounds.low = static_cast<std::uintptr_t>(low);
    current_bounds.known = true;
}

namespace {

struct Launch {
    void (*entry)(void*);
    void* argument;
    void* back;
};

// A thread that was turned into a fiber here is turned back when it ends.
struct FiberConversion {
    bool converted { false };
    ~FiberConversion()
    {
        if (converted) {
            ConvertFiberToThread();
        }
    }
};

thread_local FiberConversion fiber_conversion;

VOID CALLBACK segment_main(PVOID raw)
{
    auto* const launch = static_cast<Launch*>(raw);
    launch->entry(launch->argument);
    // A fiber function must not return: switch back to the caller.
    SwitchToFiber(launch->back);
}

} // namespace

void run_on_segment(void (*entry)(void*), void* argument)
{
    if (!IsThreadAFiber()) {
        if (ConvertThreadToFiberEx(nullptr, 0) == nullptr) {
            throw std::bad_alloc { };
        }
        fiber_conversion.converted = true;
    }
    Launch launch { entry, argument, GetCurrentFiber() };
    void* const fiber = CreateFiberEx(
        0, kStackSegmentBytes, 0, segment_main, &launch);
    if (fiber == nullptr) {
        throw std::bad_alloc { };
    }
    const auto saved = current_bounds;
    // The bounds of the fiber's stack are read again on first use.
    current_bounds.known = false;
    SwitchToFiber(fiber);
    current_bounds = saved;
    DeleteFiber(fiber);
}

#else

#if defined(__linux__)
namespace {

// The low bound of the main thread's stack, as glibc's pthread_getattr_np
// computes it (nptl/pthread_getattr_np.c): the stack mapping ends at `to`,
// grows down by at most RLIMIT_STACK (page aligned) and never below the
// end of the mapping before it. glibc finds the mapping by sscanf over every
// line of /proc/self/maps, about 0.5M instructions per process with fsim's
// libraries mapped; the lines' leading `from-to` hex fields are all this
// reads. False for another thread or when the maps cannot be read, and the
// caller asks pthread_getattr_np.
bool main_thread_low_bound(std::uintptr_t& low) noexcept
{
    if (static_cast<pid_t>(syscall(SYS_gettid)) != getpid()) {
        return false;
    }
    rlimit limit { };
    if (getrlimit(RLIMIT_STACK, &limit) != 0) {
        return false;
    }
    const int file = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (file < 0) {
        return false;
    }
    char marker;
    const auto here = reinterpret_cast<std::uintptr_t>(&marker);
    const auto hex = [](const char*& cursor, const char* end,
                         std::uintptr_t& value) {
        value = 0U;
        const char* const start = cursor;
        while (cursor < end) {
            const char c = *cursor;
            unsigned digit = 0U;
            if (c >= '0' && c <= '9') {
                digit = static_cast<unsigned>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = static_cast<unsigned>(c - 'a' + 10);
            } else {
                break;
            }
            value = (value << 4U) | digit;
            ++cursor;
        }
        return cursor != start;
    };
    char buffer[8192];
    std::size_t held = 0U;
    std::uintptr_t last_to = 0U;
    bool found = false;
    std::uintptr_t to = 0U;
    bool at_end = false;
    while (!found && !at_end) {
        const auto count = read(file, buffer + held, sizeof buffer - held);
        if (count < 0) {
            break;
        }
        at_end = count == 0;
        held += static_cast<std::size_t>(count);
        const char* line = buffer;
        const char* const end = buffer + held;
        while (!found) {
            const auto* newline = static_cast<const char*>(
                std::memchr(line, '\n', static_cast<std::size_t>(end - line)));
            if (newline == nullptr && !at_end) {
                break;
            }
            const char* const line_end = newline != nullptr ? newline : end;
            if (line == line_end) {
                break;
            }
            const char* cursor = line;
            std::uintptr_t from = 0U;
            std::uintptr_t line_to = 0U;
            if (!hex(cursor, line_end, from) || cursor == line_end
                || *cursor++ != '-' || !hex(cursor, line_end, line_to)) {
                close(file);
                return false;
            }
            if (from <= here && here < line_to) {
                to = line_to;
                found = true;
                break;
            }
            last_to = line_to;
            if (newline == nullptr) {
                break;
            }
            line = newline + 1;
        }
        const auto consumed = static_cast<std::size_t>(line - buffer);
        if (consumed == 0U && held == sizeof buffer) {
            break;
        }
        std::memmove(buffer, line, held - consumed);
        held -= consumed;
    }
    close(file);
    if (!found) {
        return false;
    }
    const auto page = static_cast<std::uintptr_t>(sysconf(_SC_PAGESIZE));
    const auto room = to - last_to;
    const auto limited = limit.rlim_cur == RLIM_INFINITY
        ? room
        : static_cast<std::uintptr_t>(limit.rlim_cur) & ~(page - 1U);
    low = limited >= room ? last_to : to - limited;
    return true;
}

} // namespace
#endif

void discover_bounds() noexcept
{
    current_bounds.known = true;
    current_bounds.low = 0U;
    // The only stack the thread reaches this code on is its own; segments
    // set their bounds when they are entered.
#if defined(__APPLE__)
    const auto self = pthread_self();
    const auto high = reinterpret_cast<std::uintptr_t>(
        pthread_get_stackaddr_np(self));
    current_bounds.low = high - pthread_get_stacksize_np(self);
#else
#if defined(__linux__)
    if (main_thread_low_bound(current_bounds.low)) {
        return;
    }
#endif
    pthread_attr_t attributes;
    if (pthread_getattr_np(pthread_self(), &attributes) != 0) {
        return;
    }
    void* address = nullptr;
    std::size_t size = 0U;
    if (pthread_attr_getstack(&attributes, &address, &size) == 0) {
        current_bounds.low = reinterpret_cast<std::uintptr_t>(address);
    }
    pthread_attr_destroy(&attributes);
#endif
}

namespace {

struct Launch {
    void (*entry)(void*);
    void* argument;
};

// The launch record for the context that is about to start; read once at its
// first instruction.
thread_local Launch* starting = nullptr;

// One released segment is kept per thread for the next switch.
struct SegmentCache {
    void* base { nullptr };
    ~SegmentCache()
    {
        if (base != nullptr) {
            munmap(base, kStackSegmentBytes);
        }
    }
};

thread_local SegmentCache segment_cache;

[[nodiscard]] std::size_t guard_bytes() noexcept
{
    const auto page = sysconf(_SC_PAGESIZE);
    return page > 0 ? static_cast<std::size_t>(page) : std::size_t { 4096 };
}

void segment_main()
{
    const auto* const launch = starting;
    launch->entry(launch->argument);
}

} // namespace

void run_on_segment(void (*entry)(void*), void* argument)
{
    const auto guard = guard_bytes();
    void* base = std::exchange(segment_cache.base, nullptr);
    if (base == nullptr) {
        base = mmap(nullptr, kStackSegmentBytes, PROT_READ | PROT_WRITE,
            MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
        if (base == MAP_FAILED) {
            throw std::bad_alloc { };
        }
        // The lowest page is a guard: an overrun faults instead of
        // corrupting memory.
        static_cast<void>(mprotect(base, guard, PROT_NONE));
    }
    const auto release = [&] {
        if (segment_cache.base == nullptr) {
            segment_cache.base = base;
        } else {
            munmap(base, kStackSegmentBytes);
        }
    };
    ucontext_t caller;
    ucontext_t segment;
    if (getcontext(&segment) != 0) {
        release();
        throw std::bad_alloc { };
    }
    segment.uc_stack.ss_sp = static_cast<char*>(base) + guard;
    segment.uc_stack.ss_size = kStackSegmentBytes - guard;
    segment.uc_link = &caller;
    makecontext(&segment, segment_main, 0);
    Launch launch { entry, argument };
    starting = &launch;
    const auto saved = current_bounds;
    current_bounds.low = reinterpret_cast<std::uintptr_t>(base) + guard;
    current_bounds.known = true;
    const int switched = swapcontext(&caller, &segment);
    current_bounds = saved;
    release();
    if (switched != 0) {
        throw std::bad_alloc { };
    }
}

#endif

} // namespace fsim::support::stack_growth_detail
