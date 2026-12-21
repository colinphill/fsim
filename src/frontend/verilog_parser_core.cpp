// SPDX-License-Identifier: Apache-2.0
#include "verilog_parser_internal.hpp"
#include "fsim/frontend/systemverilog_standard_package.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/support/symbol.hpp"
#include "parser_support.hpp"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::frontend {

// The first standard revision that reserves a structural keyword.
std::optional<StandardRevision> structural_word_standard(
    const std::string_view word) {
  if (word == "config" || word == "generate" || word == "genvar") {
    return StandardRevision::Verilog2001;
  }
  if (contains_word(
          {"alias", "assert", "assume", "bind", "class", "clocking",
           "constraint", "cover", "covergroup", "export", "extends",
           "import", "interface", "modport", "package", "program",
           "property", "restrict", "sequence", "typedef", "virtual"},
          word)) {
    return StandardRevision::SystemVerilog2005;
  }
  if (word == "checker" || word == "let") {
    return StandardRevision::SystemVerilog2009;
  }
  if (word == "implements") {
    return StandardRevision::SystemVerilog2012;
  }
  return std::nullopt;
}

namespace {

[[nodiscard]] bool profile_has(
    const std::string_view profile,
    const std::string_view name) noexcept {
  std::size_t offset = 0;
  while (offset <= profile.size()) {
    const auto separator = profile.find(',', offset);
    const auto end = separator == std::string_view::npos
        ? profile.size()
        : separator;
    if (profile.substr(offset, end - offset) == name) {
      return true;
    }
    if (separator == std::string_view::npos) {
      break;
    }
    offset = separator + 1;
  }
  return false;
}

[[nodiscard]] KeywordSet compatibility_keyword_set(
    const StandardRevision revision,
    const std::string_view profile) {
  if (revision == StandardRevision::Verilog2001NoConfig
      && profile_has(profile, "configuration")) {
    return KeywordSet::Verilog2001;
  }
  if (!profile_has(profile, "keyword-profile")) {
    return keyword_set_for_standard_revision(revision);
  }
  switch (revision) {
  case StandardRevision::Verilog2005:
    return KeywordSet::Verilog2001;
  case StandardRevision::SystemVerilog2009:
  case StandardRevision::SystemVerilog2012:
  case StandardRevision::SystemVerilog2017:
  case StandardRevision::SystemVerilog2023:
    return KeywordSet::SystemVerilog2005;
  default:
    return keyword_set_for_standard_revision(revision);
  }
}

} // namespace

[[nodiscard]] std::optional<StandardRevision>
verilog_system_service_standard(const std::string_view name)
{
    if (contains_word(
            { "$fflush", "$ferror", "$fgetc", "$fgets", "$fread",
                "$fscanf", "$fseek", "$ftell", "$rewind", "$sscanf",
                "$q_add", "$q_exam", "$q_full", "$q_initialize",
                "$q_remove", "$sformat", "$signed", "$swrite", "$swriteb",
                "$swriteh", "$swriteo", "$test$plusargs", "$ungetc",
                "$unsigned", "$value$plusargs", "$writememb", "$writememh" },
            name)) {
        return StandardRevision::Verilog2001;
    }
    if (contains_word(
            { "$acos", "$acosh", "$asin", "$asinh", "$atan", "$atan2",
                "$atanh", "$ceil", "$clog2", "$cos", "$cosh", "$exp",
                "$floor", "$hypot", "$ln", "$log10", "$pow", "$sin",
                "$sinh", "$sqrt", "$tan", "$tanh" },
            name)) {
        return StandardRevision::Verilog2005;
    }
    if (contains_word(
            { "$assertcontrol", "$assertkill", "$assertoff", "$asserton",
                "$bits", "$bitstoshortreal", "$cast", "$changed",
                "$countbits", "$countones", "$dimensions", "$error", "$exit",
                "$coverage_control", "$coverage_get", "$coverage_get_max",
                "$coverage_merge", "$coverage_save", "$fatal", "$fell", "$get_coverage",
                "$high", "$increment", "$info", "$isunknown", "$isunbounded",
                "$left", "$low", "$onehot", "$onehot0", "$past", "$right",
                "$rose", "$sampled", "$sformatf", "$shortrealtobits", "$size",
                "$stable", "$system", "$typename",
                "$unpacked_dimensions", "$urandom", "$urandom_range",
                "$warning" },
            name)) {
        return StandardRevision::SystemVerilog2005;
    }
    if (contains_word(
            { "$assertfailoff", "$assertfailon", "$assertnonvacuouson",
                "$assertpassoff", "$assertpasson", "$assertvacuousoff",
                "$changed_gclk", "$changing_gclk", "$falling_gclk",
                "$fell_gclk", "$future_gclk", "$past_gclk", "$rising_gclk",
                "$rose_gclk", "$stable_gclk", "$steady_gclk" },
            name)) {
        return StandardRevision::SystemVerilog2009;
    }
    return std::nullopt;
}

VerilogParser::VerilogParser(LexResult lexed, bool system_verilog)
    : VerilogParser(
          std::move(lexed),
          system_verilog ? StandardRevision::SystemVerilog2017
                         : StandardRevision::Verilog2005) {}

VerilogParser::VerilogParser(
    LexResult lexed,
    const StandardRevision standard_revision)
    : VerilogParser(
          std::move(lexed), standard_revision, "none") {}

VerilogParser::VerilogParser(
    LexResult lexed,
    const StandardRevision standard_revision,
    std::string compatibility_profile,
    SystemVerilogPackageMemberLookup package_member_lookup,
    SystemVerilogPackageAssertionLookup package_assertion_lookup)
    : ParserBase(std::move(lexed.tokens),
                 std::move(lexed.diagnostics)),
      source_identities_(std::move(lexed.source_identities)),
      language_(language_for_standard_revision(standard_revision)),
      standard_revision_(standard_revision),
      compatibility_profile_(std::move(compatibility_profile)),
      keyword_set_(compatibility_keyword_set(
          standard_revision, compatibility_profile_)),
      package_member_lookup_(std::move(package_member_lookup)),
      package_assertion_lookup_(std::move(package_assertion_lookup)) {}

std::uint64_t VerilogParser::systemverilog_source_order() const noexcept
{
    if (language_ != Language::SystemVerilog2017 || synthetic_token_stream_) {
        return 0U;
    }
    return static_cast<std::uint64_t>(position()) + 1U;
}

ParseResult VerilogParser::run() {
    ParsedDesign design;
    parsed_design_ = &design;
    // An escaped identifier whose characters form a simple identifier
    // names that identifier (`\abc` is `abc`, IEEE 1800-2017 5.6.1),
    // unless it is a keyword.
    for (auto& token : tokens_) {
        if (token.kind != TokenKind::Identifier || token.text.size() < 2U
            || token.text.front() != '\\') {
            continue;
        }
        const auto name = std::string_view { token.text }.substr(1U);
        const bool simple = (std::isalpha(static_cast<unsigned char>(name.front()))
                                || name.front() == '_')
            && std::ranges::all_of(name, [](const char character) {
                   return std::isalnum(static_cast<unsigned char>(character))
                       || character == '_' || character == '$';
               });
        if (simple && !keyword_reserved(keyword_set_, name)) {
            token.text = std::string { name };
        } else if (token.text.back() != ' ') {
            // The terminating white space ends the name (5.6.1); the
            // identifier keeps one space so a following `.` or `[` in a
            // hierarchical name stays outside it (`top.\w.b .l2`).
            token.text.push_back(' ');
        }
        token.symbol = support::systemverilog_symbol(token.text);
    }
    if (language_ == Language::SystemVerilog2017) {
        std::set<std::string> prefixes;
        for (std::size_t index = 0U; index + 1U < tokens_.size(); ++index) {
            if (tokens_[index].kind == TokenKind::Identifier
                && tokens_[index + 1U].kind == TokenKind::Scope) {
                prefixes.insert(tokens_[index].text);
            }
        }
        design.systemverilog_scope_prefixes.assign(
            prefixes.begin(), prefixes.end());
    }
    // `this.super` names the base class object as `super` does (IEEE
    // 1800-2017 8.15).
    for (std::size_t index = 0U; index + 2U < tokens_.size(); ++index) {
        if (tokens_[index].kind == TokenKind::Identifier
            && tokens_[index].text == "this"
            && tokens_[index + 1U].kind == TokenKind::Dot
            && tokens_[index + 2U].kind == TokenKind::Identifier
            && tokens_[index + 2U].text == "super") {
            tokens_[index + 2U].span = cover(
                tokens_[index].span, tokens_[index + 2U].span);
            tokens_.erase(tokens_.begin() + static_cast<std::ptrdiff_t>(index),
                tokens_.begin() + static_cast<std::ptrdiff_t>(index + 2U));
        }
    }
    auto item_begin = position();
    auto item_units = design.units.size();
    while (!at_end()) {
        record_unit_digests(design, item_begin, item_units);
        item_begin = position();
        item_units = design.units.size();
        if (language_ == Language::SystemVerilog2017
            && match(TokenKind::Semicolon)) {
            // An empty compilation-unit item (IEEE 1800-2017 A.1.11).
            continue;
        }
        if (verilog_attribute_instance_start()) {
            parse_verilog_attribute_instances();
        } else if (language_ == Language::SystemVerilog2017
            && keyword("constraint") && at(TokenKind::Identifier, 1)
            && at(TokenKind::Scope, 2)) {
            // An out-of-block constraint `constraint C::c { ... }`
            // (IEEE 1800-2017 18.5.1).
            const auto start = advance();
            const auto owner = advance();
            advance();
            auto definition = parse_class_constraint(
                start, support::scoped_name(owner.text),
                SystemVerilogClassVisibility::Public,
                false, false, false);
            out_of_block_constraints_.emplace_back(
                owner.text, std::move(definition));
        } else if (language_ == Language::SystemVerilog2017
            && at(TokenKind::Identifier)
            && (current().text == "sequence" || current().text == "property")) {
            // A sequence or property declared in the compilation unit
            // (IEEE 1800-2023 3.12.1, 16.8, 16.12) is visible in the design
            // elements that follow it, which take a copy as they do of a
            // compilation-unit checker.
            compilation_unit_has_design_item_ = true;
            const auto declaration_start = advance();
            auto declaration = parse_assertion_declaration(declaration_start,
                declaration_start.text == "sequence"
                    ? SystemVerilogAssertionDeclarationKind::Sequence
                    : SystemVerilogAssertionDeclarationKind::Property);
            if (std::ranges::any_of(compilation_unit_checkers_,
                    [&](const auto& existing) {
                        return !declaration.name.empty()
                            && existing.name == declaration.name;
                    })) {
                error(declaration_start, "FSIM-SV-SEM-192",
                    "duplicate compilation-unit assertion declaration '"
                        + declaration.name + "'");
            } else {
                compilation_unit_checkers_.push_back(std::move(declaration));
            }
        } else if (match_keyword("checker")) {
            compilation_unit_has_design_item_ = true;
            const auto checker_start = previous();
            (void)require_standard(
                "a checker declaration",
                StandardRevision::SystemVerilog2009,
                checker_start,
                "FSIM-SV-PARSE-348");
            auto declaration = parse_assertion_declaration(
                checker_start,
                SystemVerilogAssertionDeclarationKind::Checker);
            if (std::ranges::any_of(
                    compilation_unit_checkers_,
                    [&](const auto& existing) {
                        return !declaration.name.empty()
                            && existing.name == declaration.name;
                    })) {
                error(
                    checker_start,
                    "FSIM-SV-SEM-192",
                    "duplicate compilation-unit checker declaration '"
                        + declaration.name + "'");
            } else {
                compilation_unit_checkers_.push_back(std::move(declaration));
            }
        } else if (time_declaration_start()) {
            const auto declaration = advance();
            parse_time_declaration(nullptr, declaration);
        } else if (
            match_keyword("module")
            || match_keyword("macromodule")) {
            compilation_unit_has_design_item_ = true;
            design.units.push_back(
                parse_scoped_unit(previous(), UnitKind::VerilogModule));
        } else if (match_keyword("extern")) {
            compilation_unit_has_design_item_ = true;
            const auto extern_token = previous();
            UnitKind kind { UnitKind::VerilogModule };
            Token declaration;
            if (match_keyword("module") || match_keyword("macromodule")) {
                declaration = previous();
            } else if (match_keyword("interface")) {
                kind = UnitKind::SystemVerilogInterface;
                declaration = previous();
            } else if (match_keyword("program")) {
                kind = UnitKind::SystemVerilogProgram;
                declaration = previous();
            } else {
                error(
                    extern_token,
                    "FSIM-SV-PARSE-353",
                    "extern must introduce a module, interface, or program declaration");
                skip_to_semicolon();
                continue;
            }
            auto unit = parse_module(declaration, kind, true);
            unit.span = cover(extern_token.span, unit.span);
            design.units.push_back(std::move(unit));
        } else if (match_keyword("config")) {
            compilation_unit_has_design_item_ = true;
            const auto config_token = previous();
            if (standard_revision_ == StandardRevision::Verilog2001NoConfig
                && !compatibility_enabled("configuration")) {
                error(
                    config_token,
                    "FSIM-SV-PARSE-348",
                    "configuration declarations are disabled by selected verilog-2001-noconfig; select verilog-2001 or verilog-2005");
            } else {
                (void)require_standard(
                    "a configuration declaration",
                    StandardRevision::Verilog2001,
                    config_token,
                    "FSIM-SV-PARSE-348");
            }
            design.units.push_back(
                parse_systemverilog_configuration(config_token));
        } else if (match_keyword("bind")) {
            compilation_unit_has_design_item_ = true;
            (void)require_standard(
                "a bind directive", StandardRevision::SystemVerilog2005,
                previous(), "FSIM-SV-PARSE-348");
            design.units.push_back(make_systemverilog_bind_unit(
                parse_systemverilog_bind(previous())));
        } else if (match_keyword("interface")) {
            compilation_unit_has_design_item_ = true;
            const auto interface_token = previous();
            (void)require_standard(
                "an interface declaration",
                StandardRevision::SystemVerilog2005,
                interface_token,
                "FSIM-SV-PARSE-348");
            if (match_keyword("class")) {
                (void)require_standard(
                    "an interface class",
                    StandardRevision::SystemVerilog2012,
                    previous(),
                    "FSIM-SV-PARSE-348");
                add_class_declaration(
                    design.systemverilog_classes,
                    parse_class(previous(), support::scoped_name("$unit"), false, true),
                    interface_token);
            } else {
                design.units.push_back(parse_scoped_unit(
                    interface_token, UnitKind::SystemVerilogInterface));
            }
        } else if (match_keyword("program")) {
            compilation_unit_has_design_item_ = true;
            const auto program_token = previous();
            (void)require_standard(
                "a program declaration",
                StandardRevision::SystemVerilog2005,
                program_token,
                "FSIM-SV-PARSE-348");
            if (at(TokenKind::Semicolon)) {
                parse_anonymous_program(design, program_token);
            } else {
                design.units.push_back(parse_scoped_unit(
                    program_token, UnitKind::SystemVerilogProgram));
            }
        } else if (
            at(TokenKind::Identifier) && current().text == "program") {
            compilation_unit_has_design_item_ = true;
            const auto program_token = advance();
            (void)require_standard(
                "a program declaration",
                StandardRevision::SystemVerilog2005,
                program_token,
                "FSIM-SV-PARSE-348");
            skip_to_semicolon();
        } else if (match_keyword("virtual")) {
            compilation_unit_has_design_item_ = true;
            const auto qualifier = previous();
            if (match_keyword("class")) {
                add_class_declaration(
                    design.systemverilog_classes,
                    parse_class(previous(), support::scoped_name("$unit"), true),
                    qualifier);
            } else {
                error(
                    qualifier,
                    "FSIM-SV-PARSE-254",
                    "compilation-unit 'virtual' must introduce a class");
                skip_to_semicolon();
            }
        } else if (match_keyword("class")) {
            compilation_unit_has_design_item_ = true;
            const auto declaration = previous();
            (void)require_standard(
                "a class declaration",
                StandardRevision::SystemVerilog2005,
                declaration,
                "FSIM-SV-PARSE-348");
            add_class_declaration(
                design.systemverilog_classes,
                parse_class(declaration, support::scoped_name("$unit")),
                declaration);
        } else if (keyword("typedef") && keyword("class", 1)) {
            compilation_unit_has_design_item_ = true;
            const auto declaration = advance();
            add_class_declaration(
                design.systemverilog_classes,
                parse_class_forward_declaration(declaration, support::scoped_name("$unit")),
                declaration);
        } else if (match_keyword("function")) {
            compilation_unit_has_design_item_ = true;
            const auto declaration = previous();
            // IEEE 1364-2005 has no compilation-unit scope (IEEE 1800-2017
            // 3.12.1).
            (void)require_standard(
                "a compilation-unit function",
                StandardRevision::SystemVerilog2005,
                declaration,
                "FSIM-SV-PARSE-348");
            if (compilation_unit_class_method_definition_start()) {
                design.systemverilog_class_method_definitions.push_back(
                    parse_class_out_of_block_method(
                        declaration, SystemVerilogClassMethodKind::Function));
            } else {
                // A compilation-unit function (IEEE 1800-2017 3.12.1).
                auto& unit = compilation_unit_package(declaration);
                const auto references = implicit_net_references_.size();
                unit.functions.push_back(parse_function(declaration));
                resolve_compilation_unit_references(references, unit.functions.back().name);
                record_compilation_unit_callable(unit.functions.back().name);
            }
        } else if (match_keyword("task")) {
            compilation_unit_has_design_item_ = true;
            const auto declaration = previous();
            // IEEE 1364-2005 has no compilation-unit scope (IEEE 1800-2017
            // 3.12.1).
            (void)require_standard(
                "a compilation-unit task",
                StandardRevision::SystemVerilog2005,
                declaration,
                "FSIM-SV-PARSE-348");
            if (compilation_unit_class_method_definition_start()) {
                design.systemverilog_class_method_definitions.push_back(
                    parse_class_out_of_block_method(
                        declaration, SystemVerilogClassMethodKind::Task));
            } else {
                // A compilation-unit task (IEEE 1800-2017 3.12.1).
                auto& unit = compilation_unit_package(declaration);
                const auto references = implicit_net_references_.size();
                unit.tasks.push_back(parse_task(declaration));
                resolve_compilation_unit_references(references, unit.tasks.back().name);
                record_compilation_unit_callable(unit.tasks.back().name);
            }
        } else if (match_keyword("primitive")) {
            compilation_unit_has_design_item_ = true;
            auto declaration = parse_udp_declaration(previous());
            const bool duplicate = std::ranges::any_of(
                                       design.udp_declarations,
                                       [&](const VerilogUdpDeclaration& existing) {
                                           return existing.name == declaration.name;
                                       })
                || std::ranges::any_of(
                    design.units, [&](const DesignUnit& existing) {
                        return existing.name == declaration.name;
                    });
            if (duplicate) {
                error(
                    previous(),
                    "FSIM-SV-SEM-135",
                    "duplicate Verilog design declaration '"
                        + declaration.name + "'");
            } else {
                design.udp_declarations.push_back(std::move(declaration));
            }
        } else if (match_keyword("package")) {
            compilation_unit_has_design_item_ = true;
            (void)require_standard(
                "a package declaration",
                StandardRevision::SystemVerilog2005,
                previous(),
                "FSIM-SV-PARSE-348");
            auto package = parse_package(previous());
            // An export names an item imported into the package from that
            // package (IEEE 1800-2017 26.6).
            for (const auto& exported : package.systemverilog_exports) {
                if (exported.package == "*") {
                    continue;
                }
                const bool imported = std::ranges::any_of(
                    package.systemverilog_imports,
                    [&](const SystemVerilogImport& candidate) {
                        return candidate.package == exported.package
                            && (exported.name.empty()
                                || candidate.name.empty()
                                || candidate.name == exported.name);
                    });
                if (!imported) {
                    Token anchor;
                    anchor.kind = TokenKind::Identifier;
                    anchor.text = exported.package;
                    anchor.span = exported.span;
                    error(anchor, "FSIM-SV-SEM-399",
                        "package export '"
                            + support::spelled(
                                support::scoped_name(exported.package).child(
                                    exported.name.empty()
                                        ? std::string { "*" }
                                        : exported.name))
                            + "' is not backed by an import of that package");
                }
            }
            // Its members are visible through imports, so a use of one is
            // not an implicit net (IEEE 1800-2023 26.3).
            package_members_.add(package);
            design.units.push_back(std::move(package));
        } else if (dpi_declaration_start("import")) {
            compilation_unit_has_design_item_ = true;
            const auto declaration = advance();
            parse_dpi_declaration(
                design.systemverilog_dpi_declarations,
                declaration,
                SystemVerilogDpiDirection::Import,
                SystemVerilogDpiOwnerKind::CompilationUnit,
                "$unit");
        } else if (dpi_declaration_start("export")) {
            compilation_unit_has_design_item_ = true;
            const auto declaration = advance();
            parse_dpi_declaration(
                design.systemverilog_dpi_declarations,
                declaration,
                SystemVerilogDpiDirection::Export,
                SystemVerilogDpiOwnerKind::CompilationUnit,
                "$unit");
        } else if (match_keyword("import")) {
            compilation_unit_has_design_item_ = true;
            (void)require_standard(
                "a package import",
                StandardRevision::SystemVerilog2005,
                previous(),
                "FSIM-SV-PARSE-348");
            const auto first_new = compilation_unit_imports_.size();
            parse_import_clause(
                compilation_unit_imports_, previous());
            for (auto position = first_new;
                 position < compilation_unit_imports_.size(); ++position) {
                compilation_unit_imports_[position].compilation_unit_scope = true;
            }
        } else if (at(TokenKind::Backtick)) {
            parse_directive();
        } else if (keyword("parameter") || keyword("localparam")
            || keyword("typedef") || keyword("const")
            || keyword("let") || keyword("nettype")
            || is_declaration_start()) {
            compilation_unit_has_design_item_ = true;
            parse_compilation_unit_declaration();
        } else if (at(TokenKind::Identifier)
            && structural_word_standard(current().text)) {
            const auto later_structure = advance();
            if (later_structure.text == "config"
                && standard_revision_
                    == StandardRevision::Verilog2001NoConfig
                && !compatibility_enabled("configuration")) {
                error(
                    later_structure,
                    "FSIM-SV-PARSE-348",
                    "configuration declarations are disabled by selected verilog-2001-noconfig; select verilog-2001 or verilog-2005");
            } else {
                (void)require_standard(
                    "structural form '" + later_structure.text + "'",
                    *structural_word_standard(later_structure.text),
                    later_structure,
                    "FSIM-SV-PARSE-348");
            }
            skip_to_semicolon();
        } else {
            const auto unexpected = advance();
            error(unexpected, "FSIM-SV-UNSUPPORTED-001",
                "unsupported compilation-unit item '" + unexpected.text + "'");
            skip_to_semicolon();
        }
    }
    record_unit_digests(design, item_begin, item_units);
    for (const auto& name : deferred_checker_units_) {
        const auto unit = std::ranges::find(
            design.units, name, &DesignUnit::name);
        if (unit == design.units.end()) {
            continue;
        }
        for (const auto& checker : compilation_unit_checkers_) {
            if (std::ranges::none_of(
                    unit->systemverilog_assertion_declarations,
                    [&](const SystemVerilogAssertionDeclaration& declaration) {
                        return declaration.kind == checker.kind
                            && declaration.name == checker.name;
                    })) {
                unit->systemverilog_assertion_declarations.push_back(checker);
            }
        }
        resolve_unit_checkers(*unit);
    }
    deferred_checker_units_.clear();
    link_out_of_block_constraints(design);
    resolve_generic_interface_types(design);
    // A compilation-unit type names a declared type (IEEE 1800-2017 6.18),
    // and a forward type declaration is completed.
    if (compilation_unit_package_) {
        std::unordered_set<std::string> types(
            known_class_names_.begin(), known_class_names_.end());
        for (const auto& alias : compilation_unit_package_->type_aliases) {
            types.insert(alias.name);
        }
        for (const auto& item : compilation_unit_package_->systemverilog_classes) {
            types.insert(item.name);
        }
        for (const auto& unit : design.units) {
            for (const auto& alias : unit.type_aliases) {
                types.insert(alias.name);
            }
            // `typedef virtual I v_t;` names an interface (25.9).
            if (unit.kind == UnitKind::SystemVerilogInterface) {
                types.insert(unit.name);
            }
        }
        for (const auto& forward : compilation_unit_forward_types_) {
            if (!types.contains(forward.text)) {
                error(forward, "FSIM-SV-SEM-418",
                    "forward type '" + forward.text + "' is never defined");
            }
        }
        // (A type may come from an imported package; STD's import is implicit.)
        if (std::ranges::all_of(compilation_unit_imports_, [](const SystemVerilogImport& item) {
                return item.package == "std" || item.compilation_unit_package;
            })) {
            for (const auto& alias : compilation_unit_package_->type_aliases) {
                const auto& named = alias.type.named_type;
                if (!named.empty() && named.find_first_of(":.#") == std::string::npos
                    && !alias.type.systemverilog_virtual_interface
                    && !types.contains(named)) {
                    diagnostics_.push_back({ DiagnosticSeverity::Error, "FSIM-SV-SEM-418",
                        "type '" + named + "' is not declared", alias.span, { } });
                }
            }
        }
    }
    compilation_unit_forward_types_.clear();
    // Compilation-unit DPI declarations bind the `$unit` callables (IEEE
    // 1800-2017 35.5.4), wherever the export appears.
    {
        // The compilation unit's exports are served in every scope (IEEE
        // 1800-2023 35.5.2, 35.5.3); the package that holds its callables
        // declares the service, whose own hidden imports resolve with it.
        if (compilation_unit_package_) {
            generate_dpi_export_service(
                *compilation_unit_package_,
                design.systemverilog_dpi_declarations,
                compilation_unit_callable_tokens_, true);
            resolve_dpi_declarations(
                compilation_unit_package_->systemverilog_dpi_declarations,
                compilation_unit_package_->functions,
                compilation_unit_package_->tasks);
        }
        static const std::vector<FunctionDeclaration> no_functions;
        static const std::vector<TaskDeclaration> no_tasks;
        resolve_dpi_declarations(
            design.systemverilog_dpi_declarations,
            compilation_unit_package_ ? compilation_unit_package_->functions
                                      : no_functions,
            compilation_unit_package_ ? compilation_unit_package_->tasks
                                      : no_tasks);
    }
    if (compilation_unit_package_) {
        compilation_unit_package_->span = cover(
            compilation_unit_package_->span, previous().span);
        design.units.insert(
            design.units.begin(), std::move(*compilation_unit_package_));
        compilation_unit_package_.reset();
    }
    compilation_unit_callable_tokens_.clear();
    if (!keyword_stack_.empty()) {
        error(
            current(),
            "FSIM-SV-PP-038",
            "unterminated `begin_keywords region");
        keyword_stack_.clear();
    }
    if (const auto package = systemverilog_standard_package(
            standard_revision_)) {
        for (auto& unit : design.units) {
            unit.systemverilog_standard_package
                = SystemVerilogStandardPackageProvenance {
                    std::string { package->revision },
                    std::string { package->declaration_identity },
                };
        }
    }
    finish_unit_digests(design);
    normalize_udp_instances(design);
    design.systemverilog_token_count = tokens_.size();
    return ParseResult { std::move(design), std::move(diagnostics_) };
}

namespace {

void hash_number(support::Xxh64& state, const std::uint64_t value)
{
    std::array<std::byte, 8U> bytes { };
    for (std::size_t index = 0U; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>((value >> (8U * index)) & 0xffU);
    }
    state.update(bytes);
}

void hash_text(support::Xxh64& state, const std::string_view text)
{
    hash_number(state, text.size());
    state.update(text);
}

} // namespace

// A `__FILE__` expansion spells the name of the file the preprocessor read,
// which depends on where the project lies; a digest takes the file's
// identity (source_identities_) in its place, as the compiled design does
// when it relocates the text to the file's logical name.
std::string VerilogParser::location_independent_text(const Token& token) const
{
    const std::string_view source { token.span.source_name };
    const auto identity = source_identities_.find(source);
    if (identity == source_identities_.end()) {
        return token.text;
    }
    if (token.generated_text == GeneratedTextKind::systemverilog_file_macro) {
        return identity->second;
    }
    auto value = decode_systemverilog_string_literal(token.text)
                     .value_or(token.text);
    if (!source.empty()) {
        for (auto at = value.find(source); at != std::string::npos;
             at = value.find(source, at + identity->second.size())) {
            value.replace(at, source.size(), identity->second);
        }
    }
    return value;
}

void VerilogParser::record_unit_digests(ParsedDesign& design,
    const std::size_t begin, const std::size_t first_unit)
{
    const auto end = std::min(position(), tokens_.size());
    if (begin >= end) {
        return;
    }
    support::Xxh64 state;
    // The digest covers the item's text; the application adds the file that
    // holds it (only copies of one file's text are one unit), named the way
    // its cache keys name sources.
    for (std::size_t index = begin; index < end; ++index) {
        const auto& token = tokens_[index];
        hash_number(state, static_cast<std::uint64_t>(token.kind));
        hash_number(state, static_cast<std::uint64_t>(token.generated_text));
        if (token.generated_text == GeneratedTextKind::none) {
            hash_text(state, token.text);
        } else {
            hash_text(state, location_independent_text(token));
        }
    }
    const auto digest = state.finish();
    if (design.units.size() <= first_unit) {
        hash_number(compilation_unit_items_digest_, digest);
        return;
    }
    for (auto index = first_unit; index < design.units.size(); ++index) {
        design.units[index].content_digest = digest;
    }
}

void VerilogParser::finish_unit_digests(ParsedDesign& design)
{
    const auto items = compilation_unit_items_digest_.finish();
    for (auto& unit : design.units) {
        if (unit.content_digest == 0U
            || unit.systemverilog_compilation_unit_package) {
            unit.content_digest = 0U;
            continue;
        }
        support::Xxh64 state;
        hash_number(state, unit.content_digest);
        hash_number(state, static_cast<std::uint64_t>(unit.kind));
        hash_number(state, static_cast<std::uint64_t>(unit.language));
        hash_number(state, static_cast<std::uint64_t>(unit.standard_revision));
        hash_number(state, static_cast<std::uint64_t>(unit.unconnected_drive));
        hash_number(state, unit.is_cell ? 1U : 0U);
        hash_text(state, unit.verilog_compatibility_profile);
        hash_text(state, unit.library);
        hash_text(state, unit.time_unit);
        hash_text(state, unit.time_precision);
        hash_text(state, unit.default_nettype);
        hash_text(state, unit.default_decay_time);
        hash_text(state, unit.standard_package_revision);
        // A package cannot refer to compilation-unit items (IEEE 1800-2023
        // 26.2); every other design element can see them.
        if (unit.kind != UnitKind::SystemVerilogPackage) {
            hash_number(state, items);
        }
        const auto digest = state.finish();
        unit.content_digest = digest == 0U ? 1U : digest;
    }
}

std::pair<std::string, std::string>
VerilogParser::compilation_unit_time_scale() const {
    // $unit takes the compilation-unit timeunit, else the `timescale in
    // effect (IEEE 1800-2017 3.14.2.3).
    const auto& time_unit = compilation_time_unit_.empty()
        ? current_time_unit_
        : compilation_time_unit_;
    return {
        time_unit.empty()
            ? std::string { }
            : std::to_string(compilation_time_unit_.empty()
                      ? current_time_unit_magnitude_
                      : compilation_time_unit_magnitude_)
                + time_unit,
        compilation_time_precision_.empty()
            ? current_time_precision_
            : compilation_time_precision_,
    };
}

DesignUnit& VerilogParser::compilation_unit_package(const Token& start) {
    if (!compilation_unit_package_) {
        auto& unit = compilation_unit_package_.emplace();
        unit.kind = UnitKind::SystemVerilogPackage;
        unit.language = language_;
        unit.standard_revision = standard_revision_;
        unit.verilog_compatibility_profile = compatibility_profile_;
        unit.systemverilog_imports = compilation_unit_imports_;
        std::tie(unit.time_unit, unit.time_precision)
            = compilation_unit_time_scale();
        // The design file names its compilation unit, so separately compiled
        // files keep separate $unit scopes. A file the caller identifies is
        // named by its identity (relative to the project), not by where the
        // project lies, so the compiled bytes are the same in every copy.
        const auto identity = source_identities_.find(physical_source(start.span));
        const std::string_view unit_source = identity == source_identities_.end()
            ? std::string_view { start.span.source_name }
            : std::string_view { identity->second };
        std::uint64_t hash = 1469598103934665603ULL;
        for (const char character : unit_source) {
            hash = (hash ^ static_cast<unsigned char>(character))
                * 1099511628211ULL;
        }
        static constexpr char digits[] = "0123456789abcdef";
        std::string suffix(16U, '0');
        for (std::size_t index = 0; index < suffix.size(); ++index) {
            suffix[suffix.size() - 1U - index]
                = digits[(hash >> (4U * index)) & 0xfU];
        }
        unit.name = "fsim_unit_" + suffix;
        unit.systemverilog_compilation_unit_package = true;
        unit.span = start.span;
        compilation_unit_imports_.push_back(
            { unit.name, { }, start.span, 0U, true, true });
        active_package_imports_ = compilation_unit_imports_;
    }
    return *compilation_unit_package_;
}

void VerilogParser::parse_compilation_unit_declaration() {
    const auto start = current();
    if (!require_standard(
            "a compilation-unit declaration",
            StandardRevision::SystemVerilog2005,
            start,
            "FSIM-SV-PARSE-348")) {
        skip_to_semicolon();
        return;
    }
    auto& unit = compilation_unit_package(start);
    const auto parameters = unit.parameters.size();
    const auto signals = unit.signals.size();
    const auto before = position();
    if (match_keyword("parameter") || match_keyword("localparam")) {
        // A compilation-unit parameter is a local parameter (6.20.1).
        parse_parameter_group(unit, true, false, previous());
    } else if (match_keyword("typedef")) {
        parse_typedef(unit, previous());
    } else if (match_keyword("let")) {
        parse_let_declaration(unit, previous());
    } else if (match_keyword("event")) {
        parse_event_declaration(unit, previous());
    } else if (match_keyword("nettype")) {
        // A nettype is a compilation-unit item (IEEE 1800-2023 6.6.7,
        // A.1.4 package_or_generate_item_declaration).
        const auto aliases = unit.type_aliases.size();
        parse_nettype(unit, previous());
        for (auto index = aliases; index < unit.type_aliases.size(); ++index) {
            package_members_.add_member(unit.name, unit.type_aliases[index].name,
                SystemVerilogPackageMember::type);
        }
    } else {
        parse_declaration(unit);
    }
    if (position() == before) {
        const auto unexpected = advance();
        error(unexpected, "FSIM-SV-UNSUPPORTED-001",
            "unsupported compilation-unit item '" + unexpected.text + "'");
        skip_to_semicolon();
    }
    for (auto index = parameters; index < unit.parameters.size(); ++index) {
        package_members_.add_member(unit.name, unit.parameters[index].name,
            SystemVerilogPackageMember::value);
    }
    for (auto index = signals; index < unit.signals.size(); ++index) {
        package_members_.add_member(unit.name, unit.signals[index].name,
            SystemVerilogPackageMember::value);
    }
    for (const auto& variable : unit.variables) {
        package_members_.add_member(
            unit.name, variable.name, SystemVerilogPackageMember::value);
    }
}

[[nodiscard]] bool VerilogParser::keyword(
    const std::string_view text,
    const std::size_t lookahead,
    const bool case_insensitive) const  {
  if (!detail::ParserBase::keyword(
          text, lookahead, case_insensitive)) {
    return false;
  }
  return text.front() == '$' || keyword_reserved(keyword_set_, text);
}

[[nodiscard]] bool VerilogParser::any_keyword(
    const std::initializer_list<std::string_view> words,
    const bool case_insensitive) const  {
  return std::any_of(
      words.begin(), words.end(),
      [&](const std::string_view word) {
        return keyword(word, 0, case_insensitive);
      });
}

bool VerilogParser::match_keyword(
    const std::string_view text,
    const bool case_insensitive) {
  if (!keyword(text, 0, case_insensitive)) {
    return false;
  }
  advance();
  return true;
}

[[nodiscard]] bool VerilogParser::compatibility_enabled(
    const std::string_view name) const noexcept {
  return profile_has(compatibility_profile_, name);
}

bool VerilogParser::require_standard(
    const std::string_view feature,
    const StandardRevision required,
    const Token& token,
    const std::string_view diagnostic_code) {
  if (keyword_set_rank(keyword_set_for_standard_revision(standard_revision_))
      >= keyword_set_rank(keyword_set_for_standard_revision(required))) {
    return true;
  }
  error(
      token,
      std::string(diagnostic_code),
      std::string(feature) + " requires " + std::string(to_string(required))
          + "; selected " + std::string(to_string(standard_revision_))
          + ". Select that or a later standard revision, or rewrite the source form");
  return false;
}

void VerilogParser::note_system_service_standard(
    const std::string& name,
    const StandardRevision required,
    const Token& token) {
  if (keyword_set_rank(keyword_set_for_standard_revision(standard_revision_))
      >= keyword_set_rank(keyword_set_for_standard_revision(required))) {
    return;
  }
  warning(
      token,
      "FSIM-SV-PARSE-350",
      "the system service '" + name + "' is defined by "
          + std::string(to_string(required)) + "; selected "
          + std::string(to_string(standard_revision_))
          + " accepts it as an extension");
}

Token VerilogParser::expect_keyword(
    const std::string_view word,
    const bool case_insensitive,
    std::string code) {
  if (keyword(word, 0, case_insensitive)) {
    return advance();
  }
  error(
      current(), std::move(code),
      "expected '" + std::string(word) + "'");
  return current();
}

SourceSpan VerilogParser::span_from(const Token& first, const Token& last) {
  return cover(first.span, last.span);
}

bool VerilogParser::verilog_attribute_instance_start() const
{
    return at(TokenKind::LeftParen) && at(TokenKind::Star, 1);
}

void VerilogParser::parse_verilog_attribute_instances()
{
    pending_systemverilog_fsm_pragmas_.clear();
    pending_systemverilog_fsm_pragma_target_position_.reset();
    const auto fsm_kind = [](const std::string_view name)
        -> std::optional<SystemVerilogFsmPragmaKind> {
        if (name == "fsm_current_state") {
            return SystemVerilogFsmPragmaKind::CurrentState;
        }
        if (name == "fsm_next_state") {
            return SystemVerilogFsmPragmaKind::NextState;
        }
        if (name == "fsm_legal_states") {
            return SystemVerilogFsmPragmaKind::LegalStates;
        }
        return std::nullopt;
    };
    while (verilog_attribute_instance_start()) {
        const auto start = advance();
        (void)advance();
        SystemVerilogFsmPragma fsm_pragma;
        bool require_specification = true;
        while (!at_end()
            && !(at(TokenKind::Star) && at(TokenKind::RightParen, 1))) {
            if (!at(TokenKind::Identifier)
                || keyword_reserved(keyword_set_, current().text)) {
                error(
                    current(),
                    "FSIM-SV-PARSE-336",
                    "an attribute specification requires an attribute name");
                while (!at_end() && !at(TokenKind::Comma)
                    && !(at(TokenKind::Star)
                        && at(TokenKind::RightParen, 1))) {
                    (void)advance();
                }
            } else {
                const auto name = advance();
                std::optional<Expression> value;
                if (match(TokenKind::Assign)) {
                    if (at(TokenKind::Comma)
                        || (at(TokenKind::Star)
                            && at(TokenKind::RightParen, 1))) {
                        error(
                            current(),
                            "FSIM-SV-PARSE-338",
                            "an attribute assignment requires a constant expression");
                    } else {
                        in_verilog_attribute_ = true;
                        value = parse_expression();
                        in_verilog_attribute_ = false;
                        // IEEE 1364-2005 3.8: an attribute value is a constant
                        // expression; a name in it is a parameter.
                        const auto names_object = [&](const auto& self,
                                                      const Expression& expression) -> bool {
                            if (expression.kind == ExpressionKind::Identifier) {
                                return expression.text.find('.') == std::string::npos
                                    && !unit_value_parameter_names_.contains(expression.text)
                                    && !declared_genvars_.contains(expression.text);
                            }
                            return std::ranges::any_of(expression.operands,
                                [&](const Expression& operand) { return self(self, operand); });
                        };
                        if (!fsm_kind(name.text)
                            && names_object(names_object, *value)) {
                            error(name, "FSIM-SV-SEM-417",
                                "the value of attribute '" + name.text
                                    + "' is not a constant expression");
                        }
                    }
                }
                if (language_ == Language::SystemVerilog2017) {
                    if (const auto kind = fsm_kind(name.text)) {
                        fsm_pragma.specifications.push_back(
                            SystemVerilogFsmPragmaSpecification {
                                *kind, std::move(value), name.span });
                    }
                }
            }
            require_specification = false;
            if (!match(TokenKind::Comma)) {
                break;
            }
            require_specification = true;
        }
        if (require_specification) {
            error(
                current(),
                "FSIM-SV-PARSE-336",
                "an attribute instance requires a specification after ','");
        }
        if (!match(TokenKind::Star)) {
            error(
                start,
                "FSIM-SV-PARSE-337",
                "an attribute instance is missing its closing '*)'");
            continue;
        }
        if (!match(TokenKind::RightParen)) {
            error(
                start,
                "FSIM-SV-PARSE-337",
                "an attribute instance is missing its closing '*)'");
        }
        if (!fsm_pragma.specifications.empty()) {
            fsm_pragma.span = span_from(start, previous());
            pending_systemverilog_fsm_pragmas_.push_back(
                std::move(fsm_pragma));
        }
    }
    if (!pending_systemverilog_fsm_pragmas_.empty()) {
        pending_systemverilog_fsm_pragma_target_position_ = position();
    }
}

std::string VerilogParser::string_literal_text(const Token& token) {
  if (token.text.size() >= 2 && token.text.front() == '"'
      && token.text.back() == '"') {
    return token.text.substr(1, token.text.size() - 2);
  }
  return token.text;
}

std::string VerilogParser::decoded_string_literal_text(const Token& token) {
  const auto spelling = string_literal_text(token);
  std::string result;
  result.reserve(spelling.size());
  for (std::size_t index = 0; index < spelling.size(); ++index) {
    const char current = spelling[index];
    if (current != '\\') {
      result.push_back(current);
      continue;
    }
    if (++index >= spelling.size()) {
      error(
          token,
          "FSIM-SV-SEM-040",
          "a Verilog string literal ends with an incomplete escape");
      break;
    }
    const char escaped = spelling[index];
    switch (escaped) {
    case '\r':
    case '\n':
      // A backslash before a newline continues the literal on the next
      // line; both are dropped (IEEE 1800-2017 5.9).
      if (language_ == Language::SystemVerilog2017) {
        if (escaped == '\r' && index + 1 < spelling.size()
            && spelling[index + 1] == '\n') {
          ++index;
        }
        break;
      }
      error(token, "FSIM-SV-SEM-040",
          "unsupported Verilog string escape '\\'");
      result.push_back(escaped);
      break;
    case 'n':
      result.push_back('\n');
      break;
    case 't':
      result.push_back('\t');
      break;
    case 'v':
        if (language_ == Language::SystemVerilog2017) {
            result.push_back('\v');
        } else {
            error(token, "FSIM-SV-SEM-040",
                "unsupported Verilog string escape '\\v'");
            result.push_back(escaped);
        }
        break;
    case 'f':
        if (language_ == Language::SystemVerilog2017) {
            result.push_back('\f');
        } else {
            error(token, "FSIM-SV-SEM-040",
                "unsupported Verilog string escape '\\f'");
            result.push_back(escaped);
        }
        break;
    case 'a':
        if (language_ == Language::SystemVerilog2017) {
            result.push_back('\a');
        } else {
            error(token, "FSIM-SV-SEM-040",
                "unsupported Verilog string escape '\\a'");
            result.push_back(escaped);
        }
        break;
    case 'x':
        if (language_ == Language::SystemVerilog2017) {
            const auto hexadecimal_value = [](const char character)
                -> std::optional<unsigned> {
                if (character >= '0' && character <= '9') {
                    return static_cast<unsigned>(character - '0');
                }
                if (character >= 'a' && character <= 'f') {
                    return 10U + static_cast<unsigned>(character - 'a');
                }
                if (character >= 'A' && character <= 'F') {
                    return 10U + static_cast<unsigned>(character - 'A');
                }
                return std::nullopt;
            };
            // One or two hexadecimal digits (IEEE 1800-2023 5.9.1).
            const auto high = index + 1 < spelling.size()
                ? hexadecimal_value(spelling[index + 1])
                : std::nullopt;
            if (!high) {
                error(token, "FSIM-SV-SEM-040",
                    "a SystemVerilog string hexadecimal escape requires a digit");
                break;
            }
            const auto low = index + 2 < spelling.size()
                ? hexadecimal_value(spelling[index + 2])
                : std::nullopt;
            result.push_back(static_cast<char>(
                low ? (*high << 4U) | *low : *high));
            index += low ? 2U : 1U;
            break;
        }
        error(token, "FSIM-SV-SEM-040",
            "unsupported Verilog string escape '\\x'");
        result.push_back(escaped);
        break;
    case '\\':
      result.push_back('\\');
      break;
    case '"':
      result.push_back('"');
      break;
    case '%':
    case '.':
      result.push_back(escaped);
      break;
    default:
      if (escaped >= '0' && escaped <= '7') {
        unsigned value = static_cast<unsigned>(escaped - '0');
        std::size_t digits = 1;
        while (digits < 3 && index + 1 < spelling.size()
               && spelling[index + 1] >= '0'
               && spelling[index + 1] <= '7') {
          value = value * 8U
              + static_cast<unsigned>(
                  spelling[++index] - '0');
          ++digits;
        }
        if (value > 255U) {
          error(
              token,
              "FSIM-SV-SEM-040",
              "a Verilog string octal escape exceeds one byte");
        } else {
          result.push_back(static_cast<char>(value));
        }
      } else if (language_ == Language::SystemVerilog2017) {
        // An escaped character not in Table 5-1 is that character (IEEE
        // 1800-2023 5.9.1): "\b" is "b".
        result.push_back(escaped);
      } else {
        error(
            token,
            "FSIM-SV-SEM-040",
            "unsupported Verilog string escape '\\"
                + std::string(1, escaped) + "'");
        result.push_back(escaped);
      }
      break;
    }
  }
  return result;
}

Token VerilogParser::expect_identifier(std::string_view description) {
  if (at(TokenKind::Identifier)
      && !keyword_reserved(keyword_set_, current().text)) {
    return advance();
  }
  error(
      current(),
      "FSIM-SV-PARSE-001",
      "expected " + std::string(description)
          + ", found reserved keyword or non-identifier '"
          + current().text + "'");
  return current();
}

[[nodiscard]] bool VerilogParser::on_directive_line(const Token& tick) const  {
  return !at_end()
      && current().span.source_name == tick.span.source_name
      && current().span.begin.line == tick.span.begin.line;
}

void VerilogParser::reject_directive_arguments(
  const Token& tick,
  const Token& directive) {
  if (on_directive_line(tick)) {
    error(
        current(),
        "FSIM-SV-PP-032",
        "`" + directive.text + " does not accept arguments");
  }
}

void VerilogParser::reset_compiler_directives() {
  current_time_unit_magnitude_ = 1;
  current_time_unit_.clear();
  current_time_precision_.clear();
  current_default_nettype_ = "wire";
  current_default_decay_time_.clear();
  current_cell_define_ = false;
  current_unconnected_drive_ = VerilogUnconnectedDrive::None;
}

void VerilogParser::parse_directive(const bool design_element) {
  const auto tick = advance();
  const auto directive = at(TokenKind::Identifier) ? advance() : current();
  if (directive.text == "timescale") {
    // IEEE 1800-2017 22.7: `timescale is illegal inside a design element.
    if (design_element) {
      error(directive, "FSIM-SV-PP-054",
          "`timescale cannot appear inside a design element");
    }
    parse_timescale(directive);
  } else if (directive.text == "default_nettype") {
    parse_default_nettype(tick, directive);
  } else if (directive.text == "default_decay_time") {
    parse_default_decay_time(tick, directive);
  } else if (directive.text == "resetall") {
    // IEEE 1800-2017 22.3: `resetall is illegal inside a design element.
    if (design_element) {
      error(directive, "FSIM-SV-PP-054",
          "`resetall cannot appear inside a design element");
    }
    reset_compiler_directives();
    reject_directive_arguments(tick, directive);
  } else if (directive.text == "celldefine") {
    // IEEE 1800-2017 22.10 makes the most recent directive control the
    // state; repeated and unpaired directives are well-defined state updates.
    current_cell_define_ = true;
    reject_directive_arguments(tick, directive);
  } else if (directive.text == "endcelldefine") {
    current_cell_define_ = false;
    reject_directive_arguments(tick, directive);
  } else if (directive.text == "unconnected_drive") {
    parse_unconnected_drive(tick, directive);
  } else if (directive.text == "nounconnected_drive") {
    if (current_unconnected_drive_ == VerilogUnconnectedDrive::None) {
      error(
          directive,
          "FSIM-SV-PP-048",
          "`nounconnected_drive requires an active "
          "`unconnected_drive state");
    }
    current_unconnected_drive_ = VerilogUnconnectedDrive::None;
    reject_directive_arguments(tick, directive);
  } else if (directive.text == "begin_keywords") {
    parse_begin_keywords(tick, directive);
  } else if (directive.text == "end_keywords") {
    if (keyword_stack_.empty()) {
      error(
          directive,
          "FSIM-SV-PP-037",
          "`end_keywords without a matching `begin_keywords");
    } else {
      keyword_set_ = keyword_stack_.back();
      keyword_stack_.pop_back();
    }
    reject_directive_arguments(tick, directive);
  } else {
    error(directive, "FSIM-SV-UNSUPPORTED-002",
          "preprocessor directive `" + directive.text +
              " reached the parser without preprocessing");
  }
  const bool argument_directive =
      directive.text == "default_nettype"
      || directive.text == "default_decay_time"
      || directive.text == "unconnected_drive"
      || directive.text == "begin_keywords";
  if (!argument_directive) {
    const auto source_name = tick.span.source_name;
    const auto line = tick.span.begin.line;
    while (!at_end()
           && current().span.source_name == source_name
           && current().span.begin.line == line) {
      advance();
    }
  }
}

void VerilogParser::parse_default_nettype(
  const Token& tick,
  const Token& directive) {
  constexpr std::string_view legal[] = {
      "wire", "tri", "tri0", "tri1", "wand", "triand",
      "wor", "trior", "trireg", "uwire", "none"};
  if (current().kind != TokenKind::Identifier
      || (!on_directive_line(tick)
          && std::find(
                 std::begin(legal), std::end(legal), current().text)
              == std::end(legal))) {
    error(
        directive,
        "FSIM-SV-PP-034",
        "`default_nettype requires a standard net type or none");
    return;
  }
  const auto net_type = advance();
  if (std::find(
          std::begin(legal), std::end(legal), net_type.text)
      == std::end(legal)) {
    error(
        net_type,
        "FSIM-SV-PP-034",
        "invalid `default_nettype value '" + net_type.text + "'");
  } else {
    current_default_nettype_ = net_type.text;
  }
}

// `default_decay_time integer_constant | real_constant | infinite (IEEE
// 1800-2023 E.2): the charge decay time of the trireg nets that declare none.
void VerilogParser::parse_default_decay_time(
  const Token& tick,
  const Token& directive) {
  const bool value = on_directive_line(tick)
      && (current().kind == TokenKind::Number
          || (current().kind == TokenKind::Identifier
              && current().text == "infinite"));
  if (!value) {
    error(
        directive,
        "FSIM-SV-PP-057",
        "`default_decay_time requires an integer or real constant or "
        "infinite");
    return;
  }
  current_default_decay_time_ = advance().text;
}

void VerilogParser::parse_unconnected_drive(
  const Token& tick,
  const Token& directive) {
  if (current().kind != TokenKind::Identifier
      || (!on_directive_line(tick)
          && current().text != "pull0"
          && current().text != "pull1")) {
    error(
        directive,
        "FSIM-SV-PP-035",
        "`unconnected_drive requires pull0 or pull1");
    return;
  }
  const auto pull = advance();
  if (pull.text == "pull0") {
    current_unconnected_drive_ = VerilogUnconnectedDrive::Pull0;
  } else if (pull.text == "pull1") {
    current_unconnected_drive_ = VerilogUnconnectedDrive::Pull1;
  } else {
    error(
        pull,
        "FSIM-SV-PP-035",
        "`unconnected_drive requires pull0 or pull1");
  }
}

void VerilogParser::parse_begin_keywords(
  const Token&,
  const Token& directive) {
  if (current().kind != TokenKind::StringLiteral) {
    error(
        directive,
        "FSIM-SV-PP-036",
        "`begin_keywords requires a quoted IEEE language version");
    return;
  }
  const auto version = advance();
  const auto spelling = string_literal_text(version);
  const auto parsed = parse_keyword_set(spelling);
  if (!parsed) {
    error(
        version,
        "FSIM-SV-PP-036",
        "unsupported `begin_keywords version '" + spelling + "'");
  } else if (keyword_set_rank(*parsed)
             > keyword_set_rank(
                 keyword_set_for_standard_revision(standard_revision_))) {
    error(
        version,
        "FSIM-SV-PP-052",
        "`begin_keywords version '" + spelling
            + "' is later than selected "
            + std::string(to_string(standard_revision_))
            + "; select that or a later standard revision");
  } else {
    keyword_stack_.push_back(keyword_set_);
    keyword_set_ = *parsed;
  }
}

} // namespace fsim::frontend

