// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/zero_pages.hpp"

#if defined(_WIN32)
#  if !defined(NOMINMAX)
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <sys/mman.h>
#endif

namespace fsim::support {

void* allocate_zero_pages(const std::size_t bytes) noexcept
{
    if (bytes == 0U) {
        return nullptr;
    }
#if defined(_WIN32)
    // Committed pages are demand-zero: none joins the working set before
    // it is touched.
    return VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    void* const pages = mmap(nullptr, bytes, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return pages == MAP_FAILED ? nullptr : pages;
#endif
}

void free_zero_pages(void* const pages, const std::size_t bytes) noexcept
{
    if (pages == nullptr) {
        return;
    }
#if defined(_WIN32)
    static_cast<void>(bytes);
    VirtualFree(pages, 0, MEM_RELEASE);
#else
    munmap(pages, bytes);
#endif
}

} // namespace fsim::support
