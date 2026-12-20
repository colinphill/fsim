// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/trace.hpp"
#include "fsim/support/trace_capture.hpp"

#include "fsim/support/environment.hpp"
#include "fsim/support/native_filesystem.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace fsim::support {

namespace {

[[nodiscard]] std::string_view trimmed(std::string_view text) noexcept
{
    constexpr std::string_view blanks { " \t\r\n" };
    const auto first = text.find_first_not_of(blanks);
    if (first == std::string_view::npos) {
        return { };
    }
    const auto last = text.find_last_not_of(blanks);
    return text.substr(first, last - first + 1U);
}

[[nodiscard]] std::uint64_t every_channel() noexcept
{
    std::uint64_t mask { };
    for (const auto& info : trace_channels) {
        mask |= trace_detail::bit(info.channel);
    }
    return mask;
}

/// Where the records go: FSIM_TRACE_FILE (appended), else stderr. Opened on
/// the first record; one mutex keeps each line whole across threads.
class TraceSink final {
public:
    void write(const std::string& line)
    {
        const std::scoped_lock lock { mutex_ };
        if (capturing_) {
            captured_ += line;
            return;
        }
        emit(line);
    }

    void begin_capture()
    {
        const std::scoped_lock lock { mutex_ };
        capturing_ = true;
        captured_.clear();
    }

    void end_capture(const bool write)
    {
        const std::scoped_lock lock { mutex_ };
        capturing_ = false;
        if (write && !captured_.empty()) {
            emit(captured_);
        }
        captured_.clear();
    }

private:
    void emit(const std::string& line)
    {
        if (!opened_) {
            open();
        }
        if (file_.is_open()) {
            file_.write(line.data(), static_cast<std::streamsize>(line.size()));
            file_.flush();
            return;
        }
        std::fwrite(line.data(), 1U, line.size(), stderr);
        std::fflush(stderr);
    }

    void open()
    {
        opened_ = true;
        const auto path = environment_variable("FSIM_TRACE_FILE");
        if (!path || path->empty()) {
            return;
        }
        file_ = native_fs::open_ofstream(
            std::filesystem::path { *path }, std::ios::out | std::ios::app);
        if (!file_.is_open()) {
            std::fprintf(stderr,
                "fsim-trace: cannot open FSIM_TRACE_FILE '%s'; "
                "trace records go to stderr\n",
                path->c_str());
        }
    }

    std::mutex mutex_;
    std::ofstream file_;
    bool opened_ { };
    bool capturing_ { };
    std::string captured_;
};

[[nodiscard]] TraceSink& sink()
{
    static TraceSink instance;
    return instance;
}

} // namespace

TraceSelection parse_trace_selection(const std::string_view text)
{
    TraceSelection selection;
    std::size_t start { };
    while (start <= text.size()) {
        const auto comma = text.find(',', start);
        const auto end = comma == std::string_view::npos ? text.size() : comma;
        const auto item = trimmed(text.substr(start, end - start));
        start = end + 1U;
        if (item.empty()) {
            continue;
        }
        if (item == "all") {
            selection.mask |= every_channel();
            continue;
        }
        bool known { };
        // Configuration parsing: the table is a handful of rows.
        for (const auto& info : trace_channels) {
            if (info.name == item) {
                selection.mask |= trace_detail::bit(info.channel);
                known = true;
                break;
            }
        }
        if (!known) {
            selection.unknown.emplace_back(item);
        }
    }
    return selection;
}

std::string trace_selection_warning(const TraceSelection& selection)
{
    if (selection.unknown.empty()) {
        return { };
    }
    std::string text { "fsim-trace: warning: FSIM_TRACE names no channel " };
    for (std::size_t index { }; index < selection.unknown.size(); ++index) {
        text += (index == 0U ? "'" : ", '") + selection.unknown[index] + "'";
    }
    text += " (ignored); valid names: all";
    for (const auto& info : trace_channels) {
        text += ", ";
        text += info.name;
    }
    text += '\n';
    return text;
}

std::string_view trace_channel_name(const TraceChannel channel) noexcept
{
    const auto index = static_cast<std::size_t>(channel);
    return index < trace_channels.size() ? trace_channels[index].name
                                         : std::string_view { "?" };
}

std::uint64_t trace_detail::configured_mask() noexcept
{
    static const std::uint64_t configured = [] {
        try {
            const auto value = environment_variable("FSIM_TRACE");
            if (!value) {
                return std::uint64_t { };
            }
            const auto selection = parse_trace_selection(*value);
            if (const auto warning = trace_selection_warning(selection);
                !warning.empty()) {
                std::fwrite(warning.data(), 1U, warning.size(), stderr);
                std::fflush(stderr);
            }
            return selection.mask;
        } catch (...) {
            return std::uint64_t { };
        }
    }();
    return configured;
}

void trace(const TraceChannel channel, const TraceLocation& location,
    const std::string_view message)
{
    if (!trace_enabled(channel)) {
        return;
    }
    std::string line { "fsim-trace " };
    line.reserve(line.size() + 32U + location.path.size() + message.size());
    line += trace_channel_name(channel);
    if (!location.path.empty()) {
        line += ' ';
        line += location.path;
        line += ':';
        line += std::to_string(location.line);
        line += ':';
        line += std::to_string(location.column);
    }
    line += ": ";
    for (const char c : message) {
        line += c == '\n' || c == '\r' ? ' ' : c;
    }
    line += '\n';
    sink().write(line);
}

TraceCapture::TraceCapture()
{
    sink().begin_capture();
}

TraceCapture::~TraceCapture()
{
    if (active_) {
        sink().end_capture(false);
    }
}

void TraceCapture::commit()
{
    if (active_) {
        active_ = false;
        sink().end_capture(true);
    }
}

void trace(const TraceChannel channel, const std::string_view message)
{
    trace(channel, TraceLocation { }, message);
}

void append_lookup_mismatch_log(const char* const site) noexcept
{
    try {
        const auto log = environment_variable("FSIM_VERIFY_MISMATCH_LOG");
        if (!log || log->empty()) {
            return;
        }
        auto out = native_fs::open_ofstream(
            std::filesystem::path { *log }, std::ios::app);
        if (!out) {
            return;
        }
        out << site << '\t';
#if defined(__linux__)
        if (auto command = native_fs::open_ifstream(
                std::filesystem::path { "/proc/self/cmdline" },
                std::ios::in | std::ios::binary)) {
            for (char c { }; command.get(c);) {
                out.put(c == '\0' ? ' ' : c);
            }
        }
#endif
        out << '\n';
    } catch (...) {
        // The log is a sweep aid; verify mode reported the mismatch already.
    }
}

} // namespace fsim::support
