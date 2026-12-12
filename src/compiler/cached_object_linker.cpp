// SPDX-License-Identifier: Apache-2.0
#include "cached_object_linker.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <tuple>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <sys/mman.h>
#  include <unistd.h>
#endif

namespace fsim::compiler {
namespace {

// ELF64 (System V gABI) and its x86-64 supplement.
constexpr std::uint16_t et_rel = 1U;
constexpr std::uint16_t em_x86_64 = 62U;
constexpr std::uint32_t sht_progbits = 1U;
constexpr std::uint32_t sht_symtab = 2U;
constexpr std::uint32_t sht_rela = 4U;
constexpr std::uint32_t sht_note = 7U;
constexpr std::uint32_t sht_nobits = 8U;
constexpr std::uint32_t sht_rel = 9U;
constexpr std::uint64_t shf_write = 1U;
constexpr std::uint64_t shf_alloc = 2U;
constexpr std::uint64_t shf_execinstr = 4U;
constexpr std::uint64_t shf_tls = 0x400U;
constexpr std::uint16_t shn_undef = 0U;
constexpr std::uint16_t shn_loreserve = 0xff00U;
constexpr std::uint16_t shn_abs = 0xfff1U;
constexpr std::uint8_t stb_local = 0U;
constexpr std::uint8_t stb_global = 1U;
constexpr std::uint8_t stb_weak = 2U;
constexpr std::uint8_t stt_section = 3U;
constexpr std::uint32_t r_x86_64_none = 0U;
constexpr std::uint32_t r_x86_64_64 = 1U;
constexpr std::uint32_t r_x86_64_pc32 = 2U;
constexpr std::uint32_t r_x86_64_plt32 = 4U;
constexpr std::uint32_t r_x86_64_gotpcrel = 9U;
constexpr std::uint32_t r_x86_64_32 = 10U;
constexpr std::uint32_t r_x86_64_32s = 11U;
constexpr std::uint32_t r_x86_64_pc64 = 24U;
constexpr std::uint32_t r_x86_64_gotpcrelx = 41U;
constexpr std::uint32_t r_x86_64_rex_gotpcrelx = 42U;
// Not an ELF type: COFF IMAGE_REL_AMD64_ADDR32NB, S + A relative to the
// image base (the mapping's start), as the unwind table (.pdata) uses.
constexpr std::uint32_t r_image_relative32 = 0x10000U;
// The largest section and the largest linked image: relocations reach at
// most 2 GiB anyway.
constexpr std::uint64_t section_limit = std::uint64_t { 1 } << 30U;
constexpr std::size_t image_limit = std::size_t { 1 } << 31U;

template <typename T>
[[nodiscard]] bool read_at(const std::vector<std::byte>& bytes,
    const std::uint64_t offset, T& value)
{
    if (offset > bytes.size() || bytes.size() - offset < sizeof(T)) {
        return false;
    }
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return true;
}

[[nodiscard]] bool is_got_relocation(const std::uint32_t type)
{
    return type == r_x86_64_gotpcrel || type == r_x86_64_gotpcrelx
        || type == r_x86_64_rex_gotpcrelx;
}

enum class Region : std::uint8_t { none, code, constant, writable };

[[nodiscard]] std::size_t align_up(const std::size_t value, const std::size_t alignment)
{
    return (value + alignment - 1U) / alignment * alignment;
}

[[nodiscard]] std::size_t page_size()
{
#if defined(_WIN32)
    SYSTEM_INFO info { };
    GetSystemInfo(&info);
    return info.dwPageSize;
#else
    const auto size = sysconf(_SC_PAGESIZE);
    return size > 0 ? static_cast<std::size_t>(size) : 4096U;
#endif
}

} // namespace

struct CachedObjectLinker::Object {
    struct Section {
        std::uint64_t offset { };
        std::uint64_t size { };
        std::uint64_t alignment { 1U };
        std::uint32_t type { };
        Region region { Region::none };
        /// Offset in its region, then its address once linked.
        std::uintptr_t at { };
        /// A COFF unwind table (.pdata), registered once linked.
        bool unwind_table { };
    };
    struct Symbol {
        std::string_view name;
        std::uint16_t section { };
        std::uint8_t binding { };
        std::uint8_t type { };
        std::uint64_t value { };
    };
    struct Relocation {
        std::uint32_t section { };
        std::uint64_t offset { };
        std::uint32_t type { };
        std::uint32_t symbol { };
        std::int64_t addend { };
    };
    std::vector<std::byte> bytes;
    std::vector<Section> sections;
    std::vector<Symbol> symbols;
    std::vector<Relocation> relocations;
};

struct CachedObjectLinker::Mapping {
    std::byte* base { };
    std::size_t size { };
#if defined(_WIN32)
    /// The registered unwind tables, removed before the code goes.
    std::vector<RUNTIME_FUNCTION*> unwind_tables;
#endif

    ~Mapping()
    {
        if (base == nullptr) {
            return;
        }
#if defined(_WIN32)
        for (auto* const functions : unwind_tables) {
            (void)RtlDeleteFunctionTable(functions);
        }
        VirtualFree(base, 0, MEM_RELEASE);
#else
        munmap(base, size);
#endif
    }

    [[nodiscard]] bool allocate(const std::size_t bytes)
    {
        size = bytes;
#if defined(_WIN32)
        base = static_cast<std::byte*>(
            VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        return base != nullptr;
#else
        void* const address = mmap(nullptr, bytes, PROT_READ | PROT_WRITE,
            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (address == MAP_FAILED) {
            return false;
        }
        base = static_cast<std::byte*>(address);
        return true;
#endif
    }

    /// Pages [offset, offset + length): executable (and readable), or
    /// read-only, or left writable.
    [[nodiscard]] bool protect(const std::size_t offset, const std::size_t length,
        const Region region) const
    {
        if (length == 0U || region == Region::writable) {
            return true;
        }
#if defined(_WIN32)
        DWORD previous { };
        const DWORD access
            = region == Region::code ? PAGE_EXECUTE_READ : PAGE_READONLY;
        if (VirtualProtect(base + offset, length, access, &previous) == 0) {
            return false;
        }
        if (region == Region::code) {
            FlushInstructionCache(GetCurrentProcess(), base + offset, length);
        }
        return true;
#else
        const int access = region == Region::code ? PROT_READ | PROT_EXEC : PROT_READ;
        return mprotect(base + offset, length, access) == 0;
#endif
    }
};

CachedObjectLinker::CachedObjectLinker(
    std::unordered_map<std::string, const void*> imports)
    : imports_ { std::move(imports) }
{
}

CachedObjectLinker::~CachedObjectLinker() = default;

namespace {

/// An ELF x86-64 relocatable object (System V gABI, x86-64 psABI).
[[nodiscard]] bool parse_elf(CachedObjectLinker::Object& parsed)
{
    using Object = CachedObjectLinker::Object;
    const auto& bytes = parsed.bytes;
    std::array<unsigned char, 16> ident { };
    if (bytes.size() < 64U) {
        return false;
    }
    std::memcpy(ident.data(), bytes.data(), ident.size());
    // ELFCLASS64, ELFDATA2LSB.
    if (ident[0] != 0x7fU || ident[1] != 'E' || ident[2] != 'L' || ident[3] != 'F'
        || ident[4] != 2U || ident[5] != 1U) {
        return false;
    }
    std::uint16_t type { };
    std::uint16_t machine { };
    std::uint64_t section_table { };
    std::uint16_t section_entry { };
    std::uint16_t section_count { };
    if (!read_at(bytes, 16U, type) || !read_at(bytes, 18U, machine)
        || !read_at(bytes, 0x28U, section_table) || !read_at(bytes, 0x3aU, section_entry)
        || !read_at(bytes, 0x3cU, section_count) || type != et_rel
        || machine != em_x86_64 || section_entry != 64U || section_count == 0U) {
        return false;
    }
    struct Header {
        std::uint32_t type { };
        std::uint64_t flags { };
        std::uint64_t offset { };
        std::uint64_t size { };
        std::uint32_t link { };
        std::uint32_t info { };
        std::uint64_t alignment { };
    };
    std::vector<Header> headers(section_count);
    for (std::uint16_t index = 0U; index < section_count; ++index) {
        const auto at = section_table + std::uint64_t { index } * 64U;
        auto& header = headers[index];
        if (!read_at(bytes, at + 4U, header.type) || !read_at(bytes, at + 8U, header.flags)
            || !read_at(bytes, at + 24U, header.offset) || !read_at(bytes, at + 32U, header.size)
            || !read_at(bytes, at + 40U, header.link) || !read_at(bytes, at + 44U, header.info)
            || !read_at(bytes, at + 48U, header.alignment)) {
            return false;
        }
        if (header.type != sht_nobits
            && (header.offset > bytes.size() || bytes.size() - header.offset < header.size)) {
            return false;
        }
    }
    parsed.sections.resize(section_count);
    std::optional<std::uint16_t> symbol_table;
    for (std::uint16_t index = 0U; index < section_count; ++index) {
        const auto& header = headers[index];
        auto& section = parsed.sections[index];
        section.offset = header.offset;
        section.size = header.size;
        section.type = header.type;
        section.alignment = std::max<std::uint64_t>(header.alignment, 1U);
        if ((section.alignment & (section.alignment - 1U)) != 0U
            || section.alignment > 4096U) {
            return false;
        }
        if (header.type == sht_symtab) {
            if (symbol_table) {
                return false;
            }
            symbol_table = index;
        }
        if (header.type == sht_rel) {
            return false;
        }
        if ((header.flags & shf_alloc) == 0U) {
            continue;
        }
        if ((header.flags & shf_tls) != 0U) {
            return false;
        }
        if (header.type == sht_note) {
            continue;
        }
        // Unwind tables, initializers and the like need more than this
        // linker does.
        if (header.type != sht_progbits && header.type != sht_nobits) {
            return false;
        }
        section.region = (header.flags & shf_execinstr) != 0U ? Region::code
            : (header.flags & shf_write) != 0U              ? Region::writable
                                                            : Region::constant;
        if (header.type == sht_nobits && section.region != Region::writable) {
            return false;
        }
    }
    if (!symbol_table) {
        return false;
    }
    const auto& symbols = headers[*symbol_table];
    if (symbols.link >= section_count || headers[symbols.link].type == sht_nobits) {
        return false;
    }
    const auto& names = headers[symbols.link];
    const auto name_at = [&](const std::uint32_t offset) -> std::optional<std::string_view> {
        if (offset >= names.size) {
            return std::nullopt;
        }
        const auto* const begin = reinterpret_cast<const char*>(bytes.data() + names.offset);
        const auto* const end = static_cast<const char*>(
            std::memchr(begin + offset, '\0', names.size - offset));
        if (end == nullptr) {
            return std::nullopt;
        }
        return std::string_view { begin + offset, static_cast<std::size_t>(end - (begin + offset)) };
    };
    const auto symbol_count = symbols.size / 24U;
    parsed.symbols.resize(symbol_count);
    for (std::uint64_t index = 0U; index < symbol_count; ++index) {
        const auto at = symbols.offset + index * 24U;
        std::uint32_t name { };
        std::uint8_t info { };
        auto& symbol = parsed.symbols[index];
        if (!read_at(bytes, at, name) || !read_at(bytes, at + 4U, info)
            || !read_at(bytes, at + 6U, symbol.section) || !read_at(bytes, at + 8U, symbol.value)) {
            return false;
        }
        const auto text = name_at(name);
        if (!text) {
            return false;
        }
        symbol.name = *text;
        symbol.binding = static_cast<std::uint8_t>(info >> 4U);
        symbol.type = static_cast<std::uint8_t>(info & 15U);
        if (symbol.section != shn_undef && symbol.section != shn_abs
            && (symbol.section >= shn_loreserve || symbol.section >= section_count)) {
            // (SHN_COMMON, SHN_XINDEX.)
            if (index != 0U) {
                return false;
            }
        }
    }
    for (std::uint16_t index = 0U; index < section_count; ++index) {
        const auto& header = headers[index];
        if (header.type != sht_rela || header.info >= section_count
            || parsed.sections[header.info].region == Region::none) {
            // (Relocations of sections not loaded, e.g. debug information.)
            continue;
        }
        if (header.link != *symbol_table) {
            return false;
        }
        const auto count = header.size / 24U;
        for (std::uint64_t entry = 0U; entry < count; ++entry) {
            const auto at = header.offset + entry * 24U;
            std::uint64_t info { };
            Object::Relocation relocation;
            relocation.section = header.info;
            if (!read_at(bytes, at, relocation.offset) || !read_at(bytes, at + 8U, info)
                || !read_at(bytes, at + 16U, relocation.addend)) {
                return false;
            }
            relocation.type = static_cast<std::uint32_t>(info & 0xffffffffU);
            relocation.symbol = static_cast<std::uint32_t>(info >> 32U);
            if (relocation.symbol >= symbol_count) {
                return false;
            }
            parsed.relocations.push_back(relocation);
        }
    }
    return true;
}


/// A COFF x86-64 object (Microsoft PE/COFF specification, "COFF File
/// Header", "Section Table", "COFF Relocations", "COFF Symbol Table"),
/// in the ELF terms the linker applies: COFF relocations carry their
/// addend in the field they patch.
[[nodiscard]] bool parse_coff(CachedObjectLinker::Object& parsed)
{
    using Object = CachedObjectLinker::Object;
    const auto& bytes = parsed.bytes;
    constexpr std::uint16_t machine_amd64 = 0x8664U;
    constexpr std::uint32_t scn_cnt_uninitialized_data = 0x80U;
    constexpr std::uint32_t scn_lnk_info = 0x200U;
    constexpr std::uint32_t scn_lnk_remove = 0x800U;
    constexpr std::uint32_t scn_lnk_nreloc_ovfl = 0x01000000U;
    constexpr std::uint32_t scn_mem_discardable = 0x02000000U;
    constexpr std::uint32_t scn_mem_execute = 0x20000000U;
    constexpr std::uint32_t scn_mem_write = 0x80000000U;
    constexpr std::uint8_t class_external = 2U;
    constexpr std::uint8_t class_weak_external = 105U;
    constexpr std::uint16_t rel_absolute = 0U;
    constexpr std::uint16_t rel_addr64 = 1U;
    constexpr std::uint16_t rel_addr32 = 2U;
    constexpr std::uint16_t rel_addr32nb = 3U;
    constexpr std::uint16_t rel_rel32 = 4U;
    constexpr std::uint16_t rel_rel32_5 = 9U;
    std::uint16_t machine { };
    std::uint16_t section_count { };
    std::uint32_t symbol_table { };
    std::uint32_t symbol_count { };
    std::uint16_t optional_header { };
    if (!read_at(bytes, 0U, machine) || !read_at(bytes, 2U, section_count)
        || !read_at(bytes, 8U, symbol_table) || !read_at(bytes, 12U, symbol_count)
        || !read_at(bytes, 16U, optional_header) || machine != machine_amd64
        || optional_header != 0U || section_count == 0U || section_count >= shn_loreserve
        || symbol_count == 0U) {
        return false;
    }
    const std::uint64_t strings = std::uint64_t { symbol_table } + std::uint64_t { symbol_count } * 18U;
    std::uint32_t strings_size { };
    if (!read_at(bytes, strings, strings_size) || strings_size < 4U
        || bytes.size() - strings < strings_size) {
        return false;
    }
    const auto long_name = [&](const std::uint64_t offset) -> std::optional<std::string_view> {
        if (offset < 4U || offset >= strings_size) {
            return std::nullopt;
        }
        const auto* const begin = reinterpret_cast<const char*>(bytes.data() + strings);
        const auto* const end = static_cast<const char*>(
            std::memchr(begin + offset, '\0', strings_size - offset));
        if (end == nullptr) {
            return std::nullopt;
        }
        return std::string_view { begin + offset, static_cast<std::size_t>(end - (begin + offset)) };
    };
    const auto short_name = [&](const std::uint64_t at) {
        const auto* const text = reinterpret_cast<const char*>(bytes.data() + at);
        std::size_t length = 0U;
        while (length < 8U && text[length] != '\0') {
            ++length;
        }
        return std::string_view { text, length };
    };
    // Sections are numbered from 1; index 0 stands for "undefined".
    parsed.sections.resize(std::size_t { section_count } + 1U);
    struct Relocations {
        std::uint32_t at { };
        std::uint16_t count { };
    };
    std::vector<Relocations> relocations(parsed.sections.size());
    for (std::uint16_t number = 1U; number <= section_count; ++number) {
        const std::uint64_t at = 20U + std::uint64_t { number - 1U } * 40U;
        std::uint32_t size { };
        std::uint32_t data { };
        std::uint32_t characteristics { };
        if (at + 40U > bytes.size() || !read_at(bytes, at + 16U, size)
            || !read_at(bytes, at + 20U, data) || !read_at(bytes, at + 24U, relocations[number].at)
            || !read_at(bytes, at + 32U, relocations[number].count)
            || !read_at(bytes, at + 36U, characteristics)) {
            return false;
        }
        auto name = short_name(at);
        if (name.starts_with('/')) {
            std::uint64_t offset { };
            for (const char digit : name.substr(1U)) {
                if (digit < '0' || digit > '9') {
                    return false;
                }
                offset = offset * 10U + static_cast<unsigned>(digit - '0');
            }
            const auto text = long_name(offset);
            if (!text) {
                return false;
            }
            name = *text;
        }
        auto& section = parsed.sections[number];
        const bool uninitialized = (characteristics & scn_cnt_uninitialized_data) != 0U;
        section.type = uninitialized ? sht_nobits : sht_progbits;
        section.size = size;
        section.offset = data;
        const auto alignment = (characteristics >> 20U) & 15U;
        section.alignment = alignment == 0U ? 16U : std::uint64_t { 1 } << (alignment - 1U);
        if (section.alignment > 4096U) {
            return false;
        }
        if (!uninitialized && (data > bytes.size() || bytes.size() - data < size)) {
            return false;
        }
        if ((characteristics & (scn_lnk_info | scn_lnk_remove | scn_mem_discardable)) != 0U) {
            continue;
        }
        // Thread-local data needs more than this linker does; relocation
        // counts past 65535 are not read here.
        if (name.starts_with(".tls") || (characteristics & scn_lnk_nreloc_ovfl) != 0U) {
            return false;
        }
        section.region = (characteristics & scn_mem_execute) != 0U ? Region::code
            : (characteristics & scn_mem_write) != 0U              ? Region::writable
                                                                   : Region::constant;
        section.unwind_table = name == ".pdata";
        if (uninitialized && section.region != Region::writable) {
            return false;
        }
    }
    parsed.symbols.resize(symbol_count);
    for (std::uint32_t index = 0U; index < symbol_count;) {
        const std::uint64_t at = symbol_table + std::uint64_t { index } * 18U;
        std::uint32_t zeroes { };
        std::uint32_t value { };
        std::int16_t section { };
        std::uint8_t storage { };
        std::uint8_t auxiliary { };
        if (!read_at(bytes, at, zeroes) || !read_at(bytes, at + 8U, value)
            || !read_at(bytes, at + 12U, section) || !read_at(bytes, at + 16U, storage)
            || !read_at(bytes, at + 17U, auxiliary)) {
            return false;
        }
        auto& symbol = parsed.symbols[index];
        if (zeroes == 0U) {
            std::uint32_t offset { };
            static_cast<void>(read_at(bytes, at + 4U, offset));
            const auto text = long_name(offset);
            if (!text) {
                return false;
            }
            symbol.name = *text;
        } else {
            symbol.name = short_name(at);
        }
        symbol.value = value;
        if (storage == class_weak_external
            || (storage == class_external && section == 0 && value != 0U)) {
            // (Weak externals; common symbols.)
            return false;
        }
        symbol.binding = storage == class_external ? 1U : stb_local;
        if (section > 0) {
            if (static_cast<std::uint32_t>(section) > section_count) {
                return false;
            }
            symbol.section = static_cast<std::uint16_t>(section);
        } else if (section == 0) {
            symbol.section = shn_undef;
        } else {
            // IMAGE_SYM_ABSOLUTE, IMAGE_SYM_DEBUG.
            symbol.section = shn_abs;
            if (section != -1) {
                symbol.value = 0U;
            }
        }
        // Auxiliary records keep their indices (relocations count them).
        index += 1U + auxiliary;
    }
    for (std::uint16_t number = 1U; number <= section_count; ++number) {
        const auto& section = parsed.sections[number];
        if (section.region == Region::none) {
            continue;
        }
        for (std::uint16_t entry = 0U; entry < relocations[number].count; ++entry) {
            const std::uint64_t at = relocations[number].at + std::uint64_t { entry } * 10U;
            std::uint32_t address { };
            std::uint32_t symbol { };
            std::uint16_t type { };
            if (!read_at(bytes, at, address) || !read_at(bytes, at + 4U, symbol)
                || !read_at(bytes, at + 8U, type) || symbol >= symbol_count) {
                return false;
            }
            Object::Relocation relocation;
            relocation.section = number;
            relocation.offset = address;
            relocation.symbol = symbol;
            const auto field = section.offset + address;
            if (type == rel_absolute) {
                relocation.type = r_x86_64_none;
            } else if (type == rel_addr64) {
                std::int64_t addend { };
                if (address + 8ULL > section.size || !read_at(bytes, field, addend)) {
                    return false;
                }
                relocation.type = r_x86_64_64;
                relocation.addend = addend;
            } else if (type == rel_addr32nb) {
                std::uint32_t addend { };
                if (address + 4ULL > section.size || !read_at(bytes, field, addend)) {
                    return false;
                }
                relocation.type = r_image_relative32;
                relocation.addend = addend;
            } else if (type == rel_addr32 || (type >= rel_rel32 && type <= rel_rel32_5)) {
                std::int32_t addend { };
                if (address + 4ULL > section.size || !read_at(bytes, field, addend)) {
                    return false;
                }
                if (type == rel_addr32) {
                    relocation.type = r_x86_64_32;
                    relocation.addend = static_cast<std::uint32_t>(addend);
                } else {
                    // S + A - (P + 4 + n): ELF's S + A' - P with
                    // A' = A - 4 - n.
                    relocation.type = r_x86_64_pc32;
                    relocation.addend = std::int64_t { addend } - 4
                        - static_cast<std::int64_t>(type - rel_rel32);
                }
            } else {
                // (Section-relative forms.)
                return false;
            }
            parsed.relocations.push_back(relocation);
        }
    }
    return true;
}

} // namespace

bool CachedObjectLinker::add(const std::span<const std::byte> object)
{
    auto parsed = std::make_unique<Object>();
    parsed->bytes.assign(object.begin(), object.end());
    const auto& bytes = parsed->bytes;
    const bool elf = bytes.size() >= 4U && bytes[0] == std::byte { 0x7f }
        && bytes[1] == std::byte { 'E' } && bytes[2] == std::byte { 'L' }
        && bytes[3] == std::byte { 'F' };
    if (!(elf ? parse_elf(*parsed) : parse_coff(*parsed))) {
        return false;
    }
    // Loaded sections stay within the limit; a defined symbol lies within
    // its loaded section.
    for (const auto& section : parsed->sections) {
        if (section.region != Region::none && section.size > section_limit) {
            return false;
        }
    }
    for (const auto& symbol : parsed->symbols) {
        if (symbol.section == shn_undef || symbol.section == shn_abs) {
            continue;
        }
        if (symbol.section >= parsed->sections.size()) {
            return false;
        }
        const auto& section = parsed->sections[symbol.section];
        if (section.region != Region::none && symbol.value > section.size) {
            return false;
        }
    }
    objects_.push_back(std::move(parsed));
    return true;
}

bool CachedObjectLinker::link()
{
    if (mapping_ != nullptr) {
        return false;
    }
    // Global definitions, across the objects: the first strong one, else
    // the first weak one.
    struct Definition {
        std::size_t object { };
        std::uint32_t symbol { };
    };
    std::unordered_map<std::string_view, Definition> globals;
    for (std::size_t object = 0U; object < objects_.size(); ++object) {
        const auto& symbols = objects_[object]->symbols;
        for (std::uint32_t index = 1U; index < symbols.size(); ++index) {
            const auto& symbol = symbols[index];
            if (symbol.binding != stb_local && symbol.section != shn_undef
                && !symbol.name.empty()) {
                const auto [found, added]
                    = globals.try_emplace(symbol.name, Definition { object, index });
                if (!added && symbol.binding == stb_global
                    && objects_[found->second.object]->symbols[found->second.symbol].binding
                        == stb_weak) {
                    found->second = Definition { object, index };
                }
            }
        }
    }
    // A relocation's target: a symbol defined in an object (by object and
    // symbol), an import or an absolute value.
    struct Target {
        std::size_t object { };
        std::uint32_t symbol { };
        const void* import { };
        bool is_import { };
    };
    const auto resolve = [&](const std::size_t object, const std::uint32_t index)
        -> std::optional<Target> {
        const auto& symbol = objects_[object]->symbols[index];
        if (symbol.section != shn_undef) {
            return Target { object, index, nullptr, false };
        }
        if (const auto found = globals.find(symbol.name); found != globals.end()) {
            return Target { found->second.object, found->second.symbol, nullptr, false };
        }
        if (const auto found = imports_.find(std::string { symbol.name });
            found != imports_.end() && found->second != nullptr) {
            return Target { 0U, 0U, found->second, true };
        }
        return std::nullopt;
    };
    // Calls of imports go through stubs (the imports may lie beyond 2 GiB);
    // GOT-relative loads get a slot per target.
    std::map<const void*, std::uint32_t> stubs;
    std::map<std::tuple<bool, std::uintptr_t, std::size_t, std::uint32_t>, std::uint32_t> slots;
    std::vector<std::tuple<bool, std::uintptr_t, std::size_t, std::uint32_t>> slot_targets;
    std::vector<std::vector<Target>> targets(objects_.size());
    for (std::size_t object = 0U; object < objects_.size(); ++object) {
        for (const auto& relocation : objects_[object]->relocations) {
            if (relocation.type == r_x86_64_none) {
                targets[object].emplace_back();
                continue;
            }
            const auto target = resolve(object, relocation.symbol);
            if (!target) {
                return false;
            }
            targets[object].push_back(*target);
            if (target->is_import
                && (relocation.type == r_x86_64_plt32 || relocation.type == r_x86_64_pc32)) {
                stubs.try_emplace(target->import, static_cast<std::uint32_t>(stubs.size()));
            }
            if (is_got_relocation(relocation.type)) {
                const auto key = std::tuple { target->is_import,
                    reinterpret_cast<std::uintptr_t>(target->import), target->object,
                    target->symbol };
                if (slots.try_emplace(key, static_cast<std::uint32_t>(slot_targets.size()))
                        .second) {
                    slot_targets.push_back(key);
                }
            }
        }
    }
    // Layout: code, then the stubs; constants, then the stubs' slots and the
    // GOT; writable data. Each region starts on a page.
    std::array<std::size_t, 4> region_size { };
    for (auto& object : objects_) {
        for (auto& section : object->sections) {
            if (section.region == Region::none) {
                continue;
            }
            auto& size = region_size[static_cast<std::size_t>(section.region)];
            size = align_up(size, section.alignment);
            section.at = size;
            size += section.size;
            if (size > image_limit) {
                return false;
            }
        }
    }
    constexpr std::size_t stub_size = 8U;
    auto& code_size = region_size[static_cast<std::size_t>(Region::code)];
    code_size = align_up(code_size, 16U);
    const auto stubs_at = code_size;
    code_size += stubs.size() * stub_size;
    auto& constant_size = region_size[static_cast<std::size_t>(Region::constant)];
    constant_size = align_up(constant_size, 8U);
    const auto stub_slots_at = constant_size;
    constant_size += stubs.size() * 8U;
    const auto got_at = constant_size;
    constant_size += slot_targets.size() * 8U;
    const auto page = page_size();
    std::array<std::size_t, 4> region_at { };
    std::size_t total = 0U;
    for (const auto region : { Region::code, Region::constant, Region::writable }) {
        region_at[static_cast<std::size_t>(region)] = total;
        total += align_up(region_size[static_cast<std::size_t>(region)], page);
    }
    if (total == 0U) {
        // Nothing to load (no objects, or none with code or data).
        mapping_ = std::make_unique<Mapping>();
        objects_.clear();
        return true;
    }
    if (total > image_limit) {
        return false;
    }
    auto mapping = std::make_unique<Mapping>();
    if (!mapping->allocate(total)) {
        return false;
    }
    auto* const base = mapping->base;
    const auto address_of_region = [&](const Region region) {
        return reinterpret_cast<std::uintptr_t>(base) + region_at[static_cast<std::size_t>(region)];
    };
    for (auto& object : objects_) {
        for (auto& section : object->sections) {
            if (section.region == Region::none) {
                continue;
            }
            section.at += address_of_region(section.region);
            if (section.type != sht_nobits && section.size != 0U) {
                std::memcpy(reinterpret_cast<void*>(section.at),
                    object->bytes.data() + section.offset, section.size);
            }
        }
    }
    const auto address_of = [&](const Target& target) -> std::optional<std::uintptr_t> {
        if (target.is_import) {
            return reinterpret_cast<std::uintptr_t>(target.import);
        }
        const auto& object = *objects_[target.object];
        const auto& symbol = object.symbols[target.symbol];
        if (symbol.section == shn_abs) {
            return static_cast<std::uintptr_t>(symbol.value);
        }
        if (symbol.section >= object.sections.size()) {
            return std::nullopt;
        }
        const auto& section = object.sections[symbol.section];
        if (section.region == Region::none) {
            return std::nullopt;
        }
        return section.at + static_cast<std::uintptr_t>(symbol.value);
    };
    const auto stub_address = [&](const void* const import) {
        return address_of_region(Region::code) + stubs_at + stubs.at(import) * stub_size;
    };
    // Stubs: jmp *slot(%rip), int3 padding.
    for (const auto& [import, index] : stubs) {
        const auto stub = address_of_region(Region::code) + stubs_at + index * stub_size;
        const auto slot = address_of_region(Region::constant) + stub_slots_at + index * 8U;
        const auto value = reinterpret_cast<std::uint64_t>(import);
        std::memcpy(reinterpret_cast<void*>(slot), &value, sizeof value);
        const auto displacement = static_cast<std::int64_t>(slot)
            - static_cast<std::int64_t>(stub + 6U);
        if (displacement < std::numeric_limits<std::int32_t>::min()
            || displacement > std::numeric_limits<std::int32_t>::max()) {
            return false;
        }
        const auto relative = static_cast<std::int32_t>(displacement);
        std::array<unsigned char, stub_size> code { 0xffU, 0x25U, 0U, 0U, 0U, 0U, 0xccU, 0xccU };
        std::memcpy(code.data() + 2U, &relative, sizeof relative);
        std::memcpy(reinterpret_cast<void*>(stub), code.data(), code.size());
    }
    for (std::size_t index = 0U; index < slot_targets.size(); ++index) {
        const auto& [is_import, import, object, symbol] = slot_targets[index];
        const auto value = address_of(Target { object, symbol,
            reinterpret_cast<const void*>(import), is_import });
        if (!value) {
            return false;
        }
        const std::uint64_t word = *value;
        std::memcpy(reinterpret_cast<void*>(
                        address_of_region(Region::constant) + got_at + index * 8U),
            &word, sizeof word);
    }
    for (std::size_t object_index = 0U; object_index < objects_.size(); ++object_index) {
        const auto& object = *objects_[object_index];
        for (std::size_t index = 0U; index < object.relocations.size(); ++index) {
            const auto& relocation = object.relocations[index];
            if (relocation.type == r_x86_64_none) {
                continue;
            }
            const auto& section = object.sections[relocation.section];
            const auto& target = targets[object_index][index];
            const std::size_t width = relocation.type == r_x86_64_64
                    || relocation.type == r_x86_64_pc64
                ? 8U
                : 4U;
            if (relocation.offset > section.size || section.size - relocation.offset < width) {
                return false;
            }
            const auto place = section.at + static_cast<std::uintptr_t>(relocation.offset);
            auto symbol = address_of(target);
            if (!symbol) {
                return false;
            }
            const auto addend = relocation.addend;
            std::int64_t value { };
            switch (relocation.type) {
            case r_x86_64_64:
            case r_x86_64_32:
            case r_x86_64_32s:
                value = static_cast<std::int64_t>(*symbol) + addend;
                break;
            case r_image_relative32:
                value = static_cast<std::int64_t>(*symbol) + addend
                    - static_cast<std::int64_t>(reinterpret_cast<std::uintptr_t>(base));
                break;
            case r_x86_64_pc32:
            case r_x86_64_plt32:
            case r_x86_64_pc64: {
                const auto to = target.is_import && relocation.type != r_x86_64_pc64
                    ? stub_address(target.import)
                    : *symbol;
                value = static_cast<std::int64_t>(to) + addend
                    - static_cast<std::int64_t>(place);
                break;
            }
            case r_x86_64_gotpcrel:
            case r_x86_64_gotpcrelx:
            case r_x86_64_rex_gotpcrelx: {
                const auto slot = slots.at(std::tuple { target.is_import,
                    reinterpret_cast<std::uintptr_t>(target.import), target.object,
                    target.symbol });
                const auto got = address_of_region(Region::constant) + got_at + slot * 8U;
                value = static_cast<std::int64_t>(got) + addend
                    - static_cast<std::int64_t>(place);
                break;
            }
            default:
                return false;
            }
            if (width == 8U) {
                std::memcpy(reinterpret_cast<void*>(place), &value, sizeof value);
                continue;
            }
            if (relocation.type == r_x86_64_32 || relocation.type == r_image_relative32) {
                if (value < 0 || value > std::numeric_limits<std::uint32_t>::max()) {
                    return false;
                }
                const auto word = static_cast<std::uint32_t>(value);
                std::memcpy(reinterpret_cast<void*>(place), &word, sizeof word);
                continue;
            }
            if (value < std::numeric_limits<std::int32_t>::min()
                || value > std::numeric_limits<std::int32_t>::max()) {
                return false;
            }
            const auto word = static_cast<std::int32_t>(value);
            std::memcpy(reinterpret_cast<void*>(place), &word, sizeof word);
        }
    }
    for (const auto region : { Region::code, Region::constant }) {
        if (!mapping->protect(region_at[static_cast<std::size_t>(region)],
                align_up(region_size[static_cast<std::size_t>(region)], page), region)) {
            return false;
        }
    }
    // The unwind tables (.pdata), relative to the mapping's start, as the
    // generator's own loader registers them (WindowsUnwindMemoryManager):
    // without them nothing can walk through the code's frames. COFF code
    // linked elsewhere (the linker's tests) runs without.
    for (const auto& object : objects_) {
        for (const auto& section : object->sections) {
            if (!section.unwind_table || section.region == Region::none) {
                continue;
            }
            // RUNTIME_FUNCTION: begin, end and unwind-data offsets.
            constexpr std::size_t entry_size = 12U;
            if (section.size % entry_size != 0U) {
                return false;
            }
#if defined(_WIN32)
            const auto count = static_cast<DWORD>(section.size / entry_size);
            if (count == 0U) {
                continue;
            }
            auto* const functions = reinterpret_cast<RUNTIME_FUNCTION*>(section.at);
            if (!RtlAddFunctionTable(functions, count,
                    static_cast<DWORD64>(reinterpret_cast<std::uintptr_t>(base)))) {
                return false;
            }
            mapping->unwind_tables.push_back(functions);
#endif
        }
    }
    for (const auto& [name, definition] : globals) {
        const auto& symbol = objects_[definition.object]->symbols[definition.symbol];
        if (symbol.type == stt_section) {
            continue;
        }
        if (const auto address = address_of(Target { definition.object, definition.symbol,
                nullptr, false })) {
            defined_.emplace(std::string { name }, reinterpret_cast<const void*>(*address));
        }
    }
    mapping_ = std::move(mapping);
    // The objects' bytes are no longer needed.
    objects_.clear();
    return true;
}

const void* CachedObjectLinker::find(const std::string_view symbol) const
{
    const auto found = defined_.find(std::string { symbol });
    return found != defined_.end() ? found->second : nullptr;
}

} // namespace fsim::compiler
