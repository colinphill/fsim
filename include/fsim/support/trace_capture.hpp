// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>

namespace fsim::support {

/// Holds the FSIM_TRACE records written while it lives, from every thread:
/// for a compile attempt whose result may be discarded (REPLAN R2: the
/// narrowed-environment compile, rerun on the whole workspace when it
/// fails, and run beside it in verify mode). commit() writes them where
/// records go; destruction without commit() drops them. One at a time.
class TraceCapture final {
public:
    TraceCapture();
    ~TraceCapture();
    TraceCapture(const TraceCapture&) = delete;
    TraceCapture& operator=(const TraceCapture&) = delete;

    void commit();

private:
    bool active_ { true };
};

} // namespace fsim::support
