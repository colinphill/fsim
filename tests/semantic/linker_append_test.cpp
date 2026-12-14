// SPDX-License-Identifier: Apache-2.0
// The linker's hosted table append (analysis plan C2, audit R12-3): every
// case gives the destination's records followed by the source's, in order,
// with their contents intact, whichever buffer ends up holding them.
#include "../../src/semantic/compiled_design_linker_append.hpp"

#include <cassert>
#include <string>
#include <utility>
#include <vector>

namespace {

using fsim::semantic::linker_detail::append_records_hosted;

// A record that owns heap text (longer than any small-string buffer), so a
// record moved onto itself or left moved-from shows up as lost text.
struct Record {
    std::string text;
};

[[nodiscard]] Record record(const char prefix, const int index)
{
    return { std::string(40U, prefix) + std::to_string(index) };
}

[[nodiscard]] std::vector<Record> records(
    const char prefix, const int count, const std::size_t capacity)
{
    std::vector<Record> result;
    result.reserve(capacity);
    for (int index = 0; index < count; ++index) {
        result.push_back(record(prefix, index));
    }
    return result;
}

void check(const std::vector<Record>& linked, const int destination_count,
    const int source_count)
{
    assert(linked.size()
        == static_cast<std::size_t>(destination_count + source_count));
    for (int index = 0; index < destination_count; ++index) {
        assert(linked[static_cast<std::size_t>(index)].text
            == record('d', index).text);
    }
    for (int index = 0; index < source_count; ++index) {
        assert(linked[static_cast<std::size_t>(destination_count + index)].text
            == record('s', index).text);
    }
}

void run_case(const int destination_count, const std::size_t destination_capacity,
    const int source_count, const std::size_t source_capacity,
    const bool expect_hosted)
{
    auto destination = records('d', destination_count, destination_capacity);
    auto source = records('s', source_count, source_capacity);
    const auto* const source_buffer = source.data();
    append_records_hosted(destination, source);
    check(destination, destination_count, source_count);
    if (expect_hosted) {
        // The source's buffer now holds the linked table.
        assert(destination.data() == source_buffer);
        assert(source.empty());
    }
}

} // namespace

int main()
{
    // Empty destination, source with room: the source's buffer is adopted
    // without moving a record (the shift by zero once emptied every string).
    run_case(0, 0, 5, 8, true);
    // Fewer records in front than in the source, and more.
    run_case(3, 3, 5, 16, true);
    run_case(7, 7, 2, 16, true);
    // Source exactly full after taking the destination's records.
    run_case(4, 4, 4, 8, true);
    // Source short of room by one record: a plain append.
    run_case(4, 4, 4, 7, false);
    // Destination already has room: a plain append, never hosted.
    run_case(3, 16, 5, 64, false);
    // Empty source.
    run_case(5, 5, 0, 32, false);
    run_case(0, 0, 0, 0, false);
    // A record type without a default constructor always appends plainly.
    {
        struct Fixed {
            explicit Fixed(std::string value) : text(std::move(value)) { }
            std::string text;
        };
        std::vector<Fixed> destination;
        destination.emplace_back(std::string(40U, 'a'));
        std::vector<Fixed> source;
        source.reserve(8);
        source.emplace_back(std::string(40U, 'b'));
        append_records_hosted(destination, source);
        assert(destination.size() == 2U);
        assert(destination[0].text == std::string(40U, 'a'));
        assert(destination[1].text == std::string(40U, 'b'));
    }
    return 0;
}
