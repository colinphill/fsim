// SPDX-License-Identifier: Apache-2.0
#include "static_kernel_sva_symbols.hpp"

#include "static_kernel_warm_manifest.hpp"

#include <llvm/ADT/ArrayRef.h>
#include <llvm/Object/ObjectFile.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBufferRef.h>
#include <llvm/Support/xxhash.h>

#include <algorithm>
#include <string_view>
#include <unordered_set>

namespace fsim::compiler {
namespace {

constexpr std::string_view automaton_prefix = "fsim_sk_sva_";
constexpr std::size_t automaton_digits = 32U;

[[nodiscard]] bool is_automaton_name(const std::string_view name)
{
    return name.size() == automaton_prefix.size() + automaton_digits
        && name.starts_with(automaton_prefix)
        && std::ranges::all_of(name.substr(automaton_prefix.size()), [](const char digit) {
               return (digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f');
           });
}

} // namespace

std::string sva_automaton_symbol(const runtime::simir::static_kernel_detail::SvaNativePlan& plan)
{
    // (append_sva_plan is the warm manifest's: its check digests the plans
    // as the template key does.)
    std::string text;
    warm_manifest::append_sva_plan(text, plan, false);
    text.push_back(warm_manifest::sva_check_enabled() ? '1' : '0');
    text.push_back(warm_manifest::sva_verify_enabled() ? '1' : '0');
    const auto hash = llvm::xxh3_128bits(llvm::ArrayRef {
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size() });
    static constexpr char digits[] = "0123456789abcdef";
    std::string name { automaton_prefix };
    for (const auto half : { hash.high64, hash.low64 }) {
        for (std::size_t nibble = 0U; nibble < 16U; ++nibble) {
            name.push_back(digits[(half >> (60U - 4U * nibble)) & 15U]);
        }
    }
    return name;
}

std::vector<std::string> sva_automata_called(
    const llvm::MemoryBufferRef object, const char global_prefix)
{
    std::vector<std::string> called;
    auto file = llvm::object::ObjectFile::createObjectFile(object);
    if (!file) {
        llvm::consumeError(file.takeError());
        return called;
    }
    std::unordered_set<std::string_view> seen;
    for (const auto& symbol : (*file)->symbols()) {
        auto flags = symbol.getFlags();
        if (!flags) {
            llvm::consumeError(flags.takeError());
            continue;
        }
        if ((*flags & llvm::object::SymbolRef::SF_Undefined) == 0U) {
            continue;
        }
        auto name = symbol.getName();
        if (!name) {
            llvm::consumeError(name.takeError());
            continue;
        }
        std::string_view text { name->data(), name->size() };
        if (global_prefix != '\0' && text.starts_with(global_prefix)) {
            text.remove_prefix(1U);
        }
        if (is_automaton_name(text) && seen.insert(text).second) {
            called.emplace_back(text);
        }
    }
    return called;
}

} // namespace fsim::compiler
