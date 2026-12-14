// SPDX-License-Identifier: Apache-2.0
#include "fsim/frontend/coverage_cross_inventory.hpp"

#include "fsim/frontend/coverage_identity.hpp"
#include "fsim/frontend/coverage_limits.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::frontend {
namespace {

struct FactorBin {
    std::string operand;
    const SystemVerilogCoverageBin* bin { };
    std::string identity;
    bool excluded { };
    // An automatic bin's values (19.5.3): from its first value to the next
    // automatic bin's first value, exclusive; none for the last.
    std::optional<std::int64_t> automatic_low;
    std::optional<std::int64_t> automatic_next;
};

std::optional<std::int64_t> scalar_number(std::string spelling)
{
    spelling.erase(
        std::remove(spelling.begin(), spelling.end(), '_'), spelling.end());
    if (spelling.find('\'') != std::string::npos) return std::nullopt;
    std::int64_t value { };
    const auto parsed = std::from_chars(
        spelling.data(), spelling.data() + spelling.size(), value);
    return parsed.ec == std::errc { }
            && parsed.ptr == spelling.data() + spelling.size()
        ? std::optional<std::int64_t> { value }
        : std::nullopt;
}

using IntersectInterval = std::pair<std::int64_t, std::int64_t>;

// The value list of an `intersect` (`{v, [a:b], ...}`, 19.6.1.1) as closed
// intervals; none when an item is not an integer or a range of integers.
std::optional<std::vector<IntersectInterval>> intersect_intervals(
    const std::span<const Token> tokens)
{
    if (tokens.size() < 3U || tokens.front().kind != TokenKind::LeftBrace
        || tokens.back().kind != TokenKind::RightBrace)
        return std::nullopt;
    const auto items = tokens.subspan(1U, tokens.size() - 2U);
    std::vector<IntersectInterval> result;
    std::size_t begin { };
    int brackets { };
    for (std::size_t index = 0U; index <= items.size(); ++index) {
        const bool separator = index == items.size()
            || (items[index].kind == TokenKind::Comma && brackets == 0);
        if (!separator) {
            if (items[index].kind == TokenKind::LeftBracket) ++brackets;
            if (items[index].kind == TokenKind::RightBracket) --brackets;
            continue;
        }
        const auto item = items.subspan(begin, index - begin);
        begin = index + 1U;
        if (item.size() == 1U && item.front().kind == TokenKind::Number) {
            const auto value = scalar_number(item.front().text);
            if (!value) return std::nullopt;
            result.emplace_back(*value, *value);
            continue;
        }
        if (item.size() == 5U && item[0].kind == TokenKind::LeftBracket
            && item[1].kind == TokenKind::Number && item[2].kind == TokenKind::Colon
            && item[3].kind == TokenKind::Number
            && item[4].kind == TokenKind::RightBracket) {
            const auto left = scalar_number(item[1].text);
            const auto right = scalar_number(item[3].text);
            if (!left || !right) return std::nullopt;
            result.emplace_back(std::min(*left, *right), std::max(*left, *right));
            continue;
        }
        return std::nullopt;
    }
    if (result.empty()) return std::nullopt;
    return result;
}

bool bin_intersects(
    const FactorBin& factor,
    const std::span<const IntersectInterval> intervals)
{
    const auto& bin = *factor.bin;
    return std::ranges::any_of(intervals, [&](const IntersectInterval& selected) {
        const auto [selected_lower, selected_upper] = selected;
        if (factor.automatic_low) {
            return *factor.automatic_low <= selected_upper
                && (!factor.automatic_next || *factor.automatic_next > selected_lower);
        }
        return std::ranges::any_of(
            bin.values,
            [&](const SystemVerilogCoverageBinValue& value) {
                if (value.exact_value) {
                    return *value.exact_value >= selected_lower
                        && *value.exact_value <= selected_upper;
                }
                if (value.range_left && value.range_right) {
                    const auto lower = value.range_left_open
                        ? std::numeric_limits<std::int64_t>::min()
                        : std::min(*value.range_left, *value.range_right);
                    const auto upper = value.range_right_open
                        ? std::numeric_limits<std::int64_t>::max()
                        : std::max(*value.range_left, *value.range_right);
                    return lower <= selected_upper && upper >= selected_lower;
                }
                return false;
            });
    });
}

bool bin_intersects(
    const FactorBin& factor,
    const std::span<const Token> tokens)
{
    const auto intervals = intersect_intervals(tokens);
    return intervals && bin_intersects(factor, std::span<const IntersectInterval> { *intervals });
}

std::span<const Token> strip_parentheses(std::span<const Token> tokens)
{
    while (tokens.size() >= 2U
        && tokens.front().kind == TokenKind::LeftParen
        && tokens.back().kind == TokenKind::RightParen) {
        int depth { };
        bool complete { true };
        for (std::size_t index = 0U; index < tokens.size(); ++index) {
            if (tokens[index].kind == TokenKind::LeftParen) ++depth;
            if (tokens[index].kind == TokenKind::RightParen) --depth;
            if (depth == 0 && index + 1U != tokens.size()) {
                complete = false;
                break;
            }
        }
        if (!complete) break;
        tokens = tokens.subspan(1U, tokens.size() - 2U);
    }
    return tokens;
}

std::optional<std::size_t> top_level_operator(
    const std::span<const Token> tokens,
    const TokenKind kind)
{
    int depth { };
    for (std::size_t index = 0U; index < tokens.size(); ++index) {
        if (tokens[index].kind == TokenKind::LeftParen) ++depth;
        if (tokens[index].kind == TokenKind::RightParen) --depth;
        if (depth == 0 && tokens[index].kind == kind) return index;
    }
    return std::nullopt;
}

bool selection_matches(
    std::span<const Token> tokens,
    const SystemVerilogCoverageDeclaration& cross,
    const std::span<const FactorBin> tuple)
{
    tokens = strip_parentheses(tokens);
    if (tokens.empty()) return false;
    if (const auto operation = top_level_operator(tokens, TokenKind::OrOr)) {
        return selection_matches(tokens.first(*operation), cross, tuple)
            || selection_matches(tokens.subspan(*operation + 1U), cross, tuple);
    }
    if (const auto operation = top_level_operator(tokens, TokenKind::AndAnd)) {
        return selection_matches(tokens.first(*operation), cross, tuple)
            && selection_matches(tokens.subspan(*operation + 1U), cross, tuple);
    }
    if (tokens.front().text == "!") {
        return !selection_matches(tokens.subspan(1U), cross, tuple);
    }
    if (tokens.size() == 1U && tokens.front().text == cross.name) return true;
    if (tokens.size() < 4U || tokens.front().text != "binsof"
        || tokens[1].kind != TokenKind::LeftParen
        || tokens[2].kind != TokenKind::Identifier) {
        return false;
    }
    std::size_t right = 2U;
    int depth { 1 };
    for (; right < tokens.size(); ++right) {
        if (tokens[right].kind == TokenKind::LeftParen) ++depth;
        if (tokens[right].kind == TokenKind::RightParen) --depth;
        if (depth == 0) break;
    }
    if (right >= tokens.size()) return false;
    const auto factor = std::ranges::find(
        tuple, tokens[2].text, &FactorBin::operand);
    if (factor == tuple.end()) return false;
    std::optional<std::string_view> selected_name;
    if (right >= 5U && tokens[3].kind == TokenKind::Dot
        && tokens[4].kind == TokenKind::Identifier) {
        selected_name = tokens[4].text;
    }
    auto suffix = right + 1U;
    if (!selected_name && suffix + 1U < tokens.size()
        && tokens[suffix].kind == TokenKind::Dot
        && tokens[suffix + 1U].kind == TokenKind::Identifier) {
        selected_name = tokens[suffix + 1U].text;
        suffix += 2U;
    }
    if (selected_name
        && factor->bin->name != *selected_name
        && factor->bin->source_name != *selected_name) {
        return false;
    }
    if (suffix == tokens.size()) return true;
    return suffix + 1U < tokens.size()
        && tokens[suffix].text == "intersect"
        && bin_intersects(*factor, tokens.subspan(suffix + 1U));
}

std::string factor_identity(
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageDeclaration& coverpoint,
    const SystemVerilogCoverageBin& bin)
{
    const auto& origin = coverpoint.origin_covergroup_identity.empty()
        ? declaration.canonical_identity
        : coverpoint.origin_covergroup_identity;
    return coverage_bin_identity(origin, coverpoint.name, bin.name);
}

std::string cross_identity(
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageDeclaration& cross,
    const SystemVerilogCoverageBin* bin,
    const std::span<const FactorBin> tuple)
{
    const auto& origin = cross.origin_covergroup_identity.empty()
        ? declaration.canonical_identity
        : cross.origin_covergroup_identity;
    if (bin != nullptr) {
        return coverage_bin_identity(origin, cross.name, bin->name);
    }
    return coverage_cross_tuple_identity(origin, cross.name, tuple.size(),
        [&](const std::size_t index) -> const std::string& {
            return tuple[index].identity;
        });
}

// The automatic bins of `bin` in `instance`, in value order, each with the
// next one's first value (as the inventory's factors carry them).
std::vector<FactorBin> automatic_factors(
    const SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCoverageDeclaration& coverpoint,
    const SystemVerilogCoverageBin& bin,
    const std::string& operand)
{
    std::vector<FactorBin> bins;
    for (const auto& hit : instance.bin_hits) {
        if (hit.coverage_declaration_index != coverpoint.declaration_index
            || hit.bin_declaration_index != bin.declaration_index)
            continue;
        FactorBin factor { operand, &bin, hit.identity, false,
            std::nullopt, std::nullopt };
        factor.automatic_low = hit.automatic_value_bits.empty()
            ? hit.automatic_value
            : std::nullopt;
        bins.push_back(std::move(factor));
    }
    for (std::size_t at = 0U; at + 1U < bins.size(); ++at)
        bins[at].automatic_next = bins[at + 1U].automatic_low;
    return bins;
}

// The bins of each operand of `cross` as the inventory crosses them: the
// explicit value bins and the automatic bins of each coverpoint; none when
// an operand has another kind of bin (transition, default, array) or none.
std::optional<std::vector<std::vector<FactorBin>>> cross_factors(
    const SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageDeclaration& cross)
{
    if (cross.cross_operands.empty()) return std::nullopt;
    std::vector<std::vector<FactorBin>> factors;
    for (const auto& operand : cross.cross_operands) {
        if (!operand.resolved_declaration_index
            || *operand.resolved_declaration_index
                >= declaration.coverage_declarations.size())
            return std::nullopt;
        const auto& coverpoint = declaration.coverage_declarations[
            *operand.resolved_declaration_index];
        std::vector<FactorBin> bins;
        for (const auto& bin : coverpoint.bins) {
            if (bin.selection == SystemVerilogCoverageBinSelection::Automatic) {
                // The automatic bins the coverpoint's first sample made,
                // in value order.
                const auto first = bins.size();
                for (auto& factor :
                    automatic_factors(instance, coverpoint, bin, operand.name))
                    bins.push_back(std::move(factor));
                if (bins.size() == first) return std::nullopt;
                continue;
            }
            if (bin.selection != SystemVerilogCoverageBinSelection::Explicit
                || !bin.transitions.empty())
                return std::nullopt;
            bins.push_back({ operand.name, &bin,
                factor_identity(declaration, coverpoint, bin),
                bin.kind != SystemVerilogCoverageBinKind::Regular,
                std::nullopt, std::nullopt });
        }
        if (bins.empty()) return std::nullopt;
        factors.push_back(std::move(bins));
    }
    return factors;
}

} // namespace

std::optional<std::uint64_t> systemverilog_cross_tuple_count(
    const SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageDeclaration& cross)
{
    const auto factors = cross_factors(instance, declaration, cross);
    if (!factors) return std::nullopt;
    std::uint64_t count { 1U };
    for (const auto& bins : *factors) {
        const auto regular = static_cast<std::uint64_t>(std::ranges::count_if(
            bins, [](const FactorBin& factor) { return !factor.excluded; }));
        if (regular != 0U
            && count > std::numeric_limits<std::uint64_t>::max() / regular)
            return std::numeric_limits<std::uint64_t>::max();
        count *= regular;
    }
    return count;
}

std::optional<bool> systemverilog_coverage_bin_intersects(
    const SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageDeclaration& coverpoint,
    const std::string_view bin_identity,
    const std::span<const Token> tokens)
{
    const auto intervals = intersect_intervals(tokens);
    if (!intervals) return std::nullopt;
    const std::span<const IntersectInterval> selected { *intervals };
    for (const auto& bin : coverpoint.bins) {
        if (bin.selection == SystemVerilogCoverageBinSelection::Automatic) {
            for (const auto& factor :
                automatic_factors(instance, coverpoint, bin, coverpoint.name)) {
                if (factor.identity == bin_identity)
                    return bin_intersects(factor, selected);
            }
            continue;
        }
        if (bin.selection != SystemVerilogCoverageBinSelection::Explicit)
            continue;
        const auto identity = factor_identity(declaration, coverpoint, bin);
        if (identity == bin_identity) {
            return bin_intersects(
                FactorBin { coverpoint.name, &bin, identity, false,
                    std::nullopt, std::nullopt },
                selected);
        }
    }
    return std::nullopt;
}

bool initialize_systemverilog_cross_inventory(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    std::vector<Diagnostic>& diagnostics)
{
    if (instance.cross_inventory_initialized) return true;
    // Called again once automatic bins exist: the states made before stay.
    auto states = instance.cross_bin_state;
    std::unordered_set<std::string> existing;
    for (const auto& state : states) existing.insert(state.identity);
    for (const auto& cross : declaration.coverage_declarations) {
        if (cross.kind != SystemVerilogCoverageDeclarationKind::Cross) continue;
        for (const auto& bin : cross.bins) {
            SystemVerilogCoverageCrossBinState state;
            state.coverage_declaration_index = cross.declaration_index;
            state.bin_declaration_index = bin.declaration_index;
            state.identity = cross_identity(declaration, cross, &bin, { });
            if (existing.contains(state.identity)) continue;
            state.weight = bin.weight;
            state.goal = bin.goal;
            state.at_least = bin.at_least;
            state.excluded = bin.kind != SystemVerilogCoverageBinKind::Regular;
            states.push_back(std::move(state));
        }
        auto built = cross_factors(instance, declaration, cross);
        if (!built) continue;
        auto factors = std::move(*built);
        // A product past the work budget is not enumerated (its sampled
        // tuples are kept as sampled; its denominator is the product,
        // systemverilog_cross_tuple_count).
        std::size_t work { 1U };
        bool finite { true };
        for (const auto& bins : factors) {
            if (bins.size() > kSystemVerilogCoverageMaximumWork / work) {
                finite = false;
                break;
            }
            work *= bins.size();
        }
        if (!finite) continue;
        std::vector<FactorBin> tuple(factors.size());
        const auto visit = [&](const auto& self, const std::size_t index) -> bool {
            if (index != factors.size()) {
                for (const auto& factor : factors[index]) {
                    tuple[index] = factor;
                    if (!self(self, index + 1U)) return false;
                }
                return true;
            }
            const auto explicit_match = std::ranges::any_of(
                cross.bins,
                [&](const SystemVerilogCoverageBin& bin) {
                    return selection_matches(
                        bin.cross_selection_tokens, cross, tuple);
                });
            if (explicit_match) return true;
            if (!cross.bins.empty()
                && !declaration.effective_cross_retain_auto_bins) {
                return true;
            }
            SystemVerilogCoverageCrossBinState state;
            state.coverage_declaration_index = cross.declaration_index;
            state.identity = cross_identity(declaration, cross, nullptr, tuple);
            if (existing.contains(state.identity)) return true;
            for (const auto& factor : tuple) {
                state.operand_bin_identities.push_back(factor.identity);
                state.excluded = state.excluded || factor.excluded;
            }
            state.weight = cross.effective_weight;
            state.goal = cross.effective_goal;
            state.at_least = cross.effective_at_least;
            states.push_back(std::move(state));
            return states.size() <= kSystemVerilogCoverageMaximumStateRecords;
        };
        const auto before = states.size();
        if (!visit(visit, 0U)) {
            // More tuples than the state budget holds (an automatic cross
            // such as 64 x 64 x 64): its sampled tuples are kept as sampled
            // and its denominator is the product
            // (systemverilog_cross_tuple_count).
            states.resize(before);
        }
    }
    std::ranges::sort(states, { }, &SystemVerilogCoverageCrossBinState::identity);
    const auto duplicate = std::ranges::adjacent_find(
        states, { }, &SystemVerilogCoverageCrossBinState::identity);
    if (duplicate != states.end()
        || states.size() > kSystemVerilogCoverageMaximumStateRecords) {
        diagnostics.push_back({ DiagnosticSeverity::Error,
            "FSIM-SV-COV-005",
            "coverage cross inventory is duplicate or exceeds the governed state budget",
            declaration.span,
            { } });
        return false;
    }
    instance.cross_bin_state = std::move(states);
    instance.cross_inventory_initialized = true;
    return true;
}

} // namespace fsim::frontend
