// SPDX-License-Identifier: Apache-2.0
#include "verilog_parser_internal.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::frontend {

void mark_type_keyword_token(Token& token, const KeywordSet set)
{
  if (token.kind != TokenKind::Identifier
      || !keyword_reserved(set, token.text)) {
    return;
  }
  token.systemverilog_builtin
      = support::systemverilog_builtin_type_keyword(token.text);
  token.systemverilog_type_word = token.text == "signed"
      ? support::SystemVerilogTypeWord::signed_keyword
      : token.text == "unsigned"
      ? support::SystemVerilogTypeWord::unsigned_keyword
      : token.text == "const"
      ? support::SystemVerilogTypeWord::const_keyword
      : token.text == "var"
      ? support::SystemVerilogTypeWord::var_keyword
      : support::SystemVerilogTypeWord::none;
}

namespace {

[[nodiscard]] bool dpi_word(
    const Token& token, const std::string_view word) {
  return token.kind == TokenKind::Identifier && token.text == word;
}

[[nodiscard]] std::optional<std::size_t>
matching_right_parenthesis(
    const std::span<const Token> tokens,
    const std::size_t left) {
  std::size_t depth{};
  for (std::size_t position = left; position < tokens.size(); ++position) {
    if (tokens[position].kind == TokenKind::LeftParen) {
      ++depth;
    } else if (tokens[position].kind == TokenKind::RightParen) {
      if (depth == 0 || --depth == 0) {
        return depth == 0 ? std::optional{position} : std::nullopt;
      }
    }
  }
  return std::nullopt;
}

[[nodiscard]] bool valid_c_identifier(const std::string_view name) {
  const auto letter = [](const char character) {
    return (character >= 'a' && character <= 'z')
        || (character >= 'A' && character <= 'Z');
  };
  if (name.empty() || (!letter(name.front()) && name.front() != '_')) {
    return false;
  }
  return std::ranges::all_of(name.substr(1), [&](const char character) {
    return letter(character)
        || (character >= '0' && character <= '9')
        || character == '_';
  });
}

void append_dpi_tokens(
    std::string& profile, const std::vector<Token>& tokens) {
  for (const auto& token : tokens) {
    profile.append(std::to_string(static_cast<unsigned>(token.kind)));
    profile.push_back(':');
    profile.append(token.text);
    profile.push_back(';');
  }
}

[[nodiscard]] std::string canonical_dpi_import_profile(
    const SystemVerilogDpiDeclaration& declaration) {
  std::string profile;
  profile.reserve(declaration.profile_tokens.size() * 8U);
  profile.append(declaration.callable_kind
          == SystemVerilogDpiCallableKind::Function
      ? "function|"
      : "task|");
  profile.append(std::to_string(
      static_cast<unsigned>(declaration.qualifier)));
  profile.push_back('|');
  append_dpi_tokens(profile, declaration.return_type_tokens);
  profile.push_back('|');
  for (const auto& formal : declaration.formals) {
    profile.append(std::to_string(static_cast<unsigned>(formal.direction)));
    profile.push_back(':');
    append_dpi_tokens(profile, formal.type_tokens);
    profile.push_back(':');
    append_dpi_tokens(profile, formal.dimension_tokens);
    profile.push_back('|');
  }
  return profile;
}

}  // namespace

bool VerilogParser::dpi_declaration_start(
    const std::string_view direction) const {
  return (keyword(direction)
             || (at(TokenKind::Identifier) && current().text == direction))
      && at(TokenKind::StringLiteral, 1);
}

void VerilogParser::parse_dpi_declaration(
    std::vector<SystemVerilogDpiDeclaration>& declarations,
    const Token& start,
    const SystemVerilogDpiDirection direction,
    const SystemVerilogDpiOwnerKind owner_kind,
    std::string owner_identity) {
  const auto diagnostics_before = diagnostics_.size();
  // The token after `start`: declaration.tokens[k] is tokens_[first + k - 1].
  const auto first = position();
  (void)require_standard(
      "a DPI declaration", StandardRevision::SystemVerilog2005, start,
      "FSIM-SV-PARSE-351");
  SystemVerilogDpiDeclaration declaration;
  declaration.standard_revision = standard_revision_;
  declaration.verilog_compatibility_profile = compatibility_profile_;
  declaration.direction = direction;
  declaration.owner_kind = owner_kind;
  declaration.owner_identity = std::move(owner_identity);
  if (owner_kind == SystemVerilogDpiOwnerKind::CompilationUnit) {
    declaration.compilation_unit_imports = compilation_unit_imports_;
  }
  declaration.tokens.push_back(start);

  std::size_t parenthesis_depth{};
  std::size_t bracket_depth{};
  std::size_t brace_depth{};
  bool terminated = false;
  while (!at_end()) {
    auto token = advance();
    // The prototype stays source text; its type keywords are read here
    // under the active keyword set (IEEE 1800-2023 5.6.2, 35.5.6).
    mark_type_keyword_token(token, keyword_set_);
    declaration.tokens.push_back(token);
    switch (token.kind) {
    case TokenKind::LeftParen:
      ++parenthesis_depth;
      break;
    case TokenKind::RightParen:
      if (parenthesis_depth > 0) {
        --parenthesis_depth;
      }
      break;
    case TokenKind::LeftBracket:
      ++bracket_depth;
      break;
    case TokenKind::RightBracket:
      if (bracket_depth > 0) {
        --bracket_depth;
      }
      break;
    case TokenKind::LeftBrace:
      ++brace_depth;
      break;
    case TokenKind::RightBrace:
      if (brace_depth > 0) {
        --brace_depth;
      }
      break;
    case TokenKind::Semicolon:
      terminated = parenthesis_depth == 0
          && bracket_depth == 0
          && brace_depth == 0;
      break;
    default:
      break;
    }
    if (terminated) {
      break;
    }
  }

  if (!terminated) {
    error(
        start,
        "FSIM-SV-PARSE-324",
        "unterminated DPI declaration; expected ';'");
  }
  declaration.span = span_from(
      start, declaration.tokens.back());
  structure_dpi_declaration(declaration);
  declaration.validated = diagnostics_.size() == diagnostics_before;
  if (direction == SystemVerilogDpiDirection::Import
      && declaration.validated) {
    // Analysis types an import's result and formals from their data types
    // as a callable header declares them (IEEE 1800-2023 35.5.4, 35.5.6):
    // a typedef or a package-scoped name (`p::t`, 26.3) is resolved where
    // the import is declared, like a native callable's formal types. The
    // tokens are read again by the data type parser; the end position is
    // restored afterwards.
    const auto typed_dpi_import_profile = [this](
        const SystemVerilogDpiDeclaration& declaration,
        const std::size_t first)
        -> std::optional<SystemVerilogDpiResolvedProfile> {
      const auto& tokens = declaration.tokens;
      // The parser position of declaration.tokens[k].
      const auto at_token = [&](const std::size_t index) {
        return first + index - 1U;
      };
      // An open packed dimension `[]` (35.5.6.1) is no range the data type
      // parser reads: the element keyword and its signing are read here, and
      // the empty brackets stay in the formal's type tokens.
      const auto data_type = [&](const std::size_t end) -> std::optional<Type> {
        Type type;
        if (position() + 2U < end && at(TokenKind::Identifier)
            && (keyword("bit") || keyword("logic") || keyword("reg"))) {
          std::size_t open = 1U;
          if (keyword("signed", 1) || keyword("unsigned", 1)) {
            ++open;
          }
          if (at(TokenKind::LeftBracket, open)
              && at(TokenKind::RightBracket, open + 1U)
              && position() + open + 2U == end) {
            type = Type{ValueDomain::Logic4, {}, std::nullopt, false};
            (void)apply_systemverilog_integral_type(type, advance().text);
            parse_optional_signedness(type);
            (void)advance();
            (void)advance();
            return type;
          }
        }
        type = parse_parameter_type();
        if (position() != end || type.implicit_type) {
          return std::nullopt;
        }
        return type;
      };
      rewind(first);
      SystemVerilogDpiResolvedProfile profile;
      profile.callable_span = declaration.span;
      // The callable keyword and the name follow the link string, an optional
      // pure or context qualifier and an optional `c_identifier =`.
      std::size_t callable = 2U;
      if (declaration.qualifier_token) {
        ++callable;
      }
      if (declaration.c_identifier_token) {
        callable += 2U;
      }
      std::size_t name = callable + 1U;
      if (declaration.callable_kind == SystemVerilogDpiCallableKind::Function) {
        name += declaration.return_type_tokens.size();
        rewind(at_token(callable + 1U));
        if (declaration.return_type_tokens.size() == 1U && keyword("void")) {
          Type result;
          set_systemverilog_type_keyword(result, advance().text);
          profile.return_type = std::move(result);
        } else if (auto result = data_type(at_token(name))) {
          profile.return_type = std::move(*result);
        } else {
          return std::nullopt;
        }
      }
      if (name + 1U >= tokens.size()
          || tokens[name + 1U].kind != TokenKind::LeftParen) {
        return std::nullopt;
      }
      // Each formal's tokens follow the previous formal and its comma.
      auto formal_begin = name + 2U;
      std::optional<Type> previous_type;
      for (const auto& formal : declaration.formals) {
        SystemVerilogDpiResolvedFormal typed;
        typed.direction = formal.direction;
        typed.name = formal.name;
        typed.span = formal.span;
        const auto type_begin = formal_begin + (formal.direction_token ? 1U : 0U);
        if (formal.type_tokens.empty()) {
          // A formal without a data type is logic when it is the first or
          // names its direction, else it takes the previous formal's type
          // (IEEE 1800-2023 13.3, 35.5.4).
          if (previous_type && !formal.direction_token) {
            typed.type = *previous_type;
          } else {
            Type logic{ValueDomain::Logic4, {}, std::nullopt, false};
            (void)apply_systemverilog_integral_type(
                logic, support::SystemVerilogBuiltinType::logic);
            typed.type = std::move(logic);
          }
        } else {
          rewind(at_token(type_begin));
          auto type = data_type(at_token(type_begin + formal.type_tokens.size()));
          if (!type) {
            return std::nullopt;
          }
          typed.type = std::move(*type);
        }
        previous_type = typed.type;
        profile.formals.push_back(std::move(typed));
        formal_begin += formal.tokens.size() + 1U;
      }
      return profile;
    };
    const auto end = position();
    if (auto profile = typed_dpi_import_profile(declaration, first)) {
      declaration.resolved_profile = std::move(*profile);
    }
    rewind(end);
  }
  declarations.push_back(std::move(declaration));
}


void VerilogParser::structure_dpi_declaration(
    SystemVerilogDpiDeclaration& declaration) {
  if (declaration.tokens.size() < 2) {
    return;
  }
  const auto& tokens = declaration.tokens;
  declaration.link_name_token = tokens[1];
  declaration.link_name = string_literal_text(tokens[1]);
  if (declaration.link_name == "DPI") {
    // The deprecated string is an error here; the message carries both
    // items the LRM requires (IEEE 1800-2023 35.5.4).
    error(
        tokens[1],
        "FSIM-SV-SEM-222",
        "\"DPI\" is deprecated and should be replaced with \"DPI-C\"; use of "
        "the \"DPI-C\" string may require changes in the DPI application's "
        "C code");
  } else if (declaration.link_name != "DPI-C") {
    error(
        tokens[1],
        "FSIM-SV-SEM-222",
        "DPI declarations require the link string \"DPI-C\"");
  }

  std::size_t position = 2;
  if (position < tokens.size()
      && (dpi_word(tokens[position], "pure")
          || dpi_word(tokens[position], "context"))) {
    declaration.qualifier_token = tokens[position];
    declaration.qualifier = tokens[position].text == "pure"
        ? SystemVerilogDpiQualifier::Pure
        : SystemVerilogDpiQualifier::Context;
    ++position;
  }

  if (position + 1 < tokens.size()
      && tokens[position].kind == TokenKind::Identifier
      && tokens[position + 1].kind == TokenKind::Assign) {
    declaration.c_identifier_token = tokens[position];
    declaration.c_identifier = tokens[position].text;
    position += 2;
  }
  if (declaration.c_identifier
      && !valid_c_identifier(*declaration.c_identifier)) {
    error(
        *declaration.c_identifier_token,
        "FSIM-SV-SEM-226",
        "a DPI C linkage name must be a portable C identifier");
  }

  if (position >= tokens.size()
      || (!dpi_word(tokens[position], "function")
          && !dpi_word(tokens[position], "task"))) {
    const auto& location = position < tokens.size()
        ? tokens[position]
        : tokens.back();
    error(
        location,
        "FSIM-SV-PARSE-325",
        "expected 'function' or 'task' in DPI declaration");
    return;
  }
  declaration.callable_token = tokens[position];
  const auto callable_position = position;
  declaration.callable_kind = tokens[position].text == "function"
      ? SystemVerilogDpiCallableKind::Function
      : SystemVerilogDpiCallableKind::Task;
  ++position;

  std::optional<std::size_t> name_position;
  if (declaration.direction == SystemVerilogDpiDirection::Export
      || declaration.callable_kind == SystemVerilogDpiCallableKind::Task) {
    if (position < tokens.size()
        && tokens[position].kind == TokenKind::Identifier
        && !keyword_reserved(keyword_set_, tokens[position].text)) {
      name_position = position;
    }
  } else {
    for (std::size_t index = position; index < tokens.size(); ++index) {
      if (tokens[index].kind == TokenKind::LeftParen) {
        if (index > position
            && tokens[index - 1].kind == TokenKind::Identifier
            && !keyword_reserved(
                keyword_set_, tokens[index - 1].text)) {
          name_position = index - 1;
        }
        break;
      }
      if (tokens[index].kind == TokenKind::Semicolon) {
        for (std::size_t candidate = index;
             candidate > position; --candidate) {
          if (tokens[candidate - 1].kind == TokenKind::Identifier) {
            if (!keyword_reserved(
                    keyword_set_, tokens[candidate - 1].text)) {
              name_position = candidate - 1;
              break;
            }
          }
        }
        break;
      }
    }
  }
  if (!name_position) {
    const auto& location = position < tokens.size()
        ? tokens[position]
        : tokens.back();
    error(
        location,
        "FSIM-SV-PARSE-326",
        "expected a SystemVerilog callable name in DPI declaration");
    return;
  }
  declaration.systemverilog_name_token = tokens[*name_position];
  declaration.systemverilog_name = tokens[*name_position].text;
  structure_dpi_profile(
      declaration, callable_position, *name_position);
}

void VerilogParser::structure_dpi_profile(
    SystemVerilogDpiDeclaration& declaration,
    const std::size_t callable_position,
    const std::size_t name_position) {
  const auto& tokens = declaration.tokens;
  declaration.profile_tokens.assign(
      tokens.begin() + static_cast<std::ptrdiff_t>(callable_position),
      tokens.end());
  declaration.profile_span = span_from(
      tokens[callable_position], tokens.back());

  if (declaration.direction == SystemVerilogDpiDirection::Export) {
    if (declaration.qualifier != SystemVerilogDpiQualifier::None) {
      error(
          *declaration.qualifier_token,
          "FSIM-SV-SEM-223",
          "a DPI export cannot have a pure or context qualifier");
    }
    if (name_position + 1U >= tokens.size()
        || tokens[name_position + 1U].kind != TokenKind::Semicolon) {
      error(
          tokens[name_position],
          "FSIM-SV-PARSE-327",
          "a DPI export contains only its callable kind and name");
    }
    return;
  }

  if (declaration.qualifier == SystemVerilogDpiQualifier::Pure
      && declaration.callable_kind == SystemVerilogDpiCallableKind::Task) {
    error(
        *declaration.qualifier_token,
        "FSIM-SV-SEM-224",
        "an imported DPI task cannot be pure");
  }
  if (declaration.callable_kind == SystemVerilogDpiCallableKind::Function) {
    declaration.return_type_tokens.assign(
        tokens.begin()
            + static_cast<std::ptrdiff_t>(callable_position + 1U),
        tokens.begin() + static_cast<std::ptrdiff_t>(name_position));
    if (declaration.return_type_tokens.empty()) {
      error(
          tokens[callable_position],
          "FSIM-SV-PARSE-328",
          "an imported DPI function requires a return type");
    }
  }

  const auto left = name_position + 1U;
  if (left >= tokens.size()
      || tokens[left].kind != TokenKind::LeftParen) {
    error(
        tokens[name_position],
        "FSIM-SV-PARSE-327",
        "an imported DPI callable requires a parenthesized formal profile");
    return;
  }
  const auto right = matching_right_parenthesis(tokens, left);
  if (!right || *right + 1U >= tokens.size()
      || tokens[*right + 1U].kind != TokenKind::Semicolon
      || *right + 2U != tokens.size()) {
    error(
        tokens[left],
        "FSIM-SV-PARSE-327",
        "an imported DPI formal profile must be balanced and end at ';'");
    return;
  }
  declaration.formal_tokens.assign(
      tokens.begin() + static_cast<std::ptrdiff_t>(left + 1U),
      tokens.begin() + static_cast<std::ptrdiff_t>(*right));
  if (declaration.formal_tokens.empty()) {
    return;
  }

  const auto parse_formal = [&](const std::size_t first,
                                const std::size_t last) {
    if (first == last) {
      error(
          tokens[left],
          "FSIM-SV-PARSE-328",
          "a DPI formal profile contains an empty formal");
      return;
    }
    SystemVerilogDpiFormal formal;
    formal.tokens.assign(
        tokens.begin() + static_cast<std::ptrdiff_t>(first),
        tokens.begin() + static_cast<std::ptrdiff_t>(last));
    formal.span = span_from(tokens[first], tokens[last - 1U]);
    std::size_t position = first;
    const bool const_reference = position + 1U < last
        && dpi_word(tokens[position], "const")
        && dpi_word(tokens[position + 1U], "ref");
    const bool reference = position < last
        && dpi_word(tokens[position], "ref");
    if (const_reference) {
      formal.const_reference = true;
      formal.direction = PortDirection::Ref;
      formal.direction_token = tokens[position + 1U];
      position += 2U;
    } else if (reference) {
      formal.direction = PortDirection::Ref;
      formal.direction_token = tokens[position];
      ++position;
    } else if (position < last
               && contains_word(
                   {"input", "output", "inout"},
                   tokens[position].text)) {
      formal.direction_token = tokens[position];
      formal.direction = tokens[position].text == "output"
          ? PortDirection::Output
          : tokens[position].text == "inout"
              ? PortDirection::Inout
              : PortDirection::Input;
      ++position;
    }
    if (formal.direction == PortDirection::Ref) {
      error(
          *formal.direction_token,
          "FSIM-SV-SEM-227",
          "a DPI import formal cannot use ref or const ref passing");
    }

    std::size_t parentheses{};
    std::size_t brackets{};
    std::size_t braces{};
    std::size_t assign = last;
    std::optional<std::size_t> formal_name;
    for (std::size_t index = position; index < last; ++index) {
      const bool top_level = parentheses == 0
          && brackets == 0 && braces == 0;
      if (top_level && tokens[index].kind == TokenKind::Assign) {
        assign = index;
        break;
      }
      if (top_level && tokens[index].kind == TokenKind::Identifier
          && !keyword_reserved(keyword_set_, tokens[index].text)) {
        formal_name = index;
      }
      if (tokens[index].kind == TokenKind::LeftParen) ++parentheses;
      else if (tokens[index].kind == TokenKind::RightParen
               && parentheses > 0) --parentheses;
      else if (tokens[index].kind == TokenKind::LeftBracket) ++brackets;
      else if (tokens[index].kind == TokenKind::RightBracket
               && brackets > 0) --brackets;
      else if (tokens[index].kind == TokenKind::LeftBrace) ++braces;
      else if (tokens[index].kind == TokenKind::RightBrace
               && braces > 0) --braces;
    }
    if (position == assign) {
      error(
          tokens[first],
          "FSIM-SV-PARSE-328",
          "a DPI formal requires a type");
      return;
    }
    const bool has_name = formal_name && *formal_name > position;
    const auto type_end = has_name ? *formal_name : assign;
    formal.type_tokens.assign(
        tokens.begin() + static_cast<std::ptrdiff_t>(position),
        tokens.begin() + static_cast<std::ptrdiff_t>(type_end));
    if (has_name) {
      formal.name = tokens[*formal_name].text;
      formal.name_token = tokens[*formal_name];
      formal.dimension_tokens.assign(
          tokens.begin() + static_cast<std::ptrdiff_t>(*formal_name + 1U),
          tokens.begin() + static_cast<std::ptrdiff_t>(assign));
    }
    if (assign < last) {
      formal.default_tokens.assign(
          tokens.begin() + static_cast<std::ptrdiff_t>(assign + 1U),
          tokens.begin() + static_cast<std::ptrdiff_t>(last));
      if (!has_name || formal.direction != PortDirection::Input
          || formal.default_tokens.empty()) {
        error(
            tokens[assign],
            "FSIM-SV-SEM-227",
            "a DPI default requires a named input formal and an expression");
      }
    }
    declaration.formals.push_back(std::move(formal));
  };

  std::size_t first = left + 1U;
  std::size_t parentheses{};
  std::size_t brackets{};
  std::size_t braces{};
  for (std::size_t position = first; position < *right; ++position) {
    if (tokens[position].kind == TokenKind::Comma
        && parentheses == 0 && brackets == 0 && braces == 0) {
      parse_formal(first, position);
      first = position + 1U;
      continue;
    }
    if (tokens[position].kind == TokenKind::LeftParen) ++parentheses;
    else if (tokens[position].kind == TokenKind::RightParen
             && parentheses > 0) --parentheses;
    else if (tokens[position].kind == TokenKind::LeftBracket) ++brackets;
    else if (tokens[position].kind == TokenKind::RightBracket
             && brackets > 0) --brackets;
    else if (tokens[position].kind == TokenKind::LeftBrace) ++braces;
    else if (tokens[position].kind == TokenKind::RightBrace
             && braces > 0) --braces;
  }
  parse_formal(first, *right);
  if (declaration.qualifier == SystemVerilogDpiQualifier::Pure
      && std::ranges::any_of(
          declaration.formals,
          [](const SystemVerilogDpiFormal& formal) {
            return formal.direction != PortDirection::Input;
          })) {
    error(
        *declaration.qualifier_token,
        "FSIM-SV-SEM-225",
        "a pure DPI function can have only input formals");
  }
}

bool VerilogParser::compilation_unit_class_method_definition_start() const {
  std::optional<std::size_t> candidate;
  std::size_t parentheses{};
  std::size_t brackets{};
  for (std::size_t lookahead{};
       !at(TokenKind::EndOfFile, lookahead); ++lookahead) {
    const bool top_level = parentheses == 0 && brackets == 0;
    // A parameter value list (`C#(T)`) in the return type is not the
    // formal list.
    const bool parameter_list = lookahead > 0
        && at(TokenKind::Hash, lookahead - 1U);
    if (top_level && !parameter_list
        && (at(TokenKind::LeftParen, lookahead)
            || at(TokenKind::Semicolon, lookahead))) {
      break;
    }
    if (top_level
        && ((at(TokenKind::Identifier, lookahead)
                && !keyword_reserved(
                    keyword_set_, current(lookahead).text))
            || current(lookahead).text == "new")) {
      candidate = lookahead;
    }
    if (at(TokenKind::LeftParen, lookahead)) ++parentheses;
    else if (at(TokenKind::RightParen, lookahead)
             && parentheses > 0) --parentheses;
    else if (at(TokenKind::LeftBracket, lookahead)) ++brackets;
    else if (at(TokenKind::RightBracket, lookahead)
             && brackets > 0) --brackets;
  }
  return candidate && *candidate > 0
      && at(TokenKind::Scope, *candidate - 1U);
}

void VerilogParser::resolve_dpi_declarations(
    std::vector<SystemVerilogDpiDeclaration>& declarations,
    const std::vector<FunctionDeclaration>& functions,
    const std::vector<TaskDeclaration>& tasks) {
  std::unordered_set<std::string> systemverilog_names;
  std::unordered_set<std::string> export_linkage_names;
  for (auto& declaration : declarations) {
    const auto before = diagnostics_.size();
    if (declaration.systemverilog_name.empty()) {
      continue;
    }
    declaration.linkage_name = declaration.c_identifier.value_or(
        declaration.systemverilog_name);
    if (!systemverilog_names.insert(
            declaration.systemverilog_name).second) {
      error(
          *declaration.systemverilog_name_token,
          "FSIM-SV-SEM-228",
          "duplicate DPI declaration for SystemVerilog name '"
              + declaration.systemverilog_name + "'");
    }

    const auto function = std::ranges::find(
        functions,
        declaration.systemverilog_name,
        &FunctionDeclaration::name);
    const auto task = std::ranges::find(
        tasks,
        declaration.systemverilog_name,
        &TaskDeclaration::name);
    if (declaration.direction == SystemVerilogDpiDirection::Import) {
      if (function != functions.end() || task != tasks.end()) {
        error(
            *declaration.systemverilog_name_token,
            "FSIM-SV-SEM-229",
            "DPI import conflicts with native callable '"
                + declaration.systemverilog_name + "'");
      }
      if (declaration.validated && diagnostics_.size() == before) {
        const auto profile = canonical_dpi_import_profile(declaration);
        const auto [existing, inserted] = dpi_import_linkage_profiles_.emplace(
            declaration.linkage_name, profile);
        if (!inserted && existing->second != profile) {
          error(
              *declaration.systemverilog_name_token,
              "FSIM-SV-SEM-393",
              "DPI imports sharing C linkage name '"
                  + declaration.linkage_name
                  + "' require compatible callable profiles");
        }
      }
    } else {
      if (!export_linkage_names.insert(declaration.linkage_name).second) {
        error(
            *declaration.systemverilog_name_token,
            "FSIM-SV-SEM-228",
            "duplicate DPI export C linkage name '"
                + declaration.linkage_name + "'");
      }
      const bool function_export = declaration.callable_kind
          == SystemVerilogDpiCallableKind::Function;
      if ((function_export && function == functions.end())
          || (!function_export && task == tasks.end())) {
        error(
            *declaration.systemverilog_name_token,
            "FSIM-SV-SEM-230",
            "DPI export does not resolve to a same-kind native callable '"
                + declaration.systemverilog_name + "'");
      } else {
        SystemVerilogDpiResolvedProfile profile;
        if (function_export) {
          profile.return_type = function->return_type;
          profile.callable_span = function->span;
          for (const auto& argument : function->arguments) {
            profile.formals.push_back({
                argument.reference ? PortDirection::Ref
                                   : argument.direction,
                argument.type,
                argument.name,
                argument.reference,
                argument.span});
          }
        } else {
          profile.callable_span = task->span;
          for (const auto& argument : task->arguments) {
            profile.formals.push_back({
                argument.reference ? PortDirection::Ref
                                   : argument.direction,
                argument.type,
                argument.name,
                argument.reference,
                argument.span});
          }
        }
        declaration.resolved_profile = std::move(profile);
      }
    }
    declaration.validated = declaration.validated
        && diagnostics_.size() == before;
  }
}

namespace {

[[nodiscard]] std::string dpi_token_words(const std::vector<Token>& tokens) {
  std::string text;
  for (const auto& token : tokens) {
    text += token.text;
    text += ' ';
  }
  return text;
}

[[nodiscard]] std::string dpi_data_type(const std::vector<Token>& tokens) {
  const bool implicit = tokens.empty()
      || tokens.front().kind == TokenKind::LeftBracket
      || dpi_word(tokens.front(), "signed")
      || dpi_word(tokens.front(), "unsigned");
  return (implicit ? std::string { "logic " } : std::string { })
      + dpi_token_words(tokens);
}

// It is erroneous to declare an exported subroutine's formal as a dynamic
// array; an open array is an import's alone (IEEE 1800-2023 35.5.6,
// 35.5.6.1).
[[nodiscard]] bool dpi_dynamic_dimension(const std::vector<Token>& dimension) {
  for (std::size_t at = 0; at + 1U < dimension.size(); ++at) {
    if (dimension[at].kind == TokenKind::LeftBracket
        && (dimension[at + 1U].kind == TokenKind::RightBracket
            || dimension[at + 1U].text == "$"
            || dimension[at + 1U].text == "*")) {
      return true;
    }
  }
  return false;
}

// The directions of the formals of the callable an export declaration
// names, in the scope whose callables are given.
template <typename Functions, typename Tasks>
[[nodiscard]] std::optional<std::vector<std::pair<PortDirection, bool>>>
dpi_export_formals(
    const SystemVerilogDpiDeclaration& declaration,
    const Functions& functions,
    const Tasks& tasks) {
  const auto& name = declaration.systemverilog_name;
  std::vector<std::pair<PortDirection, bool>> formals;
  if (declaration.callable_kind == SystemVerilogDpiCallableKind::Function) {
    const auto function = std::ranges::find_if(functions,
        [&](const FunctionDeclaration& candidate) {
          return candidate.name == name;
        });
    if (function == functions.end()) return std::nullopt;
    for (const auto& argument : function->arguments) {
      formals.emplace_back(argument.direction, argument.reference);
    }
  } else {
    const auto task = std::ranges::find_if(tasks,
        [&](const TaskDeclaration& candidate) {
          return candidate.name == name;
        });
    if (task == tasks.end()) return std::nullopt;
    for (const auto& argument : task->arguments) {
      formals.emplace_back(argument.direction, argument.reference);
    }
  }
  return formals;
}

constexpr std::string_view dpi_serve_import =
    "import \"DPI-C\" context function int __fsim_dpi_export_serve("
    "input string names, input string scope);\n";

// The generated item of a DPI export service: an import with the role the
// runtime serves it with.
[[nodiscard]] DpiGeneratedItem dpi_generated_import(
    std::string text, const support::DpiHiddenImportRole role) {
  DpiGeneratedItem item;
  item.text = std::move(text);
  item.import_role = role;
  return item;
}

// The generated item of a DPI export service: a function or task with its
// role.
[[nodiscard]] DpiGeneratedItem dpi_generated_callable(
    std::string text, const support::DpiExportCallableRole role) {
  DpiGeneratedItem item;
  item.text = std::move(text);
  item.callable_role = role;
  return item;
}

// The `case` items of a step: the ordinals follow the linkage list.
[[nodiscard]] std::string dpi_export_cases(
    std::string_view linkages, const std::string_view tag) {
  std::string text;
  std::size_t ordinal {};
  while (!linkages.empty()) {
    const auto space = linkages.find(' ');
    text += std::to_string(++ordinal) + ": __fsim_dpi_export_call__"
        + std::string { linkages.substr(0U, space) } + std::string { tag }
        + "();\n";
    linkages = space == std::string_view::npos
        ? std::string_view { }
        : linkages.substr(space + 1U);
  }
  return text;
}

// Whether a declaration is one of the hidden imports of an export service.
[[nodiscard]] bool dpi_hidden_import(
    const SystemVerilogDpiDeclaration& declaration) {
  return declaration.hidden_role != support::DpiHiddenImportRole::none;
}

}  // namespace

void VerilogParser::parse_generated_dpi_items(
    const std::vector<DpiGeneratedItem>& items,
    const SourceSpan& span,
    DesignUnit& unit) {
  // Each item declares what its role says it is; the roles are set on the
  // declarations an item adds.
  for (const auto& item : items) {
    const auto imports = unit.systemverilog_dpi_declarations.size();
    const auto functions = unit.functions.size();
    const auto tasks = unit.tasks.size();
    parse_generated_items(synthetic_tokens(item.text, span), span, unit);
    for (auto at = imports; at < unit.systemverilog_dpi_declarations.size();
         ++at) {
      auto& declaration = unit.systemverilog_dpi_declarations[at];
      declaration.hidden_role = item.import_role;
      declaration.export_result = item.export_result;
      declaration.export_flows = item.export_flows;
    }
    for (auto at = functions; at < unit.functions.size(); ++at) {
      unit.functions[at].dpi_export_role = item.callable_role;
    }
    for (auto at = tasks; at < unit.tasks.size(); ++at) {
      unit.tasks[at].dpi_export_role = item.callable_role;
    }
  }
}

bool VerilogParser::dpi_export_wrapper(
    const SystemVerilogDpiDeclaration& declaration,
    const std::vector<std::pair<PortDirection, bool>>& formals,
    const CallableTypeTokens& tokens,
    const std::string_view tag,
    const std::string_view callable,
    const std::string_view end_callable,
    std::vector<DpiGeneratedItem>& items) {
  const bool function_export = declaration.callable_kind
      == SystemVerilogDpiCallableKind::Function;
  const auto& name = declaration.systemverilog_name;
  const auto linkage = declaration.c_identifier.value_or(name);
  if (formals.size() != tokens.formals.size()) return false;
  if (std::ranges::any_of(tokens.formals, [&](const auto& formal) {
        return dpi_dynamic_dimension(formal.first)
            || dpi_dynamic_dimension(formal.second);
      })) {
    error(
        *declaration.systemverilog_name_token,
        "FSIM-SV-SEM-462",
        "the exported DPI subroutine '" + name
            + "' has a dynamic array or open array formal argument; "
              "only imports can have open arrays (IEEE 1800-2023 35.5.6, "
              "35.5.6.1)");
    return false;
  }
  const bool result = function_export
      && !(tokens.result.size() == 1U
          && dpi_word(tokens.result.front(), "void"));
  std::string mask { result ? 'r' : 'v' };
  std::vector<support::DpiExportFlow> flows;
  std::string outputs;
  std::string inputs;
  std::string locals;
  std::string actuals;
  for (std::size_t index = 0; index < formals.size(); ++index) {
    const auto formal = "__a" + std::to_string(index);
    const auto type = dpi_data_type(tokens.formals[index].first);
    const auto dimensions = dpi_token_words(tokens.formals[index].second);
    const auto separator = index == 0 ? "" : ", ";
    // i: the export reads the C value; o: C reads the export's value;
    // b: both.
    const auto flow = formals[index].second ? support::DpiExportFlow::inout
        : formals[index].first == PortDirection::Input
            ? support::DpiExportFlow::input
        : formals[index].first == PortDirection::Output
            ? support::DpiExportFlow::output
            : support::DpiExportFlow::inout;
    flows.push_back(flow);
    mask += flow == support::DpiExportFlow::input    ? 'i'
        : flow == support::DpiExportFlow::output ? 'o'
                                                 : 'b';
    outputs += separator + ("output " + type + formal + ' ' + dimensions);
    inputs += ", input " + type + formal + ' ' + dimensions;
    locals += type + formal + ' ' + dimensions + ";\n";
    actuals += separator + formal;
  }
  // The names of the hidden imports carry the mask and the linkage name of
  // the export, and a tag after the linkage keeps the hidden imports of
  // different scopes apart; the runtime reads their roles, not their names.
  const auto arguments_import =
      "__fsim_dpi_export_args_" + mask + "__" + linkage + std::string { tag };
  const auto return_import =
      "__fsim_dpi_export_return_" + mask + "__" + linkage + std::string { tag };
  auto arguments_item = dpi_generated_import(
      "import \"DPI-C\" function void " + arguments_import + "("
          + outputs + ");\n",
      support::DpiHiddenImportRole::arguments);
  arguments_item.export_result = result;
  arguments_item.export_flows = flows;
  auto return_item = dpi_generated_import(
      "import \"DPI-C\" function void " + return_import + "("
          + (result ? "input " + dpi_data_type(tokens.result) + "__r" : "")
          + (result ? inputs : inputs.empty() ? "" : inputs.substr(2))
          + ");\n",
      support::DpiHiddenImportRole::results);
  return_item.export_result = result;
  return_item.export_flows = std::move(flows);
  items.push_back(std::move(arguments_item));
  items.push_back(std::move(return_item));
  items.push_back(dpi_generated_callable(
      std::string { callable } + "__fsim_dpi_export_call__" + linkage
          + std::string { tag } + "();\n"
          + locals + (result ? dpi_data_type(tokens.result) + "__r;\n" : "")
          + arguments_import + "(" + actuals + ");\n"
          + (result ? "__r = " : "") + name + "(" + actuals + ");\n"
          + return_import + "(" + (result ? "__r" : "")
          + (result && !actuals.empty() ? ", " : "") + actuals + ");\n"
          + std::string { end_callable },
      support::DpiExportCallableRole::call));
  return true;
}

void VerilogParser::generate_dpi_export_service(
    DesignUnit& unit,
    const std::vector<SystemVerilogDpiDeclaration>& declarations,
    const std::unordered_map<std::string, CallableTypeTokens>& tokens,
    const bool compilation_unit) {
  // A context import's C code may call the exports of the scope its call
  // chain is in (IEEE 1800-2023 35.5.3). Each export gets a hidden task that
  // takes its actuals from the pending C call, calls the export, and hands
  // its result and outputs back; the service task runs those tasks until the
  // import's C code returns. An export call in another scope (after
  // svSetScope) takes the foreign arm: the lowerer runs the step task of
  // every other scope that declares exports, and the one whose scope the
  // call chain is in serves it. The exports of the compilation unit have a
  // step of their own that serves them in every scope (35.5.2). The
  // `__fsim_dpi_export_` imports are served by the DPI runtime, not by C
  // code.
  // Functions serve function exports, so that an import function called
  // from a function can call them (13.4.4); task exports need tasks.
  // A unit with context import tasks and no exports of its own serves
  // the exports of other scopes, which may be tasks.
  const bool has_exports = std::ranges::any_of(
      declarations,
      [](const SystemVerilogDpiDeclaration& declaration) {
        return declaration.direction == SystemVerilogDpiDirection::Export;
      });
  const bool task_exports = std::ranges::any_of(
      declarations,
      [&](const SystemVerilogDpiDeclaration& declaration) {
        return declaration.callable_kind
                == SystemVerilogDpiCallableKind::Task
            && (declaration.direction == SystemVerilogDpiDirection::Export
                || (!has_exports
                    && declaration.qualifier
                        == SystemVerilogDpiQualifier::Context));
      });
  const std::string callable =
      task_exports ? "task automatic " : "function automatic void ";
  const std::string end_callable =
      task_exports ? "endtask\n" : "endfunction\n";
  // Hidden imports of the compilation unit's package carry a tag, so that
  // they never share a linkage name with those of a module.
  const std::string_view tag = compilation_unit ? "__u" : "";
  std::vector<DpiGeneratedItem> items;
  std::string linkages;
  std::size_t exports {};
  std::optional<SourceSpan> span;
  // A module with a context import needs the service even without exports
  // of its own: the C code may set the scope of another instance.
  const bool package = unit.kind == UnitKind::SystemVerilogPackage;
  bool context_import {};
  for (const auto& declaration : declarations) {
    if (declaration.direction == SystemVerilogDpiDirection::Import
        && declaration.qualifier == SystemVerilogDpiQualifier::Context
        && declaration.validated
        && !dpi_hidden_import(declaration)) {
      context_import = true;
      if (!span) span = declaration.span;
    }
  }
  for (const auto& declaration : declarations) {
    if (declaration.direction != SystemVerilogDpiDirection::Export
        || !declaration.validated) {
      continue;
    }
    const bool function_export = declaration.callable_kind
        == SystemVerilogDpiCallableKind::Function;
    const auto& name = declaration.systemverilog_name;
    const auto linkage = declaration.c_identifier.value_or(name);
    const auto recorded = tokens.find(name);
    if (recorded == tokens.end()
        || recorded->second.function != function_export) {
      continue;
    }
    const auto formals = dpi_export_formals(
        declaration, unit.functions, unit.tasks);
    if (!formals
        || !dpi_export_wrapper(declaration, *formals, recorded->second, tag,
            callable, end_callable, items)) {
      continue;
    }
    linkages += (linkages.empty() ? "" : " ") + linkage;
    ++exports;
    if (!span) span = declaration.span;
  }
  if (!compilation_unit) {
    callable_type_tokens_.clear();
  }
  if (exports == 0 && (package || !context_import)) {
    return;
  }
  const bool serve_declared = std::ranges::any_of(
      declarations, [](const SystemVerilogDpiDeclaration& declaration) {
        return declaration.hidden_role == support::DpiHiddenImportRole::serve;
      });
  if (package) {
    // The compilation unit is no scope a call chain runs in: its exports
    // are served in whatever scope the chain is in, by a step the other
    // scopes' foreign arm runs (the scope text `$unit` stands for any).
    if (!serve_declared) {
      items.push_back(dpi_generated_import(
          std::string { dpi_serve_import },
          support::DpiHiddenImportRole::serve));
    }
    items.push_back(dpi_generated_callable(
        callable + "__fsim_dpi_export_step();\n"
            "int __k;\n"
            "__k = __fsim_dpi_export_serve(\"" + linkages
            + "\", \"$unit\");\n"
            "case (__k)\n"
        + dpi_export_cases(linkages, tag)
        + "default: __k = 0;\n"
            "endcase\n"
        + end_callable,
        support::DpiExportCallableRole::step));
    items.push_back(dpi_generated_callable(
        callable + "__fsim_dpi_export_step_hook();\n"
        + "__fsim_dpi_export_step();\n" + end_callable,
        support::DpiExportCallableRole::step_hook));
    parse_generated_dpi_items(items, *span, unit);
    return;
  }
  items.push_back(dpi_generated_import(
      "import \"DPI-C\" context function int __fsim_dpi_export_next("
      "input string names);\n",
      support::DpiHiddenImportRole::next));
  if (!serve_declared) {
    items.push_back(dpi_generated_import(
        std::string { dpi_serve_import },
        support::DpiHiddenImportRole::serve));
  }
  items.push_back(dpi_generated_import(
      "import \"DPI-C\" function void __fsim_dpi_export_foreign();\n",
      support::DpiHiddenImportRole::foreign));
  items.push_back(dpi_generated_callable(
      callable + "__fsim_dpi_export_service();\n"
          "int __k;\n"
          "__k = __fsim_dpi_export_next(\"" + linkages + "\");\n"
          "while (__k != 0) begin\n"
          "case (__k)\n"
      + dpi_export_cases(linkages, tag)
      + "default: __fsim_dpi_export_foreign();\n"
          "endcase\n"
          "__k = __fsim_dpi_export_next(\"" + linkages + "\");\n"
          "end\n"
      + end_callable,
      support::DpiExportCallableRole::service));
  if (exports != 0) {
    // One step: serves the pending export call if the call chain is in
    // this scope, and does nothing otherwise.
    items.push_back(dpi_generated_callable(
        callable + "__fsim_dpi_export_step();\n"
            "int __k;\n"
            "__k = __fsim_dpi_export_serve(\"" + linkages + "\", \"\");\n"
            "case (__k)\n"
        + dpi_export_cases(linkages, tag)
        + "default: __k = 0;\n"
            "endcase\n"
        + end_callable,
        support::DpiExportCallableRole::step));
    items.push_back(dpi_generated_callable(
        callable + "__fsim_dpi_export_step_hook();\n"
        + "__fsim_dpi_export_step();\n" + end_callable,
        support::DpiExportCallableRole::step_hook));
  }
  // The hook a context import's call site lowers; an instance without
  // exports of its own has the foreign arm only.
  items.push_back(dpi_generated_callable(
      callable
          + (exports != 0 ? "__fsim_dpi_export_hook();\n"
                          : "__fsim_dpi_export_hook_foreign();\n")
          + "__fsim_dpi_export_service();\n" + end_callable,
      exports != 0 ? support::DpiExportCallableRole::hook
                   : support::DpiExportCallableRole::hook_foreign));
  parse_generated_dpi_items(items, *span, unit);
}

void VerilogParser::finish_generate_block_dpi_exports(
    GenerateBody& body,
    std::vector<SystemVerilogDpiDeclaration> exports) {
  // An export declaration is in the scope of the function it exports (IEEE
  // 1800-2023 35.7). One whose callable the block does not define is the
  // module's own, as before.
  std::vector<SystemVerilogDpiDeclaration> local;
  for (auto& declaration : exports) {
    const bool function_export = declaration.callable_kind
        == SystemVerilogDpiCallableKind::Function;
    const auto& name = declaration.systemverilog_name;
    const bool defined = function_export
        ? std::ranges::any_of(body.functions,
              [&](const FunctionDeclaration& candidate) {
                return candidate.name == name;
              })
        : std::ranges::any_of(body.tasks,
              [&](const TaskDeclaration& candidate) {
                return candidate.name == name;
              });
    (defined ? local : generate_dpi_declarations_).push_back(
        std::move(declaration));
  }
  if (local.empty()) {
    return;
  }
  resolve_dpi_declarations(local, body.functions, body.tasks);
  for (const auto& declaration : local) {
    if (declaration.validated && declaration.resolved_profile) {
      generate_block_dpi_exports_.push_back(declaration);
    }
  }
  // A block's service, in the block's own scope: the export tasks, a step
  // that serves a pending call whose chain is in this block instance, and
  // the hook the lowerer runs for each instance of the block. The block's
  // hidden imports are declared in the module, as its other DPI
  // declarations are.
  const bool task_exports = std::ranges::any_of(local,
      [](const SystemVerilogDpiDeclaration& declaration) {
        return declaration.callable_kind
            == SystemVerilogDpiCallableKind::Task;
      });
  const std::string callable =
      task_exports ? "task automatic " : "function automatic void ";
  const std::string end_callable =
      task_exports ? "endtask\n" : "endfunction\n";
  const auto tag = "__b" + std::to_string(++dpi_export_block_tag_);
  std::vector<DpiGeneratedItem> items;
  std::string linkages;
  std::optional<SourceSpan> span;
  for (const auto& declaration : local) {
    if (!declaration.validated) continue;
    const bool function_export = declaration.callable_kind
        == SystemVerilogDpiCallableKind::Function;
    const auto& name = declaration.systemverilog_name;
    const auto linkage = declaration.c_identifier.value_or(name);
    const auto recorded = callable_type_tokens_.find(name);
    if (recorded == callable_type_tokens_.end()
        || recorded->second.function != function_export) {
      continue;
    }
    const auto formals = dpi_export_formals(
        declaration, body.functions, body.tasks);
    if (!formals
        || !dpi_export_wrapper(declaration, *formals, recorded->second, tag,
            callable, end_callable, items)) {
      continue;
    }
    linkages += (linkages.empty() ? "" : " ") + linkage;
    if (!span) span = declaration.span;
  }
  if (linkages.empty()) {
    return;
  }
  items.push_back(dpi_generated_import(std::string { dpi_serve_import },
      support::DpiHiddenImportRole::serve));
  items.push_back(dpi_generated_callable(
      callable + "__fsim_dpi_export_step_b" + tag + "();\n"
          "int __k;\n"
          "__k = __fsim_dpi_export_serve(\"" + linkages + "\", \"\");\n"
          "case (__k)\n"
      + dpi_export_cases(linkages, tag)
      + "default: __k = 0;\n"
          "endcase\n"
      + end_callable,
      support::DpiExportCallableRole::block_step));
  items.push_back(dpi_generated_callable(
      callable + "__fsim_dpi_export_block_hook" + tag
          + "();\n__fsim_dpi_export_step_b" + tag + "();\n" + end_callable,
      support::DpiExportCallableRole::block_hook));
  DesignUnit generated;
  generated.name = "__fsim_dpi_export_block";
  parse_generated_dpi_items(items, *span, generated);
  body.functions.insert(body.functions.end(),
      std::make_move_iterator(generated.functions.begin()),
      std::make_move_iterator(generated.functions.end()));
  body.tasks.insert(body.tasks.end(),
      std::make_move_iterator(generated.tasks.begin()),
      std::make_move_iterator(generated.tasks.end()));
  for (auto& declaration : generated.systemverilog_dpi_declarations) {
    // Each block repeats the serve import.
    if (std::ranges::none_of(generate_dpi_declarations_,
            [&](const SystemVerilogDpiDeclaration& existing) {
              return existing.direction == declaration.direction
                  && existing.systemverilog_name
                      == declaration.systemverilog_name;
            })) {
      generate_dpi_declarations_.push_back(std::move(declaration));
    }
  }
}

}  // namespace fsim::frontend
