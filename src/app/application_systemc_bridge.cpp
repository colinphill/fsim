// SPDX-License-Identifier: Apache-2.0
#include "application_systemc_bridge.hpp"

#include "fsim/platform/dynamic_library.hpp"

#include <stdexcept>
#include <string>

#if !defined(FSIM_SYSTEMC_MODULE)
#error "FSIM_SYSTEMC_MODULE names the SystemC bridge library"
#endif

namespace fsim::app {

const systemc::SystemCEntriesV1& systemc_bridge()
{
    static const systemc::SystemCEntriesV1* const entries = [] {
        static constexpr char anchor { };
        std::string error;
        // Global, as when every command linked it: SystemC plug-ins loaded
        // later resolve against the one Accellera runtime it brings.
        auto* const symbol = platform::DynamicLibrary::open_beside(
            &anchor, FSIM_SYSTEMC_MODULE, "fsim_systemc_entries_v1", error, true);
        if (symbol == nullptr) {
            throw std::runtime_error { "cannot load the SystemC bridge: " + error };
        }
        // The loader's symbol address is the entry's (dlsym/GetProcAddress).
        const auto entry = reinterpret_cast<decltype(&fsim_systemc_entries_v1)>(symbol);
        return entry();
    }();
    return *entries;
}

} // namespace fsim::app
