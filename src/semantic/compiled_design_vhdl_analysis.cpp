// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"

#include "compiled_design_vhdl_analysis_internal.hpp"
#include "compiled_design_vhdl_typing_internal.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <utility>
#include <vector>

namespace fsim::semantic {

namespace {

using namespace vhdl_names;

diagnostic::SourceSpan to_span(const Model& model, const SourceSpanId id)
{
    diagnostic::SourceSpan span;
    if (const auto* const found = find_source_span(model, id); found != nullptr) {
        span.path = found->logical_name;
        span.begin = { found->begin.line, found->begin.column, found->begin.offset };
        span.end = { found->end.line, found->end.column, found->end.offset };
    }
    return span;
}

bool overloadable(const vhdl::Declaration& declaration)
{
    switch (declaration.form) {
    case vhdl::DeclarationForm::function:
    case vhdl::DeclarationForm::procedure:
    case vhdl::DeclarationForm::generic_function:
    case vhdl::DeclarationForm::generic_procedure:
    case vhdl::DeclarationForm::generic_function_template:
    case vhdl::DeclarationForm::generic_procedure_template:
    case vhdl::DeclarationForm::generic_function_instance:
    case vhdl::DeclarationForm::generic_procedure_instance:
    case vhdl::DeclarationForm::enumeration_literal:
        return true;
    case vhdl::DeclarationForm::alias:
        return static_cast<bool>(declaration.alias_signature);
    default:
        return false;
    }
}

class Analysis {
public:
    Analysis(CompiledDesign& design, diagnostic::Engine& diagnostics,
        const std::span<const VhdlAvailablePrimary> available,
        const std::span<const support::SymbolId> bound_labels)
        : design_(design)
        , diagnostics_(diagnostics)
        , regions_(design, available)
        , lookup_(regions_)
        , all_(support::vhdl_symbol("all"))
    {
        // BD2 E1 R1: a set, asked per instance name.
        for (const auto label : bound_labels) {
            bound_labels_.insert(label.index());
        }
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 vector.
            shadow_bound_labels_.assign(bound_labels.begin(), bound_labels.end());
        }
    }

    [[nodiscard]] bool run(std::span<const UnitId> units)
    {
        const std::set<std::uint32_t> wanted = [&] {
            std::set<std::uint32_t> ids;
            for (const auto id : units) {
                ids.insert(id.value());
            }
            return ids;
        }();
        std::vector<UnitId> analyzed;
        for (const auto& unit : design_.vhdl_hir.units()) {
            if (unit.id.valid() && wanted.contains(unit.id.value())
                && unit.package_instance_expansion) {
                // A package instance's expansion is re-analyzed with its
                // actuals in gate BD2 (V4; owner 11-20: exempt R1): its names
                // carry that recorded reason.
                visit_names(design_.vhdl_hir, unit, [](const NameSite& site) {
                    if (site.name != nullptr) {
                        site.name->exemption = vhdl::AnalysisExemption::package_instance;
                    }
                });
                continue;
            }
            if (!unit.id.valid() || !wanted.contains(unit.id.value())
                || regions_.primary_missing(unit.id)) {
                continue;
            }
            check_homographs(unit);
            std::vector<StatementId> unresolved_loops;
            visit_names(design_.vhdl_hir, unit,
                [&](const NameSite& site) { resolve(site); }, unresolved_loops);
            // 10.11, 10.12: the label of an exit or next statement denotes
            // an enclosing loop.
            for (const auto id : unresolved_loops) {
                const auto statement = design_.find_statement(id);
                if (statement && statement->vhdl != nullptr
                    && statement->vhdl->loop_control_label.empty()) {
                    error("FSIM-VHDL-LOOP-001",
                        std::string { statement->vhdl->kind
                                    == vhdl::StatementKind::next_loop
                                ? "a next"
                                : "an exit" }
                            + " statement is not within a loop statement",
                        statement->vhdl->source);
                } else if (statement && statement->vhdl != nullptr) {
                    error("FSIM-VHDL-NAME-001",
                        "loop label '" + statement->vhdl->loop_control_label
                            + "' of an exit or next statement denotes no enclosing loop",
                        statement->vhdl->source);
                }
            }
            analyzed.push_back(unit.id);
        }
        if (failed_) {
            return false;
        }
        // A package the compiler projects (VITAL, fixed, float, Synopsys:
        // VhdlStandardPackageForm::projection) is analyzed from its real
        // source in gate BD2 (owner 11-20: exempt R2): its names the pass
        // did not resolve carry that recorded reason.
        for (const auto& unit : design_.vhdl_hir.units()) {
            if (unit.standard_package_form == support::VhdlStandardPackageForm::projection) {
                visit_names(design_.vhdl_hir, unit, [](const NameSite& site) {
                    if (site.name != nullptr && !site.name->analyzed) {
                        site.name->exemption = vhdl::AnalysisExemption::projected_package;
                    }
                });
            }
        }
        complete_conversion_signals();
        complete_view_interfaces(analyzed);
        // Expression typing (9.3, 12.5) on the resolved names.
        return type_vhdl_expressions(design_, regions_, lookup_, analyzed, diagnostics_);
    }

private:
    // 12.3: two declarations immediately within the same declarative region
    // shall not be homographs; with at least one of them not overloadable
    // they are homographs whatever their profiles. An architecture or a
    // package body extends its primary unit's region (12.1 c, d). A
    // declaration and its completion (deferred constant, 4.8) and a
    // protected type and its body (5.6.3) are one entity. Overloadable
    // homographs (same parameter and result type profile) are left to the
    // typing (BD2).
    void check_homographs(const vhdl::Unit& unit)
    {
        const auto* const items = design_.vhdl_unit_items(unit.id);
        if (items == nullptr) {
            return;
        }
        const auto& declarations = design_.vhdl_hir.declarations();
        const auto symbol_of = [](const vhdl::Declaration& d) -> support::SymbolId {
            if (d.name.empty()) {
                return { };
            }
            if (!d.spelling.empty() && support::is_extended_vhdl_identifier(d.spelling)) {
                return support::vhdl_symbol(d.spelling);
            }
            return support::vhdl_symbol(d.name);
        };
        const auto protected_body = [&](const vhdl::Declaration& d) {
            if (d.form != vhdl::DeclarationForm::type || !d.declared_type) {
                return false;
            }
            const auto* const type = design_.vhdl_hir.find_type(*d.declared_type);
            return type != nullptr && type->form == vhdl::TypeForm::protected_body;
        };
        const auto excluded = [&](const vhdl::Declaration& d) {
            return d.form == vhdl::DeclarationForm::attribute_specification
                || d.formal_conversion_signal || protected_body(d);
        };
        // The alternatives and else part of one conditional or selection
        // generate (11.8) are HIR regions of its scope; an alternative
        // without a label carries the generate's label: not homographs.
        // (Two explicit alternative labels alike are not told apart here;
        // E1 residue.)
        std::unordered_set<std::uint32_t> branch_regions;
        {
            std::vector<const vhdl::GenerateRegion*> pending;
            for (const auto& region : unit.generates) {
                pending.push_back(&region);
            }
            while (!pending.empty()) {
                const auto* const region = pending.back();
                pending.pop_back();
                if (region->kind == vhdl::GenerateKind::conditional
                    || region->kind == vhdl::GenerateKind::selection) {
                    // Its alternatives and else part: an alternative
                    // without a label is named by the generate's label.
                    for (const auto& nested : region->nested) {
                        branch_regions.insert(nested.declaration.value());
                    }
                }
                for (const auto& nested : region->nested) {
                    pending.push_back(&nested);
                }
            }
        }
        const auto branches = [&](const vhdl::Declaration& a, const vhdl::Declaration& b) {
            return a.form == vhdl::DeclarationForm::generated
                && b.form == vhdl::DeclarationForm::generated
                && branch_regions.contains(a.id.value())
                && branch_regions.contains(b.id.value());
        };
        // The primary unit's scope when `scope` is this secondary unit's own.
        std::optional<ScopeId> primary_scope;
        if (unit.kind == vhdl::UnitKind::architecture
            || (unit.kind == vhdl::UnitKind::package && !unit.primary_name.empty())) {
            if (const auto* const region = regions_.find(unit.scope)) {
                primary_scope = region->enclosing;
            }
        }
        const auto conflict = [&](const vhdl::Declaration& later,
                                  const ScopeId region_scope,
                                  const support::SymbolId symbol,
                                  const bool same_scope_order) -> const vhdl::Declaration* {
            const auto* const region = regions_.find(region_scope);
            if (region == nullptr) {
                return nullptr;
            }
            const auto found = region->declared.find(symbol.index());
            if (found == region->declared.end()) {
                return nullptr;
            }
            for (const auto id : found->second) {
                if (id == later.id) {
                    if (same_scope_order) {
                        break; // report each pair once, at the later one
                    }
                    continue;
                }
                const auto view = design_.find_declaration(id);
                if (!view || view->vhdl == nullptr) {
                    continue;
                }
                const auto& earlier = *view->vhdl;
                if (earlier.scope != region_scope || excluded(earlier)
                    || branches(earlier, later)
                    || (overloadable(earlier) && overloadable(later))
                    || earlier.completion == later.id
                    || later.completion == earlier.id
                    // A deferred constant and its full declaration in a
                    // body compiled on its own (no completion link, 4.8).
                    || (earlier.form == vhdl::DeclarationForm::constant
                        && later.form == vhdl::DeclarationForm::constant
                        && (earlier.deferred || later.deferred))) {
                    continue;
                }
                return &earlier;
            }
            return nullptr;
        };
        for (const auto position : items->declarations) {
            const auto& declaration = declarations[position];
            if (excluded(declaration) || !declaration.scope.valid()) {
                continue;
            }
            const auto symbol = symbol_of(declaration);
            if (!symbol.valid()) {
                continue;
            }
            const auto* earlier = conflict(declaration, declaration.scope, symbol, true);
            if (earlier == nullptr && primary_scope && declaration.scope == unit.scope) {
                earlier = conflict(declaration, *primary_scope, symbol, false);
            }
            if (earlier != nullptr) {
                error("FSIM-VHDL-NAME-004",
                    "'" + declaration.name
                        + "' is a homograph of a declaration immediately within the same "
                          "declarative region (IEEE 1076-2019 12.3)",
                    declaration.source, { earlier->source }, "earlier declaration");
            }
        }
    }

    // The named constructs of the design (8.3, 10.11, 16.2.5), built once:
    // by the scope a construct owns, and by (region declaring the label,
    // label symbol) for the label of a construct (11.1, 10.10).
    struct ConstructIndex {
        std::unordered_map<std::uint32_t, vhdl::ConstructDenotation> by_scope;
        std::unordered_map<std::uint64_t, vhdl::ConstructDenotation> by_label;
    };

    static std::uint64_t label_key(const ScopeId region, const support::SymbolId label)
    {
        return (static_cast<std::uint64_t>(region.value()) << 32U) | label.index();
    }

    void build_constructs()
    {
        constructs_.emplace();
        auto& index = *constructs_;
        const auto& hir = design_.vhdl_hir;
        const auto add_scope = [&](const ScopeId scope, vhdl::ConstructDenotation entry) {
            entry.scope = scope;
            index.by_scope.emplace(scope.value(), std::move(entry));
        };
        for (const auto& unit : hir.units()) {
            if (!unit.id.valid() || !unit.scope.valid()) {
                continue;
            }
            vhdl::ConstructDenotation entry;
            switch (unit.kind) {
            case vhdl::UnitKind::entity:
                entry.kind = vhdl::ConstructKind::entity;
                break;
            case vhdl::UnitKind::architecture:
                entry.kind = vhdl::ConstructKind::architecture;
                break;
            case vhdl::UnitKind::package:
                entry.kind = vhdl::ConstructKind::package;
                break;
            default:
                continue;
            }
            add_scope(unit.scope, std::move(entry));
        }
        for (const auto& process : hir.processes()) {
            if (process.id.valid() && process.scope.valid()) {
                vhdl::ConstructDenotation entry;
                entry.kind = vhdl::ConstructKind::process;
                entry.process = process.id;
                add_scope(process.scope, std::move(entry));
            }
        }
        // Generate regions, with the alternatives of an if or case generate
        // (11.8), nested ones by an explicit stack.
        const auto add_generates = [&](const std::vector<vhdl::GenerateRegion>& roots) {
            std::vector<const vhdl::GenerateRegion*> pending;
            for (const auto& root : roots) {
                pending.push_back(&root);
            }
            while (!pending.empty()) {
                const auto* const region = pending.back();
                pending.pop_back();
                vhdl::ConstructDenotation entry;
                entry.kind = vhdl::ConstructKind::generate;
                if (region->scope.valid()) {
                    add_scope(region->scope, entry);
                }
                for (const auto& alternative : region->alternatives) {
                    if (alternative.scope.valid()) {
                        add_scope(alternative.scope, entry);
                    }
                }
                for (const auto& nested : region->nested) {
                    pending.push_back(&nested);
                }
            }
        };
        for (const auto& unit : hir.units()) {
            add_generates(unit.generates);
        }
        for (const auto& statement : hir.statements()) {
            if (!statement.id.valid()) {
                continue;
            }
            vhdl::ConstructDenotation entry;
            entry.statement = statement.id;
            switch (statement.kind) {
            case vhdl::StatementKind::loop:
                entry.kind = vhdl::ConstructKind::loop;
                break;
            case vhdl::StatementKind::block:
                entry.kind = vhdl::ConstructKind::block;
                break;
            default:
                entry.kind = vhdl::ConstructKind::statement;
                break;
            }
            // The label of a loop names its region (10.10); the label of
            // another statement is declared in the statement's own region
            // (11.1).
            if (statement.nested_scope) {
                add_scope(*statement.nested_scope, entry);
                if (!statement.loop_label.empty()) {
                    if (const auto* const region = regions_.find(*statement.nested_scope);
                        region != nullptr && region->enclosing) {
                        auto labeled = entry;
                        labeled.scope = *statement.nested_scope;
                        index.by_label.emplace(
                            label_key(*region->enclosing,
                                support::vhdl_symbol(statement.loop_label)),
                            std::move(labeled));
                    }
                }
            }
            if (!statement.label.empty() && statement.scope.valid()) {
                auto labeled = entry;
                if (statement.nested_scope) {
                    labeled.scope = *statement.nested_scope;
                }
                index.by_label.emplace(
                    label_key(statement.scope, support::vhdl_symbol(statement.label)),
                    std::move(labeled));
            }
        }
        for (const auto& instance : hir.instances()) {
            if (instance.id.valid() && instance.scope.valid() && !instance.name.empty()) {
                vhdl::ConstructDenotation entry;
                entry.kind = vhdl::ConstructKind::instance;
                entry.instance = instance.id;
                index.by_label.emplace(
                    label_key(instance.scope, support::vhdl_symbol(instance.name)),
                    std::move(entry));
            }
        }
        for (const auto& declaration : hir.declarations()) {
            if (declaration.nested_scope
                && (declaration.form == vhdl::DeclarationForm::function
                    || declaration.form == vhdl::DeclarationForm::procedure)) {
                vhdl::ConstructDenotation entry;
                entry.kind = vhdl::ConstructKind::subprogram;
                add_scope(*declaration.nested_scope, std::move(entry));
            }
        }
        // The name of a named scope is declared in its parent region (11.1),
        // as the regions declare it.
        for (const auto& scope : design_.semantics.scopes()) {
            if (scope.role != ScopeRole::named || !scope.parent || scope.name.empty()) {
                continue;
            }
            const auto owner = index.by_scope.find(scope.id.value());
            if (owner != index.by_scope.end()) {
                index.by_label.emplace(
                    label_key(*scope.parent, support::vhdl_symbol(scope.name)),
                    owner->second);
            }
        }
    }

    // The construct the leading part `designator` of a name written in
    // `site_scope` denotes: the enclosing construct `first` names (a region
    // denotation), or a label declared in an enclosing region (11.1, 12.3).
    void store_construct(vhdl::Name& name, const Denotation& first,
        const bool first_undeclared, const support::SymbolId designator,
        const ScopeId site_scope, const bool expanded)
    {
        name.construct = { };
        name.construct_parts = 0;
        if (!constructs_) {
            build_constructs();
        }
        const vhdl::ConstructDenotation* found = nullptr;
        const auto generated_scope = [&]() -> std::optional<ScopeId> {
            // A block or generate label the HIR declares (form generated):
            // outside its construct it denotes no region (classify), but
            // the name still names that construct (8.3: only allowed
            // within it; vests tc1025). Only as the prefix of an expanded
            // name: the label alone (`gen'SIMPLE_NAME`) denotes the
            // statement as before (nvc issue1125).
            if (!expanded || first.kind != Denotation::Kind::object
                || !first.declaration) {
                return std::nullopt;
            }
            const auto view = design_.find_declaration(*first.declaration);
            if (!view || view->vhdl == nullptr
                || view->vhdl->form != vhdl::DeclarationForm::generated) {
                return std::nullopt;
            }
            return view->vhdl->nested_scope;
        };
        if (first.kind == Denotation::Kind::region && first.scope) {
            const auto entry = constructs_->by_scope.find(first.scope->value());
            if (entry != constructs_->by_scope.end()) {
                found = &entry->second;
            }
        } else if (const auto scope = generated_scope()) {
            const auto entry = constructs_->by_scope.find(scope->value());
            if (entry != constructs_->by_scope.end()) {
                found = &entry->second;
            }
        } else if (first_undeclared) {
            // The innermost region of the enclosing chain that declares the
            // label (12.3: it hides outer ones).
            std::optional<ScopeId> current = site_scope;
            for (std::size_t steps = 0; current && steps < 4096U; ++steps) {
                const auto* const region = regions_.find(*current);
                if (region == nullptr) {
                    break;
                }
                if (region->undeclared.contains(designator.index())) {
                    const auto entry
                        = constructs_->by_label.find(label_key(*current, designator));
                    if (entry != constructs_->by_label.end()) {
                        found = &entry->second;
                    }
                    break;
                }
                current = region->enclosing;
            }
        }
        if (found != nullptr) {
            name.construct = *found;
            name.construct_parts = 1;
        }
    }

    void error(const char* code, std::string message, const SourceSpanId source,
        const std::vector<SourceSpanId>& notes = {},
        const char* note_label = "conflicting use clause")
    {
        if (quiet_) {
            return;
        }
        failed_ = true;
        diagnostic::Diagnostic report;
        report.severity = diagnostic::Severity::error;
        report.code = code;
        report.message = std::move(message);
        report.span = to_span(design_.semantics, source);
        for (const auto note : notes) {
            report.notes.push_back(
                { note_label, to_span(design_.semantics, note) });
        }
        diagnostics_.report(std::move(report));
    }

    void store(vhdl::Name& name, const Resolution& resolution) const
    {
        if (resolution.status != Visibility::found) {
            return;
        }
        // The stored fields hold the whole result only for declarations,
        // STANDARD entries and implicit operations; units, undeclared or
        // served entities are read by the elaboration from the name.
        name.analyzed = resolution.units.empty() && !resolution.standard_package
            && !resolution.undeclared && !resolution.available_unit
            && !resolution.served_package.valid();
        if (resolution.undeclared_projected) {
            name.exemption = vhdl::AnalysisExemption::projected_package;
        } else if (!name.analyzed) {
            name.exemption = vhdl::AnalysisExemption::no_declaration;
        }
        // One STANDARD type, subtype or attribute (16.3): no declaration
        // exists for it; the typing (D4) reads its row.
        if (resolution.candidates.empty() && resolution.standard.size() == 1U
            && (resolution.standard.front().kind == StandardEntry::Kind::type
                || resolution.standard.front().kind
                    == StandardEntry::Kind::attribute)) {
            name.standard = resolution.standard.front().declaration;
            return;
        }
        if (resolution.candidates.empty()) {
            return;
        }
        const auto* const first
            = design_.vhdl_hir.find_declaration(resolution.candidates.front());
        const bool over = first != nullptr && overloadable(*first);
        name.overloads = resolution.candidates;
        if (!over || resolution.candidates.size() == 1) {
            name.selected = resolution.candidates.front();
        } else {
            name.selected.reset();
        }
        if (name.selected && first != nullptr
            && first->form == vhdl::DeclarationForm::generic_type
            && name.exemption == vhdl::AnalysisExemption::none) {
            name.exemption = vhdl::AnalysisExemption::generic_type;
        }
    }

    // The native standard package (D2's designator index) a use clause in
    // force at `site` names (a package whose declarations carry native
    // intrinsics) that declares `designator` in some edition but not in
    // that of the unit `site` is in; null when none does.
    [[nodiscard]] const VhdlNativeIntrinsic* package_in_other_edition(
        const NameSite& site, const std::string& designator) const
    {
        const auto* const unit = regions_.unit_of(site.scope);
        if (unit == nullptr) {
            return nullptr;
        }
        const auto standard = project::parse_vhdl_standard(unit->standard);
        if (!standard) {
            return nullptr;
        }
        auto folded = designator;
        std::ranges::transform(folded, folded.begin(), [](const char c) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        });
        const auto own = 1U << static_cast<unsigned>(*standard);
        // The native package of the used unit: that of any declaration of
        // its region with an intrinsic.
        const auto native_package = [&](const UnitId used)
            -> const VhdlNativeIntrinsic* {
            const auto scope = regions_.unit_scope(used);
            const auto* const region
                = scope ? regions_.find(*scope) : nullptr;
            if (region == nullptr) {
                return nullptr;
            }
            for (const auto& [symbol, ids] : region->declared) {
                for (const auto id : ids) {
                    const auto view = regions_.design().find_declaration(id);
                    if (view && view->vhdl != nullptr
                        && view->vhdl->native_intrinsic != 0U) {
                        return vhdl_native_intrinsic(
                            view->vhdl->native_intrinsic);
                    }
                }
            }
            return nullptr;
        };
        std::optional<ScopeId> scope = site.scope;
        for (std::size_t depth { }; scope && depth < 256U; ++depth) {
            const auto* const region = regions_.find(*scope);
            if (region == nullptr) {
                break;
            }
            for (const auto& clause : region->uses) {
                if ((clause.kind != UseClause::Kind::member
                        && clause.kind != UseClause::Kind::all_of_package)
                    || !clause.unit.valid()) {
                    continue;
                }
                const auto* const native = native_package(clause.unit);
                if (native == nullptr) {
                    continue;
                }
                const auto editions = vhdl_native_designator_editions(
                    native->package_id, folded);
                if (editions != 0U && (editions & own) == 0U) {
                    return native;
                }
            }
            scope = region->enclosing;
        }
        return nullptr;
    }

    // Reports for a non-found resolution; true when it was found.
    bool check(const Resolution& resolution, const vhdl::Name& name,
        const std::string& missing)
    {
        switch (resolution.status) {
        case Visibility::found:
            return true;
        case Visibility::not_found:
            error("FSIM-VHDL-NAME-001",
                "no visible declaration of '" + missing + "'", name.source);
            return false;
        case Visibility::ambiguous:
            error("FSIM-VHDL-NAME-002",
                "'" + missing
                    + "' is ambiguous: potentially visible through more than one use clause",
                name.source, resolution.conflicting_uses);
            return false;
        }
        return false;
    }

    // The spelling of part `index` of a selected name, for messages only.
    static std::string part_text(const vhdl::Name& name, const std::size_t index)
    {
        std::size_t begin = 0;
        for (std::size_t i = 0; i < index; ++i) {
            const auto dot = name.spelling.find('.', begin);
            if (dot == std::string::npos) {
                return name.spelling;
            }
            begin = dot + 1;
        }
        const auto dot = name.spelling.find('.', begin);
        return name.spelling.substr(
            begin, dot == std::string::npos ? std::string::npos : dot - begin);
    }

    /// The scope `name` is resolved in (12.1, 12.3, 12.4). A name the front
    /// end copied from another declaration (the element subtypes of a mode
    /// view, 6.5.2; the value of a user attribute, 7.2; the subtype of an
    /// implicit formal-conversion signal, 6.5.7.1) keeps the text position of
    /// the declaration it was written in, and denotes what is visible there:
    /// the innermost scope of the unit whose text holds that position, unless
    /// that scope encloses the scope the copy is used in.
    [[nodiscard]] ScopeId scope_of_source(
        const NameSite& site, const vhdl::Name& name) const
    {
        if (site.role == NameRole::use_clause
            || site.role == NameRole::specification_component) {
            return site.scope;
        }
        const auto begin = regions_.begin(name.source);
        if (!begin.ordered) {
            return site.scope;
        }
        const auto within = [&](const SourceSpanId span) {
            const auto from = regions_.begin(span);
            const auto to = regions_.end(span);
            return from.ordered && from.file == begin.file
                && from.offset <= begin.offset && begin.offset <= to.offset;
        };
        // A component declaration's region (its local generics and ports,
        // 4.5): the region a binding indication's actuals are resolved in
        // (7.3.2.2, 7.3.2.3), though their text is the configuration
        // specification's.
        // The HIR gives a component declaration a nested scope with the
        // declaration's own text (a block with only generics is no
        // component: its generic map actuals belong to the enclosing region,
        // 11.2).
        const auto component_region_indexed = [&](const ScopeId candidate) {
            if (const auto memo = component_regions_.find(candidate.value());
                memo != component_regions_.end()) {
                return memo->second;
            }
            const auto answer = [&] {
                const auto* const nested = design_.find_scope(candidate);
                if (nested == nullptr || !nested->parent) {
                    return false;
                }
                const auto* const parent = regions_.find(*nested->parent);
                if (parent == nullptr) {
                    return false;
                }
                // The source spans of the parent region's components, once
                // per parent.
                auto sources = component_sources_.find(nested->parent->value());
                if (sources == component_sources_.end()) {
                    std::unordered_set<std::uint32_t> spans;
                    for (const auto& entry : parent->declared) {
                        for (const DeclarationId id : entry.second) {
                            const auto view = design_.find_declaration(id);
                            if (view && view->vhdl != nullptr
                                && view->vhdl->form
                                    == vhdl::DeclarationForm::component) {
                                spans.insert(view->vhdl->source.value());
                            }
                        }
                    }
                    sources = component_sources_
                                  .emplace(nested->parent->value(), std::move(spans))
                                  .first;
                }
                return sources->second.contains(nested->source.value());
            }();
            component_regions_.emplace(candidate.value(), answer);
            return answer;
        };
        const auto component_region = [&](const ScopeId candidate) {
            const bool answer = component_region_indexed(candidate);
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop over the
                // parent region's declared names.
                const auto old_answer = [&] {
                    const auto* const nested = design_.find_scope(candidate);
                    if (nested == nullptr || !nested->parent) {
                        return false;
                    }
                    const auto* const parent = regions_.find(*nested->parent);
                    if (parent == nullptr) {
                        return false;
                    }
                    return std::ranges::any_of(parent->declared, [&](const auto& entry) {
                        return std::ranges::any_of(entry.second, [&](const DeclarationId id) {
                            const auto view = design_.find_declaration(id);
                            return view && view->vhdl != nullptr
                                && view->vhdl->form == vhdl::DeclarationForm::component
                                && view->vhdl->source == nested->source;
                        });
                    });
                }();
                if (old_answer != answer) {
                    semantic::detail::lookup_shadow_mismatch(
                        "compiled_design_vhdl_analysis.cpp:Analysis::scope_of_source: "
                        "component region");
                }
            }
            return answer;
        };
        if (component_region(site.scope)) {
            return site.scope;
        }
        const auto* const scope = design_.find_scope(site.scope);
        // A name written in the scope itself is resolved there (also the
        // actuals of a block's generic map, resolved in the enclosing
        // region); one whose text a nested component declaration holds (the
        // port subtype of a component, which an implicit formal-conversion
        // signal of the architecture copies, 6.5.7.1) was written in that
        // component's region.
        const auto holder = regions_.child_scope_holding(site.scope, name.source);
        if (scope == nullptr
            || (within(scope->source) && !(holder && component_region(*holder)))) {
            return site.scope;
        }
        const auto* owner = regions_.unit_of(site.scope);
        if (owner == nullptr) {
            return site.scope;
        }
        if (!within(owner->source)) {
            // Another design unit: the smallest one holding the position.
            const vhdl::Unit* best = nullptr;
            if (!unit_spans_) {
                auto& by_file = unit_spans_.emplace();
                const auto& units = design_.vhdl_hir.units();
                for (std::size_t position { }; position < units.size(); ++position) {
                    const auto& unit = units[position];
                    if (!unit.id.valid()) {
                        continue;
                    }
                    const auto from = regions_.begin(unit.source);
                    if (!from.ordered) {
                        continue;
                    }
                    const auto to = regions_.end(unit.source);
                    by_file[from.file.value()].spans.push_back(
                        { from.offset, to.offset, to.offset - from.offset,
                            position });
                }
                for (auto& [file, spans] : by_file) {
                    std::ranges::sort(spans.spans, [](const auto& l, const auto& r) {
                        return l.begin != r.begin ? l.begin < r.begin
                                                  : l.position < r.position;
                    });
                    std::uint64_t running { };
                    for (const auto& span : spans.spans) {
                        running = std::max(running, span.end);
                        spans.running_end.push_back(running);
                    }
                }
            }
            if (const auto file = unit_spans_->find(begin.file.value());
                file != unit_spans_->end()) {
                const auto& spans = file->second;
                // The units beginning at or before the position, nearest
                // first, while some earlier one still reaches it. The
                // narrowest holder wins, the first in table order on a tie.
                std::size_t at = static_cast<std::size_t>(std::ranges::upper_bound(
                    spans.spans, begin.offset, {}, &UnitSpan::begin)
                    - spans.spans.begin());
                const UnitSpan* chosen = nullptr;
                for (; at-- > 0U && spans.running_end[at] >= begin.offset;) {
                    const auto& span = spans.spans[at];
                    if (span.end < begin.offset) {
                        continue;
                    }
                    if (chosen == nullptr || span.width < chosen->width
                        || (span.width == chosen->width
                            && span.position < chosen->position)) {
                        chosen = &span;
                    }
                }
                if (chosen != nullptr) {
                    best = &design_.vhdl_hir.units()[chosen->position];
                }
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every unit.
                const vhdl::Unit* old_best = nullptr;
                std::uint64_t old_best_width = 0;
                for (const auto& unit : design_.vhdl_hir.units()) {
                    if (!unit.id.valid() || !within(unit.source)) {
                        continue;
                    }
                    const auto width = regions_.end(unit.source).offset
                        - regions_.begin(unit.source).offset;
                    if (old_best == nullptr || width < old_best_width) {
                        old_best = &unit;
                        old_best_width = width;
                    }
                }
                if (old_best != best) {
                    semantic::detail::lookup_shadow_mismatch(
                        "compiled_design_vhdl_analysis.cpp:Analysis::scope_of_source: "
                        "smallest unit holding a position");
                }
            }
            if (best == nullptr) {
                return site.scope;
            }
            owner = best;
        }
        const auto written = regions_.innermost_scope(*owner, name.source);
        std::optional<ScopeId> current = site.scope;
        for (std::size_t steps = 0; current && steps < 4096U; ++steps) {
            if (*current == written) {
                return site.scope;
            }
            const auto* const region = regions_.find(*current);
            if (region == nullptr) {
                break;
            }
            current = region->enclosing;
        }
        return written;
    }

    void resolve(const NameSite& written_at)
    {
        if (written_at.name == nullptr) {
            return;
        }
        NameSite site = written_at;
        site.scope = scope_of_source(written_at, *written_at.name);
        vhdl::Name& name = *site.name;
        if (semantic::detail::verify_lookup_shadow() && site.instance != nullptr
            && !site.instance->component && !site.instance->configuration) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find over the vector.
            const bool old_bound = std::ranges::find(shadow_bound_labels_,
                                       support::vhdl_symbol(site.instance->name))
                != shadow_bound_labels_.end();
            const bool new_bound = bound_labels_.contains(
                support::vhdl_symbol(site.instance->name).index());
            if (old_bound != new_bound) {
                semantic::detail::lookup_shadow_mismatch(
                    "compiled_design_vhdl_analysis.cpp:Analysis::resolve: "
                    "bound instance label");
            }
        }
        if (site.instance != nullptr && !site.instance->component
            && !site.instance->configuration
            && bound_labels_.contains(
                support::vhdl_symbol(site.instance->name).index())) {
            // A project binding names this instance's target (resolved and
            // checked at elaboration, validate_bindings).
            return;
        }
        auto parts = selected_parts(name);
        // A direct instantiation's `L.E(A)` (11.7.1): the architecture is
        // the entity's, named by context; E (or L.E) is resolved here.
        if (support::VhdlTargetSpelling target;
            site.role == NameRole::unit_reference
            && support::split_vhdl_target(name.text(), target)
            && target.has_architecture) {
            auto unit = name;
            const auto text = name.text();
            unit.canonical = std::string { text.substr(
                0U, static_cast<std::size_t>(
                        target.unit.data() + target.unit.size() - text.data())) };
            unit.spelling = unit.canonical;
            parts = selected_parts(unit);
        }
        if (parts.empty()) {
            return;
        }
        const TextPoint at = regions_.begin(name.source);
        if (site.role == NameRole::use_clause) {
            resolve_use(site, name, parts, at);
        } else if (site.role == NameRole::specification_component) {
            NameSite at_specification = site;
            if (const auto* unit = design_.vhdl_scope_unit(site.scope); unit != nullptr) {
                at_specification.scope = regions_.innermost_scope(*unit, name.source);
            }
            resolve_ordinary(at_specification, name, parts, at);
        } else if (site.role == NameRole::conversion_function) {
            // Only a conversion found by visibility is stored: function
            // names, or one type mark (a type conversion, 6.5.7.1, 9.3.6).
            const bool was_quiet = quiet_;
            quiet_ = true;
            auto copy = name;
            resolve_ordinary(site, copy, parts, at);
            quiet_ = was_quiet;
            const bool functions = copy.analyzed
                && (copy.selected || !copy.overloads.empty())
                && std::ranges::all_of(copy.overloads, [&](const DeclarationId id) {
                       const auto view = design_.find_declaration(id);
                       return view && view->vhdl != nullptr
                           && view->vhdl->form == vhdl::DeclarationForm::function;
                   })
                && (!copy.selected || [&] {
                       const auto view = design_.find_declaration(*copy.selected);
                       using Form = vhdl::DeclarationForm;
                       return view && view->vhdl != nullptr
                           && (view->vhdl->form == Form::function
                               || (copy.overloads.empty()
                                   && (view->vhdl->form == Form::type
                                       || view->vhdl->form == Form::subtype)));
                   }());
            if (functions) {
                name = std::move(copy);
            }
        } else if (site.role == NameRole::binding_type_actual) {
            const bool was_quiet = quiet_;
            quiet_ = true;
            auto copy = name;
            resolve_ordinary(site, copy, parts, at);
            quiet_ = was_quiet;
            using Form = vhdl::DeclarationForm;
            const bool type_mark = copy.analyzed && copy.overloads.empty()
                && (copy.selected
                        ? [&] {
                              const auto view = design_.find_declaration(*copy.selected);
                              return view && view->vhdl != nullptr
                                  && (view->vhdl->form == Form::type
                                      || view->vhdl->form == Form::subtype);
                          }()
                        : copy.standard != support::StandardDeclaration::none
                            && provided_type_of(copy.standard).has_value());
            if (type_mark) {
                name = std::move(copy);
            }
        } else {
            target_ = std::nullopt;
            resolve_ordinary(site, name, parts, at);
            if (site.instance != nullptr && site.role == NameRole::unit_reference
                && target_ && !site.instance->configuration) {
                resolve_formals(*site.instance, *target_);
            }
        }
    }

    // The formals of an instance's named associations (6.5.7): each formal
    // designator is an interface declaration of the instantiated entity or
    // component, found by its symbol among that interface list (an operator
    // symbol of a generic function too). Individual associations of one
    // formal (`p(1) => a, p(2) => b`, `p.x => c`) are one association of
    // `p` whose element choices the parser grouped (6.5.7.1); an instance's
    // formal conversions `f(s) => d` are parsed as `s` associated with an
    // implicit signal.
    void resolve_formals(vhdl::Instance& instance, const Resolution& target)
    {
        using Form = vhdl::DeclarationForm;
        const vhdl::ComponentProfile* component = nullptr;
        const Region* entity = nullptr;
        if (target.units.size() == 1U) {
            if (const auto scope = regions_.unit_scope(target.units.front())) {
                entity = regions_.find(*scope);
            }
        } else if (target.candidates.size() == 1U) {
            if (const auto view = design_.find_declaration(target.candidates.front());
                view && view->vhdl != nullptr && view->vhdl->form == Form::component
                && view->vhdl->component) {
                component = &*view->vhdl->component;
            }
        }
        if (component == nullptr && entity == nullptr) {
            return;
        }
        const auto interface = [](const vhdl::Declaration& declaration, const bool ports) {
            return ports ? declaration.form == Form::port
                         : declaration.form == Form::generic_constant
                    || declaration.form == Form::generic_type
                    || declaration.form == Form::generic_function
                    || declaration.form == Form::generic_procedure
                    || declaration.form == Form::generic_package;
        };
        const auto bind = [&](std::vector<vhdl::Association>& map, const bool ports) {
            for (auto& association : map) {
                if (!association.formal || association.formal->analyzed
                    || association.formal_conversion) {
                    continue;
                }
                const auto parts = selected_parts(*association.formal);
                if (parts.empty()) {
                    continue;
                }
                std::optional<DeclarationId> found;
                const auto consider = [&](const DeclarationId id) {
                    const auto view = design_.find_declaration(id);
                    if (!found && view && view->vhdl != nullptr
                        && interface(*view->vhdl, ports)
                        && support::vhdl_symbol(view->vhdl->name) == parts.front()) {
                        found = id;
                    }
                };
                if (component != nullptr) {
                    for (const auto id : ports ? component->ports : component->generics) {
                        consider(id);
                    }
                } else if (const auto declared = entity->declared.find(parts.front().index());
                    declared != entity->declared.end()) {
                    for (const auto id : declared->second) {
                        consider(id);
                    }
                }
                if (!found) {
                    continue;
                }
                // The rest of a selected formal (`outer.a`) is an element
                // selected by type (8.3).
                association.formal->selected = *found;
                association.formal->overloads.clear();
                association.formal->analyzed = true;
                if (ports && association.expression) {
                    conversion_formals_.emplace_back(*association.expression, *found);
                }
            }
        };
        bind(instance.generic_map, false);
        bind(instance.port_map, true);
    }

    // The implicit signal of a formal part f(s) (6.5.7.1) has its formal's
    // subtype: its written type mark is the formal declaration's, as
    // analyzed in the formal's unit (run after every unit's names).
    // A record mode-view interface without a subtype indication of its own
    // takes the view's record subtype (6.5.2), whose type mark is resolved
    // where the view is declared: the resolved mark is the interface's too.
    void complete_view_interfaces(const std::vector<UnitId>& units)
    {
        auto& declarations = design_.vhdl_hir.mutable_declarations();
        for (const auto unit_id : units) {
            const auto unit = design_.find_unit(unit_id);
            if (!unit || unit->vhdl == nullptr) {
                continue;
            }
            for (const auto id : unit->vhdl->declarations) {
                const auto interface = design_.find_declaration(id);
                if (!interface || interface->vhdl == nullptr
                    || !interface->vhdl->interface_view || !interface->vhdl->subtype
                    || interface->vhdl->subtype->written_type_mark) {
                    continue;
                }
                const auto& profile = *interface->vhdl->interface_view;
                if (profile.explicit_subtype
                    || profile.form != vhdl::ModeViewElementForm::record_view
                    || !profile.view.selected) {
                    continue;
                }
                const auto view = design_.find_declaration(*profile.view.selected);
                if (!view || view->vhdl == nullptr || !view->vhdl->mode_view
                    || !view->vhdl->mode_view->record_subtype.written_type_mark
                    || !view->vhdl->mode_view->record_subtype.written_type_mark->analyzed) {
                    continue;
                }
                const auto position = static_cast<std::size_t>(
                    interface->vhdl - design_.vhdl_hir.declarations().data());
                declarations.at(position).subtype->written_type_mark
                    = view->vhdl->mode_view->record_subtype.written_type_mark;
            }
        }
    }

    void complete_conversion_signals()
    {
        auto& declarations = design_.vhdl_hir.mutable_declarations();
        for (const auto& [actual, formal] : conversion_formals_) {
            const auto expression = design_.find_expression(actual);
            if (!expression || expression->vhdl == nullptr
                || expression->vhdl->kind != vhdl::ExpressionKind::name
                || !expression->vhdl->referenced_name
                || !expression->vhdl->referenced_name->selected) {
                continue;
            }
            const auto signal = design_.find_declaration(
                *expression->vhdl->referenced_name->selected);
            const auto port = design_.find_declaration(formal);
            if (!signal || signal->vhdl == nullptr || !signal->vhdl->formal_conversion_signal
                || !signal->vhdl->subtype || !port || port->vhdl == nullptr
                || !port->vhdl->subtype || !port->vhdl->subtype->written_type_mark) {
                continue;
            }
            const auto position = static_cast<std::size_t>(
                signal->vhdl - design_.vhdl_hir.declarations().data());
            declarations.at(position).subtype->written_type_mark
                = port->vhdl->subtype->written_type_mark;
        }
        conversion_formals_.clear();
    }

    void resolve_ordinary(const NameSite& site, vhdl::Name& name,
        const std::vector<support::SymbolId>& parts, const TextPoint& at)
    {
        Resolution resolution;
        Denotation denotation
            = lookup_.denote(parts[0], site.scope, at, resolution);
        const Denotation first = denotation;
        const bool first_undeclared = resolution.status == Visibility::found
            && resolution.undeclared && resolution.candidates.empty();
        if (denotation.kind == Denotation::Kind::none
            && resolution.status != Visibility::found) {
            if (resolution.status == Visibility::not_found && parts.size() == 1U) {
                // Kept code (owner 11-19): a name a used standard package
                // declares only in other editions (16.4; e.g. SREAD and
                // TO_HSTRING are VHDL-2008).
                if (const auto* const package
                    = package_in_other_edition(site, part_text(name, 0));
                    package != nullptr) {
                    error("FSIM-ELAB-VHSTD-001",
                        "'" + part_text(name, 0)
                            + "' names no visible declaration: "
                            + std::string { package->library } + '.'
                            + std::string { package->package }
                            + " declares it only in another VHDL edition",
                        name.source);
                    return;
                }
            }
            (void)check(resolution, name, part_text(name, 0));
            return;
        }
        // A selection through a package instance or generic package (4.9,
        // 6.5.5) reaches declarations BD2 (V4) analyzes.
        bool through_instance = false;
        std::size_t denoted_parts = parts.size();
        for (std::size_t i = 1; i < parts.size(); ++i) {
            if (denotation.kind == Denotation::Kind::object
                || denotation.kind == Denotation::Kind::none) {
                denoted_parts = i;
                break; // 8.3, 8.4: the rest is selected by type
            }
            const auto instance_form = [&](const DeclarationId id) {
                const auto view = design_.find_declaration(id);
                return view && view->vhdl != nullptr
                    && (view->vhdl->form == vhdl::DeclarationForm::package_instance
                        || view->vhdl->form == vhdl::DeclarationForm::generic_package);
            };
            if (denotation.kind == Denotation::Kind::region && denotation.declaration
                && instance_form(*denotation.declaration)) {
                through_instance = true;
            }
            // An interface package denotes its template's region (6.5.5); the
            // prefix itself is the generic package.
            if (resolution.candidates.size() == 1U
                && instance_form(resolution.candidates.front())) {
                through_instance = true;
            }
            resolution = lookup_.member(denotation, parts[i], site.scope);
            if (resolution.status == Visibility::not_found) {
                error("FSIM-VHDL-NAME-003",
                    "'" + prefix_text(name, i) + "' has no member '"
                        + part_text(name, i) + "'",
                    name.source);
                return;
            }
            if (!check(resolution, name, part_text(name, i))) {
                return;
            }
            denotation = lookup_.denote(resolution);
        }
        store(name, resolution);
        target_ = resolution;
        store_construct(
            name, first, first_undeclared, parts[0], site.scope, parts.size() > 1U);
        if (denoted_parts < parts.size()) {
            name.selected_parts = static_cast<std::uint8_t>(
                std::min<std::size_t>(denoted_parts, 255U));
        }
        if (through_instance) {
            name.exemption = vhdl::AnalysisExemption::package_instance;
        }
        // The simple name of an enclosing named construct (an entity,
        // architecture, process, block, generate or loop label, 8.3): no
        // HIR declaration; the elaboration reads it from the name.
        if (parts.size() == 1U && denotation.kind == Denotation::Kind::region
            && resolution.status != Visibility::found) {
            name.exemption = vhdl::AnalysisExemption::no_declaration;
        }
    }

    static std::string prefix_text(const vhdl::Name& name, const std::size_t count)
    {
        std::string text;
        for (std::size_t i = 0; i < count; ++i) {
            if (i != 0) {
                text += '.';
            }
            text += part_text(name, i);
        }
        return text;
    }

    void resolve_use(const NameSite& site, vhdl::Name& name,
        const std::vector<support::SymbolId>& parts, const TextPoint& at)
    {
        Denotation denotation;
        Resolution resolution;
        if (regions_.library_visible(parts[0], site.scope, at)) {
            denotation.kind = Denotation::Kind::library;
            denotation.library = parts[0];
        } else {
            // A prefix that is not a library logical name: a package made
            // visible by an earlier use clause, a package instance or an
            // enclosing package (12.4, 8.3).
            denotation = lookup_.denote(parts[0], site.scope, at, resolution);
            if (denotation.kind == Denotation::Kind::none
                || denotation.kind == Denotation::Kind::object) {
                if (resolution.status == Visibility::found) {
                    resolution.status = Visibility::not_found;
                }
                (void)check(resolution, name, part_text(name, 0));
                return;
            }
        }
        for (std::size_t i = 1; i < parts.size(); ++i) {
            if (i + 1 == parts.size() && parts[i] == all_) {
                return; // `all`: the clause's target, nothing more to resolve
            }
            resolution = lookup_.member(denotation, parts[i], site.scope);
            if (resolution.status == Visibility::not_found) {
                error("FSIM-VHDL-NAME-003",
                    "'" + prefix_text(name, i) + "' has no member '"
                        + part_text(name, i) + "'",
                    name.source);
                return;
            }
            if (!check(resolution, name, part_text(name, i))) {
                return;
            }
            denotation = lookup_.denote(resolution);
        }
        // A clause naming a unit (`use L.P;`) denotes no declaration a Name
        // can hold; only a member of a package or region is stored.
        if (denotation.kind != Denotation::Kind::unit
            && denotation.kind != Denotation::Kind::library) {
            store(name, resolution);
        }
    }

    std::unordered_set<std::uint32_t> bound_labels_;
    // BD2 E2 shadow (verify only): the bound labels as the 2ca63ec8 vector.
    std::vector<support::SymbolId> shadow_bound_labels_;
    // BD2 E1 R1: scope_of_source memos, built once per run.
    // Per parent region: the source spans of its component declarations.
    mutable std::unordered_map<std::uint32_t, std::unordered_set<std::uint32_t>>
        component_sources_;
    // Per scope: whether it is a component declaration's region.
    mutable std::unordered_map<std::uint32_t, bool> component_regions_;
    // The design units with an ordered beginning, by file, sorted by
    // beginning (offset, table position) with the running maximum of the
    // ends, for the smallest unit holding a position.
    struct UnitSpan {
        std::uint64_t begin { };
        std::uint64_t end { };
        std::uint64_t width { };
        std::size_t position { };
    };
    struct UnitSpans {
        std::vector<UnitSpan> spans;
        std::vector<std::uint64_t> running_end;
    };
    mutable std::optional<std::unordered_map<std::uint32_t, UnitSpans>> unit_spans_;
    std::optional<ConstructIndex> constructs_;
    // The final resolution of the last ordinary name (an instance target).
    std::optional<Resolution> target_;
    // Set while a name whose absence is no error is resolved.
    bool quiet_ { };
    // (port map actual, formal port) of resolved instance formals.
    std::vector<std::pair<ExpressionId, DeclarationId>> conversion_formals_;
    CompiledDesign& design_;
    diagnostic::Engine& diagnostics_;
    Regions regions_;
    Lookup lookup_;
    support::SymbolId all_;
    bool failed_ { };
};

} // namespace

bool analyze_vhdl_names(CompiledDesign& design, const std::span<const UnitId> units,
    diagnostic::Engine& diagnostics,
    const std::span<const VhdlAvailablePrimary> available,
    const std::span<const support::SymbolId> bound_labels)
{
    Analysis analysis(design, diagnostics, available, bound_labels);
    return analysis.run(units);
}

} // namespace fsim::semantic
