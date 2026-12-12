// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/host_cpu.hpp"

#include <cstdint>
#include <cstdio>

#if defined(__x86_64__) || defined(_M_X64)
#  include <cpuid.h>
#endif

namespace fsim::support {

std::string host_cpu_fingerprint()
{
#if defined(__x86_64__) || defined(_M_X64)
    std::string text { "x86-64" };
    const auto append = [&](const std::uint32_t value) {
        char digits[10];
        std::snprintf(digits, sizeof digits, ":%08x", value);
        text += digits;
    };
    unsigned eax { };
    unsigned ebx { };
    unsigned ecx { };
    unsigned edx { };
    if (__get_cpuid_count(0U, 0U, &eax, &ebx, &ecx, &edx) == 0) {
        return { };
    }
    const auto maximum = eax;
    append(eax);
    append(ebx);
    append(edx);
    append(ecx);
    // Leaf 1: family, model and stepping, and the feature flags; EBX holds
    // the core's APIC id, which differs from core to core.
    if (__get_cpuid_count(1U, 0U, &eax, &ebx, &ecx, &edx) == 0) {
        return { };
    }
    append(eax);
    append(ecx);
    append(edx);
    const bool xsave_enabled = (ecx & (1U << 27U)) != 0U;
    for (const unsigned subleaf : { 0U, 1U }) {
        if (maximum >= 7U && __get_cpuid_count(7U, subleaf, &eax, &ebx, &ecx, &edx) != 0) {
            append(eax);
            append(ebx);
            append(ecx);
            append(edx);
        }
    }
    if (maximum >= 0xdU && __get_cpuid_count(0xdU, 1U, &eax, &ebx, &ecx, &edx) != 0) {
        append(eax);
    }
    if (__get_cpuid_count(0x80000000U, 0U, &eax, &ebx, &ecx, &edx) != 0
        && eax >= 0x80000001U
        && __get_cpuid_count(0x80000001U, 0U, &eax, &ebx, &ecx, &edx) != 0) {
        append(ecx);
        append(edx);
    }
    // The register state the system saves (AVX, AVX-512): a processor
    // feature the system leaves off cannot be used.
    if (xsave_enabled) {
        std::uint32_t low { };
        std::uint32_t high { };
        __asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0U));
        append(low);
        append(high);
    }
    return text;
#else
    return { };
#endif
}

} // namespace fsim::support
