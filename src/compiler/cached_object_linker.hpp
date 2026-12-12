// SPDX-License-Identifier: Apache-2.0
// Links the native objects the static-kernel code generator cached into this
// process without the generator (Q-C2-7: a run that only restores cached
// code does not load LLVM). x86-64 ELF or COFF relocatable objects; anything else
// is refused, and the caller restores through the generator instead.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fsim::compiler {

class CachedObjectLinker final {
public:
    /// `imports`: the symbols the objects may name but not define.
    explicit CachedObjectLinker(
        std::unordered_map<std::string, const void*> imports);
    ~CachedObjectLinker();
    CachedObjectLinker(const CachedObjectLinker&) = delete;
    CachedObjectLinker& operator=(const CachedObjectLinker&) = delete;

    /// Adds an object (copied); false when its form is not one this linker
    /// handles.
    [[nodiscard]] bool add(std::span<const std::byte> object);
    /// Lays the objects out in executable memory and applies their
    /// relocations; false when a symbol is unresolved or a relocation is
    /// not one this linker handles (nothing is then usable).
    [[nodiscard]] bool link();
    /// A linked object's defined global symbol, or null.
    [[nodiscard]] const void* find(std::string_view symbol) const;

    /// An object as the linker reads it (ELF or COFF, in ELF terms).
    struct Object;

private:
    struct Mapping;
    std::unordered_map<std::string, const void*> imports_;
    std::vector<std::unique_ptr<Object>> objects_;
    std::unordered_map<std::string, const void*> defined_;
    std::unique_ptr<Mapping> mapping_;
};

} // namespace fsim::compiler
