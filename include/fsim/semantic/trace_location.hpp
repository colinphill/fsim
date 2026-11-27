// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/model.hpp"
#include "fsim/support/trace.hpp"

#include <string>

namespace fsim::semantic {

/// The trace location of a source span (its logical file name and first
/// position); none for an unknown span. The view lives as long as `model`.
[[nodiscard]] inline support::TraceLocation trace_location(
    const Model& model, const SourceSpanId id) noexcept
{
    const auto* const span = find_source_span(model, id);
    return span == nullptr
        ? support::TraceLocation { }
        : support::TraceLocation { span->logical_name, span->begin.line,
              span->begin.column };
}

/// `path:line:column` of a source span for a trace message; `?` for an
/// unknown span.
[[nodiscard]] inline std::string trace_source_text(
    const Model& model, const SourceSpanId id)
{
    const auto location = trace_location(model, id);
    if (location.path.empty()) {
        return "?";
    }
    return std::string { location.path } + ':' + std::to_string(location.line)
        + ':' + std::to_string(location.column);
}

} // namespace fsim::semantic
