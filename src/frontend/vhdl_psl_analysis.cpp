// SPDX-License-Identifier: Apache-2.0
#include "vhdl_parser_internal.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <charconv>
#include <functional>
#include <unordered_map>
#include <unordered_set>

namespace fsim::frontend {
namespace {

    [[nodiscard]] std::string canonical_name(const std::string_view text)
    {
        if (support::is_extended_vhdl_identifier(text)) {
            return std::string { text };
        }
        std::string result;
        result.reserve(text.size());
        for (const auto character : text) {
            result.push_back(static_cast<char>(
                std::tolower(static_cast<unsigned char>(character))));
        }
        return result;
    }

    [[nodiscard]] Token token_for(const SourceSpan& span)
    {
        return Token { TokenKind::Identifier, { }, span, { } };
    }

    [[nodiscard]] SourceSpan tokens_span(const std::vector<Token>& tokens)
    {
        return tokens.empty() ? SourceSpan { }
                              : cover(tokens.front().span, tokens.back().span);
    }

    // The canonical text of a clock expression: its tokens, identifiers
    // folded (IEEE 1076-2019 15.4.2), which compares the clocks of PSL
    // declarations and directives (IEEE 1850-2010 5.3) and groups the
    // directives one sampling process serves.
    [[nodiscard]] std::string clock_identity(const std::vector<Token>& tokens)
    {
        std::string result;
        for (const auto& token : tokens) {
            if (!result.empty()) {
                result.push_back(' ');
            }
            result += token.kind == TokenKind::Identifier
                ? canonical_name(token.text)
                : token.text;
        }
        return result;
    }

    [[nodiscard]] bool opening_delimiter(const TokenKind kind)
    {
        return kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket
            || kind == TokenKind::LeftBrace;
    }

    [[nodiscard]] std::optional<std::size_t> matching_delimiter(
        const std::vector<Token>& tokens, const std::size_t left)
    {
        if (left >= tokens.size() || !opening_delimiter(tokens[left].kind)) {
            return std::nullopt;
        }
        const auto right_kind = tokens[left].kind == TokenKind::LeftParen
            ? TokenKind::RightParen
            : tokens[left].kind == TokenKind::LeftBracket
            ? TokenKind::RightBracket
            : TokenKind::RightBrace;
        std::size_t depth { };
        for (std::size_t position = left; position < tokens.size(); ++position) {
            if (tokens[position].kind == tokens[left].kind) {
                ++depth;
            } else if (tokens[position].kind == right_kind && --depth == 0U) {
                return position;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] bool top_level_at(
        const std::vector<Token>& tokens, const std::size_t target)
    {
        std::size_t parentheses { };
        std::size_t brackets { };
        std::size_t braces { };
        for (std::size_t position = 0; position < target; ++position) {
            switch (tokens[position].kind) {
            case TokenKind::LeftParen:
                ++parentheses;
                break;
            case TokenKind::RightParen:
                if (parentheses != 0U) {
                    --parentheses;
                }
                break;
            case TokenKind::LeftBracket:
                ++brackets;
                break;
            case TokenKind::RightBracket:
                if (brackets != 0U) {
                    --brackets;
                }
                break;
            case TokenKind::LeftBrace:
                ++braces;
                break;
            case TokenKind::RightBrace:
                if (braces != 0U) {
                    --braces;
                }
                break;
            default:
                break;
            }
        }
        return parentheses == 0U && brackets == 0U && braces == 0U;
    }

    [[nodiscard]] std::vector<Token> token_slice(
        const std::vector<Token>& tokens, const std::size_t begin,
        const std::size_t end)
    {
        if (begin >= end || end > tokens.size()) {
            return { };
        }
        return { tokens.begin() + static_cast<std::ptrdiff_t>(begin),
            tokens.begin() + static_cast<std::ptrdiff_t>(end) };
    }

    [[nodiscard]] std::optional<std::uint64_t> decimal_value(
        const std::vector<Token>& tokens)
    {
        if (tokens.size() != 1U || tokens.front().kind != TokenKind::Number) {
            return std::nullopt;
        }
        std::string spelling;
        for (const auto character : tokens.front().text) {
            if (character != '_') {
                spelling.push_back(character);
            }
        }
        std::uint64_t value { };
        const auto conversion = std::from_chars(
            spelling.data(), spelling.data() + spelling.size(), value);
        if (conversion.ec != std::errc { }
            || conversion.ptr != spelling.data() + spelling.size()) {
            return std::nullopt;
        }
        return value;
    }

    [[nodiscard]] VhdlPslExpressionClass declaration_class(
        const VhdlPslDeclarationKind kind)
    {
        switch (kind) {
        case VhdlPslDeclarationKind::DefaultClock:
        case VhdlPslDeclarationKind::Boolean:
            return VhdlPslExpressionClass::Boolean;
        case VhdlPslDeclarationKind::Sequence:
            return VhdlPslExpressionClass::Sequence;
        case VhdlPslDeclarationKind::Property:
            return VhdlPslExpressionClass::Property;
        case VhdlPslDeclarationKind::Endpoint:
            return VhdlPslExpressionClass::Endpoint;
        }
        return VhdlPslExpressionClass::Invalid;
    }

    [[nodiscard]] bool temporal_class(const VhdlPslExpressionClass kind)
    {
        return kind == VhdlPslExpressionClass::Sequence
            || kind == VhdlPslExpressionClass::Property
            || kind == VhdlPslExpressionClass::Endpoint;
    }

    // The class of a formal parameter, from its Param_Spec (IEEE 1850-2010
    // 6.5.1, 6.5.1.1; the parser checked its form): sequence and property
    // formals take sequences and properties; boolean and bit formals take
    // Booleans (a Bit type is interpretable as a Boolean, 5.1.1); const, alone
    // or with numeric, a statically computable Numeric (6.5.1: const without
    // a Value_Parameter is const numeric). The other kinds (mutable numeric,
    // bitvector, string, hdltype) have no class here. 1850 has no default
    // actual for a formal.
    void classify_formal(VhdlPslFormal& formal)
    {
        std::vector<std::string> words;
        for (const auto& token : formal.profile_tokens) {
            if (token.kind == TokenKind::Identifier) {
                words.push_back(canonical_name(token.text));
            }
        }
        const auto head = words.empty() ? std::string { } : words.front();
        const auto next = words.size() > 1U ? words[1] : std::string { };
        if (head == "sequence") {
            formal.expression_class = VhdlPslExpressionClass::Sequence;
        } else if (head == "property") {
            formal.expression_class = VhdlPslExpressionClass::Property;
        } else if (head == "boolean" || head == "bit"
            || ((head == "const" || head == "mutable")
                && (next == "boolean" || next == "bit"))) {
            formal.expression_class = VhdlPslExpressionClass::Boolean;
        } else if (head == "const" && (words.size() == 1U || next == "numeric")) {
            formal.expression_class = VhdlPslExpressionClass::StaticInteger;
        }
    }

    struct ExpressionContext {
        const std::unordered_map<std::string, VhdlPslDeclaration*>& declarations;
        const std::vector<VhdlPslFormal>* formals { };
    };

    [[nodiscard]] const VhdlPslFormal* find_formal(
        const ExpressionContext& context, const std::string_view name)
    {
        if (!context.formals) {
            return nullptr;
        }
        const auto found = std::ranges::find(
            *context.formals, name, &VhdlPslFormal::name);
        return found == context.formals->end() ? nullptr : &*found;
    }

    // ---- the executable form (gate BD2 F-K-V123) ----------------------

    // The PSL reserved words of the temporal layer and the abort, clock and
    // strength operators (IEEE 1850-2010 4.2.1, 6.1, 6.2): PSL structure,
    // never part of an HDL Boolean (5.1.2).
    [[nodiscard]] bool structure_keyword(const std::string_view word)
    {
        static const std::unordered_set<std::string_view> words {
            "abort", "always", "async_abort", "before", "before_",
            "eventually", "never", "next", "next_a", "next_e", "next_event",
            "next_event_a", "next_event_e", "strong", "sync_abort", "until",
            "until_", "weak", "within",
        };
        return words.contains(word);
    }

    // The VHDL logical operators (IEEE 1076-2019 9.2.2) a structure element
    // can stand next to: `b or p` with a property operand (1850 6.2.1.4).
    [[nodiscard]] bool logical_word(const std::string_view word)
    {
        return word == "and" || word == "or" || word == "xor"
            || word == "nand" || word == "nor" || word == "xnor"
            || word == "not";
    }

    // Whether the token at `position` is the `!` of a strong operator: of a
    // reserved word that has a strong form (`eventually!`, `next!`,
    // `next_a!`, `next_e!`, `next_event!`, `until!`, `before!`; IEEE
    // 1850-2010 4.2.1, 6.2.1.3, 6.2.1.6) or of a strong SERE (`{...}!`,
    // 6.1.2). The `!` is written directly after the word or brace, with no
    // separator. VHDL text reads `!` as the replacement of `|` (IEEE
    // 1076-2008 15.10), so the token is a vertical line written as `!`.
    [[nodiscard]] bool strength_suffix(
        const std::vector<Token>& tokens, const std::size_t position)
    {
        if (position == 0U || position >= tokens.size()
            || tokens[position].kind != TokenKind::Pipe
            || tokens[position].text != "!") {
            return false;
        }
        const auto& previous = tokens[position - 1U];
        if (previous.span.end.offset != tokens[position].span.begin.offset) {
            return false;
        }
        if (previous.kind == TokenKind::RightBrace) {
            return true;
        }
        if (previous.kind != TokenKind::Identifier) {
            return false;
        }
        const auto word = canonical_name(previous.text);
        return word == "eventually" || word == "next" || word == "next_a"
            || word == "next_e" || word == "next_event"
            || word == "next_event_a" || word == "next_event_e"
            || word == "until" || word == "before";
    }

    // The PSL operator at `position` (IEEE 1850-2010 4.2.1, 6.1.1, 6.2):
    // its text and token count, or 0. `braces`: the position is directly
    // inside a SERE, where `;`, `:`, `,`, `&`, `&&` and `|` are SERE
    // operators (6.1.1.2).
    [[nodiscard]] std::size_t structure_width(const std::vector<Token>& tokens,
        const std::size_t position, const std::size_t end, const bool braces,
        std::string& text)
    {
        const auto kind = [&](const std::size_t offset) {
            return position + offset < end ? tokens[position + offset].kind
                                           : TokenKind::EndOfFile;
        };
        switch (kind(0U)) {
        case TokenKind::Identifier: {
            auto word = canonical_name(tokens[position].text);
            if (!structure_keyword(word)) {
                return 0U;
            }
            text = std::move(word);
            return 1U;
        }
        case TokenKind::Minus:
            if (kind(1U) == TokenKind::Greater) {
                text = "->";
                return 2U;
            }
            return 0U;
        case TokenKind::ThinArrow:
            text = "->";
            return 1U;
        case TokenKind::Less:
            if (kind(1U) == TokenKind::Minus && kind(2U) == TokenKind::Greater) {
                text = "<->";
                return 3U;
            }
            return 0U;
        case TokenKind::Pipe:
            if (strength_suffix(tokens, position)) {
                text = "!";
                return 1U;
            }
            if (kind(1U) == TokenKind::Minus && kind(2U) == TokenKind::Greater) {
                text = "|->";
                return 3U;
            }
            if (kind(1U) == TokenKind::ThinArrow) {
                text = "|->";
                return 2U;
            }
            if (kind(1U) == TokenKind::Arrow) {
                text = "|=>";
                return 2U;
            }
            if (braces) {
                text = "|";
                return 1U;
            }
            return 0U;
        case TokenKind::Bang:
        case TokenKind::At:
            text = tokens[position].text;
            return 1U;
        case TokenKind::Semicolon:
        case TokenKind::Colon:
        case TokenKind::Comma:
        case TokenKind::Ampersand:
        case TokenKind::AndAnd:
            if (braces) {
                text = tokens[position].text;
                return 1U;
            }
            return 0U;
        default:
            return 0U;
        }
    }

    // Whether tokens [begin, end) hold a PSL operator at any depth.
    [[nodiscard]] bool contains_structure(const std::vector<Token>& tokens,
        const std::size_t begin, const std::size_t end, const bool braces)
    {
        for (std::size_t position = begin; position < end;) {
            std::string text;
            if (structure_width(tokens, position, end, braces, text) != 0U
                || tokens[position].kind == TokenKind::LeftBracket
                || tokens[position].kind == TokenKind::LeftBrace) {
                return true;
            }
            if (tokens[position].kind == TokenKind::LeftParen) {
                const auto right = matching_delimiter(tokens, position);
                if (!right || *right >= end) {
                    return false;
                }
                if (contains_structure(tokens, position + 1U, *right, false)) {
                    return true;
                }
                position = *right + 1U;
                continue;
            }
            ++position;
        }
        return false;
    }

    // A directive's property split into PSL structure and leaves, the
    // maximal HDL Booleans (IEEE 1850-2010 5.1.2): a token range holding no
    // PSL operator at any depth is one leaf; otherwise each operator, SERE
    // brace, repetition bracket and parenthesis around structure is
    // structure and the runs between them are split again.
    struct Extraction {
        std::vector<VhdlPslStructureToken> structure;
        std::vector<std::vector<Token>> leaves;
        // The leaves (positions in `leaves`) that are the condition of an
        // async_abort (1850 6.2.1.5.1).
        std::vector<std::size_t> asynchronous;
        // An `@` below the top level of the property: a clock of a
        // subproperty (1850 6.1.1.1, 6.2.1.1).
        std::optional<Token> nested_clock;
    };

    class Extractor {
    public:
        explicit Extractor(const std::vector<Token>& tokens)
            : tokens_(tokens)
        {
        }

        Extraction run()
        {
            emit(0U, tokens_.size(), false);
            return std::move(result_);
        }

    private:
        void structure(std::string text)
        {
            result_.structure.push_back(VhdlPslStructureToken {
                std::move(text), std::nullopt });
        }

        void leaf(const std::size_t begin, const std::size_t end)
        {
            const auto index = result_.leaves.size();
            result_.leaves.push_back(token_slice(tokens_, begin, end));
            if (!result_.structure.empty()
                && !result_.structure.back().leaf
                && result_.structure.back().text == "async_abort") {
                result_.asynchronous.push_back(index);
            }
            result_.structure.push_back(VhdlPslStructureToken {
                { }, static_cast<std::uint32_t>(index) });
        }

        // A run of tokens between structure elements: the logical
        // operators at its ends join structure (a VHDL expression neither
        // starts with a binary operator nor ends with an operator), the
        // rest is one leaf.
        void flush(std::size_t begin, std::size_t end)
        {
            if (begin >= end) {
                return;
            }
            std::vector<std::string> leading;
            while (begin < end && tokens_[begin].kind == TokenKind::Identifier) {
                const auto word = canonical_name(tokens_[begin].text);
                if (!logical_word(word) || word == "not") {
                    break;
                }
                leading.push_back(word);
                ++begin;
            }
            std::vector<std::string> trailing;
            while (end > begin && tokens_[end - 1U].kind == TokenKind::Identifier) {
                const auto word = canonical_name(tokens_[end - 1U].text);
                if (!logical_word(word)) {
                    break;
                }
                trailing.insert(trailing.begin(), word);
                --end;
            }
            for (auto& word : leading) {
                structure(std::move(word));
            }
            if (begin < end) {
                leaf(begin, end);
            }
            for (auto& word : trailing) {
                structure(std::move(word));
            }
        }

        void emit(const std::size_t begin, const std::size_t end,
            const bool braces)
        {
            if (!contains_structure(tokens_, begin, end, braces)) {
                flush(begin, end);
                return;
            }
            std::size_t run = begin;
            for (std::size_t position = begin; position < end;) {
                std::string text;
                if (const auto width = structure_width(
                        tokens_, position, end, braces, text);
                    width != 0U) {
                    flush(run, position);
                    if (text == "@" && !result_.nested_clock) {
                        result_.nested_clock = tokens_[position];
                    }
                    structure(std::move(text));
                    position += width;
                    run = position;
                    continue;
                }
                const auto kind = tokens_[position].kind;
                if (kind == TokenKind::LeftBracket || kind == TokenKind::LeftBrace
                    || kind == TokenKind::LeftParen) {
                    const auto right = matching_delimiter(tokens_, position);
                    if (!right || *right >= end) {
                        // Unbalanced: the rest is one leaf, which the
                        // expression parser reports.
                        break;
                    }
                    if (kind == TokenKind::LeftParen
                        && !contains_structure(tokens_, position + 1U, *right, false)) {
                        position = *right + 1U;
                        continue;
                    }
                    flush(run, position);
                    if (kind == TokenKind::LeftBracket) {
                        // A repetition or a bound (1850 6.1.1.2.2, 6.2.1.3):
                        // static, kept as written.
                        for (auto index = position; index <= *right; ++index) {
                            structure(tokens_[index].kind == TokenKind::Identifier
                                    ? canonical_name(tokens_[index].text)
                                    : tokens_[index].text);
                        }
                    } else {
                        structure(tokens_[position].text);
                        emit(position + 1U, *right, kind == TokenKind::LeftBrace);
                        structure(tokens_[*right].text);
                    }
                    position = *right + 1U;
                    run = position;
                    continue;
                }
                ++position;
            }
            flush(run, end);
        }

        const std::vector<Token>& tokens_;
        Extraction result_;
    };

    // `tokens` with each instance of a PSL declaration replaced by its
    // body, parenthesized, the actuals (or the formals' defaults) in place
    // of its formals (IEEE 1850-2010 6.3.1, 6.3.2): one property of HDL
    // Booleans and PSL operators. A cycle is reported as FSIM-VHDL-PSL-019;
    // the depth bound only stops the expansion there.
    [[nodiscard]] std::vector<Token> inline_declarations(
        const std::vector<Token>& tokens,
        const std::unordered_map<std::string, VhdlPslDeclaration*>& declarations,
        const unsigned depth)
    {
        std::vector<Token> result;
        result.reserve(tokens.size());
        for (std::size_t position { }; position < tokens.size(); ++position) {
            const auto& token = tokens[position];
            const bool selected = position != 0U
                && (tokens[position - 1U].kind == TokenKind::Dot
                    || tokens[position - 1U].kind == TokenKind::Apostrophe);
            const auto found = token.kind == TokenKind::Identifier && !selected
                    && depth < 64U
                ? declarations.find(canonical_name(token.text))
                : declarations.end();
            if (found == declarations.end()
                || found->second->kind == VhdlPslDeclarationKind::DefaultClock) {
                result.push_back(token);
                continue;
            }
            const auto& declaration = *found->second;
            std::vector<std::vector<Token>> actuals;
            if (!declaration.formals.empty() && position + 1U < tokens.size()
                && tokens[position + 1U].kind == TokenKind::LeftParen) {
                if (const auto right = matching_delimiter(tokens, position + 1U)) {
                    std::size_t begin = position + 2U;
                    std::size_t nesting { };
                    for (auto index = begin; index < *right; ++index) {
                        if (opening_delimiter(tokens[index].kind)) {
                            ++nesting;
                        } else if (tokens[index].kind == TokenKind::RightParen
                            || tokens[index].kind == TokenKind::RightBracket
                            || tokens[index].kind == TokenKind::RightBrace) {
                            nesting -= nesting != 0U ? 1U : 0U;
                        } else if (tokens[index].kind == TokenKind::Comma
                            && nesting == 0U) {
                            actuals.push_back(token_slice(tokens, begin, index));
                            begin = index + 1U;
                        }
                    }
                    actuals.push_back(token_slice(tokens, begin, *right));
                    position = *right;
                }
            }
            const auto& body = declaration.analyzed_expression
                ? declaration.analyzed_expression->expression_tokens
                : declaration.body_tokens;
            std::vector<Token> substituted;
            substituted.reserve(body.size());
            for (std::size_t index { }; index < body.size(); ++index) {
                const auto& item = body[index];
                const bool member = index != 0U
                    && (body[index - 1U].kind == TokenKind::Dot
                        || body[index - 1U].kind == TokenKind::Apostrophe);
                const auto formal = item.kind == TokenKind::Identifier && !member
                    ? std::ranges::find(declaration.formals,
                          canonical_name(item.text), &VhdlPslFormal::name)
                    : declaration.formals.end();
                if (formal == declaration.formals.end()) {
                    substituted.push_back(item);
                    continue;
                }
                const auto ordinal = static_cast<std::size_t>(
                    formal - declaration.formals.begin());
                std::vector<Token> actual;
                if (ordinal < actuals.size()) {
                    actual = actuals[ordinal];
                }
                if (actual.empty()) {
                    substituted.push_back(item);
                    continue;
                }
                if (actual.size() > 1U) {
                    substituted.push_back(Token { TokenKind::LeftParen, "(", item.span, { } });
                }
                substituted.insert(substituted.end(), actual.begin(), actual.end());
                if (actual.size() > 1U) {
                    substituted.push_back(Token { TokenKind::RightParen, ")", item.span, { } });
                }
            }
            // A sequence instance is a sequence: its body is placed as a
            // braced SERE, which stays a sequence wherever a property or a
            // SERE takes it (IEEE 1850-2010 6.1.1, 6.1.2, 6.2.1.1).
            const bool sequence = declaration.kind == VhdlPslDeclarationKind::Sequence;
            result.push_back(sequence
                    ? Token { TokenKind::LeftBrace, "{", token.span, { } }
                    : Token { TokenKind::LeftParen, "(", token.span, { } });
            auto expanded = inline_declarations(substituted, declarations, depth + 1U);
            result.insert(result.end(), std::make_move_iterator(expanded.begin()),
                std::make_move_iterator(expanded.end()));
            result.push_back(sequence
                    ? Token { TokenKind::RightBrace, "}", token.span, { } }
                    : Token { TokenKind::RightParen, ")", token.span, { } });
        }
        return result;
    }

    // Whether `tokens[position]` denotes a formal of a parameterized PSL
    // declaration (IEEE 1850-2010 6.3.1): a simple name, not a selection.
    [[nodiscard]] bool formal_at(const std::vector<Token>& tokens,
        const std::size_t position, const std::vector<VhdlPslFormal>& formals)
    {
        return tokens[position].kind == TokenKind::Identifier
            && (position == 0U
                || (tokens[position - 1U].kind != TokenKind::Dot
                    && tokens[position - 1U].kind != TokenKind::Apostrophe))
            && std::ranges::find(formals, canonical_name(tokens[position].text),
                   &VhdlPslFormal::name)
            != formals.end();
    }

    // A PSL built-in function word (IEEE 1850-2010 5.2.3; PSL keywords,
    // 4.2.1): a call of it is the built-in, no HDL name (1076-2019 12.3).
    [[nodiscard]] bool psl_builtin_function_word(const std::string_view word)
    {
        static constexpr std::string_view words[] { "countones", "ended",
            "fell", "isunknown", "nondet", "nondet_vector", "onehot",
            "onehot0", "prev", "rose", "stable" };
        return std::ranges::find(words, word) != std::end(words);
    }

    // A name of a PSL Boolean checked where its declaration is written:
    // `prefix_only` when a part after it holds a formal (the name alone).
    struct CheckedName {
        std::vector<Token> tokens;
        bool prefix_only { };
    };

    // The names of a PSL Boolean that holds a formal of its declaration,
    // checked where the declaration is written (gate BD2 F-K-V123, F-K-V167;
    // 1076-2019 8.1, 12.3): each simple name that is not a formal, with the
    // selections, attribute designators and parenthesized parts after it
    // that hold no formal. A name followed by a part holding a formal is
    // checked as the name before that part (prefix_only: it shall denote a
    // visible declaration, 12.3); its own operands are checked too.
    [[nodiscard]] std::vector<CheckedName> formal_free_names(
        const std::vector<Token>& tokens,
        const std::vector<VhdlPslFormal>& formals, const VhdlStandard standard)
    {
        std::vector<CheckedName> result;
        for (std::size_t position { }; position < tokens.size();) {
            const auto& token = tokens[position];
            if (token.kind != TokenKind::Identifier
                || (position != 0U
                    && (tokens[position - 1U].kind == TokenKind::Dot
                        || tokens[position - 1U].kind == TokenKind::Apostrophe))
                || is_vhdl_reserved_word(canonical_name(token.text), standard)
                || formal_at(tokens, position, formals)) {
                ++position;
                continue;
            }
            auto end = position + 1U;
            bool complete = true;
            while (end < tokens.size()) {
                if ((tokens[end].kind == TokenKind::Dot
                        || tokens[end].kind == TokenKind::Apostrophe)
                    && end + 1U < tokens.size()
                    && tokens[end + 1U].kind == TokenKind::Identifier) {
                    end += 2U;
                    continue;
                }
                if (tokens[end].kind != TokenKind::LeftParen) {
                    break;
                }
                const auto right = matching_delimiter(tokens, end);
                if (!right) {
                    complete = false;
                    break;
                }
                for (auto index = end + 1U; index < *right && complete; ++index) {
                    complete = !formal_at(tokens, index, formals);
                }
                if (!complete) {
                    break;
                }
                end = *right + 1U;
            }
            if (!complete) {
                // A built-in applied to a formal (`prev(a)`) names nothing.
                if (end != position + 1U
                    || !psl_builtin_function_word(canonical_name(token.text))) {
                    result.push_back(
                        { token_slice(tokens, position, end), true });
                }
                ++position;
                continue;
            }
            result.push_back({ token_slice(tokens, position, end), false });
            position = end;
        }
        return result;
    }

    // The identity of a leaf within its sampling group: its tokens by
    // source position, the parentheses inlining adds around a declaration's
    // body by text only, so one declaration used by several directives is
    // one leaf.
    [[nodiscard]] std::string leaf_key(const std::vector<Token>& tokens)
    {
        std::string key;
        for (const auto& token : tokens) {
            if (token.kind != TokenKind::LeftParen
                && token.kind != TokenKind::RightParen) {
                key += std::to_string(token.span.begin.offset);
                key += ':';
            }
            key += token.text;
            key += '\x1f';
        }
        return key;
    }

    [[nodiscard]] Token identifier_token(const std::string_view text,
        const SourceSpan& span)
    {
        Token token { TokenKind::Identifier, std::string { text }, span, { } };
        token.symbol = support::vhdl_symbol(text);
        return token;
    }

    // The PSL built-in functions written in terms of prev() (IEEE
    // 1850-2010 5.2.3.3-5.2.3.5): stable(e) is `(prev(e) = e)`, rose(e)
    // `(prev(e) = '0' and e = '1')`, fell(e) `(prev(e) = '1' and e = '0')`,
    // which the visible "=" types (1076-2019 12.5). A clock argument is not
    // supported (`unsupported` gets its token).
    [[nodiscard]] std::vector<Token> rewrite_edge_functions(
        const std::vector<Token>& tokens, std::optional<Token>& unsupported)
    {
        std::vector<Token> result;
        result.reserve(tokens.size());
        for (std::size_t position { }; position < tokens.size(); ++position) {
            const auto& token = tokens[position];
            const bool attribute = position != 0U
                && (tokens[position - 1U].kind == TokenKind::Apostrophe
                    || tokens[position - 1U].kind == TokenKind::Dot);
            const auto word = token.kind == TokenKind::Identifier && !attribute
                ? canonical_name(token.text)
                : std::string { };
            const bool edge = word == "rose" || word == "fell" || word == "stable";
            const auto right = edge && position + 1U < tokens.size()
                    && tokens[position + 1U].kind == TokenKind::LeftParen
                ? matching_delimiter(tokens, position + 1U)
                : std::nullopt;
            if (!right) {
                result.push_back(token);
                continue;
            }
            std::size_t nesting { };
            for (auto index = position + 2U; index < *right; ++index) {
                if (opening_delimiter(tokens[index].kind)) {
                    ++nesting;
                } else if (tokens[index].kind == TokenKind::RightParen
                    || tokens[index].kind == TokenKind::RightBracket
                    || tokens[index].kind == TokenKind::RightBrace) {
                    nesting -= nesting != 0U ? 1U : 0U;
                } else if (tokens[index].kind == TokenKind::Comma && nesting == 0U
                    && !unsupported) {
                    unsupported = tokens[index];
                }
            }
            const auto operand = rewrite_edge_functions(
                token_slice(tokens, position + 2U, *right), unsupported);
            const auto& span = token.span;
            const auto append = [&](std::vector<Token> items) {
                result.insert(result.end(), std::make_move_iterator(items.begin()),
                    std::make_move_iterator(items.end()));
            };
            const auto parenthesized = [&]() {
                std::vector<Token> items;
                items.push_back(Token { TokenKind::LeftParen, "(", span, { } });
                items.insert(items.end(), operand.begin(), operand.end());
                items.push_back(Token { TokenKind::RightParen, ")", span, { } });
                return items;
            };
            result.push_back(Token { TokenKind::LeftParen, "(", span, { } });
            result.push_back(identifier_token("prev", span));
            append(parenthesized());
            result.push_back(Token { TokenKind::Assign, "=", span, { } });
            if (word == "stable") {
                append(parenthesized());
            } else {
                result.push_back(Token { TokenKind::CharacterLiteral,
                    word == "rose" ? "'0'" : "'1'", span, { } });
                result.push_back(identifier_token("and", span));
                append(parenthesized());
                result.push_back(Token { TokenKind::Assign, "=", span, { } });
                result.push_back(Token { TokenKind::CharacterLiteral,
                    word == "rose" ? "'1'" : "'0'", span, { } });
            }
            result.push_back(Token { TokenKind::RightParen, ")", span, { } });
            position = *right;
        }
        return result;
    }

    struct BuiltinProblem {
        SourceSpan span;
        std::string code;
        std::string message;
    };

    // Marks the PSL built-in function calls of a parsed PSL Boolean (IEEE
    // 1850-2010 5.2.3): a call of the PSL reserved word is the built-in,
    // whatever declaration of the name is visible (1076-2019 12.3). The
    // nondeterministic functions and ended() are reported.
    void mark_builtins(Expression& expression,
        std::vector<BuiltinProblem>& problems, std::size_t& marked)
    {
        for (auto& operand : expression.operands) {
            mark_builtins(operand, problems, marked);
        }
        if (expression.kind != ExpressionKind::Call
            || expression.marker != support::ExpressionMarker::none
            || !expression.name_components.empty()
            || expression.vhdl_selected_name_spelling) {
            return;
        }
        const auto& word = expression.text;
        auto marker = support::ExpressionMarker::none;
        if (word == "prev") {
            marker = support::ExpressionMarker::vhdl_psl_prev;
        } else if (word == "countones") {
            marker = support::ExpressionMarker::vhdl_psl_countones;
        } else if (word == "onehot") {
            marker = support::ExpressionMarker::vhdl_psl_onehot;
        } else if (word == "onehot0") {
            marker = support::ExpressionMarker::vhdl_psl_onehot0;
        } else if (word == "isunknown") {
            marker = support::ExpressionMarker::vhdl_psl_isunknown;
        } else if (word == "ended" || word == "nondet" || word == "nondet_vector") {
            problems.push_back({ expression.span, "FSIM-VHDL-PSL-020",
                "the PSL built-in function " + word + "() is not supported"
                    + (word == "ended"
                            ? std::string { " (IEEE 1850-2010 5.2.3.6)" }
                            : std::string { ": a nondeterministic value of the "
                                            "verification layer has no simulation "
                                            "value (IEEE 1850-2010 5.2.3.9, 5.2.3.10)" }) });
            return;
        } else {
            return;
        }
        if (!expression.call_argument_names.empty()) {
            problems.push_back({ expression.span, "FSIM-VHDL-PSL-006",
                "the arguments of the PSL built-in function " + word
                    + "() are positional (IEEE 1850-2010 5.2.3)" });
            return;
        }
        std::string payload;
        if (marker == support::ExpressionMarker::vhdl_psl_prev) {
            if (expression.operands.size() == 3U) {
                problems.push_back({ expression.operands[2].span, "FSIM-VHDL-PSL-020",
                    "the clock argument of the PSL built-in function prev() is "
                    "not supported (IEEE 1850-2010 5.2.3.1)" });
                return;
            }
            std::uint64_t depth = 1U;
            if (expression.operands.size() == 2U) {
                const auto& count = expression.operands[1];
                std::optional<std::uint64_t> value;
                if (count.kind == ExpressionKind::IntegerLiteral) {
                    std::string digits;
                    for (const auto character : count.text) {
                        if (character != '_') {
                            digits.push_back(character);
                        }
                    }
                    std::uint64_t parsed { };
                    const auto converted = std::from_chars(
                        digits.data(), digits.data() + digits.size(), parsed);
                    if (converted.ec == std::errc { }
                        && converted.ptr == digits.data() + digits.size()) {
                        value = parsed;
                    }
                }
                if (!value || *value == 0U || *value > 65'536U) {
                    problems.push_back({ count.span, "FSIM-VHDL-PSL-014",
                        "the Number of prev() must be a statically evaluatable "
                        "positive integer (IEEE 1850-2010 5.2.3.1)" });
                    return;
                }
                depth = *value;
                expression.operands.pop_back();
            }
            payload = std::to_string(depth);
        }
        if (expression.operands.size() != 1U) {
            problems.push_back({ expression.span, "FSIM-VHDL-PSL-006",
                "the PSL built-in function " + word
                    + "() takes one argument (IEEE 1850-2010 5.2.3)" });
            return;
        }
        auto operand = std::move(expression.operands.front());
        const auto span = expression.span;
        expression = marked_expression(marker, std::move(payload),
            { std::move(operand) }, span);
        ++marked;
    }

} // namespace

void VhdlParser::analyze_vhdl_psl(ParsedDesign& design)
{
    std::unordered_map<const DesignUnit*, std::optional<VhdlPslClock>> defaults;
    std::unordered_map<const DesignUnit*, const DesignUnit*> object_scopes;

    const auto find_target = [&](const DesignUnit& verification)
        -> const DesignUnit* {
        if (!verification.vhdl_psl_verification_unit
            || verification.vhdl_psl_verification_unit->target_tokens.empty()) {
            return &verification;
        }
        const auto target = std::ranges::find_if(
            verification.vhdl_psl_verification_unit->target_tokens,
            [](const Token& token) {
                return token.kind == TokenKind::Identifier;
            });
        if (target
            == verification.vhdl_psl_verification_unit->target_tokens.end()) {
            return &verification;
        }
        const auto name = canonical_name(target->text);
        const auto found = std::ranges::find_if(
            design.units, [&](const DesignUnit& unit) {
                return unit.kind != UnitKind::VhdlPslVerificationUnit
                    && (unit.name == name || unit.primary_name == name);
            });
        return found == design.units.end() ? &verification : &*found;
    };

    for (auto& unit : design.units) {
        object_scopes[&unit] = unit.kind == UnitKind::VhdlPslVerificationUnit
            ? find_target(unit)
            : &unit;
        std::optional<VhdlPslClock> clock;
        const auto found = std::ranges::find_if(
            unit.vhdl_psl_declarations, [](const VhdlPslDeclaration& declaration) {
                return declaration.kind == VhdlPslDeclarationKind::DefaultClock;
            });
        if (found != unit.vhdl_psl_declarations.end()
            && !found->body_tokens.empty()) {
            clock = VhdlPslClock { found->body_tokens,
                clock_identity(found->body_tokens), false, true,
                tokens_span(found->body_tokens) };
        }
        defaults[&unit] = std::move(clock);
    }

    const auto inherited_default = [&](const DesignUnit& unit)
        -> std::optional<VhdlPslClock> {
        if (defaults[&unit]) {
            return defaults[&unit];
        }
        const auto* scope = object_scopes[&unit];
        if (scope && defaults[scope]) {
            return defaults[scope];
        }
        if (scope && scope->kind == UnitKind::VhdlEntity) {
            const auto architecture = std::ranges::find_if(
                design.units, [&](const DesignUnit& candidate) {
                    return candidate.kind == UnitKind::VhdlArchitecture
                        && candidate.primary_name == scope->name
                        && defaults[&candidate].has_value();
                });
            if (architecture != design.units.end()) {
                return defaults[&*architecture];
            }
        }
        return std::nullopt;
    };

    const auto static_range = [&](const ExpressionContext& context,
                                  const std::vector<Token>& tokens,
                                  const Token& marker)
        -> std::optional<VhdlPslStaticRange> {
        if (tokens.empty()) {
            VhdlPslStaticRange range;
            range.minimum = 0U;
            range.unbounded = true;
            range.span = marker.span;
            return range;
        }
        struct Bound {
            std::optional<std::uint64_t> value;
            std::string formal;
        };
        const auto resolve_bound = [&](const std::vector<Token>& bound_tokens)
            -> std::optional<Bound> {
            if (const auto value = decimal_value(bound_tokens)) {
                return Bound { *value, { } };
            }
            if (bound_tokens.size() == 1U
                && bound_tokens.front().kind == TokenKind::Identifier) {
                const auto name = canonical_name(bound_tokens.front().text);
                if (const auto* formal = find_formal(context, name);
                    formal && formal->expression_class == VhdlPslExpressionClass::StaticInteger) {
                    return Bound { std::nullopt, name };
                }
            }
            return std::nullopt;
        };
        // RANGE_SYM is `to` in the VHDL flavor (IEEE 1850-2010 4.3.2.7);
        // `:` is the Verilog and SystemVerilog flavors' RANGE_SYM.
        if (const auto other_flavor = std::ranges::find(
                tokens, TokenKind::Colon, &Token::kind);
            other_flavor != tokens.end()) {
            error(*other_flavor, "FSIM-VHDL-PSL-014",
                "a VHDL PSL range is written with 'to' (IEEE 1850-2010 "
                "4.3.2.7)");
            return std::nullopt;
        }
        const auto colon = std::ranges::find_if(tokens, [](const Token& token) {
            return token.kind == TokenKind::Identifier
                && canonical_name(token.text) == "to";
        });
        const auto separator = colon == tokens.end()
            ? tokens.size()
            : static_cast<std::size_t>(colon - tokens.begin());
        const auto minimum = resolve_bound(token_slice(tokens, 0U, separator));
        if (!minimum) {
            error(marker, "FSIM-VHDL-PSL-014",
                "a PSL temporal bound must be a locally static nonnegative integer");
            return std::nullopt;
        }
        VhdlPslStaticRange range;
        range.minimum = minimum->value;
        range.minimum_formal = minimum->formal;
        range.span = tokens_span(tokens);
        if (separator == tokens.size()) {
            range.maximum = minimum->value;
            range.maximum_formal = minimum->formal;
            return range;
        }
        const auto maximum_tokens = token_slice(tokens, separator + 1U,
            tokens.size());
        if (maximum_tokens.size() == 1U
            && canonical_name(maximum_tokens.front().text) == "inf") {
            range.unbounded = true;
            return range;
        }
        const auto maximum = resolve_bound(maximum_tokens);
        if (!maximum
            || (minimum->value && maximum->value
                && *maximum->value < *minimum->value)) {
            error(marker, "FSIM-VHDL-PSL-014",
                "a PSL temporal range requires static bounds in ascending order");
            return std::nullopt;
        }
        range.maximum = maximum->value;
        range.maximum_formal = maximum->formal;
        return range;
    };

    const auto explicit_clock = [&](std::vector<Token>& expression)
        -> std::optional<VhdlPslClock> {
        for (std::size_t position = 0; position < expression.size(); ++position) {
            if (expression[position].kind != TokenKind::At
                || !top_level_at(expression, position)) {
                continue;
            }
            const auto marker = expression[position];
            auto clock_tokens = token_slice(
                expression, position + 1U, expression.size());
            if (clock_tokens.size() >= 2U
                && clock_tokens.front().kind == TokenKind::LeftParen
                && matching_delimiter(clock_tokens, 0U)
                    == clock_tokens.size() - 1U) {
                clock_tokens = token_slice(
                    clock_tokens, 1U, clock_tokens.size() - 1U);
            }
            expression.resize(position);
            if (clock_tokens.empty() || expression.empty()) {
                error(marker, "FSIM-VHDL-PSL-018",
                    "a PSL clock override requires both an expression and a clock");
                return std::nullopt;
            }
            return VhdlPslClock { clock_tokens, clock_identity(clock_tokens),
                true, true, tokens_span(clock_tokens) };
        }
        return std::nullopt;
    };

    const auto analyze_expression = [&](const ExpressionContext& context,
                                        std::vector<Token> tokens,
                                        const VhdlPslExpressionClass result_class,
                                        const std::optional<VhdlPslClock>& default_clock)
        -> VhdlPslAnalyzedExpression {
        VhdlPslAnalyzedExpression result;
        result.expression_class = result_class;
        result.span = tokens_span(tokens);
        if (const auto override = explicit_clock(tokens)) {
            result.clock = *override;
        } else if (default_clock) {
            result.clock = *default_clock;
        }
        result.expression_tokens = tokens;

        const auto append_operator = [&](const VhdlPslTemporalOperatorKind kind,
                                         const std::size_t position,
                                         const std::size_t width,
                                         std::optional<VhdlPslStaticRange> range
                                         = std::nullopt) {
            VhdlPslTemporalOperator operation;
            operation.kind = kind;
            operation.left_tokens = token_slice(tokens, 0U, position);
            operation.right_tokens = token_slice(
                tokens, position + width, tokens.size());
            operation.range = std::move(range);
            const auto last = std::min(tokens.size() - 1U, position + width - 1U);
            operation.span = cover(tokens[position].span, tokens[last].span);
            result.temporal_operators.push_back(std::move(operation));
        };

        std::size_t parentheses { };
        std::size_t brackets { };
        std::size_t braces { };
        for (std::size_t position = 0; position < tokens.size(); ++position) {
            const auto top_level = parentheses == 0U && brackets == 0U
                && braces == 0U;
            const auto overlapped_suffix = top_level
                && position + 2U < tokens.size()
                && tokens[position].kind == TokenKind::Pipe
                && tokens[position + 1U].kind == TokenKind::Minus
                && tokens[position + 2U].kind == TokenKind::Greater;
            const auto nonoverlapped_suffix = top_level
                && position + 1U < tokens.size()
                && tokens[position].kind == TokenKind::Pipe
                && tokens[position + 1U].kind == TokenKind::Arrow;
            if (overlapped_suffix || nonoverlapped_suffix) {
                append_operator(
                    overlapped_suffix
                        ? VhdlPslTemporalOperatorKind::OverlappedSuffixImplication
                        : VhdlPslTemporalOperatorKind::NonoverlappedSuffixImplication,
                    position, overlapped_suffix ? 3U : 2U);
            }
            if (top_level && tokens[position].kind == TokenKind::Identifier) {
                const auto word = canonical_name(tokens[position].text);
                const auto kind = word == "next"
                    ? std::optional { VhdlPslTemporalOperatorKind::Next }
                    : word == "prev"
                    ? std::optional { VhdlPslTemporalOperatorKind::Previous }
                    : word == "eventually"
                    ? std::optional { VhdlPslTemporalOperatorKind::Eventually }
                    : word == "always"
                    ? std::optional { VhdlPslTemporalOperatorKind::Always }
                    : word == "until" || word == "until_"
                    ? std::optional { VhdlPslTemporalOperatorKind::Until }
                    : word == "before" || word == "before_"
                    ? std::optional { VhdlPslTemporalOperatorKind::Before }
                    : word == "within"
                    ? std::optional { VhdlPslTemporalOperatorKind::Within }
                    : std::nullopt;
                if (kind) {
                    // The `!` of a strong form belongs to the operator.
                    const auto width
                        = strength_suffix(tokens, position + 1U) ? 2U : 1U;
                    const auto bracket = position + width;
                    std::optional<VhdlPslStaticRange> range;
                    // `eventually!` takes no range; the bounded forms are
                    // next_e and next_a (IEEE 1850-2010 6.2.1.3.3,
                    // 6.2.1.4).
                    if (*kind == VhdlPslTemporalOperatorKind::Eventually
                        && bracket < tokens.size()
                        && tokens[bracket].kind == TokenKind::LeftBracket) {
                        error(tokens[position], "FSIM-VHDL-PSL-014",
                            "the PSL operator eventually! takes no range "
                            "(IEEE 1850-2010 6.2.1.3.3)");
                    } else if (bracket < tokens.size()
                        && tokens[bracket].kind == TokenKind::LeftBracket) {
                        const auto right = matching_delimiter(tokens, bracket);
                        if (!right) {
                            error(tokens[position], "FSIM-VHDL-PSL-014",
                                "a PSL temporal bound is unbalanced");
                        } else {
                            range = static_range(context, token_slice(tokens, bracket + 1U, *right),
                                tokens[position]);
                        }
                    }
                    append_operator(*kind, position, width, std::move(range));
                }
            }
            const auto goto_repetition = position + 2U < tokens.size()
                && tokens[position + 1U].kind == TokenKind::Minus
                && tokens[position + 2U].kind == TokenKind::Greater;
            if (tokens[position].kind == TokenKind::LeftBracket
                && position + 1U < tokens.size()
                && (tokens[position + 1U].kind == TokenKind::Star
                    || tokens[position + 1U].kind == TokenKind::Assign
                    || goto_repetition)) {
                const auto right = matching_delimiter(tokens, position);
                if (!right) {
                    error(tokens[position], "FSIM-VHDL-PSL-014",
                        "a PSL sequence repetition is unbalanced");
                } else {
                    const auto kind = tokens[position + 1U].kind == TokenKind::Star
                        ? VhdlPslTemporalOperatorKind::ConsecutiveRepetition
                        : tokens[position + 1U].kind == TokenKind::Assign
                        ? VhdlPslTemporalOperatorKind::NonconsecutiveRepetition
                        : VhdlPslTemporalOperatorKind::GotoRepetition;
                    append_operator(kind, position, *right - position + 1U,
                        static_range(context, token_slice(tokens, position + (goto_repetition ? 3U : 2U), *right),
                            tokens[position]));
                }
            }
            if (tokens[position].kind == TokenKind::Semicolon && braces == 1U
                && parentheses == 0U && brackets == 0U) {
                append_operator(
                    VhdlPslTemporalOperatorKind::SequenceConcatenation,
                    position, 1U);
            } else if (tokens[position].kind == TokenKind::Colon && braces == 1U
                && parentheses == 0U && brackets == 0U) {
                append_operator(VhdlPslTemporalOperatorKind::SequenceFusion,
                    position, 1U);
            }
            switch (tokens[position].kind) {
            case TokenKind::LeftParen:
                ++parentheses;
                break;
            case TokenKind::RightParen:
                if (parentheses != 0U) {
                    --parentheses;
                }
                break;
            case TokenKind::LeftBracket:
                ++brackets;
                break;
            case TokenKind::RightBracket:
                if (brackets != 0U) {
                    --brackets;
                }
                break;
            case TokenKind::LeftBrace:
                ++braces;
                break;
            case TokenKind::RightBrace:
                if (braces != 0U) {
                    --braces;
                }
                break;
            default:
                break;
            }
        }

        std::unordered_set<std::string> seen_references;
        for (const auto& token : tokens) {
            if (token.kind != TokenKind::Identifier) {
                continue;
            }
            const auto name = canonical_name(token.text);
            // A const (Numeric) formal stands for a statically computable
            // value wherever a numeric HDL expression may be written: a
            // temporal bound, an operand of an HDL expression, the actual of
            // another instance (IEEE 1850-2010 6.5.1, 6.5.1.1). Alone as a
            // Boolean it is reported where the declaration's leaves are
            // checked (5.1.2).
            if (const auto* formal = find_formal(context, name)) {
                if (seen_references.insert(name).second) {
                    result.references.push_back(VhdlPslReference {
                        name, formal->expression_class, token.span });
                }
                continue;
            }
            if (const auto declaration = context.declarations.find(name);
                declaration != context.declarations.end()) {
                if (seen_references.insert(name).second) {
                    result.references.push_back(VhdlPslReference { name,
                        declaration_class(declaration->second->kind),
                        token.span });
                }
            }
        }

        const auto has_sequence_operator = std::ranges::any_of(
            result.temporal_operators, [](const VhdlPslTemporalOperator& operation) {
                return operation.kind
                    == VhdlPslTemporalOperatorKind::SequenceConcatenation
                    || operation.kind == VhdlPslTemporalOperatorKind::SequenceFusion
                    || operation.kind
                    == VhdlPslTemporalOperatorKind::ConsecutiveRepetition
                    || operation.kind
                    == VhdlPslTemporalOperatorKind::NonconsecutiveRepetition
                    || operation.kind == VhdlPslTemporalOperatorKind::GotoRepetition
                    || operation.kind == VhdlPslTemporalOperatorKind::Within;
            });
        const auto references_sequence = std::ranges::any_of(
            result.references, [](const VhdlPslReference& reference) {
                return reference.expression_class == VhdlPslExpressionClass::Sequence;
            });
        const auto braced_sequence = tokens.size() >= 2U
            && tokens.front().kind == TokenKind::LeftBrace
            && tokens.back().kind == TokenKind::RightBrace;
        for (const auto& reference : result.references) {
            const auto legal = result_class == VhdlPslExpressionClass::Property
                || (result_class == VhdlPslExpressionClass::Boolean
                    && (reference.expression_class
                            == VhdlPslExpressionClass::Boolean
                        || reference.expression_class
                            == VhdlPslExpressionClass::Endpoint))
                || (result_class == VhdlPslExpressionClass::Sequence
                    && reference.expression_class
                        != VhdlPslExpressionClass::Property)
                || result_class == VhdlPslExpressionClass::Endpoint;
            if (!legal) {
                error(token_for(reference.span), "FSIM-VHDL-PSL-013",
                    "PSL declaration reference '" + reference.name
                        + "' has an incompatible temporal type");
            }
        }
        if (result_class == VhdlPslExpressionClass::Endpoint
            && !has_sequence_operator && !references_sequence
            && !braced_sequence) {
            error(tokens.empty() ? token_for(result.span) : tokens.front(),
                "FSIM-VHDL-PSL-016",
                "a PSL endpoint declaration requires a sequence expression");
        }
        if (result_class == VhdlPslExpressionClass::Boolean
            && !result.temporal_operators.empty()) {
            error(tokens.front(), "FSIM-VHDL-PSL-013",
                "a PSL Boolean declaration cannot contain temporal operators");
        }
        if (result_class == VhdlPslExpressionClass::Sequence
            && std::ranges::any_of(result.temporal_operators,
                [](const VhdlPslTemporalOperator& operation) {
                    return operation.kind
                        == VhdlPslTemporalOperatorKind::OverlappedSuffixImplication
                        || operation.kind
                        == VhdlPslTemporalOperatorKind::NonoverlappedSuffixImplication
                        || operation.kind == VhdlPslTemporalOperatorKind::Next
                        || operation.kind == VhdlPslTemporalOperatorKind::Previous
                        || operation.kind == VhdlPslTemporalOperatorKind::Eventually
                        || operation.kind == VhdlPslTemporalOperatorKind::Always
                        || operation.kind == VhdlPslTemporalOperatorKind::Until
                        || operation.kind == VhdlPslTemporalOperatorKind::Before;
                })) {
            error(tokens.front(), "FSIM-VHDL-PSL-013",
                "a PSL sequence declaration contains a property-only operator");
        }
        if (temporal_class(result_class) && !result.clock) {
            for (const auto& reference : result.references) {
                const auto declaration = context.declarations.find(reference.name);
                if (declaration != context.declarations.end()
                    && declaration->second->analyzed_expression
                    && declaration->second->analyzed_expression->clock) {
                    result.clock = declaration->second->analyzed_expression->clock;
                    break;
                }
            }
        }
        if (temporal_class(result_class) && !result.clock) {
            error(tokens.empty() ? token_for(result.span) : tokens.front(),
                "FSIM-VHDL-PSL-010",
                "a temporal PSL expression requires an inferred, default, or explicit clock");
        }
        return result;
    };

    for (auto& unit : design.units) {
        std::unordered_map<std::string, VhdlPslDeclaration*> declarations;
        for (auto& declaration : unit.vhdl_psl_declarations) {
            for (auto& formal : declaration.formals) {
                classify_formal(formal);
            }
            if (!declaration.name.empty()) {
                declarations.emplace(declaration.name, &declaration);
            }
        }
        const ExpressionContext unit_context { declarations };
        const auto default_clock = inherited_default(unit);
        for (auto& declaration : unit.vhdl_psl_declarations) {
            if (declaration.kind == VhdlPslDeclarationKind::DefaultClock) {
                VhdlPslAnalyzedExpression analyzed;
                analyzed.expression_class = VhdlPslExpressionClass::Boolean;
                analyzed.expression_tokens = declaration.body_tokens;
                analyzed.span = tokens_span(declaration.body_tokens);
                declaration.analyzed_expression = std::move(analyzed);
                continue;
            }
            const ExpressionContext declaration_context {
                declarations, &declaration.formals
            };
            declaration.analyzed_expression = analyze_expression(declaration_context,
                declaration.body_tokens, declaration_class(declaration.kind),
                default_clock);
        }
        for (auto& directive : unit.vhdl_psl_directives) {
            directive.analyzed_property = analyze_expression(unit_context,
                directive.property_tokens, VhdlPslExpressionClass::Property,
                default_clock);
        }

        for (const auto& declaration : unit.vhdl_psl_declarations) {
            if (!declaration.analyzed_expression
                || !declaration.analyzed_expression->clock) {
                continue;
            }
            for (const auto& reference :
                declaration.analyzed_expression->references) {
                const auto found = declarations.find(reference.name);
                if (found == declarations.end()
                    || !found->second->analyzed_expression
                    || !found->second->analyzed_expression->clock) {
                    continue;
                }
                if (found->second->analyzed_expression->clock->canonical_identity
                    != declaration.analyzed_expression->clock->canonical_identity) {
                    error(token_for(reference.span), "FSIM-VHDL-PSL-015",
                        "PSL declaration '" + declaration.name
                            + "' crosses incompatible clocks through '"
                            + reference.name + "'");
                }
            }
        }
        for (const auto& directive : unit.vhdl_psl_directives) {
            if (!directive.analyzed_property
                || !directive.analyzed_property->clock) {
                continue;
            }
            for (const auto& reference : directive.analyzed_property->references) {
                const auto found = declarations.find(reference.name);
                if (found == declarations.end()
                    || !found->second->analyzed_expression
                    || !found->second->analyzed_expression->clock) {
                    continue;
                }
                if (found->second->analyzed_expression->clock->canonical_identity
                    != directive.analyzed_property->clock->canonical_identity) {
                    error(token_for(reference.span), "FSIM-VHDL-PSL-015",
                        "PSL directive crosses incompatible clocks through '"
                            + reference.name + "'");
                }
            }
        }

        std::unordered_map<std::string, std::vector<std::string>> edges;
        for (const auto& declaration : unit.vhdl_psl_declarations) {
            if (declaration.name.empty() || !declaration.analyzed_expression) {
                continue;
            }
            for (const auto& reference :
                declaration.analyzed_expression->references) {
                edges[declaration.name].push_back(reference.name);
            }
        }
        std::unordered_set<std::string> active;
        std::unordered_set<std::string> complete;
        std::function<void(const std::string&)> visit = [&](const std::string& name) {
            if (complete.contains(name)) {
                return;
            }
            if (!active.insert(name).second) {
                const auto declaration = declarations.find(name);
                error(declaration == declarations.end()
                            || !declaration->second->name_token
                        ? token_for(unit.span)
                        : *declaration->second->name_token,
                    "FSIM-VHDL-PSL-019",
                    "cyclic PSL declaration reference involving '" + name + "'");
                return;
            }
            for (const auto& target : edges[name]) {
                if (edges.contains(target)) {
                    visit(target);
                }
            }
            active.erase(name);
            complete.insert(name);
        };
        for (const auto& [name, unused] : edges) {
            (void)unused;
            visit(name);
        }
    }

    // The executable form of the PSL directives (gate BD2 F-K-V123). Each
    // directive's property, its PSL declarations inlined, is split into PSL
    // structure and leaves, the maximal HDL Booleans (IEEE 1850-2010 5.1.2),
    // which the VHDL expression parser reads; the directives of one clock of a
    // unit form a sampling group, and the unit gets one synthesized process per
    // group that waits until the clock holds (1850 5.3, 6.1.1.1; 1076-2019
    // 10.2) and samples the group's leaves as conditions (9.2.9) and its report
    // Strings (1850 5.1.5), plus one per asynchronous abort condition (1850
    // 6.2.1.5.1). The leaves are typed and lowered as any expression of the
    // unit is; a directive of a verification unit executes as its copy in each
    // architecture the unit is bound to (1850 7.2).
    // Reads `tokens` with the VHDL expression parser.
    const auto parse_operand = [&](std::vector<Token> tokens)
        -> std::optional<Expression> {
        if (tokens.empty()) {
            return std::nullopt;
        }
        auto saved_tokens = std::move(tokens_);
        const auto saved_index = index_;
        Token end;
        end.span = tokens.back().span;
        tokens_ = std::move(tokens);
        tokens_.push_back(std::move(end));
        index_ = 0U;
        auto expression = parse_expression();
        const bool complete = at_end();
        if (!complete) {
            error(current(), "FSIM-VHDL-PSL-006",
                "a PSL Boolean or String is one VHDL expression (IEEE "
                "1850-2010 5.1.2, 5.1.5); '" + current().text
                    + "' does not continue it");
        }
        tokens_ = std::move(saved_tokens);
        index_ = saved_index;
        if (!complete || !expression.valid()) {
            return std::nullopt;
        }
        return expression;
    };
    // A PSL Boolean or String: rose/fell/stable rewritten, read, and its
    // other built-in function calls marked (IEEE 1850-2010 5.2.3).
    const auto prepare = [&](const std::vector<Token>& tokens,
                             const bool builtins_allowed)
        -> std::optional<Expression> {
        std::optional<Token> unsupported;
        auto rewritten = rewrite_edge_functions(tokens, unsupported);
        if (unsupported) {
            error(*unsupported, "FSIM-VHDL-PSL-020",
                "the clock argument of the PSL built-in functions stable(), "
                "rose() and fell() is not supported (IEEE 1850-2010 "
                "5.2.3.3-5.2.3.5)");
            return std::nullopt;
        }
        for (const auto& token : rewritten) {
            if (token.kind == TokenKind::Identifier
                && canonical_name(token.text) == "union") {
                error(token, "FSIM-VHDL-PSL-020",
                    "the PSL union expression is not supported: a "
                    "nondeterministic value has no simulation value (IEEE "
                    "1850-2010 5.2.4)");
                return std::nullopt;
            }
        }
        auto parsed = parse_operand(std::move(rewritten));
        if (!parsed) {
            return std::nullopt;
        }
        std::vector<BuiltinProblem> problems;
        std::size_t marked { };
        mark_builtins(*parsed, problems, marked);
        for (const auto& problem : problems) {
            error(token_for(problem.span), problem.code, problem.message);
        }
        if (!problems.empty()) {
            return std::nullopt;
        }
        if (marked != 0U && !builtins_allowed) {
            error(token_for(parsed->span), "FSIM-VHDL-PSL-020",
                "a PSL built-in function in a clock expression or an "
                "async_abort condition is not supported (IEEE 1850-2010 "
                "5.3, 6.2.1.5.1)");
            return std::nullopt;
        }
        return parsed;
    };
    // A verification unit's directives and declarations stay in the unit:
    // it is a library unit (IEEE 1076-2019 13.1) bound to an entity
    // (`vunit v (e)`) or an entity and architecture (`vunit v (e(a))`) of
    // its library, in this design file or analyzed before it (IEEE
    // 1850-2010 7.2). Analysis resolves its names in the bound unit's region
    // (7.2.1, 9.2) and elaboration runs it in each instance of the bound
    // unit. A binding to an instance (a hierarchical HDL name with path
    // separators) is not supported.
    std::unordered_set<const DesignUnit*> bound;
    for (auto& unit : design.units) {
        if (unit.kind != UnitKind::VhdlPslVerificationUnit
            || !unit.vhdl_psl_verification_unit) {
            continue;
        }
        const auto& target = unit.vhdl_psl_verification_unit->target_tokens;
        const bool module = target.size() == 1U
            && target[0].kind == TokenKind::Identifier;
        const bool pair = target.size() == 4U
            && target[0].kind == TokenKind::Identifier
            && target[1].kind == TokenKind::LeftParen
            && target[2].kind == TokenKind::Identifier
            && target[3].kind == TokenKind::RightParen;
        if (module || pair) {
            bound.insert(&unit);
        } else if (!target.empty()) {
            error(target.front(), "FSIM-VHDL-PSL-020",
                "a verification unit bound to a design module instance (a "
                "hierarchical HDL name) is not supported; bind it to an "
                "entity or an entity and architecture (IEEE 1850-2010 7.2)");
        }
    }
    const auto bound_units = [&](DesignUnit& verification) {
        return bound.contains(&verification)
            ? std::vector<DesignUnit*> { &verification }
            : std::vector<DesignUnit*> { };
    };

    // A verification unit's text sees every name visible in the unit it is
    // bound to (1850 7.2.1, 9.2), whatever its position relative to the
    // declarations there: its tokens are marked as generated text, which
    // visibility does not order (1076-2019 12.3).
    for (auto& unit : design.units) {
        if (unit.kind != UnitKind::VhdlPslVerificationUnit) {
            continue;
        }
        const auto origin = "PSL verification unit " + unit.name;
        const auto mark = [&](std::vector<Token>& tokens) {
            for (auto& token : tokens) {
                if (token.span.expansion_stack.empty()) {
                    token.span.expansion_stack.push_back(origin);
                }
            }
        };
        const auto mark_expression = [&](std::optional<VhdlPslAnalyzedExpression>& analyzed) {
            if (analyzed) {
                mark(analyzed->expression_tokens);
                if (analyzed->clock) {
                    mark(analyzed->clock->expression_tokens);
                }
            }
        };
        for (auto& declaration : unit.vhdl_psl_declarations) {
            mark_expression(declaration.analyzed_expression);
        }
        for (auto& directive : unit.vhdl_psl_directives) {
            mark_expression(directive.analyzed_property);
            mark(directive.report_tokens);
        }
    }

    struct Group {
        std::string identity;
        std::vector<Token> clock;
        SourceSpan span;
        std::vector<Expression> leaves;
        std::vector<Expression> reports;
        std::vector<std::uint32_t> asynchronous;
        // leaf_key of each leaf (an asynchronous one marked) -> position.
        std::unordered_map<std::string, std::uint32_t> leaf_positions;
    };
    std::unordered_map<const DesignUnit*, std::vector<Group>> groups;
    for (auto& unit : design.units) {
        if (unit.vhdl_psl_directives.empty()) {
            continue;
        }
        std::unordered_map<std::string, VhdlPslDeclaration*> declarations;
        for (auto& declaration : unit.vhdl_psl_declarations) {
            if (!declaration.name.empty()) {
                declarations.emplace(declaration.name, &declaration);
            }
        }
        const auto targets = unit.kind == UnitKind::VhdlPslVerificationUnit
            ? bound_units(unit)
            : std::vector<DesignUnit*> { &unit };
        for (auto& directive : unit.vhdl_psl_directives) {
            if (!directive.analyzed_property
                || !directive.analyzed_property->clock || targets.empty()) {
                continue;
            }
            const auto& analyzed = *directive.analyzed_property;
            const auto property = inline_declarations(
                analyzed.expression_tokens, declarations, 0U);
            const auto extraction = Extractor { property }.run();
            if (extraction.nested_clock) {
                error(*extraction.nested_clock, "FSIM-VHDL-PSL-020",
                    "a clock of a subproperty is not supported; the directive "
                    "has one clock (IEEE 1850-2010 6.1.1.1, 6.2.1.1)");
                continue;
            }
            std::vector<Expression> leaves;
            bool valid = true;
            for (std::size_t leaf { }; leaf < extraction.leaves.size(); ++leaf) {
                // An async_abort condition is sampled at any time, not at
                // the ticks prev() counts (1850 6.2.1.5.1, 5.2.3.1).
                auto parsed = prepare(extraction.leaves[leaf],
                    std::ranges::find(extraction.asynchronous, leaf)
                        == extraction.asynchronous.end());
                if (!parsed) {
                    valid = false;
                    break;
                }
                leaves.push_back(std::move(*parsed));
            }
            std::optional<Expression> report;
            if (valid && !directive.report_tokens.empty()) {
                report = prepare(directive.report_tokens, true);
                valid = report.has_value();
            }
            if (!valid) {
                continue;
            }
            const auto& clock = *analyzed.clock;
            for (auto* target : targets) {
                auto& target_groups = groups[target];
                auto group = std::ranges::find(
                    target_groups, clock.canonical_identity, &Group::identity);
                if (group == target_groups.end()) {
                    target_groups.push_back(Group { clock.canonical_identity,
                        clock.expression_tokens, clock.span, { }, { }, { }, { } });
                    group = target_groups.end() - 1;
                }
                // The directive's leaves in the group: a leaf another
                // directive of the group has is shared.
                std::vector<std::uint32_t> positions;
                positions.reserve(leaves.size());
                for (std::size_t leaf { }; leaf < leaves.size(); ++leaf) {
                    const bool asynchronous = std::ranges::find(
                        extraction.asynchronous, leaf) != extraction.asynchronous.end();
                    const auto [found, added] = group->leaf_positions.try_emplace(
                        leaf_key(extraction.leaves[leaf]) + (asynchronous ? "@" : ""),
                        static_cast<std::uint32_t>(group->leaves.size()));
                    if (added) {
                        group->leaves.push_back(leaves[leaf]);
                        if (asynchronous) {
                            group->asynchronous.push_back(found->second);
                        }
                    }
                    positions.push_back(found->second);
                }
                VhdlPslDirective* output = &directive;
                output->structure = extraction.structure;
                for (auto& token : output->structure) {
                    if (token.leaf) {
                        token.leaf = positions[*token.leaf];
                    }
                }
                output->group = static_cast<std::uint32_t>(
                    group - target_groups.begin());
                if (report) {
                    output->report = static_cast<std::uint32_t>(group->reports.size());
                    group->reports.push_back(*report);
                }
            }
        }
    }
    for (auto& unit : design.units) {
        const auto found = groups.find(&unit);
        if (found == groups.end()) {
            continue;
        }
        for (std::size_t index { }; index < found->second.size(); ++index) {
            const auto& group = found->second[index];
            const auto clock = prepare(group.clock, false);
            if (!clock) {
                continue;
            }
            const auto add_process = [&](std::string name, Expression condition,
                                         const std::uint32_t base,
                                         std::vector<Expression> leaves,
                                         const std::vector<Expression>& reports,
                                         const bool asynchronous,
                                         const SourceSpan& span) {
                Statement wait;
                wait.kind = StatementKind::WaitUntil;
                wait.condition = std::move(condition);
                wait.span = span;
                Statement sample;
                sample.kind = StatementKind::PslSample;
                sample.vhdl_psl_sample = VhdlPslSampleControl {
                    static_cast<std::uint32_t>(index), base,
                    static_cast<std::uint32_t>(leaves.size()), asynchronous };
                for (auto& leaf : leaves) {
                    const auto leaf_span = leaf.span;
                    sample.procedure_arguments.push_back(SubprogramAssociation {
                        std::nullopt, std::move(leaf), leaf_span });
                }
                for (const auto& report : reports) {
                    sample.procedure_arguments.push_back(SubprogramAssociation {
                        std::nullopt, report, report.span });
                }
                sample.statements.push_back(std::move(wait));
                sample.span = span;
                Process process;
                process.kind = ProcessKind::VhdlProcess;
                process.synthesized = true;
                process.name = std::move(name);
                process.span = span;
                process.statements.push_back(std::move(sample));
                unit.processes.push_back(std::move(process));
            };
            const auto prefix = "_psl" + std::to_string(index);
            add_process(prefix, *clock, 0U, group.leaves, group.reports, false,
                group.span);
            for (const auto leaf : group.asynchronous) {
                add_process(prefix + "_abort" + std::to_string(leaf),
                    group.leaves[leaf], leaf, { group.leaves[leaf] }, { }, true,
                    group.leaves[leaf].span);
            }
        }
    }

    // A PSL declaration is a declarative item (1076-2019 3.2, 3.3.2, 6.1):
    // it is analyzed where it is declared whether or not a directive uses
    // it. The PSL Booleans of the declarations no directive or other
    // declaration uses (a used one is typed where it is inlined) are the
    // conditions of a check-only sampling statement of each unit they are
    // visible in, typed there and never lowered; of a parameterized
    // declaration (1850 6.3.1), a Boolean holding a formal contributes its
    // other names. A default clock no group samples is one condition.
    struct Check {
        std::vector<Expression> leaves;
        std::vector<Expression> names;
    };
    std::unordered_map<const DesignUnit*, Check> checks;
    for (auto& unit : design.units) {
        if (unit.vhdl_psl_declarations.empty()) {
            continue;
        }
        const auto targets = unit.kind == UnitKind::VhdlPslVerificationUnit
            ? bound_units(unit)
            : std::vector<DesignUnit*> { &unit };
        if (targets.empty()) {
            continue;
        }
        std::unordered_map<std::string, VhdlPslDeclaration*> declarations;
        std::unordered_set<std::string> used;
        for (auto& declaration : unit.vhdl_psl_declarations) {
            if (!declaration.name.empty()) {
                declarations.emplace(declaration.name, &declaration);
            }
            if (declaration.analyzed_expression) {
                for (const auto& reference :
                    declaration.analyzed_expression->references) {
                    used.insert(reference.name);
                }
            }
        }
        for (const auto& directive : unit.vhdl_psl_directives) {
            if (directive.analyzed_property) {
                for (const auto& reference : directive.analyzed_property->references) {
                    used.insert(reference.name);
                }
            }
        }
        Check check;
        const auto add_condition = [&](const std::vector<Token>& tokens,
                                       const bool builtins_allowed) {
            if (auto parsed = prepare(tokens, builtins_allowed)) {
                check.leaves.push_back(std::move(*parsed));
            }
        };
        for (const auto& declaration : unit.vhdl_psl_declarations) {
            if (!declaration.analyzed_expression) {
                continue;
            }
            const auto& analyzed = *declaration.analyzed_expression;
            if (declaration.kind == VhdlPslDeclarationKind::DefaultClock) {
                const auto identity = clock_identity(analyzed.expression_tokens);
                const bool sampled = std::ranges::any_of(targets,
                    [&](const DesignUnit* target) {
                        const auto found = groups.find(target);
                        return found != groups.end()
                            && std::ranges::find(found->second, identity,
                                   &Group::identity)
                            != found->second.end();
                    });
                if (!sampled) {
                    add_condition(analyzed.expression_tokens, false);
                }
                continue;
            }
            if (declaration.name.empty() || used.contains(declaration.name)) {
                continue;
            }
            if (analyzed.clock && analyzed.clock->explicit_override) {
                add_condition(analyzed.clock->expression_tokens, false);
            }
            const auto body = inline_declarations(
                analyzed.expression_tokens, declarations, 0U);
            const auto extraction = Extractor { body }.run();
            for (std::size_t leaf { }; leaf < extraction.leaves.size(); ++leaf) {
                const auto& tokens = extraction.leaves[leaf];
                bool formal = false;
                for (std::size_t index { }; index < tokens.size() && !formal; ++index) {
                    formal = formal_at(tokens, index, declaration.formals);
                }
                if (!formal) {
                    add_condition(tokens,
                        std::ranges::find(extraction.asynchronous, leaf)
                            == extraction.asynchronous.end());
                    continue;
                }
                // A Boolean that is a const formal alone: a Numeric is no
                // Boolean (IEEE 1850-2010 5.1.2, 6.5.1.1).
                if (tokens.size() == 1U) {
                    const auto alone = std::ranges::find(declaration.formals,
                        canonical_name(tokens.front().text), &VhdlPslFormal::name);
                    if (alone != declaration.formals.end()
                        && alone->expression_class
                            == VhdlPslExpressionClass::StaticInteger) {
                        error(tokens.front(), "FSIM-VHDL-PSL-013",
                            "PSL const formal '" + alone->name
                                + "' is a Numeric, not a Boolean (IEEE "
                                  "1850-2010 5.1.2, 6.5.1.1)");
                        continue;
                    }
                }
                for (const auto& name :
                    formal_free_names(tokens, declaration.formals, vhdl_standard_)) {
                    if (auto parsed = prepare(name.tokens, true)) {
                        if (name.prefix_only) {
                            parsed->marker
                                = support::ExpressionMarker::vhdl_psl_name_check;
                        }
                        check.names.push_back(std::move(*parsed));
                    }
                }
            }
        }
        if (check.leaves.empty() && check.names.empty()) {
            continue;
        }
        for (auto* target : targets) {
            auto& output = checks[target];
            output.leaves.insert(output.leaves.end(), check.leaves.begin(),
                check.leaves.end());
            output.names.insert(output.names.end(), check.names.begin(),
                check.names.end());
        }
    }
    for (auto& unit : design.units) {
        const auto found = checks.find(&unit);
        if (found == checks.end()) {
            continue;
        }
        auto& check = found->second;
        Statement statement;
        statement.kind = StatementKind::PslSample;
        statement.vhdl_psl_sample = VhdlPslSampleControl { 0U, 0U,
            static_cast<std::uint32_t>(check.leaves.size()), false, true };
        statement.span = check.leaves.empty() ? check.names.front().span
                                              : check.leaves.front().span;
        for (auto* list : { &check.leaves, &check.names }) {
            for (auto& item : *list) {
                const auto span = item.span;
                statement.procedure_arguments.push_back(SubprogramAssociation {
                    std::nullopt, std::move(item), span });
            }
        }
        unit.vhdl_psl_checks.push_back(std::move(statement));
    }
}

} // namespace fsim::frontend
