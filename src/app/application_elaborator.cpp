// SPDX-License-Identifier: Apache-2.0
#include "application_elaborator.hpp"

#include "fsim/platform/dynamic_library.hpp"

#include <stdexcept>
#include <string>

#if !defined(FSIM_ELABORATOR_MODULE)
#error "FSIM_ELABORATOR_MODULE names the elaborator library"
#endif

namespace fsim::app {

const elaboration::ElaboratorEntriesV1& elaborator()
{
    static const elaboration::ElaboratorEntriesV1* const entries = [] {
        static constexpr char anchor { };
        std::string error;
        auto* const symbol = platform::DynamicLibrary::open_beside(
            &anchor, FSIM_ELABORATOR_MODULE, "fsim_elaborator_entries_v1", error);
        if (symbol == nullptr) {
            throw std::runtime_error { "cannot load the elaborator: " + error };
        }
        // The loader's symbol address is the entry's (dlsym/GetProcAddress).
        const auto entry = reinterpret_cast<decltype(&fsim_elaborator_entries_v1)>(symbol);
        return entry();
    }();
    return *entries;
}

} // namespace fsim::app
