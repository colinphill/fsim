// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/interned_text.hpp"

#include <shared_mutex>
#include <mutex>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::semantic {

template <typename Tag>
class Id final {
public:
    constexpr Id() noexcept = default;

    [[nodiscard]] static constexpr Id from_index(
        const std::uint32_t value) noexcept {
        return Id{value};
    }

    [[nodiscard]] constexpr bool valid() const noexcept {
        return value_ != invalid_value;
    }

    [[nodiscard]] constexpr std::uint32_t value() const noexcept {
        return value_;
    }

    friend constexpr auto operator<=>(const Id&, const Id&) = default;

private:
    static constexpr std::uint32_t invalid_value =
        std::numeric_limits<std::uint32_t>::max();

    explicit constexpr Id(const std::uint32_t value) noexcept : value_(value) {}

    std::uint32_t value_{invalid_value};
};

/// The record with `id` in a DENSE table (record `n` has id `n`): the
/// semantic Model's tables, which Model::add_* number by position. It never
/// searches (gate BD2 E1, owner 11-21: no linear scans); HIR tables, whose
/// ids need not be positions, use the Hir's indexed find_* instead. No
/// record has an invalid ID. Under FSIM_VERIFY_LOOKUP_INDEXES=1 a miss is
/// checked by a search, which aborts if a non-dense table holds the id.
template <typename Records, typename Tag>
[[nodiscard]] const typename Records::value_type* find_by_id(
    const Records& records, const Id<Tag> id) noexcept {
    if (!id.valid()) {
        return nullptr;
    }
    if (id.value() < records.size()
        && records[id.value()].id == id) {
        return &records[id.value()];
    }
    if (lookup_verify_enabled()) {
        for (const auto& record : records) {
            if (record.id == id) {
                lookup_mismatch("find_by_id (a table that is not dense)");
            }
        }
    }
    return nullptr;
}

/// The position of each id in one table of records with an `id` member, so
/// find_by_id never searches a table that is not dense (gate BD2 E1, owner
/// 11-21: no linear scans). Kept next to the table it indexes; copying or
/// moving the table's owner starts with an empty index, which the next
/// lookup builds. A dense hit (record `n` has id `n`) needs no index. After
/// an in-place mutation the index stays valid while the table keeps its
/// storage; a grown table is indexed over its new records, a moved or
/// shrunk one again, and a position whose record no longer has the id (an
/// erase or a reorder in place) indexes the table again. The first record
/// with an id is the one found, as find_by_id's search did.
template <typename Record>
class RecordIdIndex {
public:
    RecordIdIndex() = default;
    RecordIdIndex(const RecordIdIndex&) noexcept { }
    RecordIdIndex(RecordIdIndex&&) noexcept { }
    RecordIdIndex& operator=(const RecordIdIndex&) noexcept
    {
        reset();
        return *this;
    }
    RecordIdIndex& operator=(RecordIdIndex&&) noexcept
    {
        reset();
        return *this;
    }
    ~RecordIdIndex() = default;

    /// The record with `id` in `records`. `structure_generation` is the owning
    /// HIR's id generation (Hir::structure_generation): a writer that rewrites ids
    /// in place advances it, and the index is then built again.
    template <typename Tag>
    [[nodiscard]] const Record* find(const std::vector<Record>& records,
        const Id<Tag> id, const std::uint64_t structure_generation = 0U) const noexcept
    {
        if (!id.valid()) {
            return nullptr;
        }
        if (id.value() < records.size() && records[id.value()].id == id) {
            return &records[id.value()];
        }
        const Record* found = nullptr;
        bool decided = false;
        {
            std::shared_lock lock { mutex_ };
            if (current(records, structure_generation)) {
                found = at(records, id);
                decided = found != nullptr
                    || (!moved(id) && records.data() == full_data_);
            }
        }
        if (!decided) {
            std::unique_lock lock { mutex_ };
            if (!current(records, structure_generation)) {
                catch_up(records, structure_generation);
            }
            found = at(records, id);
            if (found == nullptr
                && (moved(id) || records.data() != full_data_)) {
                // The position no longer holds the id (an erase or a
                // reorder in place), or the table was replaced since the
                // last full index: index it again, once per storage.
                rebuild(records, structure_generation);
                found = at(records, id);
            }
        }
        // An id rewritten in place without a structure-generation change
        // leaves the positions stale; verify mode finds that writer.
        if (lookup_verify_enabled()) {
            const Record* searched = nullptr;
            for (const auto& record : records) {
                if (record.id == id) {
                    searched = &record;
                    break;
                }
            }
            if (searched != found) {
                lookup_mismatch("RecordIdIndex::find: record by id");
            }
        }
        return found;
    }

private:
    static constexpr std::uint32_t missing = 0xffff'ffffU;

    void reset() noexcept
    {
        std::unique_lock lock { mutex_ };
        positions_.clear();
        full_data_ = nullptr;
        size_ = 0U;
        generation_ = 0U;
        built_ = false;
    }
    template <typename Tag>
    [[nodiscard]] bool moved(const Id<Tag> id) const noexcept
    {
        return id.value() < positions_.size() && positions_[id.value()] != missing;
    }
    // Positions survive a reallocation (they are table positions, not
    // addresses): a table that only grew is current once its new records
    // are indexed.
    [[nodiscard]] bool current(const std::vector<Record>& records,
        const std::uint64_t structure_generation) const noexcept
    {
        return built_ && size_ == records.size() && generation_ == structure_generation;
    }
    template <typename Tag>
    [[nodiscard]] const Record* at(
        const std::vector<Record>& records, const Id<Tag> id) const noexcept
    {
        if (id.value() >= positions_.size() || positions_[id.value()] == missing
            || positions_[id.value()] >= records.size()) {
            return nullptr;
        }
        const auto& record = records[positions_[id.value()]];
        return record.id == id ? &record : nullptr;
    }
    void index_from(const std::vector<Record>& records, const std::size_t first) const
    {
        for (std::size_t position = first; position < records.size(); ++position) {
            const auto id = records[position].id;
            if (!id.valid()) {
                continue;
            }
            if (id.value() >= positions_.size()) {
                positions_.resize(static_cast<std::size_t>(id.value()) + 1U, missing);
            }
            if (positions_[id.value()] == missing) {
                positions_[id.value()] = static_cast<std::uint32_t>(position);
            }
        }
        size_ = records.size();
    }
    void rebuild(const std::vector<Record>& records,
        const std::uint64_t structure_generation) const
    {
        positions_.clear();
        index_from(records, 0U);
        full_data_ = records.data();
        generation_ = structure_generation;
        built_ = true;
    }
    void catch_up(const std::vector<Record>& records,
        const std::uint64_t structure_generation) const
    {
        if (built_ && generation_ == structure_generation && size_ <= records.size()) {
            index_from(records, size_);
        } else {
            rebuild(records, structure_generation);
        }
    }

    mutable std::shared_mutex mutex_;
    mutable std::vector<std::uint32_t> positions_;
    // The storage of the last full index: a miss in other storage (a table
    // replaced as a whole) indexes again once.
    mutable const Record* full_data_ { };
    mutable std::size_t size_ { };
    mutable std::uint64_t generation_ { };
    mutable bool built_ { };
};

struct SourceFileTag;
struct SourceSpanTag;
struct ExpansionTag;
struct OriginTag;
struct LibraryTag;
struct UnitTag;
struct ScopeTag;
struct DeclarationTag;
struct TypeTag;
struct ValueTag;
struct ExpressionTag;
struct StatementTag;
struct InstanceTag;
struct ProcessTag;
struct PortTag;
struct DriverTag;

using SourceFileId = Id<SourceFileTag>;
using SourceSpanId = Id<SourceSpanTag>;
using ExpansionId = Id<ExpansionTag>;
using OriginId = Id<OriginTag>;
using LibraryId = Id<LibraryTag>;
using UnitId = Id<UnitTag>;
using ScopeId = Id<ScopeTag>;
using DeclarationId = Id<DeclarationTag>;
using TypeId = Id<TypeTag>;
using ValueId = Id<ValueTag>;
using ExpressionId = Id<ExpressionTag>;
using StatementId = Id<StatementTag>;
using InstanceId = Id<InstanceTag>;
using ProcessId = Id<ProcessTag>;
using PortId = Id<PortTag>;
using DriverId = Id<DriverTag>;

/// Semantic inputs which prevent an HIR expression or generate region from
/// being folded before hierarchy specialization. Empty sets are completely
/// compile-time evaluable. `hierarchy` covers names whose meaning depends on
/// an occurrence path rather than a declaration identity.
struct ResidualDependencies {
    std::vector<DeclarationId> parameters;
    std::vector<DeclarationId> generics;
    std::vector<TypeId> types;
    std::vector<UnitId> packages;
    bool hierarchy { };

    friend bool operator==(const ResidualDependencies&,
        const ResidualDependencies&) = default;
};

struct SourcePosition {
    std::uint64_t offset{};
    std::uint32_t line{1};
    std::uint32_t column{1};

    friend constexpr auto operator<=>(
        const SourcePosition&, const SourcePosition&) = default;
};

struct SourceFile {
    SourceFileId id;
    std::string physical_name;
    std::string content_digest;
};

/// The definition of a macro: its name, the content digest of the source
/// file holding the `define and its position there (IEEE 1800-2023 22.5.1).
struct MacroDefinition {
    std::string name;
    std::string content_digest;
    std::uint32_t line{};
    std::uint32_t column{};

    friend bool operator==(const MacroDefinition&, const MacroDefinition&)
        = default;
};

struct Expansion {
    ExpansionId id;
    std::optional<ExpansionId> parent;
    std::string description;
    /// The definition of the outermost macro on the path from the root to
    /// this record; empty when the path holds only includes.
    std::optional<MacroDefinition> outermost_macro = std::nullopt;
};

struct SourceSpan {
    SourceSpanId id;
    SourceFileId file;
    support::InternedText logical_name;
    SourcePosition begin;
    SourcePosition end;
    std::optional<ExpansionId> expansion;
};

enum class OriginKind : std::uint8_t {
    parsed,
    intrinsic,
    generated,
    specialized,
    systemc,
};

struct Origin {
    OriginId id;
    OriginKind kind{OriginKind::parsed};
    SourceSpanId source;
    std::optional<OriginId> parent;
    std::string detail;
};

enum class Language : std::uint8_t {
    vhdl,
    verilog,
    system_verilog,
    systemc,
};

/// What a scope stands for. A scope with no name in the source keeps a
/// displayed placeholder name; no reader tests that spelling.
enum class ScopeRole : std::uint8_t {
    // A scope its construct names: a unit, a named block, a labeled process,
    // a subprogram, a class, a generate block.
    named,
    // An unnamed begin-end or VHDL block statement (IEEE 1800-2023 9.3.1).
    unnamed_block,
    // An unnamed fork-join block (9.3.2).
    unnamed_fork,
    // The region of a loop's parameter or loop variable (IEEE 1076-2019
    // 10.10, IEEE 1800-2023 12.7.1) that no label names.
    loop_parameters,
    // The pattern variables of a case matches item (12.6).
    match,
    // An unlabeled process (9.2; IEEE 1076-2019 11.3).
    unnamed_process,
    // The region of one alternative of a VHDL if or case generate statement
    // (an else, elsif or case alternative; IEEE 1076-2019 11.8): its own
    // declarative region, but no path element (16.2.5) and no label of its
    // own; the generate statement's label names the block it elaborates to
    // (14.5.3).
    generate_alternative,
    last = generate_alternative,
};

enum class UnitKind : std::uint8_t {
    vhdl_entity,
    vhdl_architecture,
    vhdl_configuration,
    vhdl_package,
    vhdl_context,
    systemverilog_package,
    systemverilog_interface,
    verilog_module,
    systemc_factory,
    systemverilog_program,
    vhdl_psl_verification_unit,
    systemverilog_configuration,
    systemverilog_bind,
    systemverilog_compilation_unit,
};

enum class TypeKind : std::uint8_t {
    declaration,
    subtype,
    alias,
    implicit,
};

enum class ValueKind : std::uint8_t {
    parameter,
    port,
    signal,
    variable,
    function,
    task,
    procedure,
    enumeration_literal,
    implicit,
    constant,
};

enum class DeclarationKind : std::uint8_t {
    type,
    subtype,
    constant,
    generic,
    port,
    signal,
    variable,
    file,
    alias,
    function,
    procedure,
    task,
    component,
    package_instance,
    configuration,
    generate,
    enumeration_literal,
    implicit,
    attribute,
    group,
    // Appended to preserve the durable values of existing declaration kinds.
    mode_view,
    // A VHDL package declaration or body that is a declarative item (IEEE
    // 1076-2019 4.7, 4.8).
    package,
};

struct TypeReference {
    TypeId target;
    SourceSpanId source;
    std::string spelling;
    // A VHDL type mark naming a predefined type the tool supplies; the
    // spelling is then its plain name (frontend Type::builtin_declaration).
    bool builtin_declaration { };

    [[nodiscard]] bool resolved() const noexcept { return target.valid(); }

    friend bool operator==(
        const TypeReference&, const TypeReference&) = default;
};

struct ValueReference {
    ValueId target;
    SourceSpanId source;
    std::string spelling;

    [[nodiscard]] bool resolved() const noexcept { return target.valid(); }
};

struct Declaration {
    DeclarationId id;
    ScopeId scope;
    DeclarationKind kind{DeclarationKind::implicit};
    std::string name;
    SourceSpanId source;
    OriginId origin;
};

struct ExpressionIdentity {
    ExpressionId id;
    ScopeId scope;
    SourceSpanId source;
    OriginId origin;
};

struct StatementIdentity {
    StatementId id;
    ScopeId scope;
    SourceSpanId source;
    OriginId origin;
};

struct ProcessIdentity {
    ProcessId id;
    ScopeId scope;
    std::string name;
    SourceSpanId source;
    OriginId origin;
};

struct Scope {
    ScopeId id;
    UnitId unit;
    std::optional<ScopeId> parent;
    std::string name;
    SourceSpanId source;
    OriginId origin;
    ScopeRole role{ScopeRole::named};
    // VHDL: the label as written when it is not `name` (an extended
    // identifier with its backslashes, or a basic one in another case),
    // else empty (IEEE 1076-2019 15.4): a path element of 'PATH_NAME and
    // 'INSTANCE_NAME is the label as written, folded only when basic
    // (16.2.5; gate BE H6 risk probe v11).
    std::string spelling {};
};

struct Unit {
    UnitId id;
    ScopeId scope;
    Language language{Language::system_verilog};
    UnitKind kind{UnitKind::verilog_module};
    std::string library;
    std::string name;
    std::string secondary_name;
    SourceSpanId source;
    OriginId origin;
    // The unit stands for no source unit: it owns one user-defined primitive
    // that has no language-unit record, and `udp_primitive` names that
    // primitive.
    bool udp_holder{};
    std::string udp_primitive;
};

/// A unit's logical key: library, kind, name and secondary name (and the
/// primitive of a UDP holder). Equal keys in two links name the same source
/// unit (the persisted lowered-body cache, REPLAN R8).
[[nodiscard]] std::string logical_unit_key(const Unit& unit);

struct Type {
    TypeId id;
    ScopeId scope;
    TypeKind kind{TypeKind::declaration};
    std::string name;
    TypeReference base;
    SourceSpanId source;
    OriginId origin;
};

struct Value {
    ValueId id;
    ScopeId scope;
    ValueKind kind{ValueKind::variable};
    std::string name;
    TypeReference type;
    SourceSpanId source;
    OriginId origin;
};

struct Instance {
    InstanceId id;
    ScopeId scope;
    std::string name;
    std::string target;
    SourceSpanId source;
    OriginId origin;
};

struct ModelRecords {
    std::vector<SourceFile> source_files;
    std::vector<Expansion> expansions;
    std::vector<SourceSpan> source_spans;
    std::vector<Origin> origins;
    std::vector<Scope> scopes;
    std::vector<Unit> units;
    std::vector<Type> types;
    std::vector<Value> values;
    std::vector<Instance> instances;
    std::vector<Declaration> declarations;
    std::vector<ExpressionIdentity> expression_identities;
    std::vector<StatementIdentity> statement_identities;
    std::vector<ProcessIdentity> process_identities;
};

/// Owning, deterministic semantic metadata store.
///
/// IDs are dense vector indices assigned in caller-supplied canonical order.
/// Records own all strings and never retain pointers or views into parser
/// storage. Identical file, expansion, and span records are interned; semantic
/// entities intentionally remain declaration occurrences and are not deduped.
class Model final {
public:
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] ModelRecords records() const;
    [[nodiscard]] ModelRecords take_records() && noexcept;
    /// `validate` false skips valid() for records a checksummed artifact
    /// already vouches for.
    [[nodiscard]] static std::optional<Model> from_records(
        ModelRecords records, bool validate = true);

    [[nodiscard]] SourceFileId intern_source_file(
        std::string physical_name,
        std::string content_digest = {});
    [[nodiscard]] std::optional<SourceFileId> find_source_file(
        std::string_view physical_name) const noexcept;
    [[nodiscard]] ExpansionId intern_expansion(
        std::span<const std::string> outermost_to_innermost,
        const MacroDefinition* outermost_macro = nullptr);
    [[nodiscard]] SourceSpanId intern_source_span(
        SourceFileId file,
        std::string logical_name,
        SourcePosition begin,
        SourcePosition end,
        std::optional<ExpansionId> expansion = std::nullopt);
    [[nodiscard]] OriginId add_origin(
        OriginKind kind,
        SourceSpanId source,
        std::optional<OriginId> parent = std::nullopt,
        std::string detail = {});
    [[nodiscard]] UnitId add_unit(
        Language language,
        UnitKind kind,
        std::string library,
        std::string name,
        std::string secondary_name,
        SourceSpanId source,
        OriginId origin,
        bool udp_holder = false,
        std::string udp_primitive = {});
    [[nodiscard]] ScopeId add_scope(
        UnitId unit,
        std::optional<ScopeId> parent,
        std::string name,
        SourceSpanId source,
        OriginId origin,
        ScopeRole role = ScopeRole::named,
        std::string spelling = {});
    [[nodiscard]] TypeId add_type(
        ScopeId scope,
        TypeKind kind,
        std::string name,
        TypeReference base,
        SourceSpanId source,
        OriginId origin);
    [[nodiscard]] ValueId add_value(
        ScopeId scope,
        ValueKind kind,
        std::string name,
        TypeReference type,
        SourceSpanId source,
        OriginId origin);
    [[nodiscard]] InstanceId add_instance(
        ScopeId scope,
        std::string name,
        std::string target,
        SourceSpanId source,
        OriginId origin);
    [[nodiscard]] DeclarationId add_declaration(
        ScopeId scope,
        DeclarationKind kind,
        std::string name,
        SourceSpanId source,
        OriginId origin);
    [[nodiscard]] ExpressionId add_expression_identity(
        ScopeId scope,
        SourceSpanId source,
        OriginId origin);
    // Moves an existing expression identity to another scope, for an
    // expression the linker rebinds to the scope that declares its name.
    void rebind_expression_scope(ExpressionId id, ScopeId scope);
    [[nodiscard]] StatementId add_statement_identity(
        ScopeId scope,
        SourceSpanId source,
        OriginId origin);
    [[nodiscard]] ProcessId add_process_identity(
        ScopeId scope,
        std::string name,
        SourceSpanId source,
        OriginId origin);

    [[nodiscard]] const std::vector<SourceFile>& source_files() const noexcept { return source_files_; }
    [[nodiscard]] const std::vector<Expansion>& expansions() const noexcept { return expansions_; }
    [[nodiscard]] const std::vector<SourceSpan>& source_spans() const noexcept { return source_spans_; }
    [[nodiscard]] const std::vector<Origin>& origins() const noexcept { return origins_; }
    [[nodiscard]] const std::vector<Scope>& scopes() const noexcept { return scopes_; }
    [[nodiscard]] const std::vector<Unit>& units() const noexcept { return units_; }
    [[nodiscard]] const std::vector<Type>& types() const noexcept { return types_; }
    [[nodiscard]] const std::vector<Value>& values() const noexcept { return values_; }
    [[nodiscard]] const std::vector<Instance>& instances() const noexcept { return instances_; }
    [[nodiscard]] const std::vector<Declaration>& declarations() const noexcept { return declarations_; }
    [[nodiscard]] const std::vector<ExpressionIdentity>&
    expression_identities() const noexcept { return expression_identities_; }
    [[nodiscard]] const std::vector<StatementIdentity>&
    statement_identities() const noexcept { return statement_identities_; }
    [[nodiscard]] const std::vector<ProcessIdentity>&
    process_identities() const noexcept { return process_identities_; }

private:
    struct FileKey {
        std::string physical_name;
        std::string content_digest;
        friend auto operator<=>(const FileKey&, const FileKey&) = default;
    };
    struct ExpansionKey {
        std::optional<ExpansionId> parent;
        std::string description;
        friend auto operator<=>(const ExpansionKey&, const ExpansionKey&) = default;
    };
    struct SpanKey {
        SourceFileId file;
        support::InternedText logical_name;
        SourcePosition begin;
        SourcePosition end;
        std::optional<ExpansionId> expansion;
        friend auto operator<=>(const SpanKey&, const SpanKey&) = default;
    };

    std::vector<SourceFile> source_files_;
    std::vector<Expansion> expansions_;
    std::vector<SourceSpan> source_spans_;
    std::vector<Origin> origins_;
    std::vector<Scope> scopes_;
    std::vector<Unit> units_;
    std::vector<Type> types_;
    std::vector<Value> values_;
    std::vector<Instance> instances_;
    std::vector<Declaration> declarations_;
    std::vector<ExpressionIdentity> expression_identities_;
    std::vector<StatementIdentity> statement_identities_;
    std::vector<ProcessIdentity> process_identities_;
    std::map<FileKey, SourceFileId> source_file_by_key_;
    std::map<std::string, SourceFileId, std::less<>> source_file_by_name_;
    std::map<ExpansionKey, ExpansionId> expansion_by_key_;
    /// Spans by key, for interning: built on the first intern after
    /// from_records (a loaded model that interns nothing, a simulation's,
    /// never builds it; REPLAN C2).
    std::map<SpanKey, SourceSpanId> source_span_by_key_;
    bool source_span_index_built_ { true };
    void build_source_span_index();
};

/// The source span with this identity, or null.
[[nodiscard]] const SourceSpan* find_source_span(
    const Model& model, SourceSpanId id) noexcept;
/// The file of a source span, or null.
[[nodiscard]] const SourceFile* find_source_file(
    const Model& model, const SourceSpan& span) noexcept;
/// The number of parent steps from `inner` up to `outer` (0 when they are
/// equal), or nothing when `outer` does not enclose `inner`.
[[nodiscard]] std::optional<std::size_t> scope_distance(
    const Model& model, ScopeId inner, ScopeId outer) noexcept;
/// Whether the valid scope `inner` is `outer` or lies within it.
[[nodiscard]] bool scope_within(
    const Model& model, ScopeId inner, ScopeId outer) noexcept;
/// Whether two spans lie in the same physical file.
[[nodiscard]] bool same_physical_source(
    const Model& model, SourceSpanId left, SourceSpanId right) noexcept;

} // namespace fsim::semantic
