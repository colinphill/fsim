// SPDX-License-Identifier: Apache-2.0
#include "fsim/runtime/scheduler_events.hpp"
#include "fsim/runtime/vpi_control.hpp"
#include "application_vhpi_foreign.hpp"
#include "fsim/runtime/run_state_sections.hpp"

#include "application_foreign_signal.hpp"
#include "fsim/platform/dynamic_library.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir_class.hpp"
#include "fsim/runtime/vhpi_bridge.h"
#include "fsim/semantic/vhdl_standard_catalog.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/version.hpp"
#include "application_foreign_run_state.hpp"
#include "application_vpi_foreign.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/vpi_callback.hpp"
#include "fsim/runtime/vpi_time.hpp"
#include "fsim/semantic/design_ir.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/vhdl_block_guard.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <cstddef>
#include <exception>
#include <ios>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vhpi_user.h>
#include "application_internal.hpp"
#include "fsim/support/stack_growth.hpp"
#include <fstream>

namespace fsim::app::application_detail {

namespace {

using runtime::Logic4;
using runtime::Logic9;
using runtime::PackedLogic4;
using runtime::simir::SignalId;
namespace vhdl = semantic::vhdl;

constexpr std::size_t maximum_startup_routines = 4096U;
constexpr std::size_t maximum_list_size = 1U << 20U;
// The revision of the standard fsim implements (vhpiVHDLversionP).
constexpr vhpiIntT vhdl_version = 2019;

// The predefined operation (IEEE 1076-2019 9.2) a VHDL operator node
// applies, as typing stored it (12.5; vhdl::applied_operator): none for an
// explicitly declared function of the operator (a call of it, 4.5.2) and
// for a node typing left undecided. The static model never reads what an
// operator does from its symbol (gate BD2 E7.1).
[[nodiscard]] vhdl::PredefinedOperation predefined_operator(
    const vhdl::Expression& expression) noexcept
{
    const auto applied = vhdl::applied_operator(expression);
    return applied.application == vhdl::OperatorApplication::predefined
        ? applied.operation
        : vhdl::PredefinedOperation::none;
}

// Whether a VHDL node applies the predefined negation (9.2.6): the sign of
// a negative literal.
[[nodiscard]] bool predefined_negation(const vhdl::Expression& expression) noexcept
{
    return expression.kind == vhdl::ExpressionKind::unary
        && expression.operands.size() == 1U
        && predefined_operator(expression) == vhdl::PredefinedOperation::negation;
}

[[nodiscard]] std::string upper(std::string_view text)
{
    std::string result { text };
    // An extended identifier keeps its case (IEEE 1076-2019 15.4.3).
    if (!result.empty() && result.front() == '\\') {
        return result;
    }
    for (auto& character : result) {
        character = static_cast<char>(
            std::toupper(static_cast<unsigned char>(character)));
    }
    return result;
}

[[nodiscard]] std::string lower(std::string_view text)
{
    std::string result { text };
    if (!result.empty() && result.front() == '\\') {
        return result;
    }
    for (auto& character : result) {
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character)));
    }
    return result;
}

[[nodiscard]] bool same_name(std::string_view left, std::string_view right)
{
    // An extended identifier is case sensitive (IEEE 1076-2019 15.4.3); a
    // basic identifier is not (15.4.2).
    if ((!left.empty() && left.front() == '\\')
        || (!right.empty() && right.front() == '\\')) {
        return left == right;
    }
    return left.size() == right.size()
        && std::ranges::equal(left, right, [](const char a, const char b) {
               return std::tolower(static_cast<unsigned char>(a))
                   == std::tolower(static_cast<unsigned char>(b));
           });
}

// The name a declaration has in VHPI (IEEE 1076-2019 15.4.3, 19.4.3): an
// extended identifier keeps its backslashes and letter case; a basic
// identifier is case folded.
[[nodiscard]] std::string_view declared_name(
    const vhdl::Declaration& declaration) noexcept
{
    return support::is_extended_vhdl_identifier(declaration.spelling)
        ? std::string_view { declaration.spelling }
        : std::string_view { declaration.name };
}

// The name of a declaration as it appears in elaborated hierarchy paths.
[[nodiscard]] std::string declared_path_part(
    const vhdl::Declaration& declaration)
{
    return support::is_extended_vhdl_identifier(declaration.spelling)
        ? declaration.name
        : lower(declaration.name);
}

// The offset of the first `.`, `:` or `(` of a name that is not inside an
// extended identifier (IEEE 1076-2019 15.4.3), or npos.
[[nodiscard]] std::size_t name_separator(const std::string_view text) noexcept
{
    bool extended { };
    for (std::size_t index = 0U; index < text.size(); ++index) {
        const auto character = text[index];
        if (character == '\\') {
            if (extended && index + 1U < text.size()
                && text[index + 1U] == '\\') {
                ++index;
            } else {
                extended = !extended;
            }
        } else if (!extended
            && (character == '.' || character == ':' || character == '(')) {
            return index;
        }
    }
    return std::string_view::npos;
}

// --- the type model --------------------------------------------------------

// How a value of a type is laid out in a packed signal value: the leftmost
// array element and the first record element are the most significant.
enum class Storage : std::uint8_t {
    integer,
    enumeration,
    logic9,
    real,
    physical,
    array,
    record,
    other,
};

struct Range {
    std::int64_t left { };
    std::int64_t right { };
    bool descending { };

    friend bool operator==(const Range&, const Range&) = default;

    [[nodiscard]] std::int64_t length() const noexcept
    {
        const auto count = descending ? left - right + 1 : right - left + 1;
        return count < 0 ? 0 : count;
    }
    // The position (0 = leftmost) of an index value, if it is in range.
    [[nodiscard]] std::optional<std::int64_t> position(
        const std::int64_t index) const noexcept
    {
        const auto offset = descending ? left - index : index - left;
        if (offset < 0 || offset >= length()) {
            return std::nullopt;
        }
        return offset;
    }
    [[nodiscard]] std::int64_t index(const std::int64_t position) const noexcept
    {
        return descending ? left - position : left + position;
    }
};

struct Object;

struct Field {
    std::string name;
    std::string case_name;
    Object* type { };
};

struct PhysicalUnit {
    std::string name;
    std::int64_t scale { 1 };
};

// The type-specific part of a type or subtype declaration object.
struct TypeData {
    Storage storage { Storage::other };
    std::size_t width { };
    // Scalar types: the range; enumeration types: the literals.
    std::optional<Range> range;
    // Real types: the bounds, which the integer range cannot carry
    // (IEEE 1076-2019 19.4.3 vhpiFloatLeftBoundP).
    std::optional<std::pair<double, double>> real_range;
    // A subtype with a resolution function, or a type whose subelements
    // all have one (IEEE 1076-2019 19.4.3 vhpiIsResolvedP).
    bool resolved { };
    // A type or subtype no declaration names (IEEE 1076-2019 19.4.3
    // vhpiIsAnonymousP).
    bool anonymous { };
    std::vector<std::string> literals;
    std::vector<PhysicalUnit> units;
    // Array types: one range per dimension, unconstrained when empty.
    std::vector<Range> dimensions;
    std::vector<Object*> index_types;
    std::size_t dimension_count { };
    bool unconstrained { };
    Object* element { };
    std::vector<Field> fields;
    // The base type, or the type itself.
    Object* base { };
    // The type mark a subtype names.
    Object* parent { };
    // Access and file types: the subtype of their values.
    const vhdl::SubtypeIndication* designated { };
    // The library and package the declaration is in, for full names.
    std::string library;
    std::string package;
};

// --- handles ---------------------------------------------------------------

enum class HandleTag : std::uint8_t {
    object,
    callback,
    iterator,
    foreign,
    // A removed callback's slot until it is reused (IEEE 1076-2019 21.2.4).
    removed,
};

// Every live handle, so a routine given a value that is not one (a VPI
// handle a mixed-language program passes on, a released callback) reports
// an error instead of following it (IEEE 1076-2019 23.3).
struct LiveHandles {
    std::mutex mutex;
    std::unordered_set<const void*> handles;
};

[[nodiscard]] LiveHandles& live_handles() noexcept
{
    static LiveHandles live;
    return live;
}

class LiveService;

struct Handle {
    explicit Handle(const HandleTag value)
        : tag { value }
    {
        auto& live = live_handles();
        const std::scoped_lock lock { live.mutex };
        live.handles.insert(this);
    }
    virtual ~Handle()
    {
        auto& live = live_handles();
        const std::scoped_lock lock { live.mutex };
        live.handles.erase(this);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    HandleTag tag;
    // The side host that made the handle for an analyzed unit the design
    // does not hold; null for the handles of the main host.
    LiveService* owner { };
};

// The kinds of child an object keeps beside its declared names.
enum class TaggedChild : std::uint8_t {
    generate,
    signal_attribute,
    statement,
    uninstantiated_instance,
    sequential,
    configuration_specification,
    formal_conversion,
    actual_conversion,
    in_port_view,
    out_port_view,
    declared_item,
    subprogram_body,
    disconnect_all,
    disconnect_others,
    disconnection,
    block_configuration,
};

enum class ListKind : std::uint8_t {
    decls,
    selected_names,
    indexed_names,
    constraints,
    record_elems,
    enum_literals,
    unit_decls,
    internal_regions,
    pack_insts,
    argvs,
    param_decls,
    // Processes and statements (IEEE 1076-2019 19.11).
    statements,
    branches,
    cond_waveforms,
    select_waveforms,
    waveform_elems,
    choices,
    // Connectivity (IEEE 1076-2019 19.12).
    drivers,
    port_assocs,
    generic_assocs,
    // Configuration specifications of an architecture body (IEEE 1076-2019
    // 19.5, Figure 3).
    config_specs,
    // Expressions and collections (IEEE 1076-2019 19.8, 19.15).
    param_assocs,
    elem_assocs,
    members,
    // The implicit signals attached to a signal (IEEE 1076-2019 19.4.3).
    sig_attrs,
    // Groups (IEEE 1076-2019 19.4, Figure 12).
    entity_designators,
    entity_class_entries,
    // Specifications and attribute declarations (Figures 30, 31, 33).
    attr_specs,
    attr_decls,
    specs,
    use_clauses,
};

// No record element: a formal part's `.` step whose choice analysis
// resolved to no element (Object::formal_elements).
inline constexpr std::uint32_t kNoElement
    = std::numeric_limits<std::uint32_t>::max();

struct Object final : Handle {
    Object()
        : Handle { HandleTag::object }
    {
    }

    vhpiClassKindT kind { vhpiRootInstK };
    std::string name;
    std::string case_name;
    std::string full_name;
    std::string full_case_name;
    // The region that declares the object, or the prefix of a name.
    Object* parent { };

    // Regions: the design hierarchy path and the declarations in scope.
    std::string path;
    const vhdl::Unit* unit { };
    // A subprogram body object: the declaration that holds the body, which
    // is `declaration` unless the body is declared apart from it.
    const vhdl::Declaration* body_declaration { };
    const vhdl::Unit* entity { };
    std::vector<const vhdl::Declaration*> region_declarations;
    // A library architecture body object lists its entity's declarations
    // first, for name lookup; this many leading declarations are the
    // entity's, not the body's own (IEEE 1076-2019 19.4.5, Figure 4).
    std::size_t inherited_declarations { };
    // A design unit object, or a block or generate statement below one, that
    // no elaboration made: its statements are those of the HIR alone.
    bool uninstantiated { };
    // A component instantiation statement of such a unit.
    const vhdl::Instance* static_instance { };
    std::vector<Object*> design_units;
    // Instances: the generic values elaboration gave them.
    const semantic::design::Specialization* specialization { };
    // Block and generate statements: the statement, and a for-generate
    // occurrence's parameter value (none for the statement itself).
    const vhdl::GenerateRegion* generate { };
    std::optional<std::int64_t> generate_index;
    // An occurrence of an if or case generate statement whose chosen
    // alternative is a region of its own in the HIR (an else branch, a case
    // alternative): the statement, which gives the label; `generate` is the
    // alternative, which gives the contents.
    const vhdl::GenerateRegion* generate_statement { };

    // Value objects and the names that select their elements: the signal,
    // the bits of this element (offset of the least significant bit), and
    // the subtype.
    const vhdl::Declaration* declaration { };
    std::optional<SignalId> signal;
    std::size_t offset { };
    Object* type { };
    // A constant or generic with a known value.
    std::optional<PackedLogic4> constant;
    // Indexed names: the index values; selected names: the element
    // declaration (vhpiSuffix).
    std::vector<std::int64_t> indexes;
    Object* suffix { };
    // Enumeration literals and physical units: their position or scale.
    std::int64_t position { };
    // Where a component instantiation statement is (vhpiFileNameP,
    // vhpiLineNoP); other objects take it from their declaration,
    // statement or design unit.
    std::optional<semantic::SourceSpanId> source;
    // A formal of a foreign subprogram call: its actual's position in the
    // running call; the call itself carries a function's result.
    std::optional<std::size_t> call_slot;
    bool call_result { };
    // An alias declaration: the object it is an alternate name for
    // (vhpiAliasedName, IEEE 1076-2019 19.4.3).
    Object* aliased { };
    // A driver: the basic signal it drives (IEEE 1076-2019 19.12.1); its
    // parent is the process or concurrent statement that holds it.
    Object* basic { };
    // An attribute name of an implicit signal (S'DELAYED(t), S'STABLE(t),
    // S'QUIET(t), S'TRANSACTION; IEEE 1076-2019 14.7.3.3, 19.4.3): the
    // designator, when the object has no expression of its own. Its
    // `signal` is the kernel signal that holds the implicit signal.
    std::string_view implicit_attribute;
    // A component instantiation: its elaborated occurrence, whose HIR
    // instance holds the port map (IEEE 1076-2019 19.10).
    const semantic::design::InstanceOccurrence* occurrence { };
    // A port or generic association element: the association of the map,
    // and whether it is one of a generic map.
    const vhdl::Association* port_association { };
    bool generic_association { };
    // An association element that is one part of an individually associated
    // formal (`r.f(1) => x`): the text of its formal part, which the HIR
    // keeps as one association with an aggregate actual (IEEE 1076-2019
    // 6.5.7.1).
    std::string formal_text;
    // The positions of the record elements the `.` steps of formal_text
    // select, in order: the position analysis stored for each choice of
    // the group (AggregateAssociation::record_element, the choice resolved
    // by the formal's record type, 6.5.7.1, 15.4), never its spelling;
    // kNoElement where analysis resolved none.
    std::vector<std::uint32_t> formal_elements;
    // A part of a formal conversion `f(s) => d` (Association::
    // formal_conversion): the call `f(s)` analysis bound for it, whose name
    // denotes the conversion function or the type mark (IEEE 1076-2019
    // 6.5.7.1, 19.12.2.2).
    std::optional<semantic::ExpressionId> conversion_call;
    // The formal declaration analysis stored for the formal designator of
    // the association (the association's formal name, or for a part of a
    // conversion group in a binding indication's port map, the port its
    // choice names; IEEE 1076-2019 6.5.7.1, 12.3): the formal is that
    // declaration, never one found by its spelling.
    const vhdl::Declaration* formal_declaration { };
    // A component configuration (class compConfig, IEEE 1076-2019 19.5): the
    // configuration specification it stands for; its binding indication's
    // formals are the generics and ports of `entity` and, when it was
    // reached from a component instantiation, `instance` is that statement,
    // which gives the actuals the component they name ports of.
    const vhdl::ComponentConfiguration* component_config { };
    // A block configuration (class blockConfig, 19.5): the HIR node of a
    // configuration declaration's block configuration or of a nested one.
    const vhdl::BlockConfiguration* block_configuration { };
    // A disconnection specification (class disconnectSpec, IEEE 1076-2019
    // 7.4, Figure 32): the HIR node; the region it is in is `parent`.
    const vhdl::DisconnectionSpecification* disconnection { };
    // A foreign architecture (IEEE 1076-2019 20.4): for the process and
    // the drivers vhpi_create made, the index of the instance in
    // foreign_instances_; an architecture body is reached from its
    // instance.
    std::optional<std::size_t> foreign;
    // The run-time process that owns the drivers of a created process, or
    // a created driver of no process (23.6).
    std::optional<runtime::simir::ProcessId> foreign_owner;
    bool foreign_process { };
    bool created_driver { };
    Object* instance { };

    // Processes and statements (IEEE 1076-2019 19.11): the process, or the
    // statement (for a branch, waveform or alternative, the statement it is
    // part of), the case alternative, the statements the object contains
    // (vhpiSeqStmts), the condition of a branch or conditional waveform and
    // the index of a branch or waveform element.
    const vhdl::Process* process { };
    const vhdl::Statement* statement { };
    const vhdl::CaseAlternative* alternative { };
    const std::vector<semantic::StatementId>* body { };
    std::optional<semantic::ExpressionId> condition;
    std::size_t part { };
    // A process or statement (class stmt), and whether it is sequential.
    bool is_stmt { };
    bool sequential { };
    // The equivalent process of a concurrent statement (IEEE 1076-2019
    // 11.4 to 11.7, Figure 38).
    bool equivalent { };
    // Expressions (IEEE 1076-2019 19.8): the expression of a function call
    // or aggregate, the element association of an aggregate, and for an
    // association element its actual and whether it is named.
    const vhdl::Expression* expression { };
    const vhdl::AggregateAssociation* association { };
    std::optional<semantic::ExpressionId> actual;
    bool named { };
    // The explicit label (vhpiLabelNameP); the implicit one is in `name`.
    std::string label_name;
    // A variable of a process (IEEE 1076-2019 22.5.2): the design process
    // that owns it and its debug-local index, found on first use.
    mutable std::optional<std::pair<runtime::simir::ProcessId, std::size_t>> local;
    mutable bool local_resolved { };
    // The debug local is in the process program's frame-local table (a
    // formal or local of a function, a loop parameter), not its debug locals.
    mutable bool local_in_frame_table { };
    // The program whose tables `local` indexes and the activation holding
    // its registers (a shared subprogram program's, gate BF P1).
    mutable runtime::simir::DebugFrameProgram local_program;

    // A stack frame (class stackFrame, IEEE 1076-2019 19.10, Figure 35): the
    // design process whose call stack it is in, its level there (0 for a call
    // made by the process) and the call and subprogram it elaborates.
    bool stack_frame { };
    // An entity designator (class entityDesignator, which Annex B gives no
    // class kind, so its objects have none) or an entity class entry
    // (class entityClassEntry): the spelling of its entity class, and for an
    // entry whether it has a box (IEEE 1076-2019 6.9, 7.2, 19.4, Figure 12).
    // An indexed or slice name whose operands are no literals, and a range
    // made from the bounds of such a slice: the region the operand
    // expressions are looked up in, and the bound expressions of the range
    // (IEEE 1076-2019 19.8, Figure 25).
    Object* dynamic_scope { };
    std::optional<semantic::ExpressionId> bound_left;
    std::optional<semantic::ExpressionId> bound_right;
    bool entity_designator { };
    // A predefined subprogram of STD.STANDARD (16.3): a pure function, or an
    // impure one (NOW), whose formals are constants or signals of mode in.
    bool predefined_subprogram { };
    bool predefined_impure { };
    std::string entity_class_text;
    bool entry_unconstrained { };
    runtime::simir::ProcessId frame_process { };
    std::size_t frame_level { };
    Object* frame_call { };
    const vhdl::Declaration* frame_callee { };
    // A declaration dynamically elaborated for a call (14.6 b): the frame of
    // that call, and the declaration its lowering bound a local to (the
    // body's formal for a formal of the specification, frame_bound_declaration).
    Object* activation { };
    std::uint32_t activation_declaration { };
    // A transaction of a driver's projected output waveform (class
    // transaction, IEEE 1076-2019 19.12.1, Figure 48): the absolute time it
    // is projected to occur at, in simulation ticks, and whether it is a
    // null transaction. Its value component is `constant`.
    std::uint64_t transaction_ticks { };
    bool transaction_null { };
    // A protected type declaration or body (classes protectedTypeDecl and
    // protectedTypeBody, IEEE 1076-2019 19.4.3, Figures 5 and 21): its HIR
    // definition, whose members are `region_declarations`.
    const vhdl::TypeDefinition* protected_definition { };

    // Type declarations.
    std::unique_ptr<TypeData> type_data;

    // Lazily built one-to-many associations.
    std::map<ListKind, std::vector<Object*>> lists;
    std::map<std::string, Object*, std::less<>> children;
    // Objects built once on demand: the range a slice name or a for loop
    // stands for, and the process equivalent to a concurrent statement.
    Object* slice_range { };
    Object* loop_range_object { };
    Object* equivalent_process_object { };
    // Children cached by role rather than by name: the parameter of a for
    // loop or for generate, the object an access value designates, the unit
    // of a region, the definition of a unit declaration; the declarations
    // a frame elaborates (keyed by the static declaration) and the objects
    // of expressions (keyed by the expression id).
    Object* parameter_child { };
    Object* dereference_child { };
    Object* unit_child { };
    Object* definition_child { };
    std::map<const Object*, Object*> frame_declaration_children;
    std::map<std::uint64_t, Object*> expression_children;

    // Children that are not found by a declared name: the kind of child and
    // the identity that tells two of that kind apart.
    std::map<std::pair<TaggedChild, std::string>, Object*> tagged_children;
};

// The full name of a member of a library unit, as the standard writes it for
// objects of the predefined packages (IEEE 1076-2019 19.3.2).
[[nodiscard]] inline std::string library_member_full_name(
    const std::string_view library, const std::string_view package,
    const std::string_view member)
{
    std::string result { "@" };
    result.append(library).append(1U, ':').append(package).append(1U, ':');
    result.append(member);
    return result;
}

// A process or concurrent statement of a region, in textual order.
struct StatementMember {
    const vhdl::Process* process { };
    const vhdl::Statement* statement { };
};

// One branch of an if statement, or one conditional waveform: the node that
// holds the condition (or the assignment of a conditional waveform), the
// condition (none for an else branch) and the statements of the branch.
struct BranchPart {
    const vhdl::Statement* node { };
    std::optional<semantic::ExpressionId> condition;
    const std::vector<semantic::StatementId>* body { };
};

struct Callback final : Handle {
    Callback()
        : Handle { HandleTag::callback }
    {
    }

    vhpiCbDataT data { };
    vhpiTimeT time { };
    vhpiValueT value { };
    bool has_time { };
    bool has_value { };
    vhpiStateT state { vhpiEnable };
    // Repetitive callbacks stay registered after they run.
    bool repetitive { };
    // AfterDelay: the registration on the simulation's timed callbacks.
    std::optional<runtime::SystemVerilogVpiCallbackHandle> managed;
    std::uint64_t delay { };
    // ValueChange and Sensitivity: the bits last seen.
    Object* object { };
    std::optional<PackedLogic4> last;
    // ValueChange on a variable: the debug local the callback watches.
    std::optional<std::pair<runtime::simir::ProcessId, std::size_t>> watched_local;
    // Sensitivity: an event since the cycle's processes last started.
    bool event { };
    // Sensitivity on an anyCollection (IEEE 1076-2019 21.3.3.3): the
    // signals of the sensitivity set, the bits last seen of each, the
    // events since the processes last started as a bitmap (bit k of
    // element k / 32 for member k) and the bitmap the callback receives.
    std::vector<Object*> members;
    std::vector<std::optional<PackedLogic4>> member_last;
    std::vector<vhpiIntT> bitmap;
    std::vector<vhpiIntT> delivered;
    // Statement callbacks (IEEE 1076-2019 21.3.4): the process they watch;
    // for vhpiCbStmt the statement whose execution point triggers it, where
    // it begins, and the object the callback reports.
    Object* process { };
    Object* trigger { };
    Object* reported { };
    std::uint32_t line { };
    std::uint32_t column { };
    // A loop placed on itself: where its later passes report.
    std::optional<std::pair<std::uint32_t, std::uint32_t>> pass;
    std::string file;
    std::uint64_t order { };
    // In `callbacks_`: neither mature nor removed.
    bool registered { };
};

struct Iterator final : Handle {
    Iterator()
        : Handle { HandleTag::iterator }
    {
    }

    std::vector<Handle*> items;
    std::size_t next { };
    // The association it iterates (IEEE 1076-2019 19.16 vhpiIteratorTypeP).
    vhpiOneToManyT relation { };
    // The object it iterates from (the +Use association of the iterator class,
    // Figure 55); none for the associations of a NULL reference.
    Handle* from { };
};

// A registered foreign subprogram model (IEEE 1076-2019 23.29
// vhpi_register_foreignf); the names are owned copies.
struct ForeignModel final : Handle {
    ForeignModel()
        : Handle { HandleTag::foreign }
    {
    }

    vhpiForeignDataT data { };
    std::string library;
    std::string model;
    // A standard direct binding (IEEE 1076-2019 20.2.4.3) names its entry
    // points: the library is the object library path ("null" for a null
    // specifier), the model the architecture name or subprogram
    // designator, and the model holds the functions found by name.
    bool direct { };
    std::string elaboration;
    std::string execution;
};

// The fields of an identity of a foreign subprogram call, separated by
// tabs (see runtime::simir::StaticCallKind::vhdl_foreign).
[[nodiscard]] std::vector<std::string_view> split_identity(
    std::string_view identity)
{
    std::vector<std::string_view> fields;
    for (;;) {
        const auto tab = identity.find('\t');
        fields.push_back(identity.substr(0U, tab));
        if (tab == std::string_view::npos) {
            return fields;
        }
        identity.remove_prefix(tab + 1U);
    }
}

// Visit the identity, after the DPI and VHPI prefixes, of each call of a
// foreign VHDL subprogram in the design's processes (IEEE 1076-2019
// 20.4.2) until `visit` returns false.
template <typename Visit>
void visit_foreign_calls(const Simulation& simulation, Visit&& visit)
{
    for (const auto& occurrence : simulation.design_ir().processes()) {
        const auto& program = simulation.process_program(
            static_cast<runtime::simir::ProcessId>(occurrence.runtime_index));
        for (std::size_t index { }; index < program.operations.size();
             ++index) {
            const auto* const call = runtime::simir::operation_get_if<
                runtime::simir::ClassStaticMethodCall>(
                &program.operations[index]);
            if (call == nullptr
                || call->call_kind
                    != runtime::simir::StaticCallKind::vhdl_foreign) {
                continue;
            }
            if (!visit(std::string_view { call->method_identity })) {
                return;
            }
        }
    }
}

[[nodiscard]] Handle* handle_of(const vhpiHandleT handle) noexcept
{
    if (handle == nullptr) {
        return nullptr;
    }
    auto& live = live_handles();
    const std::scoped_lock lock { live.mutex };
    return live.handles.contains(handle) ? reinterpret_cast<Handle*>(handle)
                                         : nullptr;
}

[[nodiscard]] vhpiHandleT to_handle(Handle* handle) noexcept
{
    return reinterpret_cast<vhpiHandleT>(handle);
}

struct ModuleSpec {
    std::filesystem::path path;
    std::string bootstrap;
};

// `lib[:bootstrap]`; a library named without extension may be a `.vhpi`
// or `.so` file.
[[nodiscard]] ModuleSpec parse_module(std::string_view text)
{
    ModuleSpec spec;
    const auto colon = text.rfind(':');
    if (colon != std::string_view::npos && colon != 0U
        && text.substr(colon + 1U).find('/') == std::string_view::npos) {
        spec.bootstrap = std::string { text.substr(colon + 1U) };
        text = text.substr(0U, colon);
    }
    spec.path = std::filesystem::path { std::string { text } };
    std::error_code error;
    if (!support::native_fs::exists(spec.path, error)) {
        for (const auto* extension : { ".vhpi", ".so" }) {
            auto candidate = spec.path;
            candidate += extension;
            if (support::native_fs::exists(candidate, error)) {
                spec.path = std::move(candidate);
                break;
            }
        }
    }
    if (support::native_fs::exists(spec.path, error)) {
        spec.path = std::filesystem::absolute(spec.path, error);
    }
    return spec;
}

// One entry of a tabular registry (IEEE 1076-2019 20.2.2): its five
// fields, an extended identifier without its delimiters.
struct RegistryEntry {
    std::size_t line { };
    std::array<std::string, 5U> fields;
    std::array<bool, 5U> extended { };
};

[[nodiscard]] bool is_c_identifier(const std::string_view text) noexcept
{
    const auto letter = [](const char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    return !text.empty() && letter(text.front())
        && std::ranges::all_of(text.substr(1U), [&](const char c) {
               return letter(c) || (c >= '0' && c <= '9');
           });
}

// The entries of a tabular registry file. Fields are separated by SPACE
// or NBSP; a comment runs from "--" to the end of the line (20.2.2).
[[nodiscard]] std::optional<std::vector<RegistryEntry>> parse_registry(
    const std::string_view text, std::string& error)
{
    std::vector<RegistryEntry> entries;
    std::size_t number { };
    std::size_t start { };
    while (start <= text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        auto line = text.substr(start, end - start);
        if (line.ends_with('\r')) {
            line.remove_suffix(1U);
        }
        start = end + 1U;
        ++number;
        const auto space = [&](const std::size_t at) -> std::size_t {
            if (line[at] == ' ') {
                return 1U;
            }
            if (line.substr(at).starts_with("\xC2\xA0")) {
                return 2U;
            }
            return line[at] == '\xA0' ? 1U : 0U;
        };
        RegistryEntry entry;
        entry.line = number;
        std::size_t count { };
        std::size_t at { };
        while (at < line.size()) {
            if (const auto width = space(at); width != 0U) {
                at += width;
                continue;
            }
            if (line.substr(at).starts_with("--")) {
                break;
            }
            std::string field;
            bool extended { };
            if (line[at] == '\\') {
                // An extended identifier; a doubled backslash stands for
                // one (15.4.3).
                extended = true;
                ++at;
                bool closed { };
                while (at < line.size()) {
                    if (line[at] == '\\') {
                        if (at + 1U < line.size() && line[at + 1U] == '\\') {
                            field += '\\';
                            at += 2U;
                            continue;
                        }
                        ++at;
                        closed = true;
                        break;
                    }
                    field += line[at++];
                }
                if (!closed || field.empty()) {
                    error = "line " + std::to_string(number)
                        + ": unterminated extended identifier";
                    return std::nullopt;
                }
            } else {
                while (at < line.size() && space(at) == 0U
                    && !line.substr(at).starts_with("--")) {
                    field += line[at++];
                }
            }
            if (count == entry.fields.size()) {
                error = "line " + std::to_string(number)
                    + ": an entry has five fields";
                return std::nullopt;
            }
            entry.extended[count] = extended;
            entry.fields[count++] = std::move(field);
        }
        if (count == 0U) {
            continue;
        }
        if (count != entry.fields.size()) {
            error = "line " + std::to_string(number)
                + ": an entry has five fields";
            return std::nullopt;
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

// The femtoseconds in one simulation tick of resolution `text` ("1fs").
[[nodiscard]] std::uint64_t femtoseconds_per_tick(const std::string_view text)
{
    std::uint64_t magnitude { };
    const auto* const end = text.data() + text.size();
    const auto [unit, error] = std::from_chars(text.data(), end, magnitude);
    if (error != std::errc { } || magnitude == 0U) {
        return 1U;
    }
    const auto suffix = std::string_view { unit, end };
    constexpr std::array<std::pair<std::string_view, std::uint64_t>, 6>
        scales { { { "fs", 1U }, { "ps", 1000U }, { "ns", 1000000U },
            { "us", 1000000000U }, { "ms", 1000000000000U },
            { "s", 1000000000000000U } } };
    for (const auto& [name, scale] : scales) {
        if (suffix == name) {
            return magnitude * scale;
        }
    }
    return 1U;
}

// A time structure counts multiples of the resolution limit, which is one
// simulation tick (IEEE 1076-2019 22.2.7).
[[nodiscard]] vhpiTimeT to_vhpi_time(const std::uint64_t ticks) noexcept
{
    return vhpiTimeT { static_cast<int32_t>(ticks >> 32U),
        static_cast<uint32_t>(ticks) };
}

[[nodiscard]] std::uint64_t from_vhpi_time(const vhpiTimeT& time) noexcept
{
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(time.high))
               << 32U)
        | time.low;
}

[[nodiscard]] bool repetitive_reason(const int32_t reason) noexcept
{
    switch (reason) {
    case vhpiCbValueChange:
    case vhpiCbForce:
    case vhpiCbRelease:
    case vhpiCbTransaction:
    case vhpiCbRepEndOfProcesses:
    case vhpiCbRepLastKnownDeltaCycle:
    case vhpiCbRepNextTimeStep:
    case vhpiCbRepEndOfTimeStep:
    case vhpiCbRepStartOfNextCycle:
    case vhpiCbRepStartOfProcesses:
    case vhpiCbRepStartOfPostponed:
    case vhpiCbRepAfterDelay:
    case vhpiCbRepTimeOut:
    case vhpiCbQuiescense:
    case vhpiCbPLIError:
    case vhpiCbSigInterrupt:
    case vhpiCbEnterInteractive:
    case vhpiCbExitInteractive:
    case vhpiCbStmt:
    case vhpiCbResume:
    case vhpiCbSuspend:
    case vhpiCbStartOfSubpCall:
    case vhpiCbEndOfSubpCall:
    case vhpiCbSensitivity:
    // The restart callbacks are one-time (IEEE 1076-2019 21.3.8.1).
    case vhpiCbStartOfSave:
    case vhpiCbEndOfSave:
    case vhpiCbStartOfReset:
    case vhpiCbEndOfReset:
        return true;
    default:
        return false;
    }
}

// The one-shot reason a repetitive one shares its dispatch point with.
[[nodiscard]] int32_t dispatch_reason(const int32_t reason) noexcept
{
    switch (reason) {
    case vhpiCbRepEndOfProcesses:
        return vhpiCbEndOfProcesses;
    case vhpiCbRepLastKnownDeltaCycle:
        return vhpiCbLastKnownDeltaCycle;
    case vhpiCbRepNextTimeStep:
        return vhpiCbNextTimeStep;
    case vhpiCbRepEndOfTimeStep:
        return vhpiCbEndOfTimeStep;
    case vhpiCbRepStartOfNextCycle:
        return vhpiCbStartOfNextCycle;
    case vhpiCbRepStartOfProcesses:
        return vhpiCbStartOfProcesses;
    case vhpiCbRepStartOfPostponed:
        return vhpiCbStartOfPostponed;
    case vhpiCbRepAfterDelay:
        return vhpiCbAfterDelay;
    case vhpiCbRepTimeOut:
        return vhpiCbTimeOut;
    default:
        return reason;
    }
}

class LiveService final : public VhpiForeignService {
public:
    LiveService(Simulation& simulation, PrintSink print,
        std::span<const std::string> arguments)
        : LiveService { simulation, simulation.vhdl_hir(),
              simulation.semantics(), std::move(print), arguments }
    {
    }

    // A host over the HIR and semantic model it is given: the side host of
    // an analyzed unit the design does not hold takes those of a design
    // linked from that unit's library object, so every id its objects carry
    // is resolved in the HIR that owns it.
    LiveService(Simulation& simulation, const semantic::vhdl::Hir& hir,
        const semantic::Model& semantics, PrintSink print,
        std::span<const std::string> arguments)
        : simulation_ { simulation }
        , hir_ { hir }
        , semantics_ { semantics }
        , design_ { simulation.design_ir() }
        , print_ { std::move(print) }
        , femtoseconds_per_tick_ {
            femtoseconds_per_tick(simulation.time_resolution())
        }
    {
        host_.abi_version = FSIM_VHPI_STD_HOST_ABI_VERSION;
        host_.struct_size = sizeof(host_);
        host_.user_data = this;
        install_routines();
        arguments_.emplace_back("fsim");
        for (const auto& argument : arguments) {
            arguments_.push_back(argument);
        }
    }

    ~LiveService() override
    {
        for (auto* const callback : callbacks_) {
            if (callback->managed) {
                (void)simulation_.systemverilog_vpi_callbacks()
                    .remove_callback(*callback->managed);
            }
        }
        for (const auto& registration : lifecycle_) {
            (void)simulation_.systemverilog_vpi_callbacks().remove_callback(
                registration);
        }
        if (next_time_) {
            (void)simulation_.systemverilog_vpi_callbacks().remove_callback(
                *next_time_);
        }
        if (safe_point_token_ != 0U) {
            simulation_.remove_safe_point_hook(safe_point_token_);
        }
        if (initialization_token_ != 0U) {
            simulation_.remove_initialization_hook(initialization_token_);
        }
        if (change_token_ != 0U) {
            simulation_.remove_signal_change_hook(change_token_);
        }
        if (force_token_ != 0U) {
            simulation_.remove_force_statement_hook(force_token_);
        }
        if (execution_token_ != 0U) {
            simulation_.remove_execution_point_hook(execution_token_);
        }
        if (transaction_token_ != 0U) {
            simulation_.remove_signal_transaction_hook(transaction_token_);
        }
        if (driver_token_ != 0U) {
            simulation_.remove_driver_transaction_hook(driver_token_);
        }
        if (local_hook_) {
            simulation_.set_process_local_change_hook({ });
        }
    }

    [[nodiscard]] bool load(const std::span<const std::string> modules,
        const std::span<const std::string> registries,
        diagnostic::Engine& diagnostics)
    {
        for (const auto& module : modules) {
            const auto spec = parse_module(module);
            std::string error;
            auto library
                = platform::DynamicLibrary::open(spec.path, error, true);
            if (!library) {
                diagnostics.error("FSIM-VHPI-LOAD-001",
                    "cannot load VHPI module '" + module + "': " + error);
                return false;
            }
            // Registration functions run before the tool starts
            // (IEEE 1076-2019 20.2.1): the named bootstrap function, or the
            // null-terminated vhpi_startup_routines table.
            Scope scope { *this };
            if (!spec.bootstrap.empty()) {
                auto* const symbol = library->symbol(spec.bootstrap, error);
                if (symbol == nullptr) {
                    diagnostics.error("FSIM-VHPI-LOAD-001",
                        "cannot load VHPI module '" + module + "': " + error);
                    return false;
                }
                reinterpret_cast<void (*)()>(symbol)();
            } else {
                auto* const table
                    = library->symbol("vhpi_startup_routines", error);
                if (table == nullptr) {
                    diagnostics.error("FSIM-VHPI-LOAD-001",
                        "cannot load VHPI module '" + module + "': " + error);
                    return false;
                }
                auto* const routines = static_cast<void (**)()>(table);
                for (std::size_t index = 0U;
                     index < maximum_startup_routines
                     && routines[index] != nullptr && !stopping_;
                     ++index) {
                    routines[index]();
                }
            }
            auto stem = support::path_to_utf8(spec.path.stem());
            module_libraries_.emplace_back(std::move(stem), library.get());
            libraries_.push_back(std::move(library));
        }
        for (const auto& registry : registries) {
            if (!load_registry(support::path_from_utf8(registry), diagnostics)) {
                return false;
            }
        }
        if (!bind_direct_foreign(diagnostics)) {
            return false;
        }
        // Immediately prior to completion of the registration phase
        // (IEEE 1076-2019 21.3.7.2).
        dispatch(vhpiCbStartOfTool);
        return verify_foreign_architectures(diagnostics);
    }

    // The physical library of an object library name (IEEE 1076-2019
    // 20.2.2 leaves the mapping to the tool): a loaded VHPI module named
    // NAME or libNAME; then NAME, NAME.vhpi, NAME.so or libNAME.so beside
    // the registry file; then libNAME.so where the system loader looks.
    [[nodiscard]] platform::DynamicLibrary* registry_library(
        const std::string& name, const std::filesystem::path& directory,
        std::string& error)
    {
        for (const auto& [stem, library] : module_libraries_) {
            if (stem == name || stem == "lib" + name) {
                return library;
            }
        }
        std::error_code status;
        std::filesystem::path found;
        for (const auto& candidate : { name, name + ".vhpi", name + ".so",
                 "lib" + name + ".so" }) {
            auto path = directory / support::path_from_utf8(candidate);
            if (support::native_fs::exists(path, status)) {
                found = std::move(path);
                break;
            }
        }
        if (found.empty()) {
            found = support::path_from_utf8("lib" + name + ".so");
        }
        auto library = platform::DynamicLibrary::open(found, error, true);
        if (!library) {
            return nullptr;
        }
        auto* const result = library.get();
        module_libraries_.emplace_back(name, result);
        libraries_.push_back(std::move(library));
        return result;
    }

    // Register the foreign models, applications and libraries of foreign
    // models that a tabular registry lists (IEEE 1076-2019 20.2.2).
    [[nodiscard]] bool load_registry(const std::filesystem::path& file,
        diagnostic::Engine& diagnostics)
    {
        const auto name = support::path_to_utf8(file);
        const auto fail = [&](const std::string& message) {
            diagnostics.error("FSIM-VHPI-LOAD-001",
                "VHPI registry '" + name + "': " + message);
            return false;
        };
        auto input = support::native_fs::open_ifstream(file, std::ios::binary);
        if (!input) {
            return fail("cannot read the file");
        }
        const std::string text { std::istreambuf_iterator<char> { input },
            std::istreambuf_iterator<char> { } };
        std::string error;
        const auto entries = parse_registry(text, error);
        if (!entries) {
            return fail(error);
        }
        std::error_code status;
        const auto directory
            = std::filesystem::absolute(file, status).parent_path();
        for (const auto& entry : *entries) {
            const auto& fields = entry.fields;
            const auto at = "line " + std::to_string(entry.line) + ": ";
            const auto reserved = [&](const std::size_t index,
                                      const std::string_view word) {
                return !entry.extended[index] && fields[index] == word;
            };
            const auto identifier = [&](const std::size_t index) {
                return entry.extended[index] || is_c_identifier(fields[index]);
            };
            const auto function = [&](const std::size_t index) {
                return !entry.extended[index] && !reserved(index, "null")
                    && is_c_identifier(fields[index]);
            };
            // The reserved words are case sensitive (20.2.2).
            vhpiForeignKindT kind { };
            if (reserved(2U, "vhpiArchF")) {
                kind = vhpiArchF;
            } else if (reserved(2U, "vhpiFuncF")) {
                kind = vhpiFuncF;
            } else if (reserved(2U, "vhpiProcF")) {
                kind = vhpiProcF;
            } else if (reserved(2U, "vhpiAppF")) {
                kind = vhpiAppF;
            } else if (reserved(2U, "vhpiLibF")) {
                kind = vhpiLibF;
            } else {
                return fail(at + "'" + fields[2]
                    + "' is not vhpiArchF, vhpiFuncF, vhpiProcF, vhpiAppF "
                      "or vhpiLibF");
            }
            const bool model = kind == vhpiArchF || kind == vhpiFuncF
                || kind == vhpiProcF;
            const bool well_formed = identifier(0U) && !reserved(0U, "null")
                && (kind == vhpiLibF
                        ? reserved(1U, "null")
                        : identifier(1U) && !reserved(1U, "null"))
                && (kind == vhpiArchF
                        ? (reserved(3U, "null") || function(3U)) && function(4U)
                        : model
                        ? reserved(3U, "null")
                            && (reserved(4U, "null") || function(4U))
                        : function(3U) && reserved(4U, "null"));
            if (!well_formed) {
                return fail(at + "the entry does not have the form of a "
                                 "registry entry for " + fields[2]);
            }
            auto* const library = registry_library(fields[0], directory, error);
            if (library == nullptr) {
                return fail(at + "cannot load object library '" + fields[0]
                    + "': " + error);
            }
            const auto entry_point = [&](const std::string& symbol) {
                return library->symbol(symbol, error);
            };
            if (model) {
                // An execution specifier of null names the function after
                // the model (20.2.2).
                const auto& execution = reserved(4U, "null") ? fields[1]
                                                            : fields[4];
                auto* const execf = entry_point(execution);
                if (execf == nullptr) {
                    return fail(at + "no execution function '" + execution
                        + "' in '" + fields[0] + "': " + error);
                }
                void* elabf { };
                if (kind == vhpiArchF && !reserved(3U, "null")) {
                    elabf = entry_point(fields[3]);
                    if (elabf == nullptr) {
                        return fail(at + "no elaboration function '"
                            + fields[3] + "' in '" + fields[0] + "': " + error);
                    }
                }
                auto library_name = fields[0];
                auto model_name = fields[1];
                vhpiForeignDataT data { };
                data.kind = kind;
                data.libraryName = library_name.data();
                data.modelName = model_name.data();
                data.elabf = reinterpret_cast<ForeignFunction>(elabf);
                data.execf = reinterpret_cast<ForeignFunction>(execf);
                if (register_foreign(&data) == nullptr) {
                    return fail(at + error_message_);
                }
                continue;
            }
            // A foreign application or library of foreign models registers
            // once per registration function (20.2.1).
            if (!registry_functions_
                     .emplace(kind, fields[0], fields[1], fields[3])
                     .second) {
                return fail(at + "'" + fields[0] + "' is already registered "
                                 "with registration function '"
                    + fields[3] + "'");
            }
            auto* const registration = entry_point(fields[3]);
            if (registration == nullptr) {
                return fail(at + "no registration function '" + fields[3]
                    + "' in '" + fields[0] + "': " + error);
            }
            Scope scope { *this };
            reinterpret_cast<vhpiRegistrationFctT>(registration)();
        }
        return true;
    }

    // Connect the callback dispatch points to the simulation.
    void attach()
    {
        auto& manager = simulation_.systemverilog_vpi_callbacks();
        const auto lifecycle = [&](const runtime::SystemVerilogVpiCallbackKind
                                       kind,
                                   auto dispatch) {
            runtime::SystemVerilogVpiCallbackRegistration registration;
            registration.kind = kind;
            registration.host_service = true;
            registration.callback
                = [this, dispatch](const runtime::SystemVerilogVpiCallbackEvent&) {
                      (this->*dispatch)();
                  };
            const auto registered
                = manager.register_callback(std::move(registration));
            if (registered) {
                lifecycle_.push_back(registered.value);
            }
        };
        lifecycle(runtime::SystemVerilogVpiCallbackKind::StartOfSimulation,
            &LiveService::start_of_simulation);
        lifecycle(runtime::SystemVerilogVpiCallbackKind::EndOfSimulation,
            &LiveService::end_of_simulation);
        ensure_change_hook();
        // Calls of foreign subprograms reach their execution functions
        // through the foreign call boundary; other calls pass on.
        simulation_.set_systemverilog_dpi_function_hook(
            [this, next = simulation_.systemverilog_dpi_function_hook()](
                const runtime::simir::ClassStaticMethodCall& call,
                std::vector<PackedLogic4>& actuals,
                std::vector<std::string>& strings,
                const std::span<const std::string> names,
                const std::span<const runtime::simir::CallActualRole> roles,
                const std::span<const std::uint8_t> directions) {
                if (call.call_kind
                    == runtime::simir::StaticCallKind::vhdl_foreign) {
                    return foreign_call(
                        std::string_view { call.method_identity },
                        actuals, strings, names, roles, directions);
                }
                if (!next) {
                    throw std::runtime_error {
                        "SystemVerilog DPI function '"
                        + (call.call_kind
                                    == runtime::simir::StaticCallKind::dpi_import
                                ? call.dpi.c_name
                                : call.method_identity)
                        + "' has no loaded implementation"
                    };
                }
                return next(call, actuals, strings, names, roles, directions);
            });
        safe_point_token_ = simulation_.add_safe_point_hook(
            [this](runtime::Scheduler& scheduler,
                const runtime::SchedulerPhase phase) {
                safe_point(scheduler, phase);
            });
        // Steps a) to d) of the initialization phase are done: the
        // processes start (IEEE 1076-2019 14.7.5.2 e).
        initialization_token_ = simulation_.add_initialization_hook(
            [this] { start_of_processes(); });
        simulation_.add_lifecycle_hook(
            [this](const Simulation::LifecycleEvent event,
                const std::string_view location) {
                phase_event(event, location);
            });
    }

    void finish() override
    {
        if (finished_) {
            return;
        }
        finished_ = true;
        if (!simulation_ended_ && !finishing_) {
            end_of_simulation();
        }
        phase_ = vhpiTerminationPhase;
        dispatch(vhpiCbEndOfTool);
    }

    [[nodiscard]] bool failed() const noexcept override { return failed_; }

    [[nodiscard]] ForeignCompanion calls() override
    {
        return {
            [this] { (void)fsim_vhpi_std_host_enter_v1(&host_); },
            [this] { (void)fsim_vhpi_std_host_leave_v1(&host_); },
        };
    }

    void set_libraries(VhpiLibraryDirectories libraries,
        VhpiLibraryUnits units = {}, VhpiLibraryDesign designs = {})
    {
        library_source_ = std::move(libraries);
        catalog_source_ = std::move(units);
        library_design_ = std::move(designs);
    }

    void set_companion(ForeignCompanion companion) override
    {
        companion_ = std::move(companion);
    }

private:
    // --- call context ----------------------------------------------------------

    // The service answers calls, and so does its companion, while a
    // routine or callback of a loaded library runs.
    class Scope final {
    public:
        explicit Scope(LiveService& service)
            : service_ { service }
        {
            entered_ = fsim_vhpi_std_host_enter_v1(&service.host_) == 0;
            if (entered_ && service.companion_.enter) {
                service.companion_.enter();
                companion_ = true;
            }
        }
        ~Scope()
        {
            if (companion_) {
                service_.companion_.leave();
            }
            if (entered_) {
                (void)fsim_vhpi_std_host_leave_v1(&service_.host_);
            }
        }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        LiveService& service_;
        bool entered_ { };
        bool companion_ { };
    };

    [[nodiscard]] static LiveService& self(void* const user_data)
    {
        return *static_cast<LiveService*>(user_data);
    }

    // Each routine clears the error state and reports through it
    // (IEEE 1076-2019 23.6 vhpi_check_error).
    template <typename Result, typename Function>
    static Result guarded(void* const user_data, const Result fallback,
        Function&& function)
    {
        return guarded_on<Result>(
            user_data, nullptr, fallback, std::forward<Function>(function));
    }

    // `subject` is the handle the routine was given, the item whose source
    // location vhpi_check_error reports for an error.
    template <typename Result, typename Function>
    static Result guarded_on(void* const user_data, const vhpiHandleT subject,
        const Result fallback, Function&& function)
    {
        auto& primary = self(user_data);
        primary.clear_error();
        primary.error_subject_ = subject;
        // A handle of a side host is served by that host; the error it
        // raises is the main host's, which holds the error callbacks.
        auto& service = primary.route(subject);
        if (&service != &primary) {
            service.clear_error();
            service.error_subject_ = subject;
            service.phase_ = primary.phase_;
        }
        auto result = fallback;
        try {
            result = function(service);
        } catch (const std::exception& error) {
            service.error(vhpiError, error.what());
        } catch (...) {
            service.error(vhpiInternal, "internal VHPI error");
        }
        if (&service != &primary) {
            primary.adopt_error(service);
        }
        primary.pli_error();
        return result;
    }

    void install_routines()
    {
        host_.register_cb = [](void* user, vhpiCbDataT* data, int32_t flags) {
            return guarded<vhpiHandleT>(user, nullptr,
                [&](LiveService& s) { return s.register_cb(data, flags); });
        };
        host_.remove_cb = [](void* user, vhpiHandleT handle) {
            return guarded_on<int>(user, handle, 1,
                [&](LiveService& s) { return s.remove_cb(handle); });
        };
        host_.disable_cb = [](void* user, vhpiHandleT handle) {
            return guarded_on<int>(user, handle, 1, [&](LiveService& s) {
                return s.set_cb_state(handle, vhpiDisable);
            });
        };
        host_.enable_cb = [](void* user, vhpiHandleT handle) {
            return guarded_on<int>(user, handle, 1, [&](LiveService& s) {
                return s.set_cb_state(handle, vhpiEnable);
            });
        };
        host_.get_cb_info = [](void* user, vhpiHandleT handle,
                                vhpiCbDataT* data) {
            return guarded_on<int>(user, handle, 1,
                [&](LiveService& s) { return s.cb_info(handle, data); });
        };
        host_.handle_by_name = [](void* user, const char* name,
                                   vhpiHandleT scope) {
            return guarded_on<vhpiHandleT>(user, scope, nullptr,
                [&](LiveService& s) { return s.handle_by_name(name, scope); });
        };
        host_.handle_by_index = [](void* user, vhpiOneToManyT relation,
                                    vhpiHandleT parent, int32_t index) {
            return guarded_on<vhpiHandleT>(user, parent, nullptr,
                [&](LiveService& s) {
                    return s.handle_by_index(relation, parent, index);
                });
        };
        host_.handle = [](void* user, vhpiOneToOneT relation,
                           vhpiHandleT reference) {
            return guarded_on<vhpiHandleT>(user, reference, nullptr,
                [&](LiveService& s) { return s.one(relation, reference); });
        };
        host_.iterator = [](void* user, vhpiOneToManyT relation,
                             vhpiHandleT reference) {
            return guarded_on<vhpiHandleT>(user, reference, nullptr,
                [&](LiveService& s) {
                    return s.iterator(relation, reference);
                });
        };
        host_.scan = [](void* user, vhpiHandleT iterator) {
            return guarded_on<vhpiHandleT>(user, iterator, nullptr,
                [&](LiveService& s) { return s.scan(iterator); });
        };
        host_.get = [](void* user, vhpiIntPropertyT property,
                        vhpiHandleT handle) {
            return guarded_on<vhpiIntT>(user, handle, vhpiUndefined,
                [&](LiveService& s) { return s.get(property, handle); });
        };
        host_.get_str = [](void* user, vhpiStrPropertyT property,
                            vhpiHandleT handle) {
            return guarded_on<const vhpiCharT*>(user, handle, nullptr,
                [&](LiveService& s) { return s.get_str(property, handle); });
        };
        host_.get_real = [](void* user, vhpiRealPropertyT property,
                             vhpiHandleT handle) {
            return guarded_on<vhpiRealT>(user, handle, 0.0,
                [&](LiveService& s) { return s.get_real(property, handle); });
        };
        host_.get_phys = [](void* user, vhpiPhysPropertyT property,
                             vhpiHandleT handle) {
            return guarded_on<vhpiPhysT>(user, handle, vhpiPhysT { 0, 0 },
                [&](LiveService& s) { return s.get_phys(property, handle); });
        };
        host_.get_value = [](void* user, vhpiHandleT handle,
                              vhpiValueT* value) {
            return guarded_on<int>(user, handle, -1,
                [&](LiveService& s) { return s.get_value(handle, value); });
        };
        host_.put_value = [](void* user, vhpiHandleT handle, vhpiValueT* value,
                              vhpiPutValueModeT mode) {
            return guarded_on<int>(user, handle, 1, [&](LiveService& s) {
                return s.put_value(handle, value, mode);
            });
        };
        host_.get_time = [](void* user, vhpiTimeT* time, long* cycles) {
            (void)guarded<int>(user, 0, [&](LiveService& s) {
                s.get_time(time, cycles);
                return 0;
            });
        };
        host_.get_next_time = [](void* user, vhpiTimeT* time) {
            return guarded<int>(user, vhpiNoActivity,
                [&](LiveService& s) { return s.get_next_time(time); });
        };
        host_.control = [](void* user, vhpiSimControlT command, int32_t) {
            return guarded<int>(user, 1,
                [&](LiveService& s) { return s.control(command); });
        };
        host_.print = [](void* user, const char* text, size_t size) {
            auto& service = self(user);
            service.print(std::string_view { text, size });
            return static_cast<int>(size);
        };
        host_.assertion = [](void* user, vhpiSeverityT severity,
                              const char* text, size_t size) {
            auto& service = self(user);
            service.assertion(severity, std::string_view { text, size });
            return 0;
        };
        host_.compare_handles = [](void* user, vhpiHandleT left,
                                    vhpiHandleT right) {
            return guarded_on<int>(user, left, 0,
                [&](LiveService& s) { return s.compare(left, right); });
        };
        host_.check_error = [](void* user, vhpiErrorInfoT* info) {
            return self(user).check_error(info);
        };
        host_.release_handle = [](void* user, vhpiHandleT handle) {
            return guarded_on<int>(user, handle, 1,
                [&](LiveService& s) { return s.release(handle); });
        };
        host_.register_foreignf = [](void* user, vhpiForeignDataT* data) {
            return guarded<vhpiHandleT>(user, nullptr, [&](LiveService& s) {
                return s.register_foreign(data);
            });
        };
        host_.get_foreignf_info = [](void* user, vhpiHandleT handle,
                                      vhpiForeignDataT* data) {
            return guarded_on<int>(user, handle, 1, [&](LiveService& s) {
                return s.foreign_info(handle, data);
            });
        };
        // A function the tool does not implement raises an error and has no
        // other effect (IEEE 1076-2019 17.3).
        host_.schedule_transaction = [](void* user, vhpiHandleT driver,
                                         vhpiValueT* values, uint32_t count,
                                         vhpiTimeT* delay, vhpiDelayModeT mode,
                                         vhpiTimeT* rejection) {
            return guarded_on<int>(user, driver, 1, [&](LiveService& s) {
                return s.schedule_transaction(
                    driver, values, count, delay, mode, rejection);
            });
        };
        host_.format_value = [](void* user, const vhpiValueT* in,
                                 vhpiValueT* out) {
            return guarded<int>(user, -1, [&](LiveService& s) {
                return s.format_value(in, out);
            });
        };
        // A foreign process and driver of a foreign architecture, and
        // collections (IEEE 1076-2019 23.6).
        host_.create = [](void* user, vhpiClassKindT kind, vhpiHandleT first,
                           vhpiHandleT second) {
            return guarded_on<vhpiHandleT>(user, first, nullptr,
                [&](LiveService& s) { return s.create(kind, first, second); });
        };
        host_.get_data = [](void* user, int32_t id, void* data, size_t size) {
            return guarded<size_t>(user, 0U, [&](LiveService& s) {
                return s.get_data(id, data, size);
            });
        };
        host_.put_data = [](void* user, int32_t id, void* data, size_t size) {
            return guarded<size_t>(user, 0U, [&](LiveService& s) {
                return s.put_data(id, data, size);
            });
        };
        host_.protected_call = [](void* user, vhpiHandleT variable,
                                   vhpiUserFctT function, void* data) {
            return guarded_on<int>(user, variable, 1, [&](LiveService& s) {
                return s.protected_call(variable, function, data);
            });
        };
    }

    template <typename Result>
    [[nodiscard]] Result not_implemented(
        const char* const function, const Result fallback)
    {
        clear_error();
        error(vhpiError, std::string { function } + " is not implemented");
        pli_error();
        return fallback;
    }

    // --- errors and output ---------------------------------------------------------

    void clear_error() noexcept
    {
        has_error_ = false;
        error_subject_ = nullptr;
    }

    // The host that serves a handle: the side host that made it, else this.
    [[nodiscard]] LiveService& route(const vhpiHandleT handle) noexcept
    {
        const auto* const base = handle_of(handle);
        return base != nullptr && base->owner != nullptr ? *base->owner : *this;
    }

    void adopt_error(const LiveService& other)
    {
        has_error_ = other.has_error_;
        error_severity_ = other.error_severity_;
        error_message_ = other.error_message_;
        error_subject_ = other.error_subject_;
    }

    // An error in a VHPI routine runs the vhpiCbPLIError callbacks as the
    // routine returns; they read it with vhpi_check_error, and the caller
    // still sees it afterwards.
    void pli_error()
    {
        if (!has_error_ || in_pli_error_ || !has_callbacks(vhpiCbPLIError)) {
            return;
        }
        in_pli_error_ = true;
        const auto severity = error_severity_;
        const auto message = error_message_;
        const auto subject = error_subject_;
        try {
            dispatch(vhpiCbPLIError);
        } catch (...) {
            in_pli_error_ = false;
            throw;
        }
        in_pli_error_ = false;
        has_error_ = true;
        error_severity_ = severity;
        error_message_ = message;
        error_subject_ = subject;
    }

    void error(const vhpiSeverityT severity, std::string message)
    {
        has_error_ = true;
        error_severity_ = severity;
        error_message_ = std::move(message);
    }

    [[nodiscard]] int check_error(vhpiErrorInfoT* const info)
    {
        if (!has_error_) {
            return 0;
        }
        if (info != nullptr) {
            info->severity = error_severity_;
            info->message = error_message_.data();
            info->str = nullptr;
            // The source of the item the failing routine was given
            // (IEEE 1076-2019 23.3).
            info->file = nullptr;
            info->line = -1;
            auto* const base = handle_of(error_subject_);
            if (base != nullptr && base->tag == HandleTag::object) {
                if (const auto location = route(error_subject_).source_location(
                        static_cast<const Object&>(*base))) {
                    error_file_ = location->file;
                    info->file = error_file_.data();
                    info->line = static_cast<decltype(info->line)>(
                        location->line);
                }
            }
        }
        return 1;
    }

    void print(const std::string_view text)
    {
        if (!print_) {
            return;
        }
        if (text.empty() || text.back() != '\n') {
            print_(std::string { text } + '\n');
        } else {
            print_(text);
        }
    }

    // vhpi_assert reports like a VHDL assertion of that severity
    // (IEEE 1076-2019 23.2); a failure ends the simulation.
    void assertion(const vhpiSeverityT severity, const std::string_view text)
    {
        const auto* name = "note";
        switch (severity) {
        case vhpiNote:
            name = "note";
            break;
        case vhpiWarning:
            name = "warning";
            break;
        case vhpiError:
            name = "error";
            break;
        case vhpiFailure:
        case vhpiSystem:
        case vhpiInternal:
            name = "failure";
            break;
        }
        print(std::string { name } + "[FSIM-VHPI-ASSERT]: "
            + std::string { text });
        if (severity == vhpiError || severity == vhpiFailure
            || severity == vhpiSystem || severity == vhpiInternal) {
            failed_ = true;
        }
        if (severity == vhpiFailure || severity == vhpiSystem
            || severity == vhpiInternal) {
            stopping_ = true;
            simulation_.request_stop();
        }
    }

    // --- callbacks ---------------------------------------------------------------

    [[nodiscard]] Callback* callback_of(const vhpiHandleT handle)
    {
        auto* const base = handle_of(handle);
        if (base == nullptr || base->tag != HandleTag::callback) {
            error(vhpiError, "handle is not a callback");
            return nullptr;
        }
        return static_cast<Callback*>(base);
    }

    [[nodiscard]] Object* object_of(const vhpiHandleT handle)
    {
        auto* const base = handle_of(handle);
        if (base == nullptr || base->tag != HandleTag::object) {
            error(vhpiError, "invalid object handle");
            return nullptr;
        }
        auto* const object = static_cast<Object*>(base);
        if (registration_restricted(*object)) {
            return nullptr;
        }
        return object;
    }

    // During the registration phase only the objects of the tool and argv
    // classes are available; accessing any other part of the information
    // model is an error (IEEE 1076-2019 20.2.1).
    [[nodiscard]] bool registration_restricted(const Object& object)
    {
        if (phase_ != vhpiRegistrationPhase || object.kind == vhpiToolK
            || object.kind == vhpiArgvK) {
            return false;
        }
        error(vhpiError,
            "only the tool and argv classes are available during the "
            "registration phase");
        return true;
    }

    [[nodiscard]] vhpiHandleT register_cb(
        vhpiCbDataT* const data, const int32_t flags)
    {
        if (data == nullptr || data->cb_rtn == nullptr) {
            error(vhpiError, "callback data has no routine");
            return nullptr;
        }
        // A start-of-restart callback is registered during the save phase,
        // for the restart that uses the saved state (IEEE 1076-2019
        // 21.3.8.3); a reset the engine cannot perform has no reset phase
        // to call back (20.1).
        if (data->reason == vhpiCbStartOfRestart
            && phase_ != vhpiSavePhase) {
            error(vhpiError,
                "vhpiCbStartOfRestart is registered during the save phase");
            return nullptr;
        }
        if ((data->reason == vhpiCbStartOfReset
                || data->reason == vhpiCbEndOfReset)
            && !simulation_.reset_supported()) {
            error(vhpiError, "vhpiCbStartOfReset and vhpiCbEndOfReset are "
                             "not implemented");
            return nullptr;
        }
        auto& callback = allocate_callback();
        // Frees the slot unless registration succeeds.
        struct Pending {
            LiveService& service;
            Callback* callback;
            ~Pending()
            {
                if (callback != nullptr) {
                    service.free_callback(*callback);
                }
            }
        } pending { *this, &callback };
        callback.data = *data;
        callback.state = (flags & vhpiDisableCb) != 0 ? vhpiDisable
                                                       : vhpiEnable;
        callback.repetitive = repetitive_reason(data->reason);
        callback.order = next_order_++;
        if (data->time != nullptr) {
            callback.time = *data->time;
            callback.has_time = true;
        }
        if (data->value != nullptr) {
            callback.value = *data->value;
            callback.has_value = true;
        }
        switch (data->reason) {
        case vhpiCbStartOfSimulation:
        case vhpiCbEndOfSimulation:
        case vhpiCbStartOfInitialization:
        case vhpiCbEndOfInitialization:
        case vhpiCbNextTimeStep:
        case vhpiCbRepNextTimeStep:
        case vhpiCbStartOfNextCycle:
        case vhpiCbRepStartOfNextCycle:
        case vhpiCbEndOfTimeStep:
        case vhpiCbRepEndOfTimeStep:
        case vhpiCbStartOfProcesses:
        case vhpiCbRepStartOfProcesses:
        case vhpiCbEndOfProcesses:
        case vhpiCbRepEndOfProcesses:
        case vhpiCbStartOfPostponed:
        case vhpiCbRepStartOfPostponed:
        case vhpiCbLastKnownDeltaCycle:
        case vhpiCbRepLastKnownDeltaCycle:
        case vhpiCbStartOfAnalysis:
        case vhpiCbEndOfAnalysis:
        case vhpiCbStartOfElaboration:
        case vhpiCbEndOfElaboration:
        case vhpiCbStartOfTool:
        case vhpiCbEndOfTool:
        case vhpiCbQuiescense:
        case vhpiCbPLIError:
        case vhpiCbSigInterrupt:
        case vhpiCbEnterInteractive:
        case vhpiCbExitInteractive:
        // The obj, time and value members of a save, restart or reset
        // callback are ignored (IEEE 1076-2019 21.3.8.1).
        case vhpiCbStartOfSave:
        case vhpiCbEndOfSave:
        case vhpiCbStartOfRestart:
        case vhpiCbEndOfRestart:
        case vhpiCbStartOfReset:
        case vhpiCbEndOfReset:
            callback.data.obj = nullptr;
            callback.data.time = nullptr;
            callback.data.value = nullptr;
            callback.has_time = false;
            callback.has_value = false;
            if (dispatch_reason(data->reason) == vhpiCbNextTimeStep) {
                ensure_next_time();
            }
            // fsim's interrupt event is SIGINT (IEEE 1076-2019
            // 21.3.7.10); it reaches the callbacks at the next safe point
            // instead of stopping the run.
            if (data->reason == vhpiCbSigInterrupt && !interrupt_trap_) {
                interrupt_trap_ = std::make_unique<ForeignSignalTrap>(SIGINT);
                if (!interrupt_trap_->valid()) {
                    interrupt_trap_.reset();
                    error(vhpiError, "cannot trap the interrupt signal");
                    return nullptr;
                }
            }
            break;
        case vhpiCbAfterDelay:
        case vhpiCbRepAfterDelay:
        case vhpiCbTimeOut:
        case vhpiCbRepTimeOut: {
            // An end-of-time-step callback cannot affect the time of the
            // next cycle (IEEE 1076-2019 21.3.6.8), unless the run accepts
            // such timers (simulate --vhpi-end-of-step-timers).
            if (time_step_ended_ && !simulation_.vhpi_end_of_step_timers()) {
                error(vhpiError,
                    "cannot register a timed callback at the end of a time "
                    "step (simulate --vhpi-end-of-step-timers accepts it)");
                return nullptr;
            }
            if (data->time == nullptr) {
                error(vhpiError, "missing time for a timed callback");
                return nullptr;
            }
            // A timeout ignores obj and value (21.3.3.2).
            if (dispatch_reason(data->reason) == vhpiCbTimeOut) {
                callback.data.obj = nullptr;
                callback.data.value = nullptr;
                callback.has_value = false;
            }
            // The delay counts resolution limits (22.2.7).
            const auto ticks = from_vhpi_time(*data->time);
            callback.delay = ticks
                    > std::numeric_limits<std::uint64_t>::max()
                        / femtoseconds_per_tick_
                ? std::numeric_limits<std::uint64_t>::max()
                : ticks * femtoseconds_per_tick_;
            if (!schedule_delay(callback)) {
                error(vhpiError, "cannot schedule the after-delay callback");
                return nullptr;
            }
            break;
        }
        case vhpiCbValueChange: {
            auto* const object = object_of(data->obj);
            if (object == nullptr) {
                return nullptr;
            }
            if (!object->signal) {
                // A variable changes by assignment, association with an
                // out or inout formal, or vhpi_put_value (IEEE 1076-2019
                // 21.3.2.2): the engine reports each change of its debug
                // local at once.
                const auto local = object->kind != vhpiDriverK
                    ? variable_local(*object) : std::nullopt;
                if (!local) {
                    error(vhpiError, "value-change callbacks need a signal, a "
                                     "driver or a variable");
                    return nullptr;
                }
                try {
                    simulation_.watch_process_local(
                        local->first, local->second, true);
                } catch (const std::exception& failure) {
                    error(vhpiError, object->full_name
                            + " cannot be watched: " + failure.what());
                    return nullptr;
                }
                // The engine counts the watches of a debug local: its
                // changes are reported until the last callback on the
                // variable or its subelements ends (release_watch).
                callback.watched_local = *local;
                ensure_local_hook();
                callback.object = object;
                callback.data.obj = to_handle(object);
                callback.last = element_bits(*object);
                break;
            }
            callback.object = object;
            callback.data.obj = to_handle(object);
            // A signal whose event of this update is still to be dispatched
            // was updated after this registration (14.7.3).
            if (flushing_.contains(*object->signal)) {
                flushing_registered_.push_back(*object->signal);
            } else {
                callback.last = element_bits(*object);
            }
            // A driver changes when its process updates it (IEEE 1076-2019
            // 21.3.2.2).
            if (object->kind == vhpiDriverK) {
                ensure_driver_hook();
            } else {
                ensure_change_hook();
            }
            break;
        }
        // An event on the signal triggers it (IEEE 1076-2019 21.3.3.3); a
        // signal's callback ignores the value member.
        case vhpiCbSensitivity: {
            auto* const object = object_of(data->obj);
            if (object == nullptr) {
                return nullptr;
            }
            // A set of signals: the trigger is an event on any member
            // (21.3.3.3); the callback gets the bitmap of the members that
            // had one when it was given a value.
            if (object->kind == vhpiAnyCollectionK) {
                callback.members = object->lists[ListKind::members];
                for (auto* const member : callback.members) {
                    if (!member->signal || member->kind == vhpiDriverK) {
                        error(vhpiError, "a sensitivity set holds signals");
                        return nullptr;
                    }
                    callback.member_last.push_back(element_bits(*member));
                }
                callback.bitmap.assign((callback.members.size() + 31U) / 32U, 0);
                callback.object = object;
                callback.data.obj = to_handle(object);
                ensure_change_hook();
                break;
            }
            if (!object->signal) {
                error(vhpiError, "a sensitivity callback needs a signal or a "
                                 "collection of signals");
                return nullptr;
            }
            callback.object = object;
            callback.data.obj = to_handle(object);
            callback.data.value = nullptr;
            callback.has_value = false;
            callback.last = element_bits(*object);
            ensure_change_hook();
            break;
        }
        // Statement callbacks (IEEE 1076-2019 21.3.4). The kernel reports
        // statements, suspensions and resumptions only when the run keeps
        // its execution probes, which the user asks for.
        case vhpiCbStmt:
        case vhpiCbResume:
        case vhpiCbSuspend:
        case vhpiCbStartOfSubpCall:
        case vhpiCbEndOfSubpCall: {
            if (!simulation_.foreign_probes()) {
                error(vhpiError,
                    std::string { "vhpi_register_cb: " }
                        + statement_reason_name(data->reason)
                        + " needs the execution probes of simulate "
                          "--foreign-probes (configuration key "
                          "simulate.foreign_probes)");
                return nullptr;
            }
            auto* const object = object_of(data->obj);
            if (object == nullptr) {
                return nullptr;
            }
            callback.has_time = false;
            callback.has_value = false;
            callback.data.time = nullptr;
            callback.data.value = nullptr;
            if (data->reason == vhpiCbStartOfSubpCall
                || data->reason == vhpiCbEndOfSubpCall) {
                if (!place_call_callback(callback, *object)) {
                    return nullptr;
                }
            } else if (data->reason != vhpiCbStmt) {
                if (object->kind != vhpiProcessStmtK) {
                    error(vhpiError, "resume and suspend callbacks need a "
                                     "process statement");
                    return nullptr;
                }
                callback.process = object;
            } else if (!place_statement_callback(callback, *object)) {
                return nullptr;
            }
            ensure_execution_hook();
            break;
        }
        // Object callbacks on a signal; a force or release callback with no
        // object watches every signal (IEEE 1076-2019 21.3.2.3-5).
        case vhpiCbForce:
        case vhpiCbRelease:
        case vhpiCbTransaction: {
            Object* object = nullptr;
            if (data->obj != nullptr || data->reason == vhpiCbTransaction) {
                object = object_of(data->obj);
                if (object == nullptr) {
                    return nullptr;
                }
                // A variable can be forced too (22.5.2).
                const bool variable = !object->signal
                    && data->reason != vhpiCbTransaction
                    && object->kind != vhpiDriverK
                    && variable_local(*object).has_value();
                if ((!object->signal && !variable)
                    || (object->kind == vhpiDriverK
                        && data->reason != vhpiCbTransaction)) {
                    error(vhpiError, "object callbacks need a signal; only "
                                     "transaction callbacks take a driver");
                    return nullptr;
                }
            }
            callback.object = object;
            callback.data.obj = object != nullptr ? to_handle(object) : nullptr;
            if (object != nullptr && !object->signal) {
                // A variable's force or release is reported where
                // vhpi_put_value makes it (local_force_event).
                break;
            }
            if (data->reason == vhpiCbTransaction) {
                if (object->kind == vhpiDriverK) {
                    ensure_driver_hook();
                    const std::array signals { *object->signal };
                    simulation_.watch_signal_changes(signals);
                    // An assignment that leaves a kernel-owned signal's value
                    // as it is is a transaction of the driver only while the
                    // signal is watched (docs/engine-v4-semantics.md S19).
                    simulation_.watch_signal_transactions(signals);
                } else {
                    ensure_transaction_hook(*object->signal);
                }
            } else {
                ensure_force_hook();
            }
            break;
        }
        default:
            error(vhpiError,
                "unsupported callback reason " + std::to_string(data->reason));
            return nullptr;
        }
        // What the callback needs of the v4 kernel (docs/engine-v4-semantics.md
        // S19): a callback within the run sees every kernel round as a
        // scheduler delta, and a value change or sensitivity callback hears
        // every change of its signals.
        if (data->reason != vhpiCbStartOfSimulation
            && data->reason != vhpiCbEndOfSimulation
            && data->reason != vhpiCbStartOfSave
            && data->reason != vhpiCbEndOfSave
            && data->reason != vhpiCbStartOfRestart
            && data->reason != vhpiCbEndOfRestart
            && data->reason != vhpiCbStartOfReset
            && data->reason != vhpiCbEndOfReset
            && data->reason != vhpiCbEnterInteractive
            && data->reason != vhpiCbExitInteractive) {
            simulation_.open_external_observation();
        }
        if ((data->reason == vhpiCbValueChange || data->reason == vhpiCbSensitivity)
            && callback.object != nullptr) {
            std::vector<SignalId> watched;
            if (callback.object->signal) {
                watched.push_back(*callback.object->signal);
            }
            for (auto* const member : callback.members) {
                if (member->signal) {
                    watched.push_back(*member->signal);
                }
            }
            simulation_.watch_signal_changes(watched);
        }
        pending.callback = nullptr;
        callback.registered = true;
        callbacks_.push_back(&callback);
        return (flags & vhpiReturnCb) != 0 ? to_handle(&callback) : nullptr;
    }

    [[nodiscard]] bool schedule_delay(Callback& callback)
    {
        const auto profile = simulation_.systemverilog_vpi_time().profile();
        // Delays are in femtoseconds; the timed service counts precision
        // quanta.
        auto quanta = callback.delay;
        for (int exponent = -15; exponent < profile.precision_exponent;
             ++exponent) {
            quanta /= 10U;
        }
        // A timer accepted at the end of a time step runs from the next
        // one (simulate --vhpi-end-of-step-timers): the step that is ending
        // takes no further cycle (IEEE 1076-2019 21.3.6.8).
        if (time_step_ended_ && quanta == 0U) {
            quanta = 1U;
        }
        runtime::SystemVerilogVpiCallbackRegistration registration;
        registration.kind = runtime::SystemVerilogVpiCallbackKind::AfterDelay;
        registration.delay = runtime::SystemVerilogVpiTimeValue { };
        registration.delay->high = static_cast<std::uint32_t>(quanta >> 32U);
        registration.delay->low = static_cast<std::uint32_t>(quanta);
        // An after-delay callback runs at the start of its cycle (IEEE
        // 1076-2019 14.7.5.3 b 3); a timeout runs with the processes that
        // resume by a timeout in that cycle, like a wait statement's
        // timeout clause (step f 3, 21.3.3.2).
        registration.at_slot_start
            = dispatch_reason(callback.data.reason) == vhpiCbAfterDelay;
        registration.callback
            = [this, target = &callback, order = callback.order](
                  const runtime::SystemVerilogVpiCallbackEvent&) {
                  timed(target, order);
              };
        const auto registered
            = simulation_.systemverilog_vpi_callbacks().register_callback(
                std::move(registration));
        if (!registered) {
            return false;
        }
        callback.managed = registered.value;
        return true;
    }

    void timed(Callback* const callback, const std::uint64_t order)
    {
        if (!live(callback, order)) {
            return;
        }
        callback->managed.reset();
        if (callback->repetitive) {
            (void)schedule_delay(*callback);
        }
        // Steps b 1) and 2) of the cycle precede its after-delay
        // callbacks (IEEE 1076-2019 14.7.5.3); a timeout runs after the
        // cycle's signal updates, with the processes (step f 3).
        begin_time_step();
        if (dispatch_reason(callback->data.reason) == vhpiCbTimeOut) {
            due_timeouts_.emplace_back(callback, order);
            return;
        }
        run(*callback);
        if (live(callback, order) && !callback->repetitive) {
            retire(callback);
        }
    }

    // Slots are never returned to the allocator, so a callback pointer
    // stays readable after removal; `order` tells a reused slot apart.
    [[nodiscard]] static bool live(
        const Callback* const callback, const std::uint64_t order) noexcept
    {
        return callback->tag == HandleTag::callback && callback->registered
            && callback->order == order;
    }

    [[nodiscard]] Callback& allocate_callback()
    {
        if (free_callbacks_.empty()) {
            return callback_pool_.emplace_back();
        }
        auto* const slot = free_callbacks_.back();
        free_callbacks_.pop_back();
        std::destroy_at(slot);
        return *std::construct_at(slot);
    }

    // A value-change callback on a variable ends: the engine stops
    // reporting the variable's changes once no callback watches it.
    void release_watch(Callback& callback)
    {
        const auto local = std::exchange(callback.watched_local, std::nullopt);
        if (!local) {
            return;
        }
        try {
            simulation_.watch_process_local(local->first, local->second, false);
        } catch (const std::exception&) {
            // The process is gone with its watch.
        }
    }

    void free_callback(Callback& callback)
    {
        release_watch(callback);
        if (callback.registered) {
            retire(&callback);
        } else if (callback.managed) {
            (void)simulation_.systemverilog_vpi_callbacks().remove_callback(
                *callback.managed);
            callback.managed.reset();
        }
        callback.tag = HandleTag::removed;
        free_callbacks_.push_back(&callback);
    }

    // A matured callback keeps its handle valid but never runs again
    // (IEEE 1076-2019 21.1).
    void retire(Callback* const callback)
    {
        release_watch(*callback);
        if (callback->managed) {
            (void)simulation_.systemverilog_vpi_callbacks().remove_callback(
                *callback->managed);
            callback->managed.reset();
        }
        if (callback->registered) {
            callback->registered = false;
            callback->state = vhpiMature;
            std::erase(callbacks_, callback);
        }
    }

    // A removed callback leaves the information model and its handles
    // become invalid (IEEE 1076-2019 21.2.4).
    [[nodiscard]] int remove_cb(const vhpiHandleT handle)
    {
        auto* const callback = callback_of(handle);
        if (callback == nullptr) {
            return 1;
        }
        free_callback(*callback);
        return 0;
    }

    [[nodiscard]] int set_cb_state(const vhpiHandleT handle,
        const vhpiStateT state)
    {
        auto* const callback = callback_of(handle);
        if (callback == nullptr) {
            return 1;
        }
        const auto required = state == vhpiEnable ? vhpiDisable : vhpiEnable;
        if (callback->state != required) {
            error(vhpiWarning,
                state == vhpiEnable
                    ? "callback must be disabled in order to enable it"
                    : "callback must be enabled in order to disable it");
            return 1;
        }
        if (state == vhpiEnable && time_step_ended_
            && !simulation_.vhpi_end_of_step_timers()
            && (dispatch_reason(callback->data.reason) == vhpiCbAfterDelay
                || dispatch_reason(callback->data.reason) == vhpiCbTimeOut)) {
            error(vhpiError,
                "cannot enable a timed callback at the end of a time step");
            return 1;
        }
        callback->state = state;
        return 0;
    }

    [[nodiscard]] int cb_info(const vhpiHandleT handle, vhpiCbDataT* const data)
    {
        auto* const callback = callback_of(handle);
        if (callback == nullptr || data == nullptr) {
            return 1;
        }
        *data = callback->data;
        data->time = callback->has_time ? &callback->time : nullptr;
        data->value = callback->has_value ? &callback->value : nullptr;
        return 0;
    }

    // Run a callback's routine with a fresh copy of its data.
    // `trigger`: the object the event occurred on, for a callback
    // registered without one.
    void run(Callback& callback, Object* const trigger = nullptr)
    {
        if (callback.state != vhpiEnable) {
            return;
        }
        auto data = callback.data;
        auto* const object = trigger != nullptr ? trigger : callback.object;
        if (trigger != nullptr) {
            data.obj = to_handle(trigger);
        }
        vhpiTimeT time { };
        if (callback.has_time) {
            time = to_vhpi_time(simulation_.now());
            data.time = &time;
        }
        auto value = callback.value;
        const bool bitmap = callback.data.reason == vhpiCbSensitivity
            && object != nullptr && object->kind == vhpiAnyCollectionK;
        if (callback.has_value && bitmap) {
            // The sensitivity-set bitmap (IEEE 1076-2019 21.3.3.3).
            value = { };
            value.format = vhpiIntVecVal;
            value.numElems = static_cast<int32_t>(callback.delivered.size());
            value.bufSize = static_cast<std::size_t>(
                callback.delivered.size() * sizeof(vhpiIntT));
            value.value.intgs = callback.delivered.data();
            data.value = &value;
        } else if (callback.has_value && object != nullptr && !bitmap) {
            (void)read_value(*object, value);
            data.value = &value;
        }
        auto* const previous = dispatching_;
        auto* const running = current_callback_;
        dispatching_ = data.obj;
        current_callback_ = to_handle(&callback);
        {
            Scope scope { *this };
            data.cb_rtn(&data);
        }
        current_callback_ = running;
        dispatching_ = previous;
    }

    // Run the callbacks registered for `reason` and its repetitive form,
    // in registration order. A one-shot callback matures even when it is
    // disabled.
    void dispatch(const int32_t reason)
    {
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (dispatch_reason(callback->data.reason) == reason
                && callback->data.reason != vhpiCbValueChange) {
                selected.emplace_back(callback, callback->order);
            }
        }
        for (const auto& [callback, order] : selected) {
            if (!live(callback, order)) {
                continue;
            }
            run(*callback);
            if (live(callback, order) && !callback->repetitive) {
                retire(callback);
            }
        }
    }

    [[nodiscard]] bool has_callbacks(const int32_t reason) const
    {
        return std::ranges::any_of(callbacks_, [&](const auto* callback) {
            return dispatch_reason(callback->data.reason) == reason;
        });
    }

    // vhpi_put_data (IEEE 1076-2019 23.27): bytes of the data set `id`,
    // appended in call order, during the save phase.
    [[nodiscard]] std::size_t put_data(
        const std::int32_t id, void* const data, const std::size_t size)
    {
        if (phase_ != vhpiSavePhase) {
            error(vhpiError, "vhpi_put_data is available only from a "
                             "vhpiCbStartOfSave or vhpiCbEndOfSave callback");
            return 0U;
        }
        if (!issued_ids_.contains(id)) {
            error(vhpiError, "vhpi_put_data: the id is not from vhpiIdP");
            return 0U;
        }
        if (data == nullptr || size == 0U) {
            error(vhpiError, "vhpi_put_data writes a positive number of bytes");
            return 0U;
        }
        save_data_[id].bytes.append(static_cast<const char*>(data), size);
        return size;
    }

    // vhpi_get_data (IEEE 1076-2019 23.12): the next bytes of the data set
    // `id` during the restart phase, zero-filled past its end.
    [[nodiscard]] std::size_t get_data(
        const std::int32_t id, void* const data, const std::size_t size)
    {
        if (phase_ != vhpiRestartPhase) {
            error(vhpiError, "vhpi_get_data is available only from a "
                             "vhpiCbStartOfRestart or vhpiCbEndOfRestart "
                             "callback");
            return 0U;
        }
        const auto found = save_data_.find(id);
        if (found == save_data_.end()) {
            error(vhpiError, "vhpi_get_data: the id has no saved data");
            return 0U;
        }
        if (data == nullptr) {
            error(vhpiError, "vhpi_get_data needs a destination");
            return 0U;
        }
        auto& saved = found->second;
        const auto count = std::min(size, saved.bytes.size() - saved.cursor);
        if (count != 0U) {
            std::memcpy(data, saved.bytes.data() + saved.cursor, count);
        }
        if (count < size) {
            std::memset(static_cast<char*>(data) + count, 0, size - count);
            error(vhpiWarning, "vhpi_get_data: fewer bytes remain than "
                               "requested");
        }
        saved.cursor += count;
        return count;
    }

    // The save, restart and reset phases (IEEE 1076-2019 20.7-20.9). Without
    // a save/restart driver only the reset phase occurs.
    void phase_event(const Simulation::LifecycleEvent event,
        const std::string_view location)
    {
        switch (event) {
        case Simulation::LifecycleEvent::start_of_save:
            resumed_phase_ = phase_;
            phase_ = vhpiSavePhase;
            save_location_ = std::string { location };
            save_data_.clear();
            dispatch(vhpiCbStartOfSave);
            break;
        case Simulation::LifecycleEvent::end_of_save:
            dispatch(vhpiCbEndOfSave);
            phase_ = resumed_phase_;
            save_location_.clear();
            break;
        // Only the restart callbacks exist after a restart (owner decision
        // 2026-11-07, as VPI 38.36.3 states for cbStartOfRestart and
        // cbEndOfRestart): every other registration is dropped, and a fresh
        // process runs no elaboration or initialization callbacks, since the
        // restart restores the model past them (20.8).
        case Simulation::LifecycleEvent::start_of_restart:
            remove_callbacks_for_restart();
            if (!initialized_) {
                // The foreign architectures' own elaboration functions still
                // run: their instances must exist for the restored state.
                elaborate_foreign_architectures();
            }
            phase_ = vhpiRestartPhase;
            save_location_ = std::string { location };
            dispatch(vhpiCbStartOfRestart);
            break;
        // The simulation phase follows, with no vhpiCbStartOfSimulation
        // callbacks (20.8 NOTE 2): the initialization phase is over.
        case Simulation::LifecycleEvent::end_of_restart:
            dispatch(vhpiCbEndOfRestart);
            phase_ = vhpiSimulationPhase;
            // The restored run is past its initialization phase: a fresh
            // process that restarts does not end initialization, and so does
            // not fire vhpiCbStartOfSimulation, afterwards.
            initialized_ = true;
            cycled_ = true;
            save_location_.clear();
            save_data_.clear();
            break;
        case Simulation::LifecycleEvent::start_of_reset:
            phase_ = vhpiResetPhase;
            dispatch(vhpiCbStartOfReset);
            remove_callbacks_but(vhpiCbEndOfReset);
            break;
        // The tool then enters the initialization phase again.
        case Simulation::LifecycleEvent::end_of_reset:
            dispatch(vhpiCbEndOfReset);
            restart_initialization();
            break;
        // The interactive modes are the front end's (IEEE 1076-2019
        // 21.3.7.8, 21.3.7.9); VHPI has no scope-change callback.
        case Simulation::LifecycleEvent::enter_interactive:
            dispatch(vhpiCbEnterInteractive);
            break;
        case Simulation::LifecycleEvent::exit_interactive:
            dispatch(vhpiCbExitInteractive);
            break;
        case Simulation::LifecycleEvent::scope_change:
            break;
        }
    }

    // The restart phase keeps vhpiCbStartOfRestart and vhpiCbEndOfRestart
    // only; the others' handles become invalid.
    void remove_callbacks_for_restart()
    {
        const auto all = callbacks_;
        for (auto* const callback : all) {
            if (callback->data.reason != vhpiCbStartOfRestart
                && callback->data.reason != vhpiCbEndOfRestart) {
                free_callback(*callback);
            }
        }
    }

    // The "foreign.vhpi" section (IEEE 1076-2019 20.7: the tool saves the
    // registration of the restart callbacks and restores it; 23.27, 23.12 the
    // data).
    [[nodiscard]] ForeignRunState save_run_state() const override
    {
        ForeignRunState state;
        for (const auto& [id, saved] : save_data_) {
            state.data.emplace(id, saved.bytes);
        }
        state.last_id = last_id_;
        for (const auto* const callback : callbacks_) {
            const auto reason = callback->data.reason;
            if (reason != vhpiCbStartOfRestart && reason != vhpiCbEndOfRestart) {
                continue;
            }
            const auto where = encode_callback_routine(
                reinterpret_cast<const void*>(callback->data.cb_rtn));
            if (!where) {
                continue;
            }
            state.callbacks.push_back({ reason, where->first, where->second,
                static_cast<std::uint64_t>(
                    reinterpret_cast<std::uintptr_t>(callback->data.user_data)),
                static_cast<std::int32_t>(callback->state) });
        }
        std::ranges::sort(state.callbacks, [](const auto& left, const auto& right) {
            return std::tie(left.reason, left.module, left.offset, left.user_data)
                < std::tie(right.reason, right.module, right.offset,
                    right.user_data);
        });
        return state;
    }

    // The class S members of the service (docs/run-state-classification.tsv):
    // flags and tables that are set and cleared inside one routine, callback
    // delivery or safe-point hook. A save point is outside all of them: it is
    // the end of a time slot or of a simulation cycle.
    void audit_rest_state(std::vector<std::string>& messages) const override
    {
        const auto busy = [&](const bool condition, const char* what) {
            if (condition) {
                messages.push_back(std::string { "FSIM-SAVE-0011: VHPI " }
                    + what + " is not at rest at the save point");
            }
        };
        // vhpi_put_value with a propagating mode: the entry is applied by the
        // update task schedule_update queued, within the same cycle.
        FSIM_RS_IDLE("foreign.vhpi_live", pending_updates_);
        busy(!pending_updates_.empty(), "a vhpi_put_value update");
        // Collected by the signal change hook and drained by flush_changes at
        // every safe point; flushing_ is the drain's own working set.
        FSIM_RS_IDLE("foreign.vhpi_live", changed_);
        busy(!changed_.empty(), "the value changes waiting for their callbacks");
        FSIM_RS_IDLE("foreign.vhpi_live", flushing_);
        busy(!flushing_.empty(), "the delivery of value changes");
        FSIM_RS_IDLE("foreign.vhpi_live", flushing_registered_);
        busy(!flushing_registered_.empty(),
            "the callbacks registered during a delivery");
        // Set around the callback routine (run, call_foreign) and restored.
        FSIM_RS_IDLE("foreign.vhpi_live", dispatching_);
        busy(dispatching_ != nullptr, "a callback routine");
        // Set around a foreign function call (the execution function).
        FSIM_RS_IDLE("foreign.vhpi_live", active_call_);
        busy(active_call_ != nullptr, "a foreign subprogram call");
        // A force of a variable of a running call lasts as long as the
        // activation, whose frame a save does not keep for the library.
        FSIM_RS_IDLE("foreign.vhpi_live", scoped_forces_);
        busy(!scoped_forces_.empty(), "a force of a subprogram call's variable");
        // Set by deliver_call for the callbacks of one call point.
        FSIM_RS_IDLE("foreign.vhpi_live", call_process_);
        busy(call_process_.has_value(), "the delivery of a subprogram call");
        // Set around the vhpiCbPLIError callbacks only.
        FSIM_RS_IDLE("foreign.vhpi_live", in_pli_error_);
        busy(in_pli_error_, "a vhpiCbPLIError delivery");
        // Set around dispatch(vhpiCbEndOfSimulation) and
        // dispatch(vhpiCbEndOfTimeStep) only.
        FSIM_RS_IDLE("foreign.vhpi_live", simulation_ending_);
        busy(simulation_ending_, "the end-of-simulation callbacks");
        FSIM_RS_IDLE("foreign.vhpi_live", time_step_ended_);
        busy(time_step_ended_, "the end-of-time-step callbacks");
    }

    // A restore starts the model past its initialization phase (IEEE
    // 1076-2019 20.8): the cycle bookkeeping that follows the scheduler's
    // events starts afresh, because those events (the end-of-time-step
    // closure, the next-time callback) are foreign callbacks that a restore
    // drops (owner decision 5), and the tool status flags of the saving
    // process do not carry over to the restarted one.
    void reset_cycle_state()
    {
        if (next_time_) {
            (void)simulation_.systemverilog_vpi_callbacks().remove_callback(
                *next_time_);
            next_time_.reset();
        }
        pending_updates_.clear();
        changed_.clear();
        flushing_.clear();
        flushing_registered_.clear();
        running_.clear();
        frames_.clear();
        scoped_forces_.clear();
        call_process_.reset();
        postponed_ = false;
        end_of_time_step_pending_ = false;
        time_step_ended_ = false;
        cycle_started_ = false;
        awaiting_update_ = false;
        due_timeouts_.clear();
        stepped_at_.reset();
        stopping_ = false;
        finishing_ = false;
        failed_ = false;
        clear_error();
    }

    void restore_run_state(ForeignRunState state) override
    {
        reset_cycle_state();
        save_data_.clear();
        for (auto& [id, bytes] : state.data) {
            save_data_[id].bytes = std::move(bytes);
        }
        last_id_ = std::max(last_id_, state.last_id);
        for (const auto& record : state.callbacks) {
            auto* const routine
                = decode_callback_routine(record.module, record.offset);
            if (routine == nullptr) {
                throw std::runtime_error { "FSIM-SAVE-0016: the library "
                    "that registered a restart callback ('" + record.module
                    + "') is not loaded, so its registration cannot be "
                      "restored (IEEE 1076-2019 20.7, IEEE 1800-2023 38.36.3)" };
            }
            vhpiCbDataT data { };
            data.reason = record.reason;
            data.cb_rtn = reinterpret_cast<decltype(data.cb_rtn)>(routine);
            data.user_data = reinterpret_cast<decltype(data.user_data)>(
                static_cast<std::uintptr_t>(record.user_data));
            const bool present = std::ranges::any_of(
                callbacks_, [&](const auto* existing) {
                    return existing->data.reason == data.reason
                        && existing->data.cb_rtn == data.cb_rtn
                        && existing->data.user_data == data.user_data;
                });
            if (present) {
                continue;
            }
            // vhpiCbStartOfRestart is registered in the save phase (21.3.8.3);
            // the restored registration stands for that one.
            const auto phase = std::exchange(phase_, vhpiSavePhase);
            (void)register_cb(&data,
                record.state == vhpiDisable ? vhpiDisableCb : 0);
            phase_ = phase;
        }
    }

    // All callbacks except those of `reason` are removed; their handles
    // become invalid (IEEE 1076-2019 20.9 b).
    void remove_callbacks_but(const int32_t reason)
    {
        const auto all = callbacks_;
        for (auto* const callback : all) {
            if (callback->data.reason != reason) {
                free_callback(*callback);
            }
        }
    }

    // The state of the cycle machinery a new initialization phase starts
    // from; the scheduler's own timers went with the reset.
    void restart_initialization()
    {
        if (next_time_) {
            (void)simulation_.systemverilog_vpi_callbacks().remove_callback(
                *next_time_);
            next_time_.reset();
        }
        initialized_ = false;
        cycled_ = false;
        stopping_ = false;
        postponed_ = false;
        time_step_ended_ = false;
        end_of_time_step_pending_ = false;
        cycle_started_ = false;
        awaiting_update_ = false;
        due_timeouts_.clear();
        stepped_at_.reset();
        // The model is reset to the beginning of the initialization phase
        // (IEEE 1076-2019 20.9), past its elaboration: the elaboration
        // functions do not run again, and the processes and drivers they
        // or any later callback created with vhpi_create still exist, their
        // drivers back at their initial contents (20.9 c). The reset
        // restored the initial values (steps a) to d) of 14.7.5.2): the
        // processes start at once.
        begin_initialization();
        start_of_processes();
    }

    // The initialization phase begins before its steps a) to d) give the
    // signals their initial values (IEEE 1076-2019 14.7.5.2, 21.3.7.5);
    // step e) follows them (start_of_processes), and the phase completes at
    // the first safe point after the processes have run.
    void start_of_simulation()
    {
        // A fresh-process restart restores the model past the elaboration and
        // initialization phases and fires none of their callbacks; the
        // start-of-restart event elaborates the foreign architectures (owner
        // decision 2026-11-07; IEEE 1076-2019 20.8).
        if (simulation_.restoring_state()) {
            return;
        }
        elaborate_foreign_architectures();
        begin_initialization();
    }

    // The initialization phase begins (IEEE 1076-2019 20.5, 21.3.7.5).
    void begin_initialization()
    {
        phase_ = vhpiInitializationPhase;
        processes_pending_ = true;
        dispatch(vhpiCbStartOfInitialization);
        // The safe point after the processes' first run completes the
        // initialization, also in a design with no process.
        simulation_.schedule_active_task([] { });
    }

    // Step e) of the initialization phase (IEEE 1076-2019 14.7.5.2,
    // 21.3.6.4): after the resolved, converted and GUARD signals have their
    // initial values, before the first process runs.
    void start_of_processes()
    {
        if (!processes_pending_) {
            return;
        }
        processes_pending_ = false;
        // Step c) gave every signal its driving and current value: a force
        // or deposit a vhpiCbStartOfInitialization callback scheduled
        // (vhpiForcePropagate, vhpiDepositPropagate) is no longer scheduled
        // (14.7.5.2 c), owner decision 11-14), and its force callbacks do
        // not fire. The update tasks find no pending update.
        pending_updates_.clear();
        forces_.clear();
        // Initialization is no event (14.7.5.2): a value-change callback
        // registered before step c) takes the initial values as seen.
        for (auto* const callback : callbacks_) {
            if (callback->data.reason == vhpiCbValueChange
                && callback->object != nullptr && callback->object->signal) {
                callback->last = element_bits(*callback->object);
            }
        }
        dispatch(vhpiCbStartOfNextCycle);
        dispatch(vhpiCbStartOfProcesses);
    }

    // Steps h) and m) of the initialization phase, then the start of the
    // simulation phase (IEEE 1076-2019 14.7.5.2, 14.7.5.3). Signals still
    // hold their initial values: the first update is in the first cycle.
    void finish_initialization(const runtime::Scheduler* const scheduler)
    {
        initialized_ = true;
        // Step g): each foreign architecture instance's execution function
        // (IEEE 1076-2019 14.7.5.2, 20.5).
        execute_foreign_architectures();
        dispatch(vhpiCbEndOfProcesses);
        dispatch(vhpiCbStartOfPostponed);
        dispatch(vhpiCbEndOfInitialization);
        phase_ = vhpiSimulationPhase;
        dispatch(vhpiCbStartOfSimulation);
        // A first simulation cycle at time zero is a delta cycle (Tn = Tc,
        // 14.7.5.1): it starts the next cycle but not a new time step.
        if (scheduler != nullptr && pending_now(*scheduler)) {
            cycle_started_ = true;
            dispatch(vhpiCbStartOfNextCycle);
        }
        if (has_callbacks(vhpiCbNextTimeStep)
            || has_callbacks(vhpiCbStartOfNextCycle)) {
            ensure_next_time();
        }
    }

    void end_of_simulation()
    {
        if (simulation_ended_) {
            return;
        }
        simulation_ended_ = true;
        if (!initialized_) {
            finish_initialization(nullptr);
        }
        flush_changes();
        // The initialization is followed by at least one simulation cycle
        // (IEEE 1076-2019 14.7.5.2), even when no process is active in it.
        if (!cycled_ && !stopping_) {
            cycled_ = true;
            dispatch(vhpiCbEndOfProcesses);
            dispatch(vhpiCbLastKnownDeltaCycle);
            start_of_postponed();
            end_of_time_step_pending_ = true;
        }
        // A time step whose postponed processes have not run yet.
        if (end_of_time_step_pending_) {
            end_of_time_step(nullptr);
        }
        simulation_ending_ = true;
        dispatch(vhpiCbEndOfSimulation);
        simulation_ending_ = false;
    }

    void ensure_next_time()
    {
        if (next_time_) {
            return;
        }
        runtime::SystemVerilogVpiCallbackRegistration registration;
        registration.kind = runtime::SystemVerilogVpiCallbackKind::NextTime;
        registration.callback
            = [this](const runtime::SystemVerilogVpiCallbackEvent&) {
                  next_time_.reset();
                  next_time_step();
              };
        const auto registered
            = simulation_.systemverilog_vpi_callbacks().register_callback(
                std::move(registration));
        if (registered) {
            next_time_ = registered.value;
        }
    }

    // The first cycle of a new time step (IEEE 1076-2019 21.3.6).
    void next_time_step()
    {
        begin_time_step();
        if (has_callbacks(vhpiCbNextTimeStep)) {
            ensure_next_time();
        }
    }

    // Steps b 1) and 2) of the first cycle of a time step, once per time
    // step; a first cycle at time zero is a delta cycle (14.7.5.1).
    void begin_time_step()
    {
        const auto now = now_femtoseconds();
        if (now == 0U || stepped_at_ == now) {
            return;
        }
        stepped_at_ = now;
        cycle_started_ = true;
        awaiting_update_ = true;
        time_step_ended_ = false;
        dispatch(vhpiCbNextTimeStep);
        dispatch(vhpiCbStartOfNextCycle);
    }

    [[nodiscard]] static bool pending_now(const runtime::Scheduler& scheduler)
    {
        if (scheduler.has_pending_activity_now()) {
            return true;
        }
        const auto next = scheduler.next_pending_time();
        return next && *next == scheduler.now();
    }

    void safe_point(runtime::Scheduler& scheduler,
        const runtime::SchedulerPhase phase)
    {
        if (interrupt_trap_ && interrupt_trap_->take()) {
            dispatch(vhpiCbSigInterrupt);
            if (!has_callbacks(vhpiCbSigInterrupt)) {
                interrupt_trap_.reset();
            }
        }
        flush_changes();
        if (phase == runtime::SchedulerPhase::update) {
            flush_forces();
        }
        // The v4 kernel runs its update phase inside its own activation and
        // reports the transactions there; the scheduler's update phase
        // reports the others.
        flush_transactions();
        flush_drivers();
        if (stopping_) {
            return;
        }
        // The signals of the cycle have been updated; its processes run
        // next (IEEE 1076-2019 14.7.5.3 f 1). A cycle whose updates resume
        // no process ends here.
        if (phase == runtime::SchedulerPhase::update && initialized_) {
            awaiting_update_ = false;
            if (pending_now(scheduler) || !due_timeouts_.empty()
                || (cycle_started_ && !end_of_time_step_pending_)) {
                dispatch(vhpiCbStartOfProcesses);
                run_sensitivity();
                run_timeouts();
                flush_changes();
                if (!pending_now(scheduler)) {
                    end_of_cycle(scheduler);
                }
            } else {
                run_sensitivity();
            }
            return;
        }
        if (phase != runtime::SchedulerPhase::active) {
            return;
        }
        if (!initialized_) {
            finish_initialization(&scheduler);
            return;
        }
        // The first active phase of a time step runs its step b); the
        // cycle's processes run after its signal updates.
        if (awaiting_update_) {
            return;
        }
        // The scheduler has begun the next delta: the cycle that ends here
        // is the one before it.
        end_of_cycle(scheduler, true);
    }

    void run_timeouts()
    {
        auto due = std::move(due_timeouts_);
        due_timeouts_.clear();
        for (const auto& [callback, order] : due) {
            if (!live(callback, order)) {
                continue;
            }
            run(*callback);
            if (live(callback, order) && !callback->repetitive) {
                retire(callback);
            }
        }
    }

    // Steps f 4) to h) of a simulation cycle (IEEE 1076-2019 14.7.5.3).
    // `next_begun`: the scheduler is already in the next delta, so the
    // ending cycle's numbers are one less than the current ones (23.18).
    void end_of_cycle(runtime::Scheduler& scheduler, const bool next_begun = false)
    {
        cycled_ = true;
        cycle_started_ = false;
        // The processes of a simulation cycle have run.
        if (next_begun && simulation_.delta() != 0U
            && simulation_.cycles() != 0U) {
            closed_cycle_.emplace(
                simulation_.delta() - 1U, simulation_.cycles() - 1U);
        }
        try {
            dispatch(vhpiCbEndOfProcesses);
        } catch (...) {
            closed_cycle_.reset();
            throw;
        }
        closed_cycle_.reset();
        if (pending_now(scheduler)) {
            cycle_started_ = true;
            if (has_callbacks(vhpiCbStartOfNextCycle)) {
                dispatch(vhpiCbStartOfNextCycle);
            }
            return;
        }
        dispatch(vhpiCbLastKnownDeltaCycle);
        flush_changes();
        if (pending_now(scheduler)) {
            cycle_started_ = true;
            dispatch(vhpiCbStartOfNextCycle);
            return;
        }
        start_of_postponed();
        // The time step ends after its postponed processes, which run at
        // the end of the time slot (14.7.5.3 h 4-6).
        if (!end_of_time_step_pending_) {
            end_of_time_step_pending_ = true;
            scheduler.schedule_end_of_time_slot(
                std::numeric_limits<runtime::StableOrder>::max(),
                runtime::foreign_callback_task([this](runtime::Scheduler& slot) {
                    end_of_time_step(&slot);
                }));
        }
    }

    // Step h 3) of a simulation cycle: from here to the end of the time
    // step nothing may cause a delta cycle (IEEE 1076-2019 14.7.5.3).
    void start_of_postponed()
    {
        postponed_ = true;
        dispatch(vhpiCbStartOfPostponed);
    }

    // No callback at the end of a time step may schedule another delta
    // cycle (IEEE 1076-2019 21.3.6.8).
    void end_of_time_step(const runtime::Scheduler* const scheduler)
    {
        if (!end_of_time_step_pending_) {
            return;
        }
        end_of_time_step_pending_ = false;
        time_step_ended_ = true;
        dispatch(vhpiCbEndOfTimeStep);
        time_step_ended_ = false;
        postponed_ = false;
        // Nothing is left to simulate (14.7.5.3 h 7); a quiescence
        // callback may cause further cycles (21.3.7.7).
        if (scheduler != nullptr && !pending_now(*scheduler)
            && !scheduler->next_pending_time()) {
            dispatch(vhpiCbQuiescense);
        }
        if (has_callbacks(vhpiCbStartOfNextCycle)) {
            ensure_next_time();
        }
    }

    // After the cycle's start-of-processes callbacks, those of the signals
    // with an event in the cycle (IEEE 1076-2019 14.7.5.3 f 1).
    void run_sensitivity()
    {
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (callback->data.reason == vhpiCbSensitivity
                && std::exchange(callback->event, false)) {
                callback->delivered = callback->bitmap;
                std::ranges::fill(callback->bitmap, 0);
                selected.emplace_back(callback, callback->order);
            }
        }
        for (const auto& [callback, order] : selected) {
            if (live(callback, order)) {
                run(*callback);
            }
        }
    }

    void ensure_change_hook()
    {
        if (change_token_ != 0U) {
            return;
        }
        change_token_ = simulation_.add_signal_change_hook(
            [this](const SignalId signal, const PackedLogic4&,
                const runtime::SimulationTick, std::uint64_t) {
                changed_.insert(signal);
            });
    }

    // Value-change callbacks run after the signal update, once per changed
    // element value (IEEE 1076-2019 21.3.3).
    void flush_changes()
    {
        while (!changed_.empty()) {
            const auto changed = std::exchange(changed_, { });
            std::vector<std::pair<Callback*, std::uint64_t>> selected;
            for (auto* const callback : callbacks_) {
                if (callback->data.reason == vhpiCbSensitivity
                    && callback->object->kind == vhpiAnyCollectionK) {
                    for (std::size_t index = 0U; index < callback->members.size();
                         ++index) {
                        const auto* const member = callback->members[index];
                        if (!changed.contains(*member->signal)) {
                            continue;
                        }
                        auto bits = element_bits(*member);
                        auto& last = callback->member_last[index];
                        if (!last || !bits || *last != *bits) {
                            last = std::move(bits);
                            callback->bitmap[index / 32U]
                                |= static_cast<vhpiIntT>(
                                    std::uint32_t { 1U } << (index % 32U));
                            callback->event = true;
                        }
                    }
                } else if (callback->data.reason == vhpiCbSensitivity
                    && changed.contains(*callback->object->signal)) {
                    auto bits = element_bits(*callback->object);
                    if (!callback->last || !bits || *callback->last != *bits) {
                        callback->last = std::move(bits);
                        callback->event = true;
                    }
                }
                if (callback->data.reason == vhpiCbValueChange
                    && callback->object != nullptr
                    && callback->object->signal
                    && callback->object->kind != vhpiDriverK
                    && changed.contains(*callback->object->signal)) {
                    selected.emplace_back(callback, callback->order);
                }
            }
            // An event's callbacks are those registered and enabled when its
            // signal is updated (IEEE 1076-2019 14.7.3): a callback of an
            // earlier signal's event that registers on a later signal runs
            // for that signal's event, and one it removes does not.
            std::vector<SignalId> signals;
            for (const auto& [callback, order] : selected) {
                if (std::ranges::find(signals, *callback->object->signal)
                    == signals.end()) {
                    signals.push_back(*callback->object->signal);
                }
            }
            flushing_ = changed;
            for (std::size_t at = 0U; at < signals.size(); ++at) {
                const auto signal = signals[at];
                flushing_.erase(signal);
                std::vector<std::pair<Callback*, std::uint64_t>> current;
                for (auto* const callback : callbacks_) {
                    if (callback->data.reason == vhpiCbValueChange
                        && callback->object != nullptr
                        && callback->object->signal
                        && *callback->object->signal == signal
                        && callback->object->kind != vhpiDriverK) {
                        current.emplace_back(callback, callback->order);
                    }
                }
                for (const auto& [callback, order] : current) {
                    if (!live(callback, order)) {
                        continue;
                    }
                    auto bits = element_bits(*callback->object);
                    if (callback->last && bits && *callback->last == *bits) {
                        continue;
                    }
                    callback->last = std::move(bits);
                    run(*callback);
                }
                // A signal still to come that a callback registered on.
                for (const auto late : std::exchange(flushing_registered_, { })) {
                    if (flushing_.contains(late)
                        && std::ranges::find(signals, late) == signals.end()) {
                        signals.push_back(late);
                    }
                }
            }
            flushing_.clear();
        }
    }

    // A force or release of a signal slice; `target` is the object a
    // vhpi_put_value named.
    struct ForceEvent {
        SignalId signal { };
        std::size_t offset { };
        std::size_t width { };
        bool release { };
        Object* target { };
    };

    void ensure_force_hook()
    {
        if (force_token_ != 0U) {
            return;
        }
        force_token_ = simulation_.add_force_statement_hook(
            [this](const runtime::simir::ProcessId, const SignalId signal,
                const std::size_t offset, const std::size_t width,
                const bool release) {
                forces_.push_back(
                    ForceEvent { signal, offset, width, release, nullptr });
            });
    }

    [[nodiscard]] static const char* statement_reason_name(
        const int32_t reason) noexcept
    {
        switch (reason) {
        case vhpiCbResume:
            return "vhpiCbResume";
        case vhpiCbSuspend:
            return "vhpiCbSuspend";
        case vhpiCbStartOfSubpCall:
            return "vhpiCbStartOfSubpCall";
        case vhpiCbEndOfSubpCall:
            return "vhpiCbEndOfSubpCall";
        default:
            return "vhpiCbStmt";
        }
    }

    // The process or concurrent statement that runs a statement, expression or
    // call object; none for one in a subprogram body, which any process that
    // calls the subprogram runs (`in_body`).
    [[nodiscard]] static Object* enclosing_owner(
        Object& object, bool& in_body) noexcept
    {
        for (auto* current = &object; current != nullptr;
             current = current->parent) {
            if (current->kind == vhpiProcessStmtK) {
                return current;
            }
            if (current->kind == vhpiSubpBodyK) {
                in_body = true;
                return nullptr;
            }
            if (current->is_stmt && !current->sequential
                && current->statement != nullptr) {
                return current;
            }
        }
        return nullptr;
    }

    // A subprogram call callback's trigger object (IEEE 1076-2019 21.3.4.5,
    // 21.3.4.6): a procedure call statement or a function call, in a
    // process, a concurrent statement or a subprogram body, or for the start
    // of a call also a subprogram declaration, whose every call triggers it.
    [[nodiscard]] bool place_call_callback(Callback& callback, Object& object)
    {
        if (data_reason(callback) == vhpiCbStartOfSubpCall
            && (object.kind == vhpiProcDeclK || object.kind == vhpiFuncDeclK)
            && object.declaration != nullptr) {
            callback.object = &object;
            return true;
        }
        if (object.kind != vhpiSeqProcCallStmtK
            && object.kind != vhpiConcProcCallStmtK
            && object.kind != vhpiFuncCallK) {
            error(vhpiError,
                data_reason(callback) == vhpiCbStartOfSubpCall
                    ? "subprogram call callbacks need a subprogram call or a "
                      "subprogram declaration"
                    : "end of subprogram call callbacks need a subprogram "
                      "call");
            return false;
        }
        bool in_body = false;
        auto* const owner = object.kind == vhpiConcProcCallStmtK
            ? &object
            : enclosing_owner(object, in_body);
        if (owner == nullptr && !in_body) {
            error(vhpiError, "the call is not part of a process");
            return false;
        }
        callback.process = owner;
        callback.trigger = &object;
        callback.reported = &object;
        std::tie(callback.line, callback.column)
            = source_position(object.source);
        callback.file = source_file(object.source);
        return true;
    }

    [[nodiscard]] static int32_t data_reason(const Callback& callback) noexcept
    {
        return callback.data.reason;
    }

    // The procedure a procedure call statement calls, when the design names
    // one.
    [[nodiscard]] const vhdl::Declaration* procedure_callee(
        const vhdl::Statement& statement) const
    {
        if (statement.resolved_procedure) {
            return hir_.find_declaration(*statement.resolved_procedure);
        }
        return statement.procedure.selected
            ? hir_.find_declaration(*statement.procedure.selected)
            : nullptr;
    }

    // The first statement of the body of the procedure a concurrent
    // procedure call statement calls (IEEE 1076-2019 21.3.4.2).
    [[nodiscard]] Object* called_body_statement(Object& call)
    {
        if (call.statement == nullptr) {
            return nullptr;
        }
        const auto* const callee = procedure_callee(*call.statement);
        if (callee == nullptr) {
            return nullptr;
        }
        // A procedure whose body is declared apart (4.8: in the package body)
        // has its body under the specification's declaration or its own.
        if (auto* const body = body_of(*callee)) {
            const auto& statements = sequential_statements(*body);
            return statements.empty() ? nullptr : statements.front();
        }
        return nullptr;
    }

    // A vhpiCbStmt trigger object (IEEE 1076-2019 21.3.4.2): a sequential
    // statement triggers before it executes; a process before its first
    // statement, which the callback reports; a concurrent procedure call
    // before the first statement of the procedure body it calls, which the
    // callback reports; a case alternative before its first statement; an if
    // statement's first branch before its condition, which the if statement's
    // own point precedes, and an elsif branch before its condition; an else
    // branch, which has no condition, before its first statement. A
    // concurrent signal assignment or assertion, the one statement of its
    // equivalent process, triggers before it executes.
    [[nodiscard]] bool place_statement_callback(
        Callback& callback, Object& object)
    {
        Object* trigger = nullptr;
        Object* reported = &object;
        if (object.kind == vhpiProcessStmtK) {
            auto& body = sequential_statements(object);
            if (!body.empty()) {
                trigger = body.front();
                reported = trigger;
            }
        } else if (object.kind == vhpiConcProcCallStmtK) {
            trigger = called_body_statement(object);
            if (trigger == nullptr) {
                error(vhpiError, "the called procedure has no body with "
                                 "statements");
                return false;
            }
            reported = trigger;
        } else if (object.kind == vhpiBranchK && object.alternative != nullptr) {
            auto& body = sequential_statements(object);
            trigger = body.empty() ? nullptr : body.front();
        } else if (object.kind == vhpiBranchK) {
            if (object.parent == nullptr) {
                error(vhpiError, "the branch has no statement");
                return false;
            }
            if (object.part == 0U) {
                trigger = object.parent;
            } else if (object.condition) {
                trigger = &object;
            } else {
                auto& body = sequential_statements(object);
                trigger = body.empty() ? nullptr : body.front();
            }
        } else if (object.is_stmt && object.sequential) {
            trigger = &object;
        } else if (object.is_stmt && !object.sequential
            && object.statement != nullptr
            && (object.kind == vhpiSimpleSigAssignStmtK
                || object.kind == vhpiCondSigAssignStmtK
                || object.kind == vhpiSelectSigAssignStmtK
                || object.kind == vhpiConcAssertStmtK)) {
            // A concurrent signal assignment or assertion is the equivalent
            // process's one statement (IEEE 1076-2019 11.4, 11.5, 21.3.4.2),
            // which triggers before it executes.
            trigger = &object;
        } else {
            error(vhpiError, "statement callbacks need a statement, a "
                             "branch or a process");
            return false;
        }
        bool in_body = false;
        auto* const owner = object.kind == vhpiConcProcCallStmtK
            ? &object
            : enclosing_owner(trigger != nullptr ? *trigger : object, in_body);
        if (owner == nullptr && !in_body) {
            error(vhpiError, "the statement is not part of a process");
            return false;
        }
        callback.process = owner;
        callback.trigger = trigger;
        callback.reported = reported;
        if (trigger != nullptr) {
            std::tie(callback.line, callback.column)
                = source_position(trigger->source);
            callback.file = source_file(trigger->source);
            if (trigger == &object && loop_kind(trigger->kind)) {
                callback.pass = source_end(trigger->source);
            }
        }
        return true;
    }

    [[nodiscard]] static bool loop_kind(const vhpiClassKindT kind) noexcept
    {
        return kind == vhpiForLoopK || kind == vhpiWhileLoopK
            || kind == vhpiForeverLoopK;
    }

    // Where a span ends: a loop's later passes report there.
    [[nodiscard]] std::pair<std::uint32_t, std::uint32_t> source_end(
        const std::optional<semantic::SourceSpanId> source) const
    {
        const auto& spans = semantics_.source_spans();
        if (!source || !source->valid() || source->value() >= spans.size()) {
            return { std::numeric_limits<std::uint32_t>::max(), 0U };
        }
        const auto& end = spans.at(source->value()).end;
        return { end.line, end.column };
    }

    [[nodiscard]] std::string source_file(
        const std::optional<semantic::SourceSpanId> source) const
    {
        const auto& semantics = semantics_;
        if (!source || !source->valid()
            || source->value() >= semantics.source_spans().size()) {
            return { };
        }
        const auto& span = semantics.source_spans().at(source->value());
        if (!span.logical_name.empty()) {
            return span.logical_name;
        }
        if (span.file.valid()
            && span.file.value() < semantics.source_files().size()) {
            return semantics.source_files().at(span.file.value()).physical_name;
        }
        return { };
    }

    void ensure_execution_hook()
    {
        if (execution_token_ != 0U) {
            return;
        }
        execution_token_ = simulation_.add_execution_point_hook(
            [this](auto&, const runtime::simir::ExecutionPoint& point) {
                deliver_point(point);
            });
    }

    // Whether a process object is the design process running a point: the
    // same HIR process, in the object's region.
    [[nodiscard]] bool runs(
        const Object& process, const runtime::simir::ProcessId running)
    {
        const auto key = std::pair { &process, running };
        if (const auto found = process_runs_.find(key);
            found != process_runs_.end()) {
            return found->second;
        }
        bool result = false;
        build_design_indexes();
        const auto occurrence_found = dix_.process_by_runtime_index.find(running);
        const auto* const occurrence
            = occurrence_found == dix_.process_by_runtime_index.end()
            ? nullptr : occurrence_found->second;
        if (process.process == nullptr) {
            // A concurrent statement is run by the process made for it.
            if (process.is_stmt && !process.sequential
                && process.statement != nullptr) {
                const auto design = design_process_of(process);
                result = design && *design == running;
            }
        } else if (occurrence != nullptr && occurrence->source_process
            && process.parent != nullptr
            && occurrence->source_process->value()
                == process.process->id.value()) {
            const auto& region = process.parent->path;
            result = occurrence->name.size() > region.size()
                && occurrence->name.starts_with(region)
                && occurrence->name[region.size()] == '.';
        }
        process_runs_.emplace(key, result);
        return result;
    }

    // The sequential statement of a process that begins at a point's
    // source position, searched through loops and branches.
    [[nodiscard]] Object* statement_in(
        Object& process, const runtime::simir::ExecutionPoint& point)
    {
        const auto key
            = std::tuple { &process, point.source.line, point.source.column };
        if (const auto found = statement_at_.find(key);
            found != statement_at_.end()) {
            return found->second;
        }
        const auto here = std::pair { point.source.line, point.source.column };
        const std::function<Object*(Object&, std::size_t)> search
            = [&](Object& owner, const std::size_t depth) -> Object* {
            const auto statements = sequential_statements(owner);
            for (auto* const statement : statements) {
                if (source_position(statement->source) == here
                    || (loop_kind(statement->kind)
                        && source_end(statement->source) == here)) {
                    return statement;
                }
                if (auto* const inner = search(*statement, depth + 1U)) {
                    return inner;
                }
                if (statement->kind == vhpiIfStmtK
                    || statement->kind == vhpiCaseStmtK) {
                    const auto branches
                        = branch_objects(*statement, ListKind::branches);
                    for (auto* const branch : branches) {
                        if (auto* const inner = search(*branch, depth + 1U)) {
                            return inner;
                        }
                    }
                }
            }
            return nullptr;
        };
        auto* const result = search(process, 0U);
        statement_at_.emplace(key, result);
        return result;
    }

    // A point reached by a process: once initialization is over, a
    // process's first statement point since it last suspended resumes it
    // (IEEE 1076-2019 14.7.5.3; no process resumes during initialization,
    // 14.7.5.2 NOTE 3). Then the callbacks of the statement there run
    // (21.3.4.2).
    void deliver_point(const runtime::simir::ExecutionPoint& point)
    {
        using Kind = runtime::simir::ExecutionPointKind;
        if (point.kind == Kind::process_suspend) {
            running_.erase(point.design_process);
            deliver_process(vhpiCbSuspend, point);
            return;
        }
        if (point.kind == Kind::process_entry) {
            // A process starts over with no call running.
            if (const auto found = frames_.find(point.design_process);
                found != frames_.end()) {
                end_scoped_forces(point.design_process, found->second, 0U);
            }
            frames_.erase(point.design_process);
            return;
        }
        note_callee_program(point);
        if (point.kind == Kind::call || point.kind == Kind::call_return) {
            deliver_call(point.kind == Kind::call ? vhpiCbStartOfSubpCall
                                                  : vhpiCbEndOfSubpCall,
                point);
            return;
        }
        if (point.kind != Kind::statement && point.kind != Kind::assertion) {
            return;
        }
        if (running_.insert(point.design_process).second && initialized_) {
            deliver_process(vhpiCbResume, point);
        }
        const auto here = std::pair { point.source.line, point.source.column };
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (callback->data.reason == vhpiCbStmt
                && callback->trigger != nullptr
                && (std::pair { callback->line, callback->column } == here
                    || callback->pass == here)
                && (callback->file.empty() || point.source.path.empty()
                    || callback->file == point.source.path.str())
                && (callback->process == nullptr
                    || runs(*callback->process, point.design_process))) {
                selected.emplace_back(callback, callback->order);
            }
        }
        for (const auto& [callback, order] : selected) {
            if (live(callback, order)) {
                run(*callback, callback->reported);
            }
        }
    }

    // Whether a source file name agrees with a point's.
    [[nodiscard]] static bool same_file(
        const std::string& file, const runtime::simir::ExecutionPoint& point)
    {
        return file.empty() || point.source.path.empty()
            || file == point.source.path.str();
    }

    // The expressions a statement holds directly, not those of the
    // statements nested in it.
    void statement_expressions(const vhdl::Statement& statement,
        std::vector<semantic::ExpressionId>& result) const
    {
        const auto add = [&](const std::optional<semantic::ExpressionId>& id) {
            if (id) {
                result.push_back(*id);
            }
        };
        add(statement.target);
        add(statement.value);
        add(statement.condition);
        add(statement.report);
        add(statement.severity);
        add(statement.loop_initial);
        add(statement.loop_limit);
        add(statement.guard);
        add(delay_expression(statement.delay));
        add(delay_expression(statement.rejection_limit));
        for (const auto& element : statement.waveform) {
            result.push_back(element.value);
            add(delay_expression(element.delay));
        }
        for (const auto& argument : statement.procedure_arguments) {
            result.push_back(argument.actual);
        }
        for (const auto& alternative : statement.alternatives) {
            result.insert(result.end(), alternative.choices.begin(),
                alternative.choices.end());
        }
    }

    // The call expression of an expression tree that begins at a point:
    // a call of a function, or of a user-defined operator. An operand is
    // searched before the call that has it.
    [[nodiscard]] std::optional<semantic::ExpressionId> call_expression_at(
        const semantic::ExpressionId id,
        const runtime::simir::ExecutionPoint& point, const std::size_t depth = 0U)
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return std::nullopt;
        }
        for (const auto operand : expression->operands) {
            if (const auto found = call_expression_at(operand, point, depth + 1U)) {
                return found;
            }
        }
        for (const auto& association : expression->associations) {
            if (const auto found
                = call_expression_at(association.value, point, depth + 1U)) {
                return found;
            }
        }
        const bool call = expression->kind == vhdl::ExpressionKind::call
            ? is_function_call(*expression)
            : (expression->kind == vhdl::ExpressionKind::unary
                  || expression->kind == vhdl::ExpressionKind::binary)
                && (expression->builtin_operator
                           == vhdl::BuiltinOperatorIdentity::none
                       || is_native_declaration(callee_of(*expression)))
                && callee_of(*expression) != nullptr;
        if (call
            && source_position(expression->source)
                == std::pair { point.source.line, point.source.column }
            && same_file(source_file(expression->source), point)) {
            return id;
        }
        return std::nullopt;
    }

    // The subprogram call a call point is at, searched in `owner`: a
    // procedure call statement or a function call among the statements of a
    // process, a subprogram body or a concurrent statement.
    [[nodiscard]] Object* call_in(Object& owner,
        const runtime::simir::ExecutionPoint& point, const std::size_t depth = 0U)
    {
        const auto here = std::pair { point.source.line, point.source.column };
        const auto in_statement
            = [&](Object& holder, const vhdl::Statement& hir) -> Object* {
            std::vector<semantic::ExpressionId> expressions;
            statement_expressions(hir, expressions);
            for (const auto id : expressions) {
                if (const auto found = call_expression_at(id, point)) {
                    return expression_object(holder, *found);
                }
            }
            return nullptr;
        };
        if (owner.is_stmt && !owner.sequential && owner.statement != nullptr) {
            if (owner.kind == vhpiConcProcCallStmtK
                && source_position(owner.source) == here
                && same_file(source_file(owner.source), point)) {
                return &owner;
            }
            const std::function<Object*(const vhdl::Statement&, std::size_t)> walk
                = [&](const vhdl::Statement& hir,
                      const std::size_t level) -> Object* {
                if (auto* const found = in_statement(owner, hir)) {
                    return found;
                }
                const auto descend
                    = [&](const std::vector<semantic::StatementId>& ids) -> Object* {
                    for (const auto id : ids) {
                        if (const auto* const child = hir_statement(id)) {
                            if (auto* const found = walk(*child, level + 1U)) {
                                return found;
                            }
                        }
                    }
                    return nullptr;
                };
                if (auto* const found = descend(hir.statements)) {
                    return found;
                }
                if (auto* const found = descend(hir.else_statements)) {
                    return found;
                }
                for (const auto& alternative : hir.alternatives) {
                    if (auto* const found = descend(alternative.statements)) {
                        return found;
                    }
                }
                return nullptr;
            };
            return walk(*owner.statement, 0U);
        }
        const auto statements = sequential_statements(owner);
        for (auto* const statement : statements) {
            if (statement->kind == vhpiSeqProcCallStmtK
                && source_position(statement->source) == here
                && same_file(source_file(statement->source), point)) {
                return statement;
            }
            // The conditions of an if statement belong to its branches.
            if (statement->statement != nullptr && statement->kind != vhpiIfStmtK) {
                if (auto* const found = in_statement(*statement, *statement->statement)) {
                    return found;
                }
            }
            if (statement->kind == vhpiIfStmtK || statement->kind == vhpiCaseStmtK) {
                const auto branches = branch_objects(*statement, ListKind::branches);
                for (auto* const branch : branches) {
                    if (statement->kind == vhpiIfStmtK && branch->condition) {
                        if (const auto found
                            = call_expression_at(*branch->condition, point)) {
                            return expression_object(*branch, *found);
                        }
                    }
                    if (auto* const inner = call_in(*branch, point, depth + 1U)) {
                        return inner;
                    }
                }
            }
            if (auto* const inner = call_in(*statement, point, depth + 1U)) {
                return inner;
            }
        }
        return nullptr;
    }

    // The subprogram call a call point is at: in the process that runs, or
    // in a subprogram body.
    [[nodiscard]] Object* call_at(const runtime::simir::ExecutionPoint& point)
    {
        const auto key = std::tuple { point.design_process, point.source.line,
            point.source.column };
        if (const auto found = call_at_.find(key); found != call_at_.end()) {
            return found->second;
        }
        Object* result = nullptr;
        if (auto* const process = process_object(point.design_process)) {
            result = call_in(*process, point);
        }
        for (auto* const body : all_bodies()) {
            if (result != nullptr) {
                break;
            }
            result = call_in(*body, point);
        }
        call_at_.emplace(key, result);
        return result;
    }

    // The subprogram a call object calls, when the design names one.
    [[nodiscard]] const vhdl::Declaration* called_declaration(
        const Object& call) const
    {
        if (call.expression != nullptr) {
            return callee_of(*call.expression);
        }
        return call.statement != nullptr ? procedure_callee(*call.statement)
                                         : nullptr;
    }

    // The start or end of a subprogram call (IEEE 1076-2019 21.3.4.5,
    // 21.3.4.6): the callbacks on the call there, and at a start those on
    // the declaration of the subprogram it calls, which report the call.
    void deliver_call(
        const int32_t reason, const runtime::simir::ExecutionPoint& point)
    {
        const auto here = std::pair { point.source.line, point.source.column };
        Object* call = nullptr;
        bool call_found = false;
        call_process_ = point.design_process;
        if (reason == vhpiCbStartOfSubpCall) {
            // The call's frame exists from its start (IEEE 1076-2019 14.6 b).
            call_found = true;
            call = call_at(point);
            push_frame(call, point);
        }
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (callback->data.reason != reason) {
                continue;
            }
            if (callback->trigger != nullptr) {
                if (std::pair { callback->line, callback->column } == here
                    && same_file(callback->file, point)
                    && (callback->process == nullptr
                        || runs(*callback->process, point.design_process))) {
                    selected.emplace_back(callback, callback->order);
                }
                continue;
            }
            if (!call_found) {
                call_found = true;
                call = call_at(point);
            }
            if (call != nullptr) {
                const auto* const callee = called_declaration(*call);
                if (callee != nullptr && callback->object != nullptr
                    && callback->object->declaration != nullptr
                    && (callback->object->declaration->id == callee->id
                        || (callback->object->body_declaration != nullptr
                            && callback->object->body_declaration->id
                                == callee->id))) {
                    selected.emplace_back(callback, callback->order);
                }
            }
        }
        for (const auto& [callback, order] : selected) {
            if (live(callback, order)) {
                run(*callback,
                    callback->trigger != nullptr ? callback->reported : call);
            }
        }
        // The frame outlives the end-of-call callbacks (21.3.4.6).
        if (reason == vhpiCbEndOfSubpCall) {
            pop_frame(point);
        }
        call_process_.reset();
    }

    // The variable or formal of a call a force reaches (IEEE 1076-2019 14.6 b,
    // 22.5.2): the force lasts until the activation returns. The object
    // names the newest activation of its subprogram, whose register the
    // process shares with the others; a deeper activation of the same
    // subprogram starts with the register free (suspended), and the force
    // holds again when that call returns, the object being the outer
    // activation's. The record keeps the forced value to apply again.
    struct CallRecord {
        Object* call { };
        const vhdl::Declaration* callee { };
        std::uint32_t line { };
        std::uint32_t column { };
        Object* frame { };
        // The program the call is made in (its call point's), and the
        // shared subprogram program the call runs once a point of it shows
        // (gate BF P1): its frame is that program's body frame.
        runtime::simir::DebugFrameProgram caller_program;
        std::optional<runtime::simir::DebugFrameProgram> callee_program;
    };

    struct ScopedForce {
        const Object* frame { };
        const vhdl::Declaration* callee { };
        runtime::simir::ProcessId process { };
        std::size_t local { };
        std::size_t offset { };
        std::size_t width { };
        PackedLogic4 value;
        bool suspended { };
    };

    [[nodiscard]] static const Object* activation_root(const Object& object)
    {
        const Object* root = &object;
        while ((root->kind == vhpiIndexedNameK || root->kind == vhpiSelectedNameK
                   || root->kind == vhpiSliceNameK)
            && root->parent != nullptr) {
            root = root->parent;
        }
        return root->activation;
    }

    void note_scoped_force(const Object& object,
        const std::pair<runtime::simir::ProcessId, std::size_t>& local,
        const PackedLogic4& value, const std::size_t offset,
        const std::size_t width)
    {
        const auto* const frame = activation_root(object);
        if (frame == nullptr) {
            return;
        }
        scoped_forces_.push_back(ScopedForce { frame, frame->frame_callee,
            local.first, local.second, offset, width, value, false });
    }

    // A release of bits ends the scoped forces they cover.
    void drop_scoped_forces(const Object& object,
        const std::pair<runtime::simir::ProcessId, std::size_t>& local,
        const std::size_t offset, const std::size_t width)
    {
        const auto* const frame = activation_root(object);
        if (frame == nullptr) {
            return;
        }
        std::erase_if(scoped_forces_, [&](const ScopedForce& force) {
            return force.frame == frame && force.process == local.first
                && force.local == local.second && force.offset < offset + width
                && offset < force.offset + force.width;
        });
    }

    // A call of a subprogram that has a forced activation: that activation's
    // forces are suspended for the new one.
    void suspend_scoped_forces(const runtime::simir::ProcessId process,
        const vhdl::Declaration* const callee)
    {
        for (auto& force : scoped_forces_) {
            if (force.process == process && force.callee == callee
                && !force.suspended) {
                force.suspended = true;
                try {
                    simulation_.release_process_local(
                        force.process, force.local, force.offset, force.width);
                } catch (const std::exception&) {
                }
            }
        }
    }

    // A call returned: the forces of its activations end, and the forces
    // it suspended hold again where no deeper activation of their subprogram
    // is left.
    void end_scoped_forces(const runtime::simir::ProcessId process,
        const std::vector<CallRecord>& stack, const std::size_t kept)
    {
        if (scoped_forces_.empty()) {
            return;
        }
        for (auto index = kept; index < stack.size(); ++index) {
            const auto* const frame = stack[index].frame;
            std::erase_if(scoped_forces_, [&](const ScopedForce& force) {
                if (force.frame != frame || force.process != process) {
                    return false;
                }
                if (!force.suspended) {
                    try {
                        simulation_.release_process_local(force.process,
                            force.local, force.offset, force.width);
                    } catch (const std::exception&) {
                    }
                }
                return true;
            });
        }
        for (auto& force : scoped_forces_) {
            if (force.process != process || !force.suspended) {
                continue;
            }
            bool deeper = false;
            bool alive = false;
            for (std::size_t index = 0U; index < kept; ++index) {
                if (stack[index].frame == force.frame) {
                    alive = true;
                } else if (alive && stack[index].callee == force.callee) {
                    deeper = true;
                }
            }
            if (alive && !deeper) {
                force.suspended = false;
                try {
                    simulation_.force_process_local(force.process, force.local,
                        force.value, force.offset, force.width);
                } catch (const std::exception&) {
                }
            }
        }
    }

    // A call that enters a subprogram of the design opens a frame on its
    // process's stack; a predefined operator has none.
    void push_frame(Object* const call,
        const runtime::simir::ExecutionPoint& point)
    {
        if (call == nullptr) {
            return;
        }
        const auto* const callee = called_declaration(*call);
        if (callee == nullptr || !callee->callable) {
            return;
        }
        suspend_scoped_forces(point.design_process, callee);
        frames_[point.design_process].push_back(CallRecord { call, callee,
            point.source.line, point.source.column, nullptr,
            point.frame_program, std::nullopt });
    }

    // A point of a newer activation than the innermost call's caller runs
    // in the shared subprogram program that call invoked (gate BF P1).
    void note_callee_program(const runtime::simir::ExecutionPoint& point)
    {
        const auto found = frames_.find(point.design_process);
        if (found == frames_.end() || found->second.empty()) {
            return;
        }
        auto& record = found->second.back();
        if (!record.callee_program && point.frame_program.subprogram
            && point.frame_program.activation_depth
                > record.caller_program.activation_depth) {
            record.callee_program = point.frame_program;
        }
    }

    // The return of the call that began where the point is: it and the
    // frames above it end.
    void pop_frame(const runtime::simir::ExecutionPoint& point)
    {
        const auto found = frames_.find(point.design_process);
        if (found == frames_.end()) {
            return;
        }
        auto& stack = found->second;
        for (auto index = stack.size(); index > 0U; --index) {
            const auto& record = stack[index - 1U];
            if (record.line == point.source.line
                && record.column == point.source.column) {
                end_scoped_forces(point.design_process, stack, index - 1U);
                stack.resize(index - 1U);
                break;
            }
        }
        if (stack.empty()) {
            frames_.erase(found);
        }
    }

    // Whether a stack frame object is still on its process's stack.
    [[nodiscard]] bool frame_alive(const Object& frame) const
    {
        const auto found = frames_.find(frame.frame_process);
        return found != frames_.end() && frame.frame_level < found->second.size()
            && found->second[frame.frame_level].frame == &frame;
    }

    // The frame object of a call record, made on first use (class
    // stackFrame has no class kind in Annex B, so its objects have none).
    [[nodiscard]] Object* frame_object(
        const runtime::simir::ProcessId process, const std::size_t level)
    {
        auto& record = frames_.at(process).at(level);
        if (record.frame == nullptr) {
            auto* const frame = make_object(
                static_cast<vhpiClassKindT>(0), record.call->name, record.call);
            frame->stack_frame = true;
            frame->frame_process = process;
            frame->frame_level = level;
            frame->frame_call = record.call;
            frame->frame_callee = record.callee;
            record.frame = frame;
        }
        return record.frame;
    }

    // The frame of the latest running execution of a call object, looked
    // for first in the process whose point is delivered (vhpiCurStackFrame,
    // Figure 35); none while the call is not running.
    [[nodiscard]] Object* current_frame(const Object& call)
    {
        const auto search = [&](const runtime::simir::ProcessId process,
                                const std::vector<CallRecord>& stack) -> Object* {
            for (auto index = stack.size(); index > 0U; --index) {
                if (stack[index - 1U].call == &call) {
                    return frame_object(process, index - 1U);
                }
            }
            return nullptr;
        };
        if (call_process_) {
            if (const auto found = frames_.find(*call_process_);
                found != frames_.end()) {
                if (auto* const frame = search(found->first, found->second)) {
                    return frame;
                }
            }
        }
        for (const auto& [process, stack] : frames_) {
            if (auto* const frame = search(process, stack)) {
                return frame;
            }
        }
        return nullptr;
    }

    [[nodiscard]] static bool is_subprogram_call(const Object& object) noexcept
    {
        return object.kind == vhpiFuncCallK
            || object.kind == vhpiSeqProcCallStmtK
            || object.kind == vhpiConcProcCallStmtK;
    }

    // The body object of a subprogram of the design.
    [[nodiscard]] Object* body_of(const vhdl::Declaration& callee)
    {
        for (auto* const body : all_bodies()) {
            if (body->declaration != nullptr
                && (body->declaration->id == callee.id
                    || (body->body_declaration != nullptr
                        && body->body_declaration->id == callee.id))) {
                return body;
            }
        }
        return nullptr;
    }

    // The process (or the concurrent statement equivalent to one) a call
    // object is made by.
    [[nodiscard]] static Object* calling_process(Object& call) noexcept
    {
        for (auto* current = &call; current != nullptr;
             current = current->parent) {
            if (current->kind == vhpiProcessStmtK
                || (current->is_stmt && !current->sequential)) {
                return current;
            }
        }
        return nullptr;
    }

    // The full name and full case name of the frame as the prefix of the
    // declarations it elaborates: the full name of the process that started
    // the chain of calls, then the name of each call of the chain down to the
    // frame (IEEE 1076-2019 19.4.3, dynamically elaborated named entities;
    // the owner reads the embedded full names as the names of the calls, so
    // the chain is not a sequence of strings that each begin with a colon).
    // Without a process to start at, the frame's call names it alone.
    [[nodiscard]] std::pair<std::string, std::string> frame_prefix(
        const Object& frame)
    {
        const auto* const call = frame.frame_call;
        std::pair<std::string, std::string> fallback {
            call->full_name, call->full_case_name
        };
        const auto stack = frames_.find(frame.frame_process);
        if (stack == frames_.end() || stack->second.empty()
            || frame.frame_level >= stack->second.size()
            || stack->second.front().call == nullptr) {
            return fallback;
        }
        const auto* const process = calling_process(*stack->second.front().call);
        if (process == nullptr) {
            return fallback;
        }
        auto result = std::pair { process->full_name, process->full_case_name };
        for (std::size_t level = 0U; level <= frame.frame_level; ++level) {
            const auto* const entry = stack->second[level].call;
            if (entry == nullptr) {
                return fallback;
            }
            // A concurrent procedure call is its own equivalent process.
            if (entry == process) {
                continue;
            }
            result.first += ":" + entry->name;
            result.second += ":" + entry->case_name;
        }
        return result;
    }

    // The declaration a frame elaborates for a static declaration of its
    // subprogram: an object of the same class, with the value the frame
    // holds (IEEE 1076-2019 14.6 b, 19.4.6).
    [[nodiscard]] Object* bound_declaration(Object& frame, Object& declaration)
    {
        if (const auto found = frame.frame_declaration_children.find(&declaration);
            found != frame.frame_declaration_children.end()) {
            return found->second;
        }
        auto* const call = frame.frame_call;
        auto* const object
            = make_object(declaration.kind, declaration.name, call);
        object->case_name = declaration.case_name;
        object->declaration = declaration.declaration;
        object->type = declaration.type;
        object->position = declaration.position;
        object->source = declaration.source;
        // A dynamically elaborated declaration is named from the equivalent
        // process the chain of calls starts at, through every call of the
        // chain (IEEE 1076-2019 19.4.3): `:top:p:f:g:v` for the variable v
        // of g, which f called, which the process p called.
        const auto [chain, case_chain] = frame_prefix(frame);
        object->full_name = chain + ":" + object->name;
        object->full_case_name = case_chain + ":" + object->case_name;
        object->activation = &frame;
        if (declaration.declaration != nullptr) {
            object->activation_declaration
                = frame_bound_declaration(frame, *declaration.declaration);
        }
        // A formal signal parameter denotes its actual signal for the call
        // and takes its constraint (IEEE 1076-2019 4.2.2.3, 6.5.6.3), so it
        // is a signal of the model with basic signals of its own (19.12.2.1).
        if (declaration.kind == vhpiSigParamDeclK
            && declaration.declaration != nullptr) {
            if (const auto* const actual
                = signal_parameter_actual(*call, *declaration.declaration)) {
                object->signal = actual->signal;
                object->offset = actual->offset;
                object->type = actual->type;
            }
        }
        frame.frame_declaration_children.emplace(&declaration, object);
        return object;
    }

    // The declarations a running call elaborates (vhpiParamDecls,
    // vhpiVarDecls, vhpiConstDecls and vhpiDecls of a subpCall, Figures 8,
    // 18 and 35): its formals, and the variables and constants of the body.
    [[nodiscard]] std::vector<Object*> frame_declarations(
        const vhpiOneToManyT relation, Object& frame)
    {
        std::vector<Object*> result;
        if (frame.frame_callee == nullptr) {
            return result;
        }
        auto* const body = body_of(*frame.frame_callee);
        if (body == nullptr) {
            return result;
        }
        std::vector<Object*> statics;
        if (relation == vhpiParamDecls) {
            if (body->parent != nullptr && body->declaration != nullptr) {
                if (auto* const subprogram
                    = declared(*body->parent, *body->declaration)) {
                    statics = parameter_declarations(*subprogram);
                }
            }
        } else {
            statics = list(relation, body);
        }
        for (auto* const declaration : statics) {
            if (relation == vhpiParamDecls
                || declaration->kind == vhpiVarDeclK
                || declaration->kind == vhpiConstDeclK) {
                result.push_back(bound_declaration(frame, *declaration));
            }
        }
        return result;
    }

    // The frame (`Process::call_frames`) each level of a process's call stack
    // runs, from the process down: a call runs the frame the lowering
    // recorded for its call site in the body of the frame above it (IEEE
    // 1076-2019 14.6 b). A level whose call has no recorded site, or whose
    // site the lowering made several frames for, has no frame, and nor have
    // the levels below it.
    // A call that runs a shared subprogram program runs the program's body
    // frame, in the program's map (gate BF P1); any other call's frame is in
    // the map of the program it is made in.
    static constexpr std::uint32_t no_frame = 0xFFFFFFFFU;
    struct ChainFrame {
        std::uint32_t frame { no_frame };
        runtime::simir::DebugFrameProgram program;
    };
    [[nodiscard]] std::vector<ChainFrame> frame_chain(
        const runtime::simir::ProcessId process) const
    {
        const auto& stack = frames_.at(process);
        std::vector<ChainFrame> chain;
        std::uint32_t caller { };
        runtime::simir::DebugFrameProgram context;
        for (const auto& record : stack) {
            if (record.callee_program) {
                chain.push_back({ runtime::simir::shared_program_body_frame,
                    *record.callee_program });
                caller = chain.back().frame;
                context = chain.back().program;
                continue;
            }
            std::uint32_t frame = no_frame;
            const auto* const call = record.call;
            const auto& sites = simulation_.frame_program(
                process, record.caller_program).call_frames.sites;
            if (caller != no_frame && call != nullptr
                && record.caller_program == context
                && (call->expression != nullptr || call->statement != nullptr)) {
                const bool expression = call->expression != nullptr;
                const auto site = expression ? call->expression->id.value()
                                             : call->statement->id.value();
                for (const auto& entry : sites) {
                    if (entry.expression == expression && entry.site == site
                        && entry.caller == caller) {
                        frame = frame == no_frame || frame == entry.frame
                            ? entry.frame
                            : no_frame;
                        if (frame == no_frame) {
                            break;
                        }
                    }
                }
            }
            chain.push_back({ frame, record.caller_program });
            caller = frame;
            context = record.caller_program;
        }
        return chain;
    }

    // The frame a stack frame object runs and how many activations of that
    // frame are newer on its process's stack: the registers of the frame
    // are shared by its activations, the newer ones having saved the
    // registers of the older (IEEE 1076-2019 14.6 b, 22.5.2).
    struct FrameIdentity {
        std::uint32_t frame { };
        std::size_t newer { };
        runtime::simir::DebugFrameProgram program;
    };
    [[nodiscard]] std::optional<FrameIdentity> frame_identity(
        const Object& frame) const
    {
        const auto chain = frame_chain(frame.frame_process);
        if (frame.frame_level >= chain.size()
            || chain[frame.frame_level].frame == no_frame) {
            return std::nullopt;
        }
        const auto& own = chain[frame.frame_level];
        FrameIdentity result { own.frame, 0U, own.program };
        // (Another activation of a shared program has registers of its own.)
        for (auto level = frame.frame_level + 1U; level < chain.size(); ++level) {
            if (chain[level].frame == result.frame
                && chain[level].program == result.program) {
                ++result.newer;
            }
        }
        return result;
    }

    // The declaration a frame's lowering bound for `declaration`: a formal
    // of the specification the frame's body completes stands for the body's
    // formal at its position (the formal parts conform, IEEE 1076-2019 4.10;
    // the body object shares the specification's parameters, 19.10), which
    // the lowering binds whichever declaration the call named.
    [[nodiscard]] std::uint32_t frame_bound_declaration(
        const Object& frame, const vhdl::Declaration& declaration)
    {
        const auto* const body = frame.frame_callee != nullptr
            ? body_of(*frame.frame_callee)
            : nullptr;
        if (body == nullptr || body->declaration == nullptr
            || body->body_declaration == nullptr
            || !body->declaration->callable
            || !body->body_declaration->callable) {
            return declaration.id.value();
        }
        const auto& specification = body->declaration->callable->formals;
        const auto& completion = body->body_declaration->callable->formals;
        const auto found = std::ranges::find(specification, declaration.id);
        if (found == specification.end()
            || specification.size() != completion.size()) {
            return declaration.id.value();
        }
        return completion[static_cast<std::size_t>(
                              found - specification.begin())]
            .value();
    }

    // Whether `declaration` is a formal of the subprogram a frame runs: of
    // the declaration the call named, of the specification or of the body
    // declared apart (4.2.1, 4.10).
    [[nodiscard]] bool frame_formal(
        const Object& frame, const vhdl::Declaration& declaration)
    {
        const auto has = [&](const vhdl::Declaration* const callable) {
            return callable != nullptr && callable->callable
                && std::ranges::find(callable->callable->formals, declaration.id)
                != callable->callable->formals.end();
        };
        if (frame.frame_callee == nullptr) {
            return false;
        }
        if (has(frame.frame_callee)) {
            return true;
        }
        const auto* const body = body_of(*frame.frame_callee);
        return body != nullptr
            && (has(body->declaration) || has(body->body_declaration));
    }

    // The value a frame holds for a declaration it elaborated: the local
    // the lowering bound to the declaration in the frame the call runs
    // (`Process::call_frames`), of this activation when the frame runs again
    // deeper in the stack (IEEE 1076-2019 22.5.2). Only what the lowering
    // keeps a local for is readable.
    [[nodiscard]] std::optional<PackedLogic4> activation_value(
        const Object& object) const
    {
        const auto& frame = *object.activation;
        if (!frame_alive(frame) || frame.frame_callee == nullptr
            || object.declaration == nullptr) {
            return std::nullopt;
        }
        const auto identity = frame_identity(frame);
        if (!identity) {
            return std::nullopt;
        }
        try {
            if (!object.local_resolved
                || object.local_program != identity->program) {
                object.local_resolved = true;
                object.local.reset();
                object.local_program = identity->program;
                const auto& locals = simulation_.frame_program(
                    frame.frame_process, identity->program)
                                         .call_frames.locals;
                const auto bound = std::ranges::find_if(locals,
                    [&](const runtime::simir::FrameLocalBinding& binding) {
                        return binding.frame == identity->frame
                            && binding.declaration
                            == object.activation_declaration;
                    });
                if (bound != locals.end()) {
                    object.local = std::pair { frame.frame_process,
                        static_cast<std::size_t>(bound->index) };
                    object.local_in_frame_table = bound->frame_table;
                }
            }
            if (!object.local) {
                return std::nullopt;
            }
            if (object.local_in_frame_table) {
                return simulation_.read_process_frame_local(
                    object.local->first, object.local->second,
                    identity->newer, identity->program);
            }
            return simulation_.read_process_local(object.local->first,
                object.local->second, identity->newer, identity->program);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }

    // The process statement object of a design process, found among the
    // process statements of the whole hierarchy.
    [[nodiscard]] Object* process_object(const runtime::simir::ProcessId id)
    {
        if (const auto found = process_objects_.find(id);
            found != process_objects_.end()) {
            return found->second;
        }
        if (!all_processes_) {
            all_processes_.emplace();
            std::vector<Object*> pending;
            if (auto* const top = root()) {
                pending.push_back(top);
            }
            while (!pending.empty()) {
                auto* const region = pending.back();
                pending.pop_back();
                for (auto* const item : region_statements(*region)) {
                    if (item->kind == vhpiProcessStmtK
                        || (item->is_stmt && !item->sequential
                            && item->statement != nullptr)) {
                        all_processes_->push_back(item);
                    } else if (is_region(*item)) {
                        pending.push_back(item);
                    }
                }
            }
        }
        Object* result = nullptr;
        for (auto* const process : *all_processes_) {
            if (runs(*process, id)) {
                result = process;
                break;
            }
        }
        process_objects_.emplace(id, result);
        return result;
    }

    // A suspension reports the wait statement it executed, a resumption
    // the statement it resumes at; otherwise the process (IEEE 1076-2019
    // 21.3.4.3, 21.3.4.4).
    void deliver_process(
        const int32_t reason, const runtime::simir::ExecutionPoint& point)
    {
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (callback->data.reason == reason && callback->process != nullptr
                && runs(*callback->process, point.design_process)) {
                selected.emplace_back(callback, callback->order);
            }
        }
        for (const auto& [callback, order] : selected) {
            if (!live(callback, order)) {
                continue;
            }
            auto* reported = statement_in(*callback->process, point);
            if (reported == nullptr
                || (reason == vhpiCbSuspend
                    && reported->kind != vhpiWaitStmtK)) {
                reported = callback->process;
            }
            run(*callback, reported);
        }
    }

    // A driver is active when its process updates it, with or without a
    // change of its value (IEEE 1076-2019 14.7.2); the callbacks on it run
    // after the update phase.
    void ensure_driver_hook()
    {
        if (driver_token_ != 0U) {
            return;
        }
        driver_token_ = simulation_.add_driver_transaction_hook(
            [this](const runtime::simir::ProcessId process, const SignalId signal,
                const std::uint32_t offset, const std::uint32_t width) {
                driver_active_[{ process, signal }].emplace_back(offset, width);
            });
    }

    void ensure_local_hook()
    {
        if (std::exchange(local_hook_, true)) {
            return;
        }
        simulation_.set_process_local_change_hook(
            [this](const runtime::simir::ProcessId process, const std::size_t local) {
                local_changed(process, local);
            });
    }

    // A variable's debug local changed (IEEE 1076-2019 21.3.2.2): the
    // value-change callbacks on it, or on a subelement whose value changed,
    // run at once.
    void local_changed(const runtime::simir::ProcessId process,
        const std::size_t local)
    {
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (callback->data.reason != vhpiCbValueChange
                || callback->object == nullptr || callback->object->signal
                || callback->object->kind == vhpiDriverK) {
                continue;
            }
            const auto target = variable_local(*callback->object);
            if (target && target->first == process && target->second == local) {
                selected.emplace_back(callback, callback->order);
            }
        }
        for (const auto& [callback, order] : selected) {
            if (!live(callback, order)) {
                continue;
            }
            auto bits = element_bits(*callback->object);
            if (callback->last && bits && *callback->last == *bits) {
                continue;
            }
            callback->last = std::move(bits);
            run(*callback);
        }
    }

    // A force or release of a variable or a subelement of one by
    // vhpi_put_value (IEEE 1076-2019 21.3.2.3-4): the callbacks on an
    // object the update covers, and those with no object.
    void local_force_event(Object& object,
        const std::pair<runtime::simir::ProcessId, std::size_t>& local,
        const bool release)
    {
        const auto reason = release ? vhpiCbRelease : vhpiCbForce;
        const auto low = object.offset;
        const auto high = low + (object.type != nullptr ? width_of(*object.type) : 0U);
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (callback->data.reason != reason) {
                continue;
            }
            if (callback->object != nullptr) {
                if (callback->object->signal) {
                    continue;
                }
                const auto target = variable_local(*callback->object);
                const auto bits = callback->object->type != nullptr
                    ? width_of(*callback->object->type) : 0U;
                if (!target || *target != local || callback->object->offset < low
                    || callback->object->offset + bits > high) {
                    continue;
                }
            }
            selected.emplace_back(callback, callback->order);
        }
        for (const auto& [callback, order] : selected) {
            if (live(callback, order)) {
                run(*callback, callback->object != nullptr ? nullptr : &object);
            }
        }
    }

    // Driver transaction callbacks run for each driver that was updated, and
    // value-change callbacks when the update changed the driving value
    // (IEEE 1076-2019 21.3.2.2, 21.3.2.5).
    void flush_drivers()
    {
        if (driver_active_.empty()) {
            return;
        }
        const auto active = std::exchange(driver_active_, { });
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if ((callback->data.reason != vhpiCbTransaction
                    && callback->data.reason != vhpiCbValueChange)
                || callback->object == nullptr
                || callback->object->kind != vhpiDriverK
                || !callback->object->signal) {
                continue;
            }
            // A driver is one scalar subelement's (IEEE 1076-2019 14.7.2):
            // active when a transaction is on its bits.
            const auto process = driver_process(*callback->object);
            if (!process) {
                continue;
            }
            const auto ranges
                = active.find({ *process, *callback->object->signal });
            if (ranges == active.end()) {
                continue;
            }
            const auto& driver = *callback->object;
            const auto low = driver.offset;
            const auto high = low
                + (driver.type != nullptr ? width_of(*driver.type) : 0U);
            if (std::ranges::any_of(ranges->second, [&](const auto& range) {
                    const auto [offset, width] = range;
                    return offset < high && low < std::size_t { offset } + width;
                })) {
                selected.emplace_back(callback, callback->order);
            }
        }
        for (const auto& [callback, order] : selected) {
            if (!live(callback, order)) {
                continue;
            }
            if (callback->data.reason == vhpiCbValueChange) {
                // A driver a null transaction turned off has no value, so
                // going off is no change of it; it changes when a value
                // transaction gives it a value other than its last one
                // (IEEE 1076-2019 14.7.2, 21.3.2.5).
                if (driver_off(*callback->object)) {
                    continue;
                }
                auto bits = element_bits(*callback->object);
                if (callback->last && bits && *callback->last == *bits) {
                    continue;
                }
                callback->last = std::move(bits);
            }
            run(*callback);
        }
    }

    // Whether a null transaction turned the driver off (IEEE 1076-2019
    // 14.7.2): it has no value then.
    [[nodiscard]] bool driver_off(const Object& driver) const
    {
        if (!driver.signal || driver.type == nullptr) {
            return false;
        }
        const auto process = driver_process(driver);
        return process
            && simulation_.driver_disconnected(*process, *driver.signal,
                static_cast<std::uint32_t>(driver.offset),
                static_cast<std::uint32_t>(width_of(*driver.type)));
    }

    void ensure_transaction_hook(const SignalId signal)
    {
        // A transaction of a signal the v4 kernel owns reaches the scheduler
        // only while the signal is watched (docs/engine-v4-semantics.md S19).
        if (transaction_watch_.insert(signal).second) {
            const std::array signals { signal };
            simulation_.watch_signal_transactions(signals);
        }
        if (transaction_token_ != 0U) {
            return;
        }
        transaction_token_ = simulation_.add_signal_transaction_hook(
            [this](const SignalId active) {
                if (transaction_watch_.contains(active)) {
                    active_.insert(active);
                }
            });
    }

    // Whether forcing `width` bits of `signal` from `offset` forces the
    // trigger object: the target is the object or contains it
    // (IEEE 1076-2019 21.3.2.3).
    [[nodiscard]] bool forces(const Object& object, const ForceEvent& event)
    {
        if (!object.signal || *object.signal != event.signal) {
            return false;
        }
        const auto bits = object.type != nullptr ? width_of(*object.type) : 0U;
        return object.offset >= event.offset
            && object.offset + bits <= event.offset + event.width;
    }

    // The declared signal a force with no named target object refers to.
    [[nodiscard]] Object* signal_object(const SignalId signal)
    {
        const auto declared = [](const Object& object) {
            return object.signal && object.declaration != nullptr
                && object.offset == 0U && object.aliased == nullptr;
        };
        // The first such object of objects_ (creation order). The index
        // catches up on objects made since the last call (objects are never
        // removed, and their fields are set while they are made); verify
        // mode compares each answer with the old scan.
        auto* const indexed = semantic::checked_find(
            "VHPI LiveService::signal_object: declared object by signal",
            [&]() -> Object* {
                if (declared_signal_objects_indexed_ > objects_.size()) {
                    declared_signal_objects_.clear();
                    declared_signal_objects_indexed_ = 0U;
                }
                for (; declared_signal_objects_indexed_ < objects_.size();
                     ++declared_signal_objects_indexed_) {
                    auto& object = *objects_[declared_signal_objects_indexed_];
                    if (declared(object)) {
                        declared_signal_objects_.try_emplace(
                            *object.signal, &object);
                    }
                }
                const auto found = declared_signal_objects_.find(signal);
                return found == declared_signal_objects_.end()
                    ? nullptr : found->second;
            },
            [&]() -> Object* {
                for (const auto& object : objects_) {
                    if (declared(*object) && *object->signal == signal) {
                        return object.get();
                    }
                }
                return nullptr;
            });
        if (indexed != nullptr) {
            return indexed;
        }
        const auto path = simulation_.signal_path(signal);
        if (!path) {
            return nullptr;
        }
        // The lookup is the tool's own; it leaves the error state as it was.
        const auto had_error = has_error_;
        const auto severity = error_severity_;
        auto message = error_message_;
        auto* const handle = handle_by_name(path->c_str(), nullptr);
        auto* const found = handle != nullptr ? object_of(handle) : nullptr;
        has_error_ = had_error;
        error_severity_ = severity;
        error_message_ = std::move(message);
        return found != nullptr && found->signal && *found->signal == signal
            ? found
            : nullptr;
    }

    // Force and release callbacks run once the update that applies them
    // has taken place, with the resulting value (IEEE 1076-2019 21.3.2.1).
    void flush_forces()
    {
        while (!forces_.empty()) {
            const auto events = std::exchange(forces_, { });
            for (const auto& event : events) {
                deliver_force(event);
            }
        }
    }

    void deliver_force(const ForceEvent& event)
    {
        const auto reason = event.release ? vhpiCbRelease : vhpiCbForce;
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (callback->data.reason == reason
                && (callback->object == nullptr
                    || forces(*callback->object, event))) {
                selected.emplace_back(callback, callback->order);
            }
        }
        Object* target = event.target;
        for (const auto& [callback, order] : selected) {
            if (!live(callback, order)) {
                continue;
            }
            if (callback->object != nullptr) {
                run(*callback);
                continue;
            }
            if (target == nullptr) {
                target = signal_object(event.signal);
                if (target == nullptr) {
                    return;
                }
            }
            run(*callback, target);
        }
    }

    // A signal is active in each cycle with a transaction on it
    // (IEEE 1076-2019 14.7.3.1, 21.3.2.5).
    void flush_transactions()
    {
        if (active_.empty()) {
            return;
        }
        const auto active = std::exchange(active_, { });
        std::vector<std::pair<Callback*, std::uint64_t>> selected;
        for (auto* const callback : callbacks_) {
            if (callback->data.reason == vhpiCbTransaction
                && callback->object != nullptr && callback->object->signal
                && callback->object->kind != vhpiDriverK
                && active.contains(*callback->object->signal)) {
                selected.emplace_back(callback, callback->order);
            }
        }
        for (const auto& [callback, order] : selected) {
            if (live(callback, order)) {
                run(*callback);
            }
        }
    }

    // --- time and control ----------------------------------------------------------

    [[nodiscard]] std::uint64_t now_femtoseconds() const
    {
        return simulation_.now() * femtoseconds_per_tick_;
    }

    void get_time(vhpiTimeT* const time, long* const cycles)
    {
        // IEEE 1076-2019 23.18: errors.
        if (time == nullptr && cycles == nullptr) {
            error(vhpiError, "vhpi_get_time needs a time or a cycle count");
            return;
        }
        // The save, restart and reset callbacks read the time too (IEEE
        // 1076-2019 21.3.8.2-4).
        if (phase_ != vhpiInitializationPhase
            && phase_ != vhpiSimulationPhase && phase_ != vhpiSavePhase
            && phase_ != vhpiRestartPhase && phase_ != vhpiResetPhase) {
            error(vhpiError,
                "vhpi_get_time is available only during initialization, "
                "simulation, save, restart and reset");
            return;
        }
        if (time != nullptr) {
            *time = to_vhpi_time(simulation_.now());
        }
        if (cycles != nullptr) {
            // With a time: the delta cycles that have occurred at Tc; the
            // cycle that advanced to Tc is not one (IEEE 1076-2019 14.7.5.1).
            // Without one: every simulation cycle of the simulation phase
            // (IEEE 1076-2019 23.18).
            // The end of the processes of a cycle the scheduler has already
            // moved past reports that cycle. The start of the simulation
            // phase precedes its first cycle (vhpiCbStartOfSimulation): no
            // simulation cycle has occurred yet.
            const auto count = phase_ != vhpiSimulationPhase
                    || (!cycled_ && !cycle_started_)
                ? 0U
                : closed_cycle_ ? (time != nullptr ? closed_cycle_->first
                                                   : closed_cycle_->second)
                : time != nullptr ? simulation_.delta()
                                  : simulation_.cycles();
            *cycles = static_cast<long>(count);
        }
    }

    // Tn, the time of the next simulation cycle: the current time for a
    // pending delta cycle, TIME'HIGH when no activity remains
    // (IEEE 1076-2019 23.14, 14.7.5.1).
    [[nodiscard]] int get_next_time(vhpiTimeT* const time)
    {
        if (phase_ != vhpiSimulationPhase) {
            error(vhpiError,
                "vhpi_get_next_time is available only during simulation");
            return 1;
        }
        const auto next = simulation_.next_pending_time();
        if (time != nullptr) {
            *time = next ? to_vhpi_time(*next)
                         : vhpiTimeT { std::numeric_limits<int32_t>::max(),
                               std::numeric_limits<uint32_t>::max() };
        }
        return next ? 0 : vhpiNoActivity;
    }

    [[nodiscard]] int control(const vhpiSimControlT command)
    {
        // A stop or finish request outside the simulation phase is an error
        // (IEEE 1076-2019 23.5), and so is a reset request outside the
        // initialization and simulation phases (20.9).
        if ((command == vhpiStop || command == vhpiFinish)
            && phase_ != vhpiSimulationPhase) {
            error(vhpiError,
                "vhpi_control stop and finish are available only during "
                "simulation");
            return 1;
        }
        // A stop, finish or reset request outside the simulation phase is an
        // error (IEEE 1076-2019 23.5, Errors), the initialization phase
        // included.
        if (command == vhpiReset && phase_ != vhpiSimulationPhase) {
            error(vhpiError,
                "vhpi_control reset is available only during simulation");
            return 1;
        }
        // The tool enters the reset phase once the calling callback returns
        // (IEEE 1076-2019 23.5, 20.9); with no further argument it goes on
        // simulating afterwards. A control action the tool does not implement
        // is an error.
        if (command == vhpiReset) {
            if (!simulation_.request_reset(Simulation::ResetRequest { })) {
                // 20.9: a tool may allow a reset; the control action is an
                // error where the tool does not implement it (23.5).
                error(vhpiError, "vhpiReset is not implemented: "
                    + simulation_.reset_refusal());
                return 1;
            }
            return 0;
        }
        switch (command) {
        case vhpiStop:
            stopping_ = true;
            simulation_.request_stop();
            return 0;
        case vhpiFinish: {
            // The tool enters its termination phase, without
            // vhpiCbEndOfSimulation callbacks (IEEE 1076-2019 23.5).
            runtime::SystemVerilogVpiControlRequest finish;
            finish.operation = runtime::SystemVerilogVpiControlOperation::Finish;
            if (!simulation_.systemverilog_vpi_control().submit(finish)) {
                error(vhpiError, "cannot finish the simulation");
                return 1;
            }
            stopping_ = true;
            finishing_ = true;
            return 0;
        }
        default:
            // Any other command is an implementation-defined action, here
            // none (IEEE 1076-2019 23.5).
            return 0;
        }
    }

    // --- handles -------------------------------------------------------------------

    [[nodiscard]] int compare(const vhpiHandleT left, const vhpiHandleT right)
    {
        if (left == right) {
            return 1;
        }
        auto* const a = handle_of(left);
        auto* const b = handle_of(right);
        if (a == nullptr || b == nullptr || a->tag != HandleTag::object
            || b->tag != HandleTag::object) {
            return 0;
        }
        // A subtype with no constraint of its own denotes its base type.
        return canonical(static_cast<Object*>(a))
                == canonical(static_cast<Object*>(b))
            ? 1
            : 0;
    }

    [[nodiscard]] static Object* canonical(Object* object)
    {
        return object;
    }

    // Objects are shared and live as long as the service; releasing one is
    // a no-op, except for the handle a callback is running with
    // (IEEE 1076-2019 23.29).
    [[nodiscard]] int release(const vhpiHandleT handle)
    {
        auto* const base = handle_of(handle);
        if (base == nullptr) {
            error(vhpiError, "invalid handle");
            return 1;
        }
        if (handle == dispatching_) {
            error(vhpiError,
                "cannot release this handle as it is owned by the system");
            return 1;
        }
        if (base->tag == HandleTag::iterator) {
            const auto found = std::ranges::find_if(iterators_,
                [&](const auto& stored) { return stored.get() == base; });
            if (found != iterators_.end()) {
                iterators_.erase(found);
            }
        }
        return 0;
    }

    [[nodiscard]] Object* make_object(const vhpiClassKindT kind,
        const std::string_view name, Object* const parent)
    {
        auto object = std::make_unique<Object>();
        object->kind = kind;
        // The letter case of the Name property is not specified (IEEE
        // 1076-2019 19.4.3); it keeps the declared case like CaseName.
        object->case_name = std::string { name };
        object->name = std::string { name };
        object->parent = parent;
        if (side_) {
            object->owner = this;
        }
        objects_.push_back(std::move(object));
        return objects_.back().get();
    }

    // An object for a declaration: CaseName is the declaration's spelling
    // and Name its case folded form; an extended identifier keeps its
    // backslashes and case in both (IEEE 1076-2019 15.4.3, 19.4.3).
    [[nodiscard]] Object* make_declared_object(const vhpiClassKindT kind,
        const vhdl::Declaration& declaration, Object* const parent)
    {
        auto* const object
            = make_object(kind, declared_name(declaration), parent);
        if (!declaration.spelling.empty()) {
            object->case_name = declaration.spelling;
        }
        return object;
    }

    // --- the design hierarchy ------------------------------------------------------

    [[nodiscard]] const vhdl::Unit* unit_for(const semantic::UnitId id) const
    {
        build_hir_indexes();
        const auto found = hix_.units_by_id.find(id.value());
        const auto* const result
            = found == hix_.units_by_id.end() ? nullptr : found->second;
        return result;
    }

    [[nodiscard]] const vhdl::Unit* entity_of(const vhdl::Unit& unit) const
    {
        if (unit.kind != vhdl::UnitKind::architecture) {
            return nullptr;
        }
        for (const auto* const c : units_named(unit.primary_name)) {
            if (c->kind == vhdl::UnitKind::entity
                && same_name(c->library, unit.library)
                && same_name(c->name, unit.primary_name)) {
                return c;
            }
        }
        // An entity declaration only the library catalog lists.
        for (const auto* const candidate : catalog_units_named(unit.primary_name)) {
            if (candidate->kind == vhdl::UnitKind::entity
                && same_name(candidate->library, unit.library)
                && same_name(candidate->name, unit.primary_name)) {
                return candidate;
            }
        }
        return nullptr;
    }

    // The declarations of an instance: the entity's generics and ports,
    // then the entity's and the architecture's declarative items.
    void collect_region(Object& region)
    {
        const auto add = [&](const vhdl::Unit& unit) {
            for (const auto id : unit.declarations) {
                if (const auto* const declaration
                    = hir_.find_declaration(id);
                    declaration != nullptr) {
                    region.region_declarations.push_back(declaration);
                }
            }
        };
        if (region.entity != nullptr) {
            add(*region.entity);
        }
        if (region.unit != nullptr) {
            add(*region.unit);
        }
    }

    [[nodiscard]] Object* instance_object(
        const semantic::design::InstanceOccurrence& instance, Object* parent)
    {
        const auto path = std::string { design_.path(instance.path) };
        if (const auto found = instances_.find(path);
            found != instances_.end()) {
            return found->second;
        }
        const auto& specialization
            = design_.specializations().at(instance.specialization.value());
        const auto* const unit = unit_for(specialization.unit);
        const auto* const entity = unit != nullptr ? entity_of(*unit) : nullptr;
        const auto name = instance.name.empty()
            ? (entity != nullptr ? entity->name : specialization.name)
            : instance.name;
        auto* const object = make_object(
            parent == nullptr ? vhpiRootInstK : vhpiCompInstStmtK,
            parent == nullptr && entity != nullptr ? entity->name : name,
            parent);
        object->path = path;
        object->unit = unit;
        object->entity = entity;
        object->specialization = &specialization;
        object->occurrence = &instance;
        if (parent != nullptr) {
            object->source = instance.source;
        }
        if (parent == nullptr) {
            object->full_name = ":" + object->name;
            object->full_case_name = ":" + object->case_name;
        } else {
            object->full_name = parent->full_name + ":" + object->name;
            object->full_case_name
                = parent->full_case_name + ":" + object->case_name;
        }
        collect_region(*object);
        instances_.emplace(path, object);
        return object;
    }

    // A root has no enclosing path. An instance in a block or generate
    // statement has no parent instance either (IEEE 1076-2019 19.4.2).
    [[nodiscard]] bool root_instance(
        const semantic::design::InstanceOccurrence& instance) const
    {
        return !instance.parent
            && design_.path(instance.path).find('.') == std::string_view::npos;
    }

    [[nodiscard]] Object* root()
    {
        if (root_ != nullptr || side_) {
            return root_;
        }
        // The first VHDL root; in a design with no VHDL root, the first
        // root, whose VHDL descendants are then reachable.
        const semantic::design::InstanceOccurrence* fallback = nullptr;
        for (const auto& instance : design_.instances()) {
            if (!root_instance(instance) || !design_unit_instance(instance)) {
                continue;
            }
            const auto& specialization = design_.specializations().at(
                instance.specialization.value());
            if (specialization.language != semantic::Language::vhdl) {
                if (fallback == nullptr) {
                    fallback = &instance;
                }
                continue;
            }
            root_ = instance_object(instance, nullptr);
            break;
        }
        if (root_ == nullptr && fallback != nullptr && has_vhdl_instance()) {
            root_ = instance_object(*fallback, nullptr);
        }
        return root_;
    }

    // A root other than the root instance, by name: the other tops of a
    // design with several.
    [[nodiscard]] Object* other_root(const std::string_view name)
    {
        build_design_indexes();
        if (const auto found = dix_.design_roots_by_name.find(lower(name));
            found != dix_.design_roots_by_name.end()) {
            auto* const object = instance_object(*found->second, nullptr);
            return object != root() ? object : nullptr;
        }
        return nullptr;
    }

    // An instance of an entity, architecture, configuration or module, not
    // a package's or another synthetic one.
    [[nodiscard]] bool design_unit_instance(
        const semantic::design::InstanceOccurrence& instance) const
    {
        const auto& specialization
            = design_.specializations().at(instance.specialization.value());
        const auto& units = semantics_.units();
        if (specialization.unit.value() >= units.size()) {
            return false;
        }
        switch (units.at(specialization.unit.value()).kind) {
        case semantic::UnitKind::vhdl_entity:
        case semantic::UnitKind::vhdl_architecture:
        case semantic::UnitKind::vhdl_configuration:
        case semantic::UnitKind::verilog_module:
        case semantic::UnitKind::systemverilog_interface:
        case semantic::UnitKind::systemverilog_program:
            return true;
        default:
            return false;
        }
    }

    [[nodiscard]] bool has_vhdl_instance() const
    {
        return std::ranges::any_of(
            design_.specializations(), [](const auto& specialization) {
                return specialization.language == semantic::Language::vhdl;
            });
    }

    // The instance of a package (IEEE 1076-2019 19.4.2 vhpiPackInstK), a
    // root region named `:package`.
    [[nodiscard]] Object* package_instance(const std::string_view name)
    {
        const auto key = lower(name);
        if (const auto found = packages_.find(key); found != packages_.end()) {
            return found->second;
        }
        const vhdl::Unit* unit { };
        for (const auto* const u : units_named(name)) {
            if (u->kind == vhdl::UnitKind::package && same_name(u->name, name)) {
                unit = u;
                break;
            }
        }
        if (unit == nullptr) {
            // STANDARD is part of every design (IEEE 1076-2019 16.3) though
            // its declarations are predefined rather than analyzed.
            if (key != "standard") {
                return nullptr;
            }
            auto* const object = make_object(vhpiPackInstK, "STANDARD", nullptr);
            object->path = "std.standard";
            object->full_name = ":" + object->name;
            object->full_case_name = object->full_name;
            packages_.emplace(key, object);
            return object;
        }
        auto* const object = make_object(vhpiPackInstK, unit->name, nullptr);
        object->unit = unit;
        object->path = lower(unit->library) + "." + lower(unit->name);
        object->full_name = ":" + object->name;
        object->full_case_name = ":" + object->case_name;
        collect_region(*object);
        packages_.emplace(key, object);
        return object;
    }

    [[nodiscard]] std::vector<Object*> child_instances(Object& region)
    {
        std::vector<Object*> result;
        if (region.kind == vhpiPackInstK || side_) {
            return result;
        }
        // An instance in a block or generate statement is in that
        // statement's region (IEEE 1076-2019 19.4.2). Its occurrence has no
        // parent instance there, since the statement is not an instance; a
        // root has no enclosing path.
        build_design_indexes();
        if (const auto listed
            = dix_.instances_by_parent_path.find(std::string { region.path });
            listed != dix_.instances_by_parent_path.end()) {
            for (const auto* const instance : listed->second) {
                result.push_back(instance_object(*instance, &region));
            }
        }
        return result;
    }

    // A block statement, a generate statement occurrence, or (with no
    // index) a for-generate statement, whose occurrences `indexed`
    // selects (IEEE 1076-2019 19.4.2, 11.8).
    //
    // `statement` is the if or case generate statement when `generate` is
    // the region of its chosen alternative, and `elaborated` the path that
    // elaboration gave that alternative (an elsif branch's is nested in the
    // else branch's).
    [[nodiscard]] Object* generate_object(Object& region,
        const vhdl::GenerateRegion& generate,
        const std::optional<std::int64_t> index,
        const vhdl::GenerateRegion* statement = nullptr,
        std::optional<std::string> elaborated = std::nullopt)
    {
        const auto& named = statement != nullptr ? *statement : generate;
        auto name = named.label;
        auto path = elaborated ? std::move(*elaborated)
                               : region.path + "." + lower(generate.label);
        if (index) {
            name += "(" + std::to_string(*index) + ")";
            path += "[" + std::to_string(*index) + "]";
        }
        const auto key = std::pair { TaggedChild::generate, lower(name) };
        if (const auto found = region.tagged_children.find(key);
            found != region.tagged_children.end()) {
            return found->second;
        }
        const auto kind = named.kind == vhdl::GenerateKind::block
            ? vhpiBlockStmtK
            : named.kind == vhdl::GenerateKind::iterative
            ? vhpiForGenerateK
            : vhpiIfGenerateK;
        auto* const object = make_object(kind, name, &region);
        object->uninstantiated = region.uninstantiated;
        // CaseName keeps the label as declared (IEEE 1076-2019 19.4.3).
        if (const auto* const declaration
            = hir_.find_declaration(named.declaration);
            declaration != nullptr && !declaration->spelling.empty()) {
            object->case_name = declaration->spelling;
            if (index) {
                object->case_name += "(" + std::to_string(*index) + ")";
            }
        }
        object->path = std::move(path);
        object->unit = region.unit;
        object->generate = &generate;
        object->generate_index = index;
        object->generate_statement = statement;
        object->full_name = region.full_name + ":" + object->name;
        object->full_case_name
            = region.full_case_name + ":" + object->case_name;
        for (const auto id : generate.declarations) {
            if (const auto* const declaration = hir_.find_declaration(id)) {
                object->region_declarations.push_back(declaration);
            }
        }
        // The generate parameter is a constant of the occurrence (IEEE
        // 1076-2019 11.8, 19.4.2 vhpiParamDecl).
        if (index && !generate.iterator.empty()) {
            auto* const parameter
                = make_object(vhpiConstDeclK, generate.iterator, object);
            parameter->full_name = object->full_name + ":" + parameter->name;
            parameter->full_case_name
                = object->full_case_name + ":" + parameter->case_name;
            parameter->type = standard_type(support::StandardDeclaration::integer);
            const auto width = parameter->type != nullptr
                    && parameter->type->type_data != nullptr
                    && parameter->type->type_data->width != 0U
                ? parameter->type->type_data->width
                : 32U;
            parameter->constant = PackedLogic4::from_aval_bval(
                width, static_cast<std::uint64_t>(*index), 0U);
            object->children.emplace(lower(generate.iterator), parameter);
            object->parameter_child = parameter;
        }
        region.tagged_children.emplace(key, object);
        return object;
    }

    // The block and generate statement occurrences elaboration recorded for
    // the instance that holds `region`, and the path of `region` relative to
    // that instance ("" for the instance itself).
    [[nodiscard]] std::pair<
        const std::vector<std::pair<std::string, semantic::DeclarationId>>*,
        std::string>
    recorded_generate_occurrences(const Object& region)
    {
        const auto* instance = &region;
        while (instance != nullptr && instance->occurrence == nullptr) {
            instance = instance->parent;
        }
        if (instance == nullptr) {
            return { nullptr, { } };
        }
        if (specializations_by_instance_.empty()) {
            for (const auto& specialization :
                simulation_.design().specializations()) {
                specializations_by_instance_.emplace(
                    specialization.instance, &specialization);
            }
        }
        const auto found = specializations_by_instance_.find(instance->path);
        if (found == specializations_by_instance_.end()) {
            return { nullptr, { } };
        }
        const auto* const specialization = found->second;
        auto relative = region.path.size() > instance->path.size()
            ? region.path.substr(instance->path.size() + 1U)
            : std::string { };
        return { &specialization->vhdl_generate_occurrences,
            std::move(relative) };
    }

    // The region an if generate statement's else part lowers to, which
    // the HIR marks (GenerateRegion::else_branch): a block nested in the
    // statement, or for an elsif part the conditional region of that
    // alternative itself (IEEE 1076-2019 11.8, 14.5.3). Never found by its
    // label, which is the statement's.
    [[nodiscard]] static const vhdl::GenerateRegion* else_branch(
        const vhdl::GenerateRegion& generate)
    {
        if (generate.kind != vhdl::GenerateKind::conditional) {
            return nullptr;
        }
        const auto found = std::ranges::find(
            generate.nested, true, &vhdl::GenerateRegion::else_branch);
        return found == generate.nested.end() ? nullptr : &*found;
    }

    // Whether `nested` is the region of an alternative of `statement` (its
    // else branch, or a case generate alternative) rather than a block or
    // generate statement of its own: the occurrence of `statement` stands
    // for it (IEEE 1076-2019 11.8, 14.5.3).
    [[nodiscard]] static bool is_alternative_body(
        const vhdl::GenerateRegion& statement,
        const vhdl::GenerateRegion& nested)
    {
        if (statement.kind == vhdl::GenerateKind::conditional) {
            return &nested == else_branch(statement);
        }
        if (statement.kind != vhdl::GenerateKind::selection
            || nested.kind != vhdl::GenerateKind::block) {
            return false;
        }
        // One region per alternative, in their order, after any other
        // nested region (the HIR builder's layout).
        const auto alternatives = statement.alternatives.size();
        if (statement.nested.size() < alternatives) {
            return false;
        }
        const auto position = static_cast<std::size_t>(
            &nested - statement.nested.data());
        return position < statement.nested.size()
            && position >= statement.nested.size() - alternatives;
    }

    // Whether the region declares, instantiates or holds anything of its
    // own besides nested generate statements.
    [[nodiscard]] static bool holds_items(const vhdl::GenerateRegion& region)
    {
        return !region.declarations.empty() || !region.instances.empty()
            || !region.processes.empty()
            || !region.concurrent_statements.empty();
    }

    // The occurrences of a generate statement that elaboration made, in
    // elaboration order: one for each value of a for generate statement's
    // range and one for the chosen alternative of an if or case generate
    // statement, also when the occurrence holds nothing but declarations or
    // other generate statements (IEEE 1076-2019 14.5.3, 19.4.2); a block
    // statement is always elaborated (14.5.2). The regions of alternatives
    // are no statements of their own.
    [[nodiscard]] std::vector<Object*> generate_occurrences(Object& region,
        const vhdl::GenerateRegion& generate)
    {
        std::vector<Object*> result;
        if (region.generate != nullptr
            && is_alternative_body(*region.generate, generate)) {
            return result;
        }
        if (generate.kind == vhdl::GenerateKind::block) {
            result.push_back(generate_object(region, generate, std::nullopt));
            return result;
        }
        const auto [recorded, relative] = recorded_generate_occurrences(region);
        if (recorded == nullptr) {
            return result;
        }
        const auto path_of = [&](const std::string_view label) {
            return relative.empty() ? lower(label)
                                    : lower(relative) + "." + lower(label);
        };
        const auto made = [&](const std::string_view path,
                              const vhdl::GenerateRegion& body) {
            return std::ranges::any_of(*recorded, [&](const auto& entry) {
                return entry.second == body.declaration
                    && lower(entry.first) == path;
            });
        };
        // The path of an occurrence below `region`, from its path relative
        // to the instance.
        const auto elaborated = [&](const std::string_view path) {
            return region.path + "."
                + std::string { path.substr(
                    relative.empty() ? 0U : relative.size() + 1U) };
        };
        const auto base = path_of(generate.label);
        switch (generate.kind) {
        case vhdl::GenerateKind::iterative:
            for (const auto& [entry, declaration] : *recorded) {
                if (declaration != generate.declaration) {
                    continue;
                }
                const auto path = lower(entry);
                if (path.size() <= base.size() + 2U
                    || !path.starts_with(base) || path[base.size()] != '['
                    || path.back() != ']') {
                    continue;
                }
                const auto digits = std::string_view { path }.substr(
                    base.size() + 1U, path.size() - base.size() - 2U);
                std::int64_t index { };
                const auto [last, failure] = std::from_chars(
                    digits.data(), digits.data() + digits.size(), index);
                if (failure != std::errc { }
                    || last != digits.data() + digits.size()) {
                    continue;
                }
                auto* const object = generate_object(region, generate, index);
                if (std::ranges::find(result, object) == result.end()) {
                    result.push_back(object);
                }
            }
            break;
        case vhdl::GenerateKind::conditional: {
            // The first alternative whose condition is true; an elsif
            // alternative is the else region of the one before it, a
            // conditional region elaborated at the statement's path (IEEE
            // 1076-2019 11.8, 14.5.3).
            const auto* current = &generate;
            const auto path = base;
            while (current != nullptr) {
                if (made(path, *current)) {
                    result.push_back(current == &generate
                            ? generate_object(region, generate, std::nullopt)
                            : generate_object(region, *current, std::nullopt,
                                  &generate, elaborated(path)));
                    break;
                }
                const auto* const alternative = else_branch(*current);
                if (alternative == nullptr) {
                    break;
                }
                if (alternative->kind == vhdl::GenerateKind::conditional) {
                    current = alternative;
                    continue;
                }
                if (!made(path, *alternative)) {
                    break;
                }
                // Without an else part the branch is empty: no alternative
                // was chosen and there is no occurrence.
                if (holds_items(*alternative) || !alternative->nested.empty()) {
                    result.push_back(generate_object(region, *alternative,
                        std::nullopt, &generate, elaborated(path)));
                }
                break;
            }
            break;
        }
        case vhdl::GenerateKind::selection:
            for (const auto& alternative : generate.nested) {
                if (!is_alternative_body(generate, alternative)) {
                    continue;
                }
                const auto path = path_of(alternative.label);
                if (made(path, alternative)) {
                    result.push_back(generate_object(region, alternative,
                        std::nullopt, &generate, elaborated(path)));
                    break;
                }
            }
            break;
        case vhdl::GenerateKind::block:
            break;
        }
        return result;
    }

    // The block and generate statements directly in a region.
    [[nodiscard]] std::vector<Object*> child_statements(Object& region)
    {
        std::vector<Object*> result;
        const std::vector<vhdl::GenerateRegion>* generates = nullptr;
        if (region.generate != nullptr) {
            if (region.kind == vhpiForGenerateK && !region.generate_index) {
                return result;
            }
            generates = &region.generate->nested;
        } else if (region.unit != nullptr && region.kind != vhpiPackInstK) {
            generates = &region.unit->generates;
        }
        if (generates == nullptr) {
            return result;
        }
        for (const auto& generate : *generates) {
            auto occurrences = generate_occurrences(region, generate);
            result.insert(result.end(), occurrences.begin(), occurrences.end());
        }
        return result;
    }

    // --- processes and statements (IEEE 1076-2019 19.11) -----------------------------

    [[nodiscard]] const vhdl::Statement* hir_statement(
        const semantic::StatementId id) const
    {
        return hir_.find_statement(id);
    }

    [[nodiscard]] const vhdl::Process* hir_process(
        const semantic::ProcessId id) const
    {
        return hir_.find_process(id);
    }

    // Where a statement begins, for the textual order of 19.4.2.3; what has
    // no source sorts last.
    [[nodiscard]] std::pair<std::uint32_t, std::uint32_t> source_position(
        const std::optional<semantic::SourceSpanId> source) const
    {
        const auto& spans = semantics_.source_spans();
        if (!source || !source->valid() || source->value() >= spans.size()) {
            return { std::numeric_limits<std::uint32_t>::max(), 0U };
        }
        const auto& begin = spans.at(source->value()).begin;
        return { begin.line, begin.column };
    }

    // The class of a concurrent statement that is equivalent to a process
    // (IEEE 1076-2019 11.4 to 11.7, Figure 38).
    [[nodiscard]] static std::optional<vhpiClassKindT> concurrent_kind(
        const vhdl::Statement& statement)
    {
        switch (statement.kind) {
        case vhdl::StatementKind::signal_assignment:
            return vhpiSimpleSigAssignStmtK;
        case vhdl::StatementKind::conditional:
            if (statement.conditional_assignment) {
                return vhpiCondSigAssignStmtK;
            }
            return std::nullopt;
        case vhdl::StatementKind::selection:
            if (statement.selected_assignment) {
                return vhpiSelectSigAssignStmtK;
            }
            return std::nullopt;
        case vhdl::StatementKind::assertion:
            return vhpiConcAssertStmtK;
        case vhdl::StatementKind::procedure_call:
            return vhpiConcProcCallStmtK;
        default:
            return std::nullopt;
        }
    }

    // The class of a sequential statement (IEEE 1076-2019 Figure 42). A
    // sequential block, force and release statement have no class.
    [[nodiscard]] std::optional<vhpiClassKindT> sequential_kind(
        const vhdl::Statement& statement) const
    {
        switch (statement.kind) {
        case vhdl::StatementKind::signal_assignment:
            return vhpiSeqSigAssignStmtK;
        case vhdl::StatementKind::variable_assignment:
            return vhpiVarAssignStmtK;
        case vhdl::StatementKind::conditional:
            // A conditional variable assignment with an unaffected
            // alternative is held as its equivalent if statement (IEEE
            // 1076-2008 10.6.3); it is one variable assignment statement.
            if (statement.conditional_assignment
                && assignment_of(statement).kind
                    == vhdl::StatementKind::variable_assignment) {
                return vhpiVarAssignStmtK;
            }
            return vhpiIfStmtK;
        case vhdl::StatementKind::selection:
            return vhpiCaseStmtK;
        case vhdl::StatementKind::loop:
            if (!statement.loop_variable.empty()) {
                return vhpiForLoopK;
            }
            return forever_loop(statement) ? vhpiForeverLoopK : vhpiWhileLoopK;
        case vhdl::StatementKind::exit_loop:
            return vhpiExitStmtK;
        case vhdl::StatementKind::next_loop:
            return vhpiNextStmtK;
        case vhdl::StatementKind::return_statement:
            return vhpiReturnStmtK;
        case vhdl::StatementKind::procedure_call:
            return vhpiSeqProcCallStmtK;
        case vhdl::StatementKind::assertion:
            return vhpiSeqAssertStmtK;
        case vhdl::StatementKind::report:
            return vhpiReportStmtK;
        case vhdl::StatementKind::wait_statement:
            return vhpiWaitStmtK;
        case vhdl::StatementKind::null_statement:
            return vhpiNullStmtK;
        default:
            return std::nullopt;
        }
    }

    // A loop statement without an iteration scheme is a plain loop (class
    // foreverLoop, IEEE 1076-2019 10.10); the frontend gives it the
    // condition `true` at the position of the statement's first token, where
    // the condition of `while true loop` has a position of its own.
    [[nodiscard]] bool forever_loop(const vhdl::Statement& statement) const
    {
        if (!statement.condition) {
            return true;
        }
        // A loop statement without an iteration scheme (10.10): the parser
        // supplied its condition.
        const auto* const condition = hir_expression(*statement.condition);
        return condition != nullptr
            && condition->marker
            == support::ExpressionMarker::vhdl_implicit_true;
    }

    // The implicit signals S'DELAYED(t), S'STABLE(t), S'QUIET(t) and
    // S'TRANSACTION the design uses of a declared signal or port, in the
    // order elaboration created them (vhpiSigAttrs, IEEE 1076-2019 14.7.3.3,
    // 19.4.3). Each is an attribute name whose signal is the kernel signal
    // `<signal>'<attribute>(<ticks>)` the lowering made for it; S'STABLE and
    // S'QUIET with no time are the signals of ticks 0 and are simple
    // attribute names. S(i)'TRANSACTION belongs to the element or slice
    // object: its kernel signal is `<signal>'transaction(0)[<offset>+<width>]`.
    [[nodiscard]] std::vector<Object*> implicit_signals(Object& object)
    {
        std::vector<Object*> result;
        const bool whole = object.kind == vhpiSigDeclK
            || object.kind == vhpiPortDeclK;
        const bool element = object.kind == vhpiIndexedNameK
            || object.kind == vhpiSelectedNameK
            || object.kind == vhpiSliceNameK;
        if ((!whole && !element) || !object.signal
            || (whole && object.declaration == nullptr)
            || (element && object.type == nullptr)) {
            return result;
        }
        if (const auto found = object.lists.find(ListKind::sig_attrs);
            found != object.lists.end()) {
            return found->second;
        }
        const auto* const source = signal_info(*object.signal);
        if (source != nullptr) {
            static constexpr std::array<std::string_view, 4> designators {
                "delayed", "stable", "quiet", "transaction"
            };
            const std::string prefix = source->name + "'";
            const std::string element_suffix = element
                ? "[" + std::to_string(object.offset) + "+"
                    + std::to_string(width_of(*object.type)) + "]"
                : std::string { };
            for (const auto& info : simulation_.design().signals()) {
                if (!info.name.starts_with(prefix)) {
                    continue;
                }
                std::string_view rest
                    = std::string_view { info.name }.substr(prefix.size());
                // An element's own implicit signal carries its selection.
                const bool selected = rest.ends_with(']');
                if (selected) {
                    if (!element || !rest.ends_with(element_suffix)) {
                        continue;
                    }
                    rest.remove_suffix(element_suffix.size());
                } else if (element) {
                    continue;
                }
                const auto open = rest.find('(');
                if (open == std::string_view::npos || !rest.ends_with(')')) {
                    continue;
                }
                const auto designator = std::ranges::find(
                    designators, rest.substr(0U, open));
                const auto ticks = rest.substr(open + 1U, rest.size() - open - 2U);
                if (designator == designators.end() || ticks.empty()
                    || !std::ranges::all_of(ticks, [](const char c) {
                           return c >= '0' && c <= '9';
                       })
                    || (element && *designator != "transaction")) {
                    continue;
                }
                const bool parameterized = *designator == "delayed"
                    || ((*designator == "stable" || *designator == "quiet")
                        && ticks != "0");
                const auto key = std::pair { TaggedChild::signal_attribute, info.name };
                auto* attribute = static_cast<Object*>(nullptr);
                if (const auto existing = object.tagged_children.find(key);
                    existing != object.tagged_children.end()) {
                    attribute = existing->second;
                } else {
                    attribute = make_object(parameterized ? vhpiParamAttrNameK
                                                          : vhpiSimpAttrNameK,
                        object.name + "'" + std::string { *designator }, &object);
                    attribute->case_name = object.case_name + "'"
                        + std::string { *designator };
                    attribute->full_name
                        = object.full_name + "'" + std::string { *designator };
                    attribute->full_case_name = object.full_case_name + "'"
                        + std::string { *designator };
                    attribute->implicit_attribute = *designator;
                    attribute->signal = info.id;
                    // S'TRANSACTION is of type BIT, S'STABLE and S'QUIET
                    // BOOLEAN (IEEE 1076-2019 16.2.4).
                    attribute->type = *designator == "delayed"
                        ? object.type
                        : standard_type(*designator == "transaction"
                                  ? support::StandardDeclaration::bit
                                  : support::StandardDeclaration::boolean);
                    object.tagged_children.emplace(key, attribute);
                }
                result.push_back(attribute);
            }
        }
        object.lists[ListKind::sig_attrs] = result;
        return result;
    }

    // The implicit signal an attribute name S'DELAYED(T), S'STABLE(T),
    // S'QUIET(T) or S'TRANSACTION in an expression denotes (IEEE 1076-2019
    // 16.2.4): the object vhpiSigAttrs gives for its prefix, so that a read
    // of it or an association with it is one of the implicit signal and not
    // of the prefix (19.12.2.2, 19.12.2.3). None for any other expression.
    [[nodiscard]] Object* implicit_signal_name(
        Object& scope, const semantic::ExpressionId id)
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr
            || expression->kind != vhdl::ExpressionKind::call
            || !expression->text.starts_with('\'')
            || expression->operands.empty()
            || expression->operands.size() > 2U) {
            return nullptr;
        }
        const auto designator = lower(expression->text.substr(1U));
        if (designator != "delayed" && designator != "stable"
            && designator != "quiet" && designator != "transaction") {
            return nullptr;
        }
        auto* const prefix
            = target_object(scope, expression->operands.front(), 0U);
        if (prefix == nullptr || !is_signal_object(*prefix)) {
            return nullptr;
        }
        std::vector<std::pair<Object*, std::string_view>> candidates;
        for (auto* const attribute : implicit_signals(*prefix)) {
            if (attribute->implicit_attribute != designator
                || !attribute->signal) {
                continue;
            }
            const auto* const info = signal_info(*attribute->signal);
            if (info != nullptr) {
                candidates.emplace_back(attribute, info->name);
            }
        }
        // The lowering made one implicit signal for each distinct use, so a
        // single candidate is the one denoted.
        if (candidates.size() <= 1U) {
            return candidates.empty() ? nullptr : candidates.front().first;
        }
        // Several: the parameter's time in resolution limits names it
        // (`<signal>'<attribute>(<ticks>)`); no parameter is 0 ns.
        std::uint64_t ticks { };
        if (expression->operands.size() == 2U) {
            auto* const parameter
                = expression_object(scope, expression->operands[1]);
            if (parameter == nullptr) {
                return nullptr;
            }
            vhpiValueT value { };
            value.format = vhpiTimeVal;
            if (read_value(*parameter, value) != 0) {
                return nullptr;
            }
            const auto femtoseconds
                = (static_cast<std::uint64_t>(
                       static_cast<std::uint32_t>(value.value.phys.high))
                      << 32U)
                | value.value.phys.low;
            if (femtoseconds % femtoseconds_per_tick_ != 0U) {
                return nullptr;
            }
            ticks = femtoseconds / femtoseconds_per_tick_;
        }
        const auto suffix = "'" + designator + "(" + std::to_string(ticks) + ")";
        for (const auto& [attribute, name] : candidates) {
            const auto open = name.find(suffix);
            if (open != std::string_view::npos
                && (open + suffix.size() == name.size()
                    || name[open + suffix.size()] == '[')) {
                return attribute;
            }
        }
        return nullptr;
    }

    // The implicit signal GUARD of a guarded block (IEEE 1076-2019 11.2):
    // the declaration the frontend makes in a block with a guard condition
    // (vhdl::block_guard_declaration). A block with no guard condition has
    // none.
    [[nodiscard]] Object* block_guard_signal(Object& block)
    {
        if (block.kind != vhpiBlockStmtK || block.generate == nullptr) {
            return nullptr;
        }
        const auto guard = vhdl::block_guard_declaration(*block.generate,
            [&](const semantic::DeclarationId id) {
                return hir_.find_declaration(id);
            });
        const auto* const declaration
            = guard ? hir_.find_declaration(*guard) : nullptr;
        return declaration == nullptr ? nullptr : declared(block, *declaration);
    }

    // The signal GUARD a guarded signal assignment reads (IEEE 1076-2019
    // 11.6): the declaration analysis stored for the assignment's implied
    // name GUARD (a guarded block's implicit GUARD or an explicitly declared
    // BOOLEAN signal GUARD visible at the statement; gate BD2 K3). None when
    // the statement is no guarded assignment or analysis found no signal.
    [[nodiscard]] Object* assignment_guard_signal(
        Object& owner, const vhdl::Statement& statement)
    {
        const auto* guarded = &statement;
        if (!guarded->guarded_assignment) {
            guarded = &assignment_of(statement);
        }
        if (!guarded->guarded_assignment || !guarded->guard) {
            return nullptr;
        }
        const auto* const name = hir_expression(*guarded->guard);
        if (name == nullptr || !name->referenced_name
            || !name->referenced_name->analyzed
            || !name->referenced_name->selected) {
            return nullptr;
        }
        const auto* const declaration
            = hir_.find_declaration(*name->referenced_name->selected);
        return declaration == nullptr ? nullptr
                                      : declaration_object(owner, *declaration);
    }

    // The driver the frontend adds to a guarded block for GUARD.
    [[nodiscard]] bool guard_driver(
        const Object& region, const vhdl::Statement& statement) const
    {
        if (region.generate == nullptr
            || region.generate->kind != vhdl::GenerateKind::block
            || !region.generate->condition
            || statement.kind != vhdl::StatementKind::signal_assignment
            || !statement.target) {
            return false;
        }
        // Its target is the block's implicit GUARD declaration.
        const auto* const target = hir_expression(*statement.target);
        const auto guard = vhdl::block_guard_declaration(*region.generate,
            [&](const semantic::DeclarationId id) {
                return hir_.find_declaration(id);
            });
        return target != nullptr && guard && target->referenced_name
            && target->referenced_name->selected == *guard;
    }

    // The processes and the concurrent statements equivalent to processes
    // that a declarative part holds, in textual order.
    [[nodiscard]] std::vector<StatementMember> unit_members(
        const std::vector<semantic::ProcessId>& processes,
        const std::vector<semantic::StatementId>& statements,
        const Object& region) const
    {
        std::vector<StatementMember> result;
        for (const auto id : processes) {
            // A PSL sampling process is no process of the source (gate BD2
            // F-K-V123): no object.
            if (const auto* const process = hir_process(id);
                process != nullptr && !process->synthesized) {
                result.push_back({ process, nullptr });
            }
        }
        for (const auto id : statements) {
            const auto* const statement = hir_statement(id);
            if (statement != nullptr && concurrent_kind(*statement)
                && !guard_driver(region, *statement)) {
                result.push_back({ nullptr, statement });
            }
        }
        std::ranges::stable_sort(
            result, { }, [&](const StatementMember& member) {
                return source_position(member.process != nullptr
                        ? member.process->source
                        : member.statement->source);
            });
        return result;
    }

    // The process and concurrent statement objects of a region: those of
    // the entity declaration, then of the architecture body, a block or a
    // generate statement. An unlabeled one has the implicit label `_P<n>`
    // (IEEE 1076-2019 19.4.2.3), which counts the unlabeled ones only, those
    // of the architecture after those of the entity.
    // Whether a process is unlabeled (IEEE 1076-2019 11.3): its scope's
    // role, not its displayed name.
    [[nodiscard]] bool unnamed_process(const vhdl::Process& process) const
    {
        const auto& scopes = semantics_.scopes();
        return process.scope.valid() && process.scope.value() < scopes.size()
            && scopes[process.scope.value()].role
                == semantic::ScopeRole::unnamed_process;
    }

    [[nodiscard]] std::vector<Object*>& concurrent_statements(Object& region)
    {
        auto& result = region.lists[ListKind::statements];
        if (!result.empty() || !is_region(region)
            || region.kind == vhpiPackInstK) {
            return result;
        }
        std::size_t sequence { };
        const auto add = [&](const std::vector<StatementMember>& members) {
            for (const auto& member : members) {
                const auto& declared_label = member.process != nullptr
                    ? member.process->name
                    : member.statement->label;
                const bool implicit = declared_label.empty()
                    || (member.process != nullptr
                        && unnamed_process(*member.process));
                const auto label = implicit
                    ? "_P" + std::to_string(sequence++)
                    : declared_label;
                result.push_back(member_object(region, member, label, implicit));
            }
        };
        if (region.generate != nullptr) {
            if (region.kind != vhpiForGenerateK || region.generate_index
                || region.uninstantiated) {
                add(unit_members(region.generate->processes,
                    region.generate->concurrent_statements, region));
            }
        } else if (region.unit != nullptr) {
            if (region.entity != nullptr) {
                add(unit_members(region.entity->processes,
                    region.entity->concurrent_statements, region));
            }
            add(unit_members(region.unit->processes,
                region.unit->concurrent_statements, region));
        }
        return result;
    }

    [[nodiscard]] Object* member_object(Object& region,
        const StatementMember& member, const std::string& label,
        const bool implicit)
    {
        const void* const identity = member.process != nullptr
            ? static_cast<const void*>(member.process)
            : static_cast<const void*>(member.statement);
        const auto key = std::pair { TaggedChild::statement,
            std::to_string(reinterpret_cast<std::uintptr_t>(identity)) };
        if (const auto found = region.tagged_children.find(key);
            found != region.tagged_children.end()) {
            return found->second;
        }
        const auto kind = member.process != nullptr
            ? vhpiProcessStmtK
            : *concurrent_kind(*member.statement);
        auto* const object = make_object(kind, label, &region);
        object->process = member.process;
        object->statement = member.statement;
        object->is_stmt = true;
        object->label_name = implicit ? std::string { } : label;
        object->source = member.process != nullptr ? member.process->source
                                                   : member.statement->source;
        object->path = region.path + "." + lower(label);
        object->full_name = region.full_name + ":" + object->name;
        object->full_case_name = region.full_case_name + ":" + object->case_name;
        if (member.process != nullptr) {
            object->body = &member.process->statements;
            for (const auto id : member.process->declarations) {
                if (const auto* const declaration = hir_.find_declaration(id)) {
                    object->region_declarations.push_back(declaration);
                }
            }
            std::size_t next_loop { };
            number_loops(member.process->statements, next_loop);
        }
        region.tagged_children.emplace(key, object);
        return object;
    }

    // The sequence numbers of the loop statements of a process, in textual
    // order, labeled ones included (IEEE 1076-2019 19.4.2.2).
    void number_loops(const std::vector<semantic::StatementId>& statements,
        std::size_t& next)
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return number_loops(statements, next); });
        }
        for (const auto id : statements) {
            const auto* const statement = hir_statement(id);
            if (statement == nullptr) {
                continue;
            }
            if (statement->kind == vhdl::StatementKind::loop) {
                loop_numbers_.emplace(statement, next++);
            }
            number_loops(statement->statements, next);
            number_loops(statement->else_statements, next);
            for (const auto& alternative : statement->alternatives) {
                number_loops(alternative.statements, next);
            }
        }
    }

    // The statements of a region (vhpiStmts): its processes and concurrent
    // statements, then its component instantiations, block and generate
    // statements.
    [[nodiscard]] std::vector<Object*> region_statements(Object& region)
    {
        if (region.uninstantiated) {
            return uninstantiated_statements(region);
        }
        auto result = concurrent_statements(region);
        const auto instances = child_instances(region);
        result.insert(result.end(), instances.begin(), instances.end());
        const auto statements = child_statements(region);
        result.insert(result.end(), statements.begin(), statements.end());
        return result;
    }

    // The declarations of a design unit's own declarative part, and the
    // object that holds the objects made for them: the instance region when
    // the unit object belongs to one (so the objects are those the instance
    // lists), else the unit object (IEEE 1076-2019 19.4.5, Figure 4).
    [[nodiscard]] std::vector<const vhdl::Declaration*> unit_declarations(
        Object& unit, Object*& holder)
    {
        std::vector<const vhdl::Declaration*> result;
        holder = unit.instance != nullptr ? unit.instance : &unit;
        if (unit.unit == nullptr) {
            return result;
        }
        if (unit.instance != nullptr) {
            for (const auto id : unit.unit->declarations) {
                if (const auto* const declaration = hir_.find_declaration(id);
                    declaration != nullptr) {
                    result.push_back(declaration);
                }
            }
            return result;
        }
        const auto skip = std::min(
            unit.inherited_declarations, unit.region_declarations.size());
        result.assign(unit.region_declarations.begin()
                + static_cast<std::ptrdiff_t>(skip),
            unit.region_declarations.end());
        return result;
    }

    // Whether a process or concurrent statement belongs to the unit's own
    // statement part.
    [[nodiscard]] bool unit_owns_member(
        const vhdl::Unit& unit, const Object& member) const
    {
        if (member.process != nullptr) {
            return std::ranges::any_of(unit.processes, [&](const auto id) {
                return hir_process(id) == member.process;
            });
        }
        return std::ranges::any_of(unit.concurrent_statements, [&](const auto id) {
            return hir_statement(id) == member.statement;
        });
    }

    // The processes and the concurrent statements equivalent to processes of
    // an entity declaration or architecture body no elaboration made. An
    // unlabeled one is `_P<n>` as in a region, counting the entity's first
    // (IEEE 1076-2019 19.4.2.3).
    [[nodiscard]] std::vector<Object*>& unit_concurrent_statements(Object& unit)
    {
        auto& result = unit.lists[ListKind::statements];
        if (!result.empty() || unit.unit == nullptr) {
            return result;
        }
        const auto implicit_label = [&](const StatementMember& member) {
            const auto& label = member.process != nullptr
                ? member.process->name
                : member.statement->label;
            return label.empty()
                || (member.process != nullptr
                    && unnamed_process(*member.process));
        };
        std::size_t sequence { };
        if (unit.kind == vhpiArchBodyK && unit.entity != nullptr) {
            for (const auto& member : unit_members(unit.entity->processes,
                     unit.entity->concurrent_statements, unit)) {
                if (implicit_label(member)) {
                    ++sequence;
                }
            }
        }
        for (const auto& member : unit_members(
                 unit.unit->processes, unit.unit->concurrent_statements, unit)) {
            const bool implicit = implicit_label(member);
            const auto label = implicit
                ? "_P" + std::to_string(sequence++)
                : (member.process != nullptr ? member.process->name
                                             : member.statement->label);
            result.push_back(member_object(unit, member, label, implicit));
        }
        return result;
    }

    // A component instantiation statement of an entity or architecture no
    // elaboration made: its label, class and source place only.
    [[nodiscard]] Object* uninstantiated_instance(
        Object& scope, const vhdl::Instance& instance)
    {
        const auto key = std::pair { TaggedChild::uninstantiated_instance,
            std::to_string(reinterpret_cast<std::uintptr_t>(&instance)) };
        if (const auto found = scope.tagged_children.find(key);
            found != scope.tagged_children.end()) {
            return found->second;
        }
        auto* const object
            = make_object(vhpiCompInstStmtK, instance.name, &scope);
        object->uninstantiated = true;
        object->static_instance = &instance;
        object->source = instance.source;
        object->full_name = scope.full_name + ":" + object->name;
        object->full_case_name = scope.full_case_name + ":" + object->case_name;
        scope.tagged_children.emplace(key, object);
        // The formals of its maps: the generics and ports of the component
        // it instantiates, or of the entity it names (IEEE 1076-2019 11.7;
        // the formals of a map are objects of the instantiated unit, 19.6).
        if (auto* const component = component_declaration(*object)) {
            object->region_declarations = component->region_declarations;
        } else if (const auto* const entity = instance.linked_entity
                       ? unit_for(*instance.linked_entity)
                       : nullptr) {
            // A direct instantiation names an entity declaration: the unit the
            // linker bound it to (`vhdl::Instance::linked_entity`), the binding
            // elaboration uses.
            for (const auto id : entity->declarations) {
                if (const auto* const declaration = hir_.find_declaration(id)) {
                    object->region_declarations.push_back(declaration);
                }
            }
        }
        return object;
    }

    // The component instantiations, or the block and generate statements, an
    // uninstantiated region holds (vhpiCompInstStmts, vhpiBlockStmts,
    // vhpiGenerateStmts, vhpiInternalRegions); `kinds` selects them.
    [[nodiscard]] std::vector<Object*> uninstantiated_children(
        Object& region, const bool instances, const bool blocks,
        const bool generates)
    {
        std::vector<Object*> result;
        for (auto* const item : uninstantiated_statements(region)) {
            const bool instance = item->kind == vhpiCompInstStmtK;
            const bool block = item->kind == vhpiBlockStmtK;
            const bool generate = item->kind == vhpiForGenerateK
                || item->kind == vhpiIfGenerateK;
            if ((instance && instances) || (block && blocks)
                || (generate && generates)) {
                result.push_back(item);
            }
        }
        return result;
    }

    // The statements of a design unit or of a block or generate statement
    // below one that no elaboration made (Figure 4 `stmt`): its processes
    // and concurrent statements, then its component instantiations, block
    // and generate statements, in the HIR's order.
    [[nodiscard]] std::vector<Object*> uninstantiated_statements(Object& scope)
    {
        std::vector<Object*> result;
        const std::vector<semantic::InstanceId>* instances = nullptr;
        const std::vector<vhdl::GenerateRegion>* generates = nullptr;
        if (scope.generate != nullptr) {
            result = concurrent_statements(scope);
            instances = &scope.generate->instances;
            generates = &scope.generate->nested;
        } else if (scope.unit != nullptr) {
            result = unit_concurrent_statements(scope);
            if (scope.kind == vhpiArchBodyK) {
                instances = &scope.unit->instances;
                generates = &scope.unit->generates;
            }
        }
        if (instances != nullptr) {
            for (const auto id : *instances) {
                if (const auto* const instance = hir_.find_instance(id)) {
                    result.push_back(uninstantiated_instance(scope, *instance));
                }
            }
        }
        if (generates != nullptr) {
            for (const auto& generate : *generates) {
                result.push_back(generate_object(scope, generate, std::nullopt));
            }
        }
        return result;
    }

    // The statements of an entity declaration or architecture body object
    // (vhpiStmts, Figure 4). A unit object that belongs to an instance lists
    // the instance's objects that its own statement part holds; any other
    // lists the statements of the HIR.
    [[nodiscard]] std::vector<Object*> unit_statements(Object& unit)
    {
        std::vector<Object*> result;
        if (unit.unit == nullptr
            || (unit.kind != vhpiEntityDeclK && unit.kind != vhpiArchBodyK)) {
            return result;
        }
        if (unit.instance == nullptr) {
            return uninstantiated_statements(unit);
        }
        for (auto* const item : concurrent_statements(*unit.instance)) {
            if (unit_owns_member(*unit.unit, *item)) {
                result.push_back(item);
            }
        }
        if (unit.kind == vhpiArchBodyK) {
            const auto instances = child_instances(*unit.instance);
            result.insert(result.end(), instances.begin(), instances.end());
            const auto statements = child_statements(*unit.instance);
            result.insert(result.end(), statements.begin(), statements.end());
        }
        return result;
    }

    // STD.STANDARD, the package every design unit implicitly uses (IEEE
    // 1076-2019 12.4). It is predefined, so the design's units hold it only
    // when the design analyzed one; otherwise a unit that carries the name,
    // kind and library stands for it.
    [[nodiscard]] const vhdl::Unit& standard_package_unit()
    {
        const auto matches = [](const vhdl::Unit& unit) {
            return unit.kind == vhdl::UnitKind::package
                && unit.primary_name.empty() && same_name(unit.library, "std")
                && same_name(unit.name, "standard");
        };
        for (const auto* const found : units_named("standard")) {
            if (matches(*found)) {
                return *found;
            }
        }
        if (!standard_unit_) {
            vhdl::Unit unit;
            unit.kind = vhdl::UnitKind::package;
            unit.library = "std";
            unit.name = "standard";
            standard_unit_ = std::move(unit);
        }
        return *standard_unit_;
    }

    // The standard whose STANDARD the design has: the newest of its units
    // (a design has one STD.STANDARD, 12.4), 2019 when no unit says; 1076-2002
    // and 2000 added nothing to the package, so they count as 1993.
    [[nodiscard]] int standard_revision() const
    {
        const auto newest_revision = [&] {
            int newest { };
            for (const auto& unit : hir_.units()) {
                int value { };
                const auto* const last
                    = unit.standard.data() + unit.standard.size();
                const auto [end, failure] = std::from_chars(
                    unit.standard.data(), last, value);
                if (failure != std::errc { } || end != last) {
                    continue;
                }
                if (value < 100) {
                    value += value < 50 ? 2000 : 1900;
                }
                newest = std::max(newest, value);
            }
            return newest == 0 || newest >= 2019 ? 2019
                : newest >= 2008 ? 2008 : newest >= 1993 ? 1993 : 1987;
        };
        // The memo is compared with a fresh pass over the units (verify
        // mode).
        return semantic::checked_find(
            "application_vhpi_foreign.cpp:standard_revision: revision of the "
            "design",
            [&] {
                if (!standard_revision_) {
                    standard_revision_ = newest_revision();
                }
                return *standard_revision_;
            },
            newest_revision);
    }

    // Whether a design unit object is the package STD.STANDARD.
    [[nodiscard]] static bool is_standard_package(const Object& object) noexcept
    {
        return object.kind == vhpiPackDeclK && object.unit != nullptr
            && same_name(object.unit->library, "std")
            && same_name(object.unit->name, "standard");
    }

    // A formal parameter of a predefined function, `NAME/CLASS/TYPE`.
    void predefined_parameters(Object& function, const std::string_view text)
    {
        std::size_t start { };
        while (start < text.size()) {
            auto end = text.find(',', start);
            if (end == std::string_view::npos) {
                end = text.size();
            }
            const auto item = text.substr(start, end - start);
            const auto first = item.find('/');
            const auto second = item.find('/', first + 1U);
            const auto name = item.substr(0U, first);
            const bool signal = item.substr(first + 1U, second - first - 1U) == "s";
            auto* const parameter = make_object(
                signal ? vhpiSigParamDeclK : vhpiConstParamDeclK, name, &function);
            parameter->full_name = function.full_name + ":" + parameter->name;
            parameter->full_case_name
                = function.full_case_name + ":" + parameter->case_name;
            parameter->type = catalog_type(item.substr(second + 1U));
            function.lists[ListKind::param_decls].push_back(parameter);
            start = end + 1U;
        }
    }

    // The object of a catalog row of STD.STANDARD (IEEE 1076-2019 16.3):
    // types and range records are the predefined type objects, functions are
    // funcDecl objects with their formals and result, the attribute FOREIGN
    // an attrDecl.
    [[nodiscard]] Object* predefined_object(Object& package,
        const semantic::VhdlStandardCatalogEntry& entry,
        const support::StandardDeclaration declaration)
    {
        switch (entry.kind) {
        case 't':
            return standard_type(declaration);
        case 'r':
            return standard_type(declaration);
        case 'a': {
            auto* const attribute
                = make_object(vhpiAttrDeclK, entry.name, &package);
            attribute->full_name = library_member_full_name(
                "STD", "STANDARD", attribute->name);
            attribute->full_case_name = library_member_full_name(
                "std", "standard", attribute->case_name);
            attribute->type = catalog_type(entry.result);
            return attribute;
        }
        case 'f':
        case 'i': {
            auto* const function
                = make_object(vhpiFuncDeclK, entry.name, &package);
            function->predefined_subprogram = true;
            function->predefined_impure = entry.kind == 'i';
            function->full_name = library_member_full_name(
                "STD", "STANDARD", function->name);
            function->full_case_name = library_member_full_name(
                "std", "standard", function->case_name);
            function->type = catalog_type(entry.result);
            predefined_parameters(*function, entry.parameters);
            return function;
        }
        default:
            return nullptr;
        }
    }

    // The range record type of a scalar type, `X_range_record`, with the
    // elements Left, Right and Direction (16.3, 5.2.6): `declaration` is the
    // record's own catalog row, `base` the catalog's name of the scalar type.
    [[nodiscard]] Object* standard_range_record(
        const support::StandardDeclaration declaration,
        const std::string_view base)
    {
        const auto key = standard_type_key(declaration);
        if (const auto found = standard_types_.find(key);
            found != standard_types_.end()) {
            return found->second;
        }
        auto* const record = make_type(vhpiRecordTypeDeclK,
            std::string { base } + "_range_record", "std", "standard");
        auto& data = *record->type_data;
        data.storage = Storage::record;
        auto* const scalar = catalog_type(base);
        auto* const direction
            = standard_type(support::StandardDeclaration::range_direction);
        data.fields.push_back(Field { "LEFT", "Left", scalar });
        data.fields.push_back(Field { "RIGHT", "Right", scalar });
        data.fields.push_back(Field { "DIRECTION", "Direction", direction });
        standard_types_.emplace(key, record);
        return record;
    }

    // The declarations of STD.STANDARD for the design's standard, in the
    // order of 16.3: its types and subtypes, their predefined operations
    // (the implicit declarations the package lists in comments), the function
    // NOW and the attribute FOREIGN. A function the newer standard redeclares
    // (NOW) is listed once.
    [[nodiscard]] std::vector<Object*> standard_declarations(Object& package)
    {
        auto& cached = package.lists[ListKind::decls];
        if (!cached.empty()) {
            return cached;
        }
        const auto revision = standard_revision();
        const auto catalog = semantic::vhdl_standard_catalog();
        for (std::size_t row = 0U; row < catalog.size(); ++row) {
            const auto& entry = catalog[row];
            if (entry.since > revision
                || (entry.kind == 'i' && entry.since == 1987 && revision >= 1993)) {
                continue;
            }
            // Each catalog row is the StandardDeclaration row + 1.
            const auto declaration
                = static_cast<support::StandardDeclaration>(row + 1U);
            if (auto* const object = predefined_object(package, entry, declaration)) {
                cached.push_back(object);
            }
        }
        return cached;
    }

    [[nodiscard]] static Object* enclosing_process(Object& object) noexcept
    {
        for (auto* current = &object; current != nullptr;
             current = current->parent) {
            if (current->kind == vhpiProcessStmtK) {
                return current;
            }
        }
        return nullptr;
    }

    // The sequential statements of a process, loop statement or branch
    // (vhpiSeqStmts).
    [[nodiscard]] std::vector<Object*>& sequential_statements(Object& owner)
    {
        auto& result = owner.lists[ListKind::statements];
        if (!result.empty() || owner.body == nullptr) {
            return result;
        }
        for (const auto id : *owner.body) {
            const auto* const statement = hir_statement(id);
            if (statement != nullptr && sequential_kind(*statement)) {
                result.push_back(sequential_object(owner, *statement));
            }
        }
        return result;
    }

    [[nodiscard]] Object* sequential_object(
        Object& owner, const vhdl::Statement& statement)
    {
        const auto key = std::pair { TaggedChild::sequential,
            std::to_string(reinterpret_cast<std::uintptr_t>(&statement)) };
        if (const auto found = owner.tagged_children.find(key);
            found != owner.tagged_children.end()) {
            return found->second;
        }
        const bool loop = statement.kind == vhdl::StatementKind::loop;
        // A loop statement is named by its label, explicit or implicit
        // (IEEE 1076-2019 19.4.3); other statements by none.
        const auto& declared_label = loop && !statement.loop_label.empty()
            ? statement.loop_label
            : statement.label;
        auto label = declared_label;
        if (loop && label.empty()) {
            if (const auto found = loop_numbers_.find(&statement);
                found != loop_numbers_.end()) {
                label = "_L" + std::to_string(found->second);
            }
        }
        auto* const object = make_object(*sequential_kind(statement), label, &owner);
        object->statement = &statement;
        object->is_stmt = true;
        object->sequential = true;
        object->label_name = declared_label;
        object->source = statement.source;
        // A procedure call is named by the procedure (IEEE 1076-2019 19.4.3).
        if (statement.kind == vhdl::StatementKind::procedure_call) {
            const auto name = simple_name(!statement.procedure.spelling.empty()
                    ? std::string_view { statement.procedure.spelling }
                    : statement.procedure.text());
            object->name = name;
            object->case_name = name;
        }
        if (const auto* const process = enclosing_process(owner)) {
            if (loop && !label.empty()) {
                object->full_name = process->full_name + ":" + object->name;
                object->full_case_name
                    = process->full_case_name + ":" + object->case_name;
                object->path = process->path + "." + lower(label);
            }
        }
        if (loop) {
            object->body = &statement.statements;
            for (const auto id : statement.declarations) {
                if (const auto* const declaration = hir_.find_declaration(id)) {
                    object->region_declarations.push_back(declaration);
                }
            }
            // The loop parameter of a for loop (IEEE 1076-2019 19.11
            // Figure 40).
            if (object->kind == vhpiForLoopK
                && !object->region_declarations.empty()) {
                if (auto* const parameter
                    = declared(*object, *object->region_declarations.front())) {
                    object->parameter_child = parameter;
                }
            }
        }
        owner.tagged_children.emplace(key, object);
        return object;
    }

    // The branches of an if statement: the if and every elsif, then the else.
    // An else part that holds one if statement is an elsif only when the
    // parser made it one; `else if` is an else branch with an if statement.
    [[nodiscard]] std::vector<BranchPart> if_branches(
        const vhdl::Statement& statement) const
    {
        std::vector<BranchPart> result;
        const auto* node = &statement;
        while (node != nullptr) {
            result.push_back({ node, node->condition, &node->statements });
            const vhdl::Statement* next = nullptr;
            if (node->else_statements.size() == 1U) {
                const auto* const child = hir_statement(node->else_statements.front());
                if (child != nullptr
                    && child->kind == vhdl::StatementKind::conditional
                    && child->elsif_branch && !child->conditional_assignment) {
                    next = child;
                }
            }
            if (next == nullptr && !node->else_statements.empty()) {
                result.push_back({ nullptr, std::nullopt, &node->else_statements });
            }
            node = next;
        }
        return result;
    }

    // The conditional waveforms of a concurrent conditional signal
    // assignment (IEEE 1076-2019 11.6): the assignment of each part, with
    // its condition, none for the last part.
    [[nodiscard]] std::vector<BranchPart> conditional_waveform_parts(
        const vhdl::Statement& statement) const
    {
        std::vector<BranchPart> result;
        const auto* node = &statement;
        while (node != nullptr && node->kind == vhdl::StatementKind::conditional
            && node->conditional_assignment) {
            if (!node->statements.empty()) {
                if (const auto* const leaf = hir_statement(node->statements.front())) {
                    result.push_back({ leaf, node->condition, nullptr });
                }
            }
            const vhdl::Statement* next = nullptr;
            if (!node->else_statements.empty()) {
                const auto* const child = hir_statement(node->else_statements.front());
                if (child != nullptr
                    && child->kind == vhdl::StatementKind::conditional
                    && child->conditional_assignment) {
                    next = child;
                } else if (child != nullptr) {
                    result.push_back({ child, std::nullopt, nullptr });
                }
            }
            node = next;
        }
        return result;
    }

    // The signal assignment a concurrent conditional or selected signal
    // assignment holds first, which has the target and the delay mechanism.
    [[nodiscard]] const vhdl::Statement& assignment_of(
        const vhdl::Statement& statement) const
    {
        const vhdl::Statement* leaf = nullptr;
        if (statement.kind == vhdl::StatementKind::conditional
            && statement.conditional_assignment) {
            // The first part that assigns: an unaffected alternative of a
            // conditional variable assignment holds no statement.
            for (const auto* node = &statement; node != nullptr && leaf == nullptr;) {
                if (!node->statements.empty()) {
                    leaf = hir_statement(node->statements.front());
                    break;
                }
                const vhdl::Statement* next = nullptr;
                if (!node->else_statements.empty()) {
                    const auto* const child = hir_statement(node->else_statements.front());
                    if (child != nullptr && child->kind == vhdl::StatementKind::conditional
                        && child->conditional_assignment) {
                        next = child;
                    } else {
                        leaf = child;
                    }
                }
                node = next;
            }
        } else if (statement.kind == vhdl::StatementKind::selection
            && statement.selected_assignment && !statement.alternatives.empty()
            && !statement.alternatives.front().statements.empty()) {
            leaf = hir_statement(statement.alternatives.front().statements.front());
        }
        return leaf != nullptr ? *leaf : statement;
    }

    // The branches of an if or case statement (vhpiBranchs), the
    // conditional waveforms (vhpiCondWaveforms) or the selected waveforms
    // (vhpiSelectWaveforms) of a concurrent signal assignment.
    [[nodiscard]] std::vector<Object*>& branch_objects(
        Object& owner, const ListKind kind)
    {
        auto& result = owner.lists[kind];
        if (!result.empty() || owner.statement == nullptr) {
            return result;
        }
        const auto& statement = *owner.statement;
        const auto add = [&](const vhpiClassKindT object_kind) -> Object& {
            auto* const object = make_object(object_kind, "", &owner);
            object->part = result.size();
            result.push_back(object);
            return *object;
        };
        if (kind == ListKind::branches && owner.kind == vhpiIfStmtK) {
            for (const auto& part : if_branches(statement)) {
                auto& object = add(vhpiBranchK);
                object.statement = part.node != nullptr ? part.node : &statement;
                object.condition = part.condition;
                object.body = part.body;
                if (part.node != nullptr) {
                    object.source = part.node->source;
                }
                object.sequential = true;
            }
        } else if (kind == ListKind::branches) {
            for (const auto& alternative : statement.alternatives) {
                auto& object = add(vhpiBranchK);
                object.statement = &statement;
                object.alternative = &alternative;
                object.body = &alternative.statements;
                object.source = alternative.source;
                object.sequential = true;
            }
        } else if (kind == ListKind::cond_waveforms) {
            for (const auto& part : conditional_waveform_parts(statement)) {
                auto& object = add(vhpiCondWaveformK);
                object.statement = part.node;
                object.condition = part.condition;
                // The frontend's assignment of the first part carries no
                // source of its own; its waveform does.
                object.source = part.node->waveform.empty()
                    ? part.node->source
                    : part.node->waveform.front().source;
            }
        } else {
            for (const auto& alternative : statement.alternatives) {
                auto& object = add(vhpiSelectWaveformK);
                object.alternative = &alternative;
                object.statement = alternative.statements.empty()
                    ? nullptr
                    : hir_statement(alternative.statements.front());
                object.source = alternative.source;
            }
        }
        return result;
    }

    // The waveform elements of a signal assignment (vhpiWaveformElems); a
    // conditional or selected waveform holds the assignment of its part.
    [[nodiscard]] std::vector<Object*>& waveform_elements(Object& owner)
    {
        auto& result = owner.lists[ListKind::waveform_elems];
        const auto* const assignment = owner.statement;
        if (!result.empty() || assignment == nullptr) {
            return result;
        }
        const auto count = assignment->waveform.empty()
            ? (assignment->unaffected ? std::size_t { 1U } : std::size_t { })
            : assignment->waveform.size();
        for (std::size_t index = 0U; index < count; ++index) {
            auto* const object = make_object(vhpiWaveformElemK, "", &owner);
            object->statement = assignment;
            object->part = index;
            object->source = index < assignment->waveform.size()
                ? assignment->waveform[index].source
                : assignment->source;
            result.push_back(object);
        }
        return result;
    }

    // The choices of a case branch or selected waveform (vhpiChoices); the
    // choices that are ranges have no object.
    [[nodiscard]] std::vector<Object*>& choice_objects(Object& owner)
    {
        auto& result = owner.lists[ListKind::choices];
        if (!result.empty() || owner.alternative == nullptr) {
            return result;
        }
        for (const auto choice : owner.alternative->choices) {
            if (auto* const object = expression_object(owner, choice)) {
                result.push_back(object);
            }
        }
        if (owner.alternative->is_default) {
            auto* const others = make_object(vhpiOthersK, "others", &owner);
            others->source = owner.alternative->source;
            result.push_back(others);
        }
        return result;
    }

    // The signals a process or concurrent statement is sensitive to, or a
    // wait statement waits on (vhpiSensitivitys, vhpiSigNames). The
    // sensitivity of a concurrent statement is implicit and not listed.
    [[nodiscard]] std::vector<Object*> sensitivity_objects(Object& owner)
    {
        std::vector<Object*> result;
        const std::vector<vhdl::Sensitivity>* sensitivities = nullptr;
        if (owner.process != nullptr) {
            sensitivities = &owner.process->sensitivities;
        } else if (owner.statement != nullptr && owner.is_stmt) {
            sensitivities = &owner.statement->sensitivities;
        }
        if (sensitivities == nullptr) {
            return result;
        }
        for (const auto& sensitivity : *sensitivities) {
            Object* object = nullptr;
            if (sensitivity.expression) {
                object = expression_object(owner, *sensitivity.expression);
            }
            if (object == nullptr) {
                object = lookup_name(owner, sensitivity.signal);
            }
            if (object != nullptr) {
                result.push_back(object);
            }
        }
        return result;
    }

    // --- connectivity (IEEE 1076-2019 19.12) ---------------------------------------

    // Whether an object denotes a signal or a part of one.
    [[nodiscard]] static bool is_signal_object(const Object& object) noexcept
    {
        return object.signal && object.kind != vhpiDriverK
            && object.type != nullptr && object.type->type_data != nullptr;
    }

    // The scalar subelements of a signal object in left-to-right order;
    // each is a basic signal (19.12.2.1).
    void basic_leaves(Object& object, std::vector<Object*>& result,
        const std::size_t depth)
    {
        if (result.size() >= maximum_list_size
            || !is_signal_object(object)) {
            return;
        }
        switch (object.type->type_data->storage) {
        case Storage::array:
            for (auto* const element : indexed_names(&object)) {
                basic_leaves(*element, result, depth + 1U);
            }
            break;
        case Storage::record:
            for (auto* const element : selected_names(&object)) {
                basic_leaves(*element, result, depth + 1U);
            }
            break;
        default:
            result.push_back(&object);
            break;
        }
    }

    // The basic signals of a signal (vhpiBasicSignals).
    [[nodiscard]] std::vector<Object*> basic_signals(Object& object)
    {
        std::vector<Object*> result;
        basic_leaves(object, result, 0U);
        return result;
    }

    // The identifier at the start of a name's text.
    [[nodiscard]] static std::string_view leading_identifier(
        std::string_view text)
    {
        while (!text.empty()
            && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
            text.remove_prefix(1U);
        }
        if (!text.empty() && text.front() == '\\') {
            const auto end = text.find('\\', 1U);
            return end == std::string_view::npos ? text
                                                 : text.substr(0U, end + 1U);
        }
        std::size_t length { };
        while (length < text.size()
            && (std::isalnum(static_cast<unsigned char>(text[length])) != 0
                || text[length] == '_')) {
            ++length;
        }
        return text.substr(0U, length);
    }

    // The signal part a target or actual designates, down to its longest
    // static prefix (IEEE 1076-2019 14.7.2): literal indexes and bounds select
    // an element or slice, any other index or bound leaves the prefix.
    [[nodiscard]] Object* target_object(Object& scope,
        const semantic::ExpressionId id, const std::size_t depth)
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return nullptr;
        }
        switch (expression->kind) {
        case vhdl::ExpressionKind::index: {
            if (expression->operands.size() < 2U) {
                return nullptr;
            }
            auto* const prefix
                = target_object(scope, expression->operands[0], depth + 1U);
            if (prefix == nullptr) {
                return nullptr;
            }
            std::vector<std::int64_t> indexes;
            for (std::size_t operand = 1U; operand < expression->operands.size();
                 ++operand) {
                const auto index = integer_literal(expression->operands[operand]);
                if (!index) {
                    return prefix;
                }
                indexes.push_back(*index);
            }
            auto* const element = indexed(*prefix, indexes);
            return element != nullptr ? element : prefix;
        }
        case vhdl::ExpressionKind::slice: {
            if (expression->operands.size() != 3U) {
                return nullptr;
            }
            auto* const prefix
                = target_object(scope, expression->operands[0], depth + 1U);
            if (prefix == nullptr) {
                return nullptr;
            }
            const auto left = integer_literal(expression->operands[1]);
            const auto right = integer_literal(expression->operands[2]);
            if (!left || !right) {
                return prefix;
            }
            auto* const part = sliced(*prefix,
                Range { *left, *right, expression->range_direction == semantic::vhdl::WrittenRangeDirection::downto });
            return part != nullptr ? part : prefix;
        }
        default:
            return expression_object(scope, id);
        }
    }

    // The formal parameter a call's argument is associated with: by name,
    // or by position (IEEE 1076-2019 4.2.2.3, 9.3.7).
    [[nodiscard]] const vhdl::Declaration* call_formal(
        const vhdl::Statement& call, const std::size_t index) const
    {
        if (index >= call.procedure_arguments.size()) {
            return nullptr;
        }
        const auto* const callee = procedure_callee(call);
        if (callee == nullptr || !callee->callable) {
            return nullptr;
        }
        const auto& formals = callee->callable->formals;
        const auto& argument = call.procedure_arguments[index];
        if (argument.formal && !argument.formal->spelling.empty()) {
            const auto wanted = leading_identifier(argument.formal->spelling);
            for (const auto id : formals) {
                const auto* const candidate = hir_.find_declaration(id);
                if (candidate != nullptr && same_name(candidate->name, wanted)) {
                    return candidate;
                }
            }
            return nullptr;
        }
        return index < formals.size() ? hir_.find_declaration(formals[index])
                                      : nullptr;
    }

    // Whether a formal is a signal parameter of mode out.
    [[nodiscard]] static bool out_signal_parameter(
        const vhdl::Declaration* const formal) noexcept
    {
        return formal != nullptr
            && formal->object_class == vhdl::ObjectClass::signal
            && formal->direction == vhdl::Direction::output;
    }

    // The signals that the out and inout signal parameters of a procedure
    // call are associated with; the process holds a driver for each
    // (IEEE 1076-2019 4.2.2.3).
    void collect_call_targets(Object& scope, const vhdl::Statement& call,
        std::vector<Object*>& result)
    {
        for (std::size_t index = 0U; index < call.procedure_arguments.size();
             ++index) {
            const auto* const formal = call_formal(call, index);
            if (formal == nullptr
                || formal->object_class != vhdl::ObjectClass::signal
                || (formal->direction != vhdl::Direction::output
                    && formal->direction != vhdl::Direction::inout)) {
                continue;
            }
            if (hidden_target(call.procedure_arguments[index].actual)) {
                continue;
            }
            if (auto* const object = target_object(
                    scope, call.procedure_arguments[index].actual, 0U);
                object != nullptr && object->signal) {
                basic_leaves(*object, result, 0U);
            }
        }
    }

    // Whether a target names a formal parameter or a declaration of the
    // procedure body being searched, which is not a signal of the calling
    // process's scope.
    [[nodiscard]] bool hidden_target(
        const semantic::ExpressionId id, const std::size_t depth = 0U) const
    {
        if (callee_hidden_ == nullptr || callee_hidden_->empty()) {
            return false;
        }
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return false;
        }
        switch (expression->kind) {
        case vhdl::ExpressionKind::name: {
            const std::string_view text = expression->referenced_name
                    && !expression->referenced_name->spelling.empty()
                ? std::string_view { expression->referenced_name->spelling }
                : std::string_view { expression->text };
            return callee_hidden_->contains(lower(leading_identifier(text)));
        }
        case vhdl::ExpressionKind::index:
        case vhdl::ExpressionKind::slice:
            return !expression->operands.empty()
                && hidden_target(expression->operands[0], depth + 1U);
        default:
            return false;
        }
    }

    // The signals the body of a procedure a process calls assigns directly:
    // the process holds a driver for each (IEEE 1076-2019 14.7.2). The names
    // of the formals and of the body's own declarations hide signals of the
    // caller's scope; the procedures the body calls follow, each once along a
    // chain of calls.
    void collect_callee_targets(Object& owner, const vhdl::Declaration& callee,
        std::vector<Object*>& result)
    {
        auto* const body = body_of(callee);
        if (body == nullptr || body->body == nullptr
            || body->declaration == nullptr || !body->declaration->callable
            || std::ranges::find(callee_active_, body) != callee_active_.end()) {
            return;
        }
        std::set<std::string> hidden;
        for (const auto id : body->declaration->callable->formals) {
            if (const auto* const formal = hir_.find_declaration(id)) {
                hidden.insert(lower(formal->name));
            }
        }
        for (const auto* const declaration : body->region_declarations) {
            hidden.insert(lower(declared_name(*declaration)));
        }
        const auto* const outer = std::exchange(callee_hidden_, &hidden);
        callee_active_.push_back(body);
        collect_assigned(owner, *body->body, result, 0U);
        callee_active_.pop_back();
        callee_hidden_ = outer;
    }

    // The signal a procedure call associates with a formal signal parameter:
    // the actual of the argument for that formal (IEEE 1076-2019 4.2.2.3).
    [[nodiscard]] Object* signal_parameter_actual(
        Object& call, const vhdl::Declaration& formal)
    {
        // A function's signal parameters are associated the same way, with
        // the operands of the call (IEEE 1076-2019 4.2.2.3, 9.3.4: the
        // formal parameters of a function are of mode in).
        if (call.kind == vhpiFuncCallK && call.expression != nullptr) {
            const auto* const callee = callee_of(*call.expression);
            if (callee == nullptr || !callee->callable) {
                return nullptr;
            }
            auto* scope = call.parent;
            while (scope != nullptr && !is_declarative(*scope)) {
                scope = scope->parent;
            }
            if (scope == nullptr) {
                return nullptr;
            }
            const auto& names = call.expression->argument_names;
            const auto& formals = callee->callable->formals;
            const auto& operands = call.expression->operands;
            for (std::size_t index = 0U; index < operands.size(); ++index) {
                const vhdl::Declaration* candidate = nullptr;
                if (index < names.size() && !names[index].empty()) {
                    for (const auto id : formals) {
                        const auto* const named = hir_.find_declaration(id);
                        if (named != nullptr
                            && same_name(named->name, names[index])) {
                            candidate = named;
                            break;
                        }
                    }
                } else if (index < formals.size()) {
                    candidate = hir_.find_declaration(formals[index]);
                }
                if (candidate == nullptr || candidate->id != formal.id) {
                    continue;
                }
                auto* const actual
                    = frame_target(call, *scope, operands[index], 0U);
                return actual != nullptr && actual->signal ? actual : nullptr;
            }
            return nullptr;
        }
        if (call.statement == nullptr
            || call.statement->kind != vhdl::StatementKind::procedure_call) {
            return nullptr;
        }
        auto* scope = call.parent;
        while (scope != nullptr && !is_declarative(*scope)) {
            scope = scope->parent;
        }
        if (scope == nullptr) {
            return nullptr;
        }
        for (std::size_t index = 0U;
             index < call.statement->procedure_arguments.size(); ++index) {
            const auto* const candidate = call_formal(*call.statement, index);
            if (candidate == nullptr || candidate->id != formal.id) {
                continue;
            }
            // A call in the body of another subprogram may pass that
            // subprogram's own signal parameter, or an element or slice of
            // it, which denotes part of the signal the enclosing call was
            // given (4.2.2.3).
            auto* const actual = frame_target(call, *scope,
                call.statement->procedure_arguments[index].actual, 0U);
            return actual != nullptr && actual->signal ? actual : nullptr;
        }
        return nullptr;
    }

    // The signal part an actual of `call` designates: what `target_object`
    // finds, except that a signal parameter of the subprogram whose body
    // holds the call, with a literal index, slice or record element applied
    // to it, is the part of the signal the enclosing call's frame bound it
    // to (IEEE 1076-2019 4.2.2.3, 14.6 b).
    [[nodiscard]] Object* frame_target(Object& call, Object& scope,
        const semantic::ExpressionId id, const std::size_t depth)
    {
        auto* const direct = target_object(scope, id, 0U);
        if (direct != nullptr && direct->signal) {
            return direct;
        }
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return nullptr;
        }
        switch (expression->kind) {
        case vhdl::ExpressionKind::index: {
            if (expression->operands.size() < 2U) {
                return nullptr;
            }
            auto* const base
                = frame_target(call, scope, expression->operands[0], depth + 1U);
            if (base == nullptr) {
                return nullptr;
            }
            std::vector<std::int64_t> indexes;
            for (std::size_t operand = 1U; operand < expression->operands.size();
                 ++operand) {
                const auto index
                    = static_integer(scope, expression->operands[operand]);
                if (!index) {
                    return nullptr;
                }
                indexes.push_back(*index);
            }
            return indexed(*base, indexes);
        }
        case vhdl::ExpressionKind::slice: {
            if (expression->operands.size() != 3U) {
                return nullptr;
            }
            auto* const base
                = frame_target(call, scope, expression->operands[0], depth + 1U);
            const auto left = static_integer(scope, expression->operands[1]);
            const auto right = static_integer(scope, expression->operands[2]);
            if (base == nullptr || !left || !right) {
                return nullptr;
            }
            return sliced(*base,
                Range { *left, *right, expression->range_direction == semantic::vhdl::WrittenRangeDirection::downto });
        }
        case vhdl::ExpressionKind::name: {
            // `x.f.g`: the record elements of a signal parameter.
            std::vector<Object*> chain;
            auto* root = direct;
            while (root != nullptr && root->kind == vhpiSelectedNameK
                && root->parent != nullptr) {
                chain.push_back(root);
                root = root->parent;
            }
            if (root == nullptr || root->signal
                || root->kind != vhpiSigParamDeclK
                || root->declaration == nullptr) {
                return nullptr;
            }
            auto* current = enclosing_frame_parameter(call, *root);
            for (auto link = chain.rbegin();
                 current != nullptr && link != chain.rend(); ++link) {
                // The element the link selected, by its position
                // (selected_at sets the suffix declaration).
                const auto* const suffix = (*link)->suffix;
                current = suffix != nullptr && suffix->position >= 0
                    ? selected_at(*current,
                          static_cast<std::size_t>(suffix->position))
                    : nullptr;
            }
            return current;
        }
        default:
            return nullptr;
        }
    }

    // The signal parameter `parameter` of the running call that made `call`,
    // as that call's frame elaborated it: the call below this one on the
    // process's stack, when the parameter is a formal of its subprogram
    // (IEEE 1076-2019 14.6 b, 19.12.2.2 c).
    [[nodiscard]] Object* enclosing_frame_parameter(
        Object& call, Object& parameter)
    {
        const auto* const inner = current_frame(call);
        if (inner == nullptr || inner->frame_level == 0U
            || parameter.declaration == nullptr) {
            return nullptr;
        }
        auto* const outer
            = frame_object(inner->frame_process, inner->frame_level - 1U);
        if (outer == nullptr || !frame_formal(*outer, *parameter.declaration)) {
            return nullptr;
        }
        return bound_declaration(*outer, parameter);
    }

    // The frame-bound signal parameter a signal object is, or is a part of.
    [[nodiscard]] static Object* signal_parameter_root(Object& object) noexcept
    {
        auto* root = &object;
        while (root->parent != nullptr
            && (root->kind == vhpiIndexedNameK
                || root->kind == vhpiSelectedNameK
                || root->kind == vhpiSliceNameK)) {
            root = root->parent;
        }
        return root->kind == vhpiSigParamDeclK && root->activation != nullptr
                && root->activation->frame_call != nullptr
                && root->declaration != nullptr
            ? root
            : nullptr;
    }

    // The basic signal of the actual that a basic signal of a formal signal
    // parameter of a running call stands for (IEEE 1076-2019 19.12.2.2 c).
    [[nodiscard]] Object* formal_actual_basic(Object& basic)
    {
        auto* const root = signal_parameter_root(basic);
        if (root == nullptr) {
            return nullptr;
        }
        auto* const actual = signal_parameter_actual(
            *root->activation->frame_call, *root->declaration);
        if (actual == nullptr) {
            return nullptr;
        }
        for (auto* const candidate : basic_signals(*actual)) {
            if (candidate->signal == basic.signal
                && candidate->offset == basic.offset) {
                auto* result = canonical_basic(*candidate);
                // An actual that is itself a formal signal parameter of an
                // enclosing call denotes that call's actual in turn (4.2.2.3):
                // follow the chain of calls to the basic signal of a declared
                // signal. Each step moves to an enclosing frame, so the
                // chain ends.
                while (auto* const outer = formal_actual_basic(*result)) {
                    result = outer;
                }
                return result;
            }
        }
        return nullptr;
    }

    // The driver the process that makes a call holds for the actual of an
    // out or inout formal signal parameter: the driver for the formal
    // (IEEE 1076-2019 4.2.2.3, 19.12.2.2 c).
    [[nodiscard]] std::vector<Object*> formal_drivers(Object& basic)
    {
        std::vector<Object*> result;
        auto* const root = signal_parameter_root(basic);
        auto* const actual = formal_actual_basic(basic);
        if (root == nullptr || actual == nullptr
            || root->declaration->direction == vhdl::Direction::input) {
            return result;
        }
        // The process that runs the chain of calls holds the driver, also
        // when the call is in the body of another subprogram.
        auto* owner = process_object(root->activation->frame_process);
        if (owner == nullptr) {
            owner = root->activation->frame_call;
            while (owner != nullptr && owner->kind != vhpiProcessStmtK
                && !(owner->is_stmt && !owner->sequential)) {
                owner = owner->parent;
            }
        }
        if (owner == nullptr) {
            return result;
        }
        for (auto* const driver : process_drivers(*owner)) {
            if (driver->basic == actual) {
                result.push_back(driver);
            }
        }
        return result;
    }

    // The signals a target names, as basic signals: names, indexed names,
    // slices and aggregates of those, to the longest static prefix.
    void collect_targets(Object& scope, const semantic::ExpressionId id,
        std::vector<Object*>& result, const std::size_t depth)
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return;
        }
        if (expression->kind == vhdl::ExpressionKind::aggregate) {
            for (const auto& association : expression->associations) {
                collect_targets(scope, association.value, result, depth + 1U);
            }
            for (const auto operand : expression->operands) {
                collect_targets(scope, operand, result, depth + 1U);
            }
            return;
        }
        if (hidden_target(id)) {
            return;
        }
        if (auto* const object = target_object(scope, id, 0U);
            object != nullptr && object->signal) {
            basic_leaves(*object, result, 0U);
        }
    }

    // The signals the signal assignments of a statement and of the
    // statements inside it target (14.7.2), and those its procedure calls
    // associate with out and inout signal parameters, and the signals the
    // bodies of the procedures it calls assign directly.
    void collect_statement_targets(Object& owner, const vhdl::Statement& statement,
        std::vector<Object*>& result, const std::size_t depth)
    {
        if (statement.kind == vhdl::StatementKind::signal_assignment
            && statement.target) {
            collect_targets(owner, *statement.target, result, 0U);
        }
        if (statement.kind == vhdl::StatementKind::procedure_call) {
            collect_call_targets(owner, statement, result);
            if (const auto* const callee = procedure_callee(statement)) {
                collect_callee_targets(owner, *callee, result);
            }
        }
        collect_assigned(owner, statement.statements, result, depth + 1U);
        collect_assigned(owner, statement.else_statements, result, depth + 1U);
        for (const auto& alternative : statement.alternatives) {
            collect_assigned(owner, alternative.statements, result, depth + 1U);
        }
    }

    void collect_assigned(Object& owner,
        const std::vector<semantic::StatementId>& statements,
        std::vector<Object*>& result, const std::size_t depth)
    {
        for (const auto id : statements) {
            if (const auto* const statement = hir_statement(id)) {
                collect_statement_targets(owner, *statement, result, depth);
            }
        }
    }

    // The basic signal of a declared signal that a scalar subelement name
    // stands for: an element of a slice is the element of the signal.
    [[nodiscard]] Object* canonical_basic(Object& leaf)
    {
        auto* root = &leaf;
        while (root->parent != nullptr
            && (root->kind == vhpiIndexedNameK || root->kind == vhpiSelectedNameK
                || root->kind == vhpiSliceNameK)) {
            root = root->parent;
        }
        if (root == &leaf) {
            return &leaf;
        }
        for (auto* const candidate : basic_signals(*root)) {
            if (candidate->signal == leaf.signal && candidate->offset == leaf.offset) {
                return candidate;
            }
        }
        return &leaf;
    }

    // The drivers of a process or of a concurrent statement equivalent to
    // one: a driver for each scalar subelement of each signal it assigns
    // (IEEE 1076-2019 14.7.2, 19.12.1).
    [[nodiscard]] std::vector<Object*>& process_drivers(Object& owner)
    {
        auto& result = owner.lists[ListKind::drivers];
        if (!result.empty() || !owner.is_stmt || owner.sequential
            || (owner.process == nullptr && owner.statement == nullptr)) {
            return result;
        }
        std::vector<Object*> targets;
        if (owner.process != nullptr) {
            collect_assigned(owner, owner.process->statements, targets, 0U);
        } else {
            collect_statement_targets(owner, *owner.statement, targets, 0U);
        }
        std::set<std::pair<SignalId, std::size_t>> seen;
        for (auto* const target : targets) {
            if (!seen.emplace(*target->signal, target->offset).second) {
                continue;
            }
            auto* const driver = make_object(vhpiDriverK, "", &owner);
            driver->basic = canonical_basic(*target);
            driver->signal = target->signal;
            driver->offset = target->offset;
            driver->type = target->type;
            result.push_back(driver);
        }
        return result;
    }

    // The innermost region that declares the signal an object denotes.
    [[nodiscard]] static Object* declaring_region(const Object& object) noexcept
    {
        auto* region = object.parent;
        while (region != nullptr && !is_region(*region)) {
            region = region->parent;
        }
        return region;
    }

    // Whether a basic signal lies within the bits of another signal object.
    [[nodiscard]] static bool covers(const Object& whole, const Object& part)
    {
        if (!whole.signal || !part.signal || *whole.signal != *part.signal
            || whole.type == nullptr || part.type == nullptr) {
            return false;
        }
        return whole.offset <= part.offset
            && part.offset + width_of(*part.type)
            <= whole.offset + width_of(*whole.type);
    }

    // The processes and concurrent statements of a region and of the
    // blocks and generate statements inside it; the places a signal declared
    // in the region can be assigned or read directly (IEEE 1076-2019 14.7.2).
    void region_members(Object& region, std::vector<Object*>& result,
        const std::size_t depth)
    {
        for (auto* const member : concurrent_statements(region)) {
            if (member->process != nullptr || member->statement != nullptr) {
                result.push_back(member);
            }
        }
        for (auto* const inner : child_statements(region)) {
            region_members(*inner, result, depth + 1U);
        }
    }

    // The drivers of a basic signal (vhpiDrivers, vhpiLocalContributors).
    [[nodiscard]] std::vector<Object*> signal_drivers(Object& basic)
    {
        std::vector<Object*> result;
        auto* const region = declaring_region(basic);
        if (region == nullptr || !basic.signal) {
            return result;
        }
        std::vector<Object*> members;
        region_members(*region, members, 0U);
        for (auto* const member : members) {
            for (auto* const driver : process_drivers(*member)) {
                if (driver->signal == basic.signal && driver->offset == basic.offset) {
                    result.push_back(driver);
                }
            }
        }
        // The drivers of foreign processes (IEEE 1076-2019 23.6).
        for (auto* const driver : created_drivers_) {
            if (driver->signal == basic.signal && driver->offset == basic.offset) {
                result.push_back(driver);
            }
        }
        return result;
    }

    // The local contributors of a basic signal, appended to `result`: the
    // drivers, the ports and conversions associated with the signal, and a
    // default expression when it has no source (IEEE 1076-2019 19.12.2.2).
    // A formal signal parameter of mode in or inout has those of the actual
    // signal it is associated with; one of mode out has the driver for the
    // formal (19.12.2.2 c).
    void local_contributors(Object& basic, std::vector<Object*>& result)
    {
        if (signal_parameter_root(basic) != nullptr) {
            if (signal_parameter_root(basic)->declaration->direction
                == vhdl::Direction::output) {
                const auto drivers = formal_drivers(basic);
                result.insert(result.end(), drivers.begin(), drivers.end());
            } else if (auto* const actual = formal_actual_basic(basic)) {
                std::vector<Object*> inherited;
                local_contributors(*actual, inherited);
                for (auto* const contributor : inherited) {
                    if (std::ranges::find(result, contributor) == result.end()) {
                        result.push_back(contributor);
                    }
                }
            }
            return;
        }
        const auto first = result.size();
        const auto drivers = signal_drivers(basic);
        result.insert(result.end(), drivers.begin(), drivers.end());
        for (auto* const other : connection_objects(basic, true)) {
            if (std::ranges::find(result, other) == result.end()) {
                result.push_back(other);
            }
        }
        if (result.size() == first && basic.declaration != nullptr
            && basic.declaration->form == vhdl::DeclarationForm::signal
            && basic.declaration->initializer) {
            if (auto* const region = declaring_region(basic)) {
                if (auto* const initial = expression_object(
                        *region, *basic.declaration->initializer)) {
                    result.push_back(initial);
                }
            }
        }
    }

    // The drivers of a signal: those of its basic signals.
    [[nodiscard]] std::vector<Object*> drivers_of(Object& object)
    {
        std::vector<Object*> result;
        if (object.kind == vhpiProcessStmtK || (object.is_stmt && !object.sequential)) {
            return process_drivers(object);
        }
        for (auto* const basic : basic_signals(object)) {
            // The driver of a formal signal parameter is the one its call's
            // process holds for the actual (19.12.2.2 c).
            const auto drivers = signal_parameter_root(*basic) != nullptr
                ? formal_drivers(*basic)
                : signal_drivers(*basic);
            result.insert(result.end(), drivers.begin(), drivers.end());
        }
        return result;
    }

    // --- port associations (IEEE 1076-2019 19.10, 19.12.2) ---------------------------

    // What a port association element connects: the port, or the part of one,
    // that the formal part designates and the signal, part of a signal or
    // expression that the actual part designates, with the conversions of
    // either part.
    struct PortConnection {
        Object* formal { };
        Object* actual { };
        Object* formal_conversion { };
        Object* actual_conversion { };
        bool actual_signal { };
        bool open { };
    };

    // The port map of an instance or block statement.
    [[nodiscard]] const std::vector<vhdl::Association>* port_map_of(
        const Object& region) const
    {
        if (region.static_instance != nullptr) {
            return &region.static_instance->port_map;
        }
        if (region.generate != nullptr) {
            return region.generate->kind == vhdl::GenerateKind::block
                ? &region.generate->port_map
                : nullptr;
        }
        if (region.kind != vhpiCompInstStmtK || region.occurrence == nullptr
            || !region.occurrence->source_instance || region.unit == nullptr) {
            return nullptr;
        }
        const auto* const instance = hir_.find_instance(*region.occurrence->source_instance);
        return instance != nullptr ? &instance->port_map : nullptr;
    }

    // The generic map of an instance or block statement.
    [[nodiscard]] const std::vector<vhdl::Association>* generic_map_of(
        const Object& region) const
    {
        if (region.static_instance != nullptr) {
            return &region.static_instance->generic_map;
        }
        if (region.generate != nullptr) {
            return region.generate->kind == vhdl::GenerateKind::block
                ? &region.generate->generic_map
                : nullptr;
        }
        if (region.kind != vhpiCompInstStmtK || region.occurrence == nullptr
            || !region.occurrence->source_instance || region.unit == nullptr) {
            return nullptr;
        }
        const auto* const instance = hir_.find_instance(*region.occurrence->source_instance);
        return instance != nullptr ? &instance->generic_map : nullptr;
    }

    // The association elements of a port map or a generic map of an instance,
    // a block statement or a component configuration, in order
    // (vhpiPortAssocs, vhpiGenericAssocs).
    // Whether an actual is the aggregate the parser makes of the individual
    // associations of one formal (`d(7) => x, d(6 downto 0) => y`).
    // Whether an actual is the reserved word OPEN (IEEE 1076-2019
    // 6.5.7.1): a name node that is no name (vhdl::open_actual).
    [[nodiscard]] bool is_open_expression(const semantic::ExpressionId id) const
    {
        const auto* const expression = hir_expression(id);
        return expression != nullptr && vhdl::open_actual(*expression);
    }

    [[nodiscard]] bool is_formal_subelements(
        const semantic::ExpressionId id) const
    {
        const auto* const expression = hir_expression(id);
        return expression != nullptr
            && expression->kind == vhdl::ExpressionKind::aggregate
            && expression->marker
                == support::ExpressionMarker::vhdl_formal_subelements;
    }

    // The source text of a choice of a formal subelement: a literal index
    // or a range `left to right`.
    [[nodiscard]] std::string choice_text(const semantic::ExpressionId id) const
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return { };
        }
        if (expression->kind == vhdl::ExpressionKind::binary
            && expression->operands.size() == 2U) {
            return choice_text(expression->operands[0]) + " " + expression->text
                + " " + choice_text(expression->operands[1]);
        }
        return expression->text;
    }

    // The association elements of an individually associated formal, one per
    // part, in the order written (IEEE 1076-2019 6.5.7.1, 19.12.2.2): the
    // formal part of each is the formal's name followed by its record
    // elements and indexes or slices.
    void expand_subelements(Object& region, const vhdl::Association& association,
        const std::string& prefix, const std::vector<std::uint32_t>& elements,
        const semantic::ExpressionId aggregate, const std::size_t depth,
        std::vector<Object*>& result)
    {
        const auto* const expression = hir_expression(aggregate);
        if (expression == nullptr) {
            return;
        }
        for (std::size_t position_in_group { };
             position_in_group < expression->associations.size(); ++position_in_group) {
            const auto& part = expression->associations[position_in_group];
            const bool index = part.choice_marker
                == support::ExpressionMarker::vhdl_array_choice;
            std::string text = prefix;
            auto part_elements = elements;
            if (index) {
                text += "(";
                for (std::size_t position = 0U; position < part.choices.size();
                     ++position) {
                    text += (position == 0U ? "" : ", ")
                        + choice_text(part.choices[position]);
                }
                text += ")";
            } else {
                // The element goes by the position analysis stored for the
                // choice (formal_elements); the text keeps only the step.
                text += ".";
                part_elements.push_back(
                    part.record_element.value_or(kNoElement));
            }
            if (is_formal_subelements(part.value)) {
                expand_subelements(region, association, text, part_elements,
                    part.value, depth + 1U, result);
                continue;
            }
            auto* const object = make_object(vhpiAssocElemK, "", &region);
            object->position = static_cast<std::int64_t>(result.size());
            object->port_association = &association;
            object->actual = part.value;
            object->formal_text = std::move(text);
            object->formal_elements = std::move(part_elements);
            if (association.formal_conversion && depth == 0U
                && position_in_group < association.formal_conversion_calls.size()) {
                object->conversion_call
                    = association.formal_conversion_calls[position_in_group];
            }
            // A conversion group's part converts the port its choice
            // names; any other part belongs to the association's formal.
            const auto* const choice = association.formal_conversion
                    && part.choices.size() == 1U
                ? hir_expression(part.choices.front())
                : nullptr;
            object->formal_declaration = association.formal_conversion
                ? (choice != nullptr && choice->referenced_name
                          && choice->referenced_name->selected
                      ? hir_.find_declaration(*choice->referenced_name->selected)
                      : nullptr)
                : stored_formal(association);
            object->named = true;
            object->source = part.source;
            result.push_back(object);
        }
    }

    [[nodiscard]] std::vector<Object*>& associations(
        Object& region, const bool generic)
    {
        auto& result
            = region.lists[generic ? ListKind::generic_assocs
                                   : ListKind::port_assocs];
        if (!result.empty()) {
            return result;
        }
        const std::vector<vhdl::Association>* map = nullptr;
        if (region.component_config != nullptr) {
            map = generic ? &region.component_config->binding.generic_map
                          : &region.component_config->binding.port_map;
        } else {
            map = generic ? generic_map_of(region) : port_map_of(region);
        }
        if (map == nullptr) {
            return result;
        }
        for (std::size_t index = 0U; index < map->size(); ++index) {
            const auto& association = (*map)[index];
            if (!generic && association.formal && association.expression
                && is_formal_subelements(*association.expression)) {
                expand_subelements(region, association, association.formal->spelling,
                    { }, *association.expression, 0U, result);
                continue;
            }
            auto* const object = make_object(vhpiAssocElemK, "", &region);
            object->position = static_cast<std::int64_t>(result.size());
            object->port_association = &association;
            object->generic_association = generic;
            object->actual = association.expression;
            object->named
                = association.formal && !association.formal->spelling.empty();
            object->source = association.source;
            result.push_back(object);
        }
        return result;
    }

    // The association elements of a port map, in order (vhpiPortAssocs).
    [[nodiscard]] std::vector<Object*>& port_associations(Object& region)
    {
        return associations(region, false);
    }

    // The entity declaration a binding indication names, if it binds an
    // entity (IEEE 1076-2019 7.3.2.2).
    [[nodiscard]] const vhdl::Unit* binding_entity(
        const vhdl::BindingIndication& binding) const
    {
        if (binding.kind != vhdl::BindingKind::entity) {
            return nullptr;
        }
        auto text = binding.entity.text();
        const auto dot = text.rfind('.');
        const auto leaf = dot == std::string_view::npos
            ? text
            : text.substr(dot + 1U);
        const auto library = dot == std::string_view::npos
            ? std::string_view { }
            : text.substr(0U, dot);
        const auto library_dot = library.rfind('.');
        const auto library_name = library_dot == std::string_view::npos
            ? library
            : library.substr(library_dot + 1U);
        for (const auto* const c : units_named(leaf)) {
            if (c->kind == vhdl::UnitKind::entity && same_name(c->name, leaf)
                && (library_name.empty() || same_name(c->library, library_name))) {
                return c;
            }
        }
        return nullptr;
    }

    // The component configuration object of a configuration specification of
    // an architecture body (class compConfig, IEEE 1076-2019 19.5): its
    // region declarations are the generics and ports of the entity its
    // binding indication names, the formals of its maps.
    [[nodiscard]] Object* config_spec_object(Object& architecture,
        const vhdl::ComponentConfiguration& specification)
    {
        const auto key = std::pair { TaggedChild::configuration_specification,
            std::to_string(reinterpret_cast<std::uintptr_t>(&specification)) };
        if (const auto found = architecture.tagged_children.find(key);
            found != architecture.tagged_children.end()) {
            return found->second;
        }
        auto* const object
            = make_object(vhpiCompConfigK, "", &architecture);
        object->component_config = &specification;
        object->entity = binding_entity(specification.binding);
        if (object->entity != nullptr) {
            for (const auto id : object->entity->declarations) {
                if (const auto* const declaration = hir_.find_declaration(id)) {
                    object->region_declarations.push_back(declaration);
                }
            }
        }
        architecture.tagged_children.emplace(key, object);
        return object;
    }

    // The configuration specifications of an architecture body, in order
    // (vhpiConfigSpecs).
    [[nodiscard]] std::vector<Object*> config_specs(Object& architecture)
    {
        std::vector<Object*> result;
        if (architecture.kind != vhpiArchBodyK || architecture.unit == nullptr) {
            return result;
        }
        for (const auto& specification :
            architecture.unit->component_configurations) {
            result.push_back(config_spec_object(architecture, specification));
        }
        return result;
    }

    // Whether a configuration specification applies to an instantiation
    // statement (IEEE 1076-2019 7.3.2.1).
    [[nodiscard]] static bool specification_applies(
        const vhdl::ComponentConfiguration& specification,
        const vhdl::Instance& source)
    {
        return same_name(specification.component.text(), source.target.text())
            && (specification.selection != vhdl::InstanceSelection::labels
                || std::ranges::any_of(specification.labels,
                    [&](const std::string& label) {
                        return same_name(label, source.name);
                    }));
    }

    // The configuration specification that binds a component instantiation
    // (vhpiConfigSpec); none when the binding is the default one.
    [[nodiscard]] Object* config_spec_of(Object& instance)
    {
        const auto* const source = instantiation_of(instance);
        if (source == nullptr || !source->component || source->configuration) {
            return nullptr;
        }
        for (auto* region = instance.parent; region != nullptr;
             region = region->parent) {
            if (region->unit == nullptr) {
                continue;
            }
            auto* const architecture = design_unit_object(*region);
            if (architecture == nullptr || architecture->unit == nullptr) {
                return nullptr;
            }
            for (const auto& specification :
                architecture->unit->component_configurations) {
                if (specification_applies(specification, *source)) {
                    auto* const object
                        = config_spec_object(*architecture, specification);
                    if (object->instance == nullptr) {
                        object->instance = &instance;
                    }
                    return object;
                }
            }
            return nullptr;
        }
        return nullptr;
    }

    // The part of a port that one parenthesized group of a formal part
    // selects: a literal slice or literal indexes.
    [[nodiscard]] Object* designated_group(Object& base, std::string_view group)
    {
        if (const auto range = parse_slice(group)) {
            return sliced(base, *range);
        }
        std::vector<std::int64_t> indexes;
        while (!group.empty()) {
            while (!group.empty() && group.front() == ' ') {
                group.remove_prefix(1U);
            }
            std::int64_t value { };
            const auto parsed = std::from_chars(
                group.data(), group.data() + group.size(), value);
            if (parsed.ec != std::errc { }) {
                return nullptr;
            }
            indexes.push_back(value);
            group.remove_prefix(
                static_cast<std::size_t>(parsed.ptr - group.data()));
            while (!group.empty() && group.front() == ' ') {
                group.remove_prefix(1U);
            }
            if (!group.empty()) {
                if (group.front() != ',') {
                    return nullptr;
                }
                group.remove_prefix(1U);
            }
        }
        return indexes.empty() ? nullptr : indexed(base, indexes);
    }

    // The part of a port that `rest` (what follows the port name in a formal
    // part) selects: nothing, or a chain of literal indexes, literal slices
    // and record elements (`(1)(2)`, `.f`, `.f(1)`, `(0).f(1 to 2)`), each
    // applied to the part before it (IEEE 1076-2019 6.5.7.1, 6.5.7.3). Each
    // `.` step selects the element at the next of `elements` (the positions
    // analysis stored, Object::formal_elements), never by a spelling.
    [[nodiscard]] Object* designated_part(Object& base, std::string_view rest,
        std::span<const std::uint32_t> elements)
    {
        Object* current = &base;
        for (;;) {
            while (!rest.empty() && rest.front() == ' ') {
                rest.remove_prefix(1U);
            }
            if (rest.empty()) {
                return current;
            }
            if (rest.front() == '.') {
                rest.remove_prefix(1U);
                if (elements.empty()) {
                    return nullptr;
                }
                current = selected_at(*current, elements.front());
                elements = elements.subspan(1U);
                if (current == nullptr) {
                    return nullptr;
                }
                continue;
            }
            if (rest.front() != '(') {
                return nullptr;
            }
            std::size_t depth { };
            std::size_t close { };
            for (; close < rest.size(); ++close) {
                if (rest[close] == '(') {
                    ++depth;
                } else if (rest[close] == ')' && --depth == 0U) {
                    break;
                }
            }
            if (close >= rest.size()) {
                return nullptr;
            }
            current = designated_group(*current, rest.substr(1U, close - 1U));
            if (current == nullptr) {
                return nullptr;
            }
            rest.remove_prefix(close + 1U);
        }
    }

    // A conversion in a port association (IEEE 1076-2019 19.12.2.2): a type
    // conversion (class typeConv) or a conversion function call (convFunc).
    [[nodiscard]] Object* conversion_object(Object& scope,
        const std::string_view name, const bool function,
        const std::pair<TaggedChild, std::string>& key)
    {
        if (const auto found = scope.tagged_children.find(key);
            found != scope.tagged_children.end()) {
            return found->second;
        }
        auto* const object
            = make_object(function ? vhpiConvFuncK : vhpiTypeConvK, name, &scope);
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        scope.tagged_children.emplace(key, object);
        return object;
    }

    // The port part a formal part designates; a conversion function or type
    // mark around the port name is recorded in `conversion`, of the class
    // the association's stored conversion name decides (`conversion_mark`,
    // Association::conversion: the function or type mark F of
    // `F(formal_designator)` as analysis resolved it, 6.5.7.1, 12.3).
    [[nodiscard]] Object* named_formal(Object& region, std::string_view text,
        const std::span<const std::uint32_t> elements,
        Object*& conversion, const std::size_t depth,
        const vhdl::DeclarationForm form,
        const vhdl::Name* const conversion_mark,
        const vhdl::Declaration* const formal, const bool converted)
    {
        const auto name = leading_identifier(text);
        if (name.empty()) {
            return nullptr;
        }
        auto rest = text.substr(
            static_cast<std::size_t>(name.data() - text.data()) + name.size());
        // The formal designator: the declaration analysis stored for it
        // (12.3), a formal of the region of the kind the map associates.
        if (!converted) {
            const auto* const local
                = formal != nullptr && formal->form == form
                ? region_formal(region, *formal)
                : nullptr;
            auto* const port
                = local != nullptr ? declared(region, *local) : nullptr;
            return port != nullptr ? designated_part(*port, rest, elements)
                                   : nullptr;
        }
        // `conversion(port part)`.
        while (!rest.empty() && rest.front() == ' ') {
            rest.remove_prefix(1U);
        }
        while (!rest.empty() && rest.back() == ' ') {
            rest.remove_suffix(1U);
        }
        if (!rest.starts_with('(') || !rest.ends_with(')')) {
            return nullptr;
        }
        auto* const part = named_formal(
            region, rest.substr(1U, rest.size() - 2U), elements, conversion,
            depth + 1U,
            form, nullptr, formal, false);
        if (part != nullptr && conversion == nullptr) {
            // A type mark makes a type conversion (class typeConv), any
            // other name a conversion function (convFunc, 19.12.2.2).
            const bool function = conversion_mark == nullptr
                || type_of_mark(*conversion_mark) == nullptr;
            conversion = conversion_object(region, name, function,
                std::pair { TaggedChild::formal_conversion, lower(name) });
        }
        return part;
    }

    // The declaration of `region` a stored formal denotes: the formal
    // itself when it is one of the region's declarations; for the instance
    // of a component bound to an entity (whose declarations are the
    // entity's), the formal is the component's local, and the binding
    // indication associates it with an entity formal. A configuration
    // specification whose binding indication writes a generic or port map
    // associates each entity formal with the local its actual names
    // (IEEE 1076-2019 7.3.2.1, 6.5.7.1); an omitted map is the default one,
    // which associates the entity formal of the same simple name (7.3.3;
    // identifier equality, 15.4).
    [[nodiscard]] const vhdl::Declaration* region_formal(
        Object& region, const vhdl::Declaration& formal)
    {
        auto [entry, inserted] = region_formals_.try_emplace(&region);
        auto& index = entry->second;
        if (inserted) {
            for (const auto* const declaration : region.region_declarations) {
                index.members.insert(declaration);
                index.by_symbol.try_emplace(
                    support::vhdl_symbol(declaration->name).index(), declaration);
            }
            const auto* const specification = region.kind == vhpiCompInstStmtK
                ? config_spec_of(region)
                : nullptr;
            if (specification != nullptr
                && specification->component_config != nullptr) {
                const auto& binding = specification->component_config->binding;
                index.generic_map_written = !binding.generic_map.empty();
                index.port_map_written = !binding.port_map.empty();
                for (const auto* const map : { &binding.generic_map, &binding.port_map }) {
                    for (const auto& association : *map) {
                        const auto* const entity_formal = stored_formal(association);
                        const auto* const actual = association.expression
                            ? hir_expression(*association.expression)
                            : nullptr;
                        if (entity_formal != nullptr && actual != nullptr
                            && actual->kind == vhdl::ExpressionKind::name
                            && actual->referenced_name
                            && actual->referenced_name->selected) {
                            index.by_local.try_emplace(
                                actual->referenced_name->selected->value(),
                                entity_formal);
                        }
                    }
                }
            }
        }
        if (index.members.contains(&formal)) {
            return &formal;
        }
        if (formal.form == vhdl::DeclarationForm::port
                ? index.port_map_written
                : index.generic_map_written) {
            const auto bound = index.by_local.find(formal.id.value());
            return bound != index.by_local.end() && bound->second->form == formal.form
                ? bound->second
                : nullptr;
        }
        const auto found
            = index.by_symbol.find(support::vhdl_symbol(formal.name).index());
        return found != index.by_symbol.end() && found->second->form == formal.form
            ? found->second
            : nullptr;
    }

    // The generic or port at `position` of the component declaration a
    // component instantiation names, as analysis stored it on the
    // instantiated unit's name (11.7.1, 6.8); none when it stored none.
    [[nodiscard]] const vhdl::Declaration* component_local(
        const vhdl::Instance& source, const vhdl::DeclarationForm form,
        const std::int64_t position) const
    {
        const auto* const component = source.target.selected
            ? hir_.find_declaration(*source.target.selected)
            : nullptr;
        if (component == nullptr || !component->component || position < 0) {
            return nullptr;
        }
        const auto& locals = form == vhdl::DeclarationForm::port
            ? component->component->ports
            : component->component->generics;
        return static_cast<std::size_t>(position) < locals.size()
            ? hir_.find_declaration(locals[static_cast<std::size_t>(position)])
            : nullptr;
    }

    // The formal declaration analysis stored on an association's formal
    // name (6.5.7.1, 12.3), none when it stored none.
    [[nodiscard]] const vhdl::Declaration* stored_formal(
        const vhdl::Association& association) const
    {
        return association.formal && association.formal->analyzed
                && association.formal->selected
            ? hir_.find_declaration(*association.formal->selected)
            : nullptr;
    }

    // The actual part of an association: a signal, a part of one, an
    // expression, or a conversion of a signal (scope: the region the
    // instantiation is in).
    void resolve_actual(Object& scope, const semantic::ExpressionId id,
        PortConnection& connection)
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return;
        }
        if (expression->kind == vhdl::ExpressionKind::call
            && expression->operands.size() == 1U
            && expression->marker == support::ExpressionMarker::none
            && !expression->text.empty() && expression->text.front() != '@'
            && expression->text.find('\'') == std::string::npos) {
            auto* const inner
                = target_object(scope, expression->operands.front(), 0U);
            // The operand is a signal, or a local port of the component a
            // binding indication's map names (no signal of its own).
            const bool local_port = inner != nullptr && !inner->signal
                && inner->declaration != nullptr
                && inner->declaration->form == vhdl::DeclarationForm::port;
            if (inner != nullptr
                && ((inner->signal && is_signal_object(*inner)) || local_port)) {
                connection.actual = inner;
                connection.actual_signal = true;
                connection.actual_conversion = conversion_object(scope,
                    simple_name(expression->referenced_name
                            && !expression->referenced_name->spelling.empty()
                        ? std::string_view { expression->referenced_name->spelling }
                        : std::string_view { expression->text }),
                    is_function_call(*expression),
                    std::pair { TaggedChild::actual_conversion,
                        std::to_string(id.value()) });
                return;
            }
        }
        // An implicit signal S'DELAYED(T) and the like is a signal actual
        // (IEEE 1076-2019 16.2.4, 19.12.2.2 NOTE).
        auto* object = implicit_signal_name(scope, id);
        if (object == nullptr) {
            object = target_object(scope, id, 0U);
        }
        connection.actual = object;
        connection.actual_signal
            = object != nullptr && object->signal && is_signal_object(*object);
    }

    // The name of the function or type mark that converts the formal part
    // of `association` (6.5.7.1): for a part of a formal conversion
    // group, the name of the call `f(s)` analysis bound for that part (a
    // type mark makes a type conversion, any other name a conversion
    // function, 19.12.2.2); otherwise the conversion typing decided for
    // the association (Association::conversion), if any.
    [[nodiscard]] const vhdl::Name* conversion_mark(
        const Object& association, const vhdl::Association& source) const
    {
        if (association.conversion_call) {
            const auto* const call = hir_expression(*association.conversion_call);
            return call != nullptr && call->referenced_name ? &*call->referenced_name
                                                            : nullptr;
        }
        return source.conversion ? &*source.conversion : nullptr;
    }

    [[nodiscard]] const PortConnection& port_connection(Object& association)
    {
        if (const auto found = connections_.find(&association);
            found != connections_.end()) {
            return found->second;
        }
        PortConnection connection;
        auto* const region = association.parent;
        const auto* const source = association.port_association;
        const auto form = association.generic_association
            ? vhdl::DeclarationForm::generic_constant
            : vhdl::DeclarationForm::port;
        if (region != nullptr && source != nullptr) {
            const auto actual = association.formal_text.empty()
                ? source->expression
                : association.actual;
            connection.open = source->kind == vhdl::AssociationKind::open
                || source->kind == vhdl::AssociationKind::default_box
                || !actual || is_open_expression(*actual);
            if (association.named) {
                // A part of a conversion group (`f(s) => d` in the port map
                // of an instance, a block or a binding indication,
                // Association::formal_conversion) writes the conversion
                // around the formal.
                connection.formal = named_formal(*region,
                    association.formal_text.empty()
                        ? std::string_view { source->formal->spelling }
                        : std::string_view { association.formal_text },
                    association.formal_elements,
                    connection.formal_conversion, 0U, form,
                    conversion_mark(association, *source),
                    association.formal_text.empty()
                        ? stored_formal(*source)
                        : association.formal_declaration,
                    source->formal_conversion
                        && !association.formal_text.empty());
            } else if (const auto* const source_instance = region->kind == vhpiCompInstStmtK
                           ? instantiation_of(*region)
                           : nullptr;
                       source_instance != nullptr && source_instance->component) {
                // A positional element of a component instantiation's map
                // associates the component's local at its position (6.5.7.1),
                // which the binding associates with an entity formal.
                const auto* const local = component_local(
                    *source_instance, form, association.position);
                const auto* const bound
                    = local != nullptr ? region_formal(*region, *local) : nullptr;
                connection.formal
                    = bound != nullptr ? declared(*region, *bound) : nullptr;
            } else {
                std::size_t seen { };
                for (const auto* const declaration : region->region_declarations) {
                    if (declaration->form == form
                        && seen++ == static_cast<std::size_t>(association.position)) {
                        connection.formal = declared(*region, *declaration);
                        break;
                    }
                }
            }
            // The actual part of a binding indication names the generics and
            // ports of the component, of a map of an instance or block the
            // objects of the region around it.
            Object* actual_scope = region->parent;
            if (region->component_config != nullptr) {
                actual_scope = region->instance != nullptr
                    ? component_declaration(*region->instance)
                    : nullptr;
            }
            if (!connection.open && actual_scope != nullptr) {
                resolve_actual(*actual_scope, *actual, connection);
            }
        }
        return connections_.emplace(&association, connection).first->second;
    }

    // A port seen as an inPort or an outPort (IEEE 1076-2019 19.12.1,
    // Figure 46): the same signal, as an object of the port class.
    [[nodiscard]] Object* port_view(Object& port, const vhpiClassKindT kind)
    {
        const auto key = std::pair { kind == vhpiInPortK ? TaggedChild::in_port_view
                                                  : TaggedChild::out_port_view,
            std::string { } };
        if (const auto found = port.tagged_children.find(key);
            found != port.tagged_children.end()) {
            return found->second;
        }
        auto* const object = make_object(kind, port.name, port.parent);
        object->case_name = port.case_name;
        object->path = port.path;
        object->full_name = port.full_name;
        object->full_case_name = port.full_case_name;
        object->declaration = port.declaration;
        object->signal = port.signal;
        object->offset = port.offset;
        object->type = port.type;
        object->indexes = port.indexes;
        object->suffix = port.suffix;
        object->position = port.position;
        object->source = port.source;
        port.tagged_children.emplace(key, object);
        return object;
    }

    // The aspects of a port: the part read from inside (an inPort) and the
    // part driven from inside (an outPort), IEEE 1076-2019 6.5.6.3.
    [[nodiscard]] static bool port_reads(const vhdl::Declaration* const port) noexcept
    {
        return port != nullptr && port->form == vhdl::DeclarationForm::port
            && !port->linkage
            && (port->direction == vhdl::Direction::input
                || port->direction == vhdl::Direction::inout
                || port->direction == vhdl::Direction::buffer);
    }

    [[nodiscard]] static bool port_drives(const vhdl::Declaration* const port) noexcept
    {
        return port != nullptr && port->form == vhdl::DeclarationForm::port
            && !port->linkage
            && (port->direction == vhdl::Direction::output
                || port->direction == vhdl::Direction::inout
                || port->direction == vhdl::Direction::buffer);
    }

    // The instances and the blocks with port maps in a region and in the
    // blocks and generate statements inside it, not inside instances: the
    // places that name a signal of the region as an actual.
    [[nodiscard]] const std::vector<Object*>& connection_owners(Object& region)
    {
        if (const auto found = owners_.find(&region); found != owners_.end()) {
            return found->second;
        }
        std::vector<Object*> result;
        std::vector<Object*> pending { &region };
        while (!pending.empty()) {
            auto* const current = pending.back();
            pending.pop_back();
            for (auto* const instance : child_instances(*current)) {
                result.push_back(instance);
            }
            for (auto* const inner : child_statements(*current)) {
                if (const auto* const map = port_map_of(*inner);
                    map != nullptr && !map->empty()) {
                    result.push_back(inner);
                }
                pending.push_back(inner);
            }
        }
        return owners_.emplace(&region, std::move(result)).first->second;
    }

    // The scalar subelement of `to` that sits where `basic` sits in `from`;
    // both are the two sides of a connection of the same type.
    [[nodiscard]] Object* counterpart(
        Object& from, Object& to, const Object& basic)
    {
        const auto from_leaves = basic_signals(from);
        const auto to_leaves = basic_signals(to);
        if (from_leaves.size() != to_leaves.size()) {
            return nullptr;
        }
        for (std::size_t index = 0U; index < from_leaves.size(); ++index) {
            if (from_leaves[index]->signal == basic.signal
                && from_leaves[index]->offset == basic.offset) {
                return to_leaves[index];
            }
        }
        return nullptr;
    }

    // The contributors (IEEE 1076-2019 19.12.2.2) or loads (19.12.2.3) of a
    // basic signal that are not drivers or processes: the ports and
    // conversions of the associations that name it, the association of the
    // port it is, and default expressions.
    [[nodiscard]] std::vector<Object*> connection_objects(
        Object& basic, const bool contributors)
    {
        std::vector<Object*> result;
        auto* const region = declaring_region(basic);
        if (region == nullptr || !basic.signal) {
            return result;
        }
        const auto add = [&](Object* const object) {
            if (object != nullptr
                && std::ranges::find(result, object) == result.end()) {
                result.push_back(object);
            }
        };
        // The signal as an actual: the ports it is associated with.
        for (auto* const owner : connection_owners(*region)) {
            for (auto* const association : port_associations(*owner)) {
                const auto& connection = port_connection(*association);
                if (connection.formal == nullptr || connection.actual == nullptr
                    || !connection.actual_signal
                    || !covers(*connection.actual, basic)) {
                    continue;
                }
                const auto* const port = connection.formal->declaration;
                if (contributors) {
                    // A port driving the signal, or the conversion of its
                    // formal part.
                    if (!port_drives(port)) {
                        continue;
                    }
                    if (connection.formal_conversion != nullptr) {
                        add(connection.formal_conversion);
                    } else if (auto* const leaf = counterpart(
                                   *connection.actual, *connection.formal, basic)) {
                        add(port_view(*leaf, vhpiOutPortK));
                    }
                } else if (port_reads(port)) {
                    // A port reading the signal, or the conversion of its
                    // actual part.
                    if (connection.actual_conversion != nullptr) {
                        add(connection.actual_conversion);
                    } else if (auto* const leaf = counterpart(
                                   *connection.actual, *connection.formal, basic)) {
                        add(port_view(*leaf, vhpiInPortK));
                    }
                }
            }
        }
        // The signal as a port: the actual it is associated with in the map
        // of its instance or block.
        const auto* const declaration = basic.declaration;
        if (declaration != nullptr
            && declaration->form == vhdl::DeclarationForm::port
            && port_map_of(*region) != nullptr) {
            const bool in_side = declaration->direction == vhdl::Direction::input
                || declaration->direction == vhdl::Direction::inout;
            bool associated { };
            for (auto* const association : port_associations(*region)) {
                const auto& connection = port_connection(*association);
                if (connection.formal == nullptr || connection.open
                    || !covers(*connection.formal, basic)) {
                    continue;
                }
                associated = true;
                if (contributors ? !in_side : !port_drives(declaration)) {
                    continue;
                }
                if (contributors && connection.actual_conversion != nullptr) {
                    add(connection.actual_conversion);
                } else if (!contributors && connection.formal_conversion != nullptr) {
                    add(connection.formal_conversion);
                } else if (connection.actual_signal) {
                    add(counterpart(*connection.formal, *connection.actual, basic));
                } else {
                    add(connection.actual);
                }
            }
            // An unassociated port takes its default expression.
            if (contributors && in_side && !associated
                && declaration->initializer) {
                add(expression_object(*region, *declaration->initializer));
            }
        }
        return result;
    }

    // The signals an expression reads. A name with a non-literal index reads
    // the whole prefix.
    void collect_reads(Object& scope, const semantic::ExpressionId id,
        std::vector<Object*>& result, const std::size_t depth)
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return;
        }
        if (expression->kind == vhdl::ExpressionKind::name
            || expression->kind == vhdl::ExpressionKind::index) {
            if (auto* const object = expression_object(scope, id);
                object != nullptr && object->signal) {
                result.push_back(object);
                return;
            }
        }
        // S'DELAYED(T) and the like read the implicit signal, not S
        // (IEEE 1076-2019 16.2.4, 19.12.2.3).
        if (auto* const implicit = implicit_signal_name(scope, id)) {
            result.push_back(implicit);
            return;
        }
        for (const auto operand : expression->operands) {
            collect_reads(scope, operand, result, depth + 1U);
        }
        for (const auto& association : expression->associations) {
            collect_reads(scope, association.value, result, depth + 1U);
        }
    }

    void collect_sensitivity_reads(Object& owner,
        const std::vector<vhdl::Sensitivity>& sensitivities,
        std::vector<Object*>& result)
    {
        for (const auto& sensitivity : sensitivities) {
            Object* object = nullptr;
            if (sensitivity.expression) {
                object = implicit_signal_name(owner, *sensitivity.expression);
                if (object == nullptr) {
                    object = expression_object(owner, *sensitivity.expression);
                }
            }
            if (object == nullptr) {
                object = lookup_name(owner, sensitivity.signal);
            }
            if (object != nullptr && object->signal) {
                result.push_back(object);
            }
        }
    }

    void collect_statement_reads(Object& owner, const vhdl::Statement& statement,
        std::vector<Object*>& result, const std::size_t depth)
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return collect_statement_reads(owner, statement, result, depth); });
        }
        const auto read = [&](const std::optional<semantic::ExpressionId>& id) {
            if (id) {
                collect_reads(owner, *id, result, 0U);
            }
        };
        read(statement.value);
        read(statement.condition);
        read(statement.loop_initial);
        read(statement.loop_limit);
        read(statement.report);
        read(statement.severity);
        if (statement.guarded_assignment) {
            // The signal GUARD of a guarded assignment (11.6), as analysis
            // resolved its implied name GUARD.
            if (auto* const guard = assignment_guard_signal(owner, statement)) {
                result.push_back(guard);
            }
        } else {
            read(statement.guard);
        }
        read(delay_expression(statement.delay));
        read(delay_expression(statement.rejection_limit));
        for (const auto& element : statement.waveform) {
            collect_reads(owner, element.value, result, 0U);
            read(delay_expression(element.delay));
        }
        for (std::size_t index = 0U; index < statement.procedure_arguments.size();
             ++index) {
            // An actual of a signal parameter of mode out is not read.
            if (out_signal_parameter(call_formal(statement, index))) {
                continue;
            }
            collect_reads(
                owner, statement.procedure_arguments[index].actual, result, 0U);
        }
        collect_sensitivity_reads(owner, statement.sensitivities, result);
        const auto inner = [&](const std::vector<semantic::StatementId>& ids) {
            for (const auto id : ids) {
                if (const auto* const nested = hir_statement(id)) {
                    collect_statement_reads(owner, *nested, result, depth + 1U);
                }
            }
        };
        inner(statement.statements);
        inner(statement.else_statements);
        for (const auto& alternative : statement.alternatives) {
            inner(alternative.statements);
        }
    }

    // The signals a process or concurrent statement reads, its implicit or
    // explicit sensitivity included.
    [[nodiscard]] const std::vector<Object*>& member_reads(Object& member)
    {
        if (const auto found = reads_cache_.find(&member);
            found != reads_cache_.end()) {
            return found->second;
        }
        std::vector<Object*> result;
        if (member.process != nullptr) {
            collect_sensitivity_reads(member, member.process->sensitivities, result);
            for (const auto id : member.process->statements) {
                if (const auto* const statement = hir_statement(id)) {
                    collect_statement_reads(member, *statement, result, 0U);
                }
            }
        } else if (member.statement != nullptr) {
            // The equivalent process of a guarded signal assignment reads
            // the signal GUARD (IEEE 1076-2019 11.6): collect_statement_reads
            // reads the analyzed implied name GUARD of the statement.
            collect_statement_reads(member, *member.statement, result, 0U);
        }
        return reads_cache_.emplace(&member, std::move(result)).first->second;
    }

    // The processes and concurrent statements that read a basic signal
    // (vhpiLocalLoads): those of the declaring region and the blocks and
    // generates inside it. Port associations and conversions are not loads
    // here.
    [[nodiscard]] std::vector<Object*> signal_loads(Object& basic)
    {
        std::vector<Object*> result;
        auto* const region = declaring_region(basic);
        if (region == nullptr || !basic.signal) {
            return result;
        }
        std::vector<Object*> members;
        region_members(*region, members, 0U);
        for (auto* const member : members) {
            const auto& reads = member_reads(*member);
            if (std::ranges::any_of(reads, [&](const Object* const read) {
                    return covers(*read, basic);
                })) {
                result.push_back(member);
            }
        }
        return result;
    }

    // The design process that runs a process or concurrent statement object,
    // found by the process or statement it was lowered from within the
    // object's region (IEEE 1076-2019 11.1).
    [[nodiscard]] std::optional<runtime::simir::ProcessId> design_process_of(
        const Object& owner) const
    {
        if (owner.parent == nullptr) {
            return std::nullopt;
        }
        const auto prefix = owner.parent->path + ".";
        const auto direct_child = [&](const std::string& name) {
            return name.starts_with(prefix)
                && name.find('.', prefix.size()) == std::string::npos;
        };
        build_design_indexes();
        if (owner.process != nullptr) {
            if (const auto listed
                = dix_.processes_by_source_process.find(owner.process->id.value());
                listed != dix_.processes_by_source_process.end()) {
                for (const auto* const occurrence : listed->second) {
                    if (direct_child(occurrence->name)) {
                        return static_cast<runtime::simir::ProcessId>(
                            occurrence->runtime_index);
                    }
                }
            }
            return std::nullopt;
        }
        if (owner.statement == nullptr || !owner.statement->source.valid()) {
            return std::nullopt;
        }
        // A concurrent statement's equivalent process records the statement
        // it was lowered from (ProcessOccurrence::source, its extent); the
        // one of this region's occurrence is the region's child (IEEE
        // 1076-2019 11.1).
        if (const auto listed
            = dix_.processes_by_source_span.find(owner.statement->source.value());
            listed != dix_.processes_by_source_span.end()) {
            for (const auto* const occurrence : listed->second) {
                if (direct_child(occurrence->name)) {
                    return static_cast<runtime::simir::ProcessId>(
                        occurrence->runtime_index);
                }
            }
        }
        return std::nullopt;
    }

    // The design process that holds a driver: the one that runs its
    // process or concurrent statement, or the placeholder process of the
    // foreign architecture a created driver belongs to.
    [[nodiscard]] std::optional<runtime::simir::ProcessId> driver_process(
        const Object& driver) const
    {
        if (driver.foreign) {
            return driver.foreign_owner
                ? *driver.foreign_owner
                : foreign_instances_[*driver.foreign].process;
        }
        if (driver.parent == nullptr) {
            return std::nullopt;
        }
        return design_process_of(*driver.parent);
    }

    // The transactions of a driver's projected output waveform that are still
    // to be applied, in time order (vhpiTransactions, IEEE 1076-2019 14.7.2,
    // 19.12.1 Figure 48). They are a snapshot: an object keeps the time and
    // the value component it had when the iteration made it, and the list
    // is made again by each iteration. The transaction that determines the
    // driver's current value is the driver's own value (vhpi_get_value of
    // the driver), so it is not listed.
    [[nodiscard]] std::vector<Object*> driver_transactions(Object& driver)
    {
        std::vector<Object*> result;
        const auto process = driver_process(driver);
        if (!process || !driver.signal || driver.type == nullptr) {
            return result;
        }
        std::vector<runtime::simir::DriverTransaction> pending;
        try {
            pending = simulation_.foreign_driver_transactions(
                *process, *driver.signal, driver.offset, width_of(*driver.type));
        } catch (const std::exception&) {
            return result;
        }
        for (auto& transaction : pending) {
            auto* const object = make_object(vhpiTransactionK, "", &driver);
            object->type = driver.type;
            object->transaction_ticks = transaction.time;
            object->transaction_null = transaction.null;
            if (!transaction.null) {
                object->constant = std::move(transaction.value);
            }
            result.push_back(object);
        }
        return result;
    }

    // The value a driver contributes now (IEEE 1076-2019 14.7.2), as the
    // bits of its basic signal.
    [[nodiscard]] std::optional<PackedLogic4> driver_bits(const Object& driver)
    {
        if (!driver.signal) {
            return std::nullopt;
        }
        const auto process = driver_process(driver);
        if (!process) {
            return std::nullopt;
        }
        try {
            return simulation_.read_driver(*process, *driver.signal);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }

    // The object a name denotes, searched from `scope` outward through the
    // processes, loops and regions that enclose it.
    [[nodiscard]] Object* lookup_name(Object& scope, const std::string_view text)
    {
        if (text.empty()) {
            return nullptr;
        }
        const std::string name { text };
        for (auto* current = &scope; current != nullptr;
             current = current->parent) {
            if (!is_declarative(*current)) {
                continue;
            }
            if (const auto found = handle_by_name(name.c_str(), to_handle(current))) {
                return object_of(found);
            }
        }
        return nullptr;
    }

    // The object a name expression denotes, by the declaration analysis
    // and typing stored for it (IEEE 1076-2019 12.3, 12.5; gate BD2 K3):
    // that declaration's object in the region around `scope` or in a
    // package instance (declaration_object), or the parameter of an
    // enclosing for generate occurrence (11.8, 19.4.2). The parts of a
    // selected name after the object (Name::selected_parts) select its
    // elements (8.3). None for a name analysis did not resolve to a
    // declaration.
    [[nodiscard]] Object* stored_name_object(
        Object& scope, const vhdl::Expression& expression)
    {
        const auto& name = expression.referenced_name;
        if (!name || !name->analyzed || !name->selected) {
            return nullptr;
        }
        const auto* const declaration = hir_.find_declaration(*name->selected);
        if (declaration == nullptr) {
            return nullptr;
        }
        Object* object = nullptr;
        if (declaration->form == vhdl::DeclarationForm::generate_parameter) {
            for (auto* current = &scope; current != nullptr && object == nullptr;
                 current = current->parent) {
                if (current->generate != nullptr
                    && current->generate->parameter == declaration->id) {
                    object = current->parameter_child;
                }
            }
        } else {
            object = declaration_object(scope, *declaration);
        }
        if (object == nullptr || name->selected_parts == 0U) {
            return object;
        }
        // The element suffixes of `r.f.g`: the text after the parts that
        // denote the object.
        std::string_view suffix = name->spelling.empty()
            ? std::string_view { expression.text }
            : std::string_view { name->spelling };
        for (std::uint8_t part { }; part < name->selected_parts; ++part) {
            const auto split = name_separator(suffix);
            if (split == std::string_view::npos || suffix[split] != '.') {
                return nullptr;
            }
            suffix.remove_prefix(split + 1U);
        }
        const std::string elements { suffix };
        const auto found = handle_by_name(elements.c_str(), to_handle(object));
        return found == nullptr ? nullptr : object_of(found);
    }

    // The object an expression stands for: a name that denotes a declared
    // object or a part of one with literal indexes, or an integer literal.
    // Other expressions have no object.
    [[nodiscard]] Object* expression_object(
        Object& scope, const semantic::ExpressionId id)
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return nullptr;
        }
        // A static call that normalization folded still is a funcCall of the
        // static model; the literal stays the simulated value.
        if (expression->unfolded_call
            && is_function_call(*expression->unfolded_call)) {
            return call_object(scope, id, *expression->unfolded_call);
        }
        switch (expression->kind) {
        case vhdl::ExpressionKind::name:
            return stored_name_object(scope, *expression);
        case vhdl::ExpressionKind::index: {
            if (expression->operands.size() < 2U) {
                return nullptr;
            }
            auto* const prefix = expression_object(scope, expression->operands[0]);
            if (prefix == nullptr) {
                return nullptr;
            }
            std::vector<std::int64_t> indexes;
            for (std::size_t operand = 1U; operand < expression->operands.size();
                 ++operand) {
                const auto index = integer_literal(expression->operands[operand]);
                if (!index) {
                    // An index that is no literal: a name without a value.
                    return dynamic_name(scope, id, *expression, *prefix);
                }
                indexes.push_back(*index);
            }
            return indexed(*prefix, indexes);
        }
        case vhdl::ExpressionKind::slice: {
            if (expression->operands.size() < 3U) {
                return nullptr;
            }
            auto* const prefix = expression_object(scope, expression->operands[0]);
            if (prefix == nullptr) {
                return nullptr;
            }
            // A slice with literal bounds is the sliceName of the model.
            const auto left = integer_literal(expression->operands[1]);
            const auto right = integer_literal(expression->operands[2]);
            if (left && right) {
                return sliced(*prefix,
                    Range { *left, *right, expression->range_direction == semantic::vhdl::WrittenRangeDirection::downto });
            }
            return dynamic_name(scope, id, *expression, *prefix);
        }
        case vhdl::ExpressionKind::integer_literal:
            return literal_object(id);
        case vhdl::ExpressionKind::unary:
            if (integer_literal(id)) {
                return literal_object(id);
            }
            return expression_class_object(scope, id, *expression);
        default:
            return expression_class_object(scope, id, *expression);
        }
    }

    [[nodiscard]] Object* literal_object(const semantic::ExpressionId id)
    {
        if (const auto found = literal_objects_.find(id.value());
            found != literal_objects_.end()) {
            return found->second;
        }
        const auto value = integer_literal(id);
        if (!value) {
            return nullptr;
        }
        auto* const object
            = make_object(vhpiIntLiteralK, std::to_string(*value), nullptr);
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        object->type = standard_type(support::StandardDeclaration::integer);
        const auto width = object->type != nullptr
                && object->type->type_data != nullptr
                && object->type->type_data->width != 0U
            ? object->type->type_data->width
            : 32U;
        object->constant = PackedLogic4::from_aval_bval(
            width, static_cast<std::uint64_t>(*value), 0U);
        literal_objects_.emplace(id.value(), object);
        return object;
    }

    // --- expression objects (IEEE 1076-2019 19.8, Figures 23 to 26) ----------------

    [[nodiscard]] static std::string simple_name(std::string_view text)
    {
        if (const auto dot = text.rfind('.'); dot != std::string_view::npos) {
            text.remove_prefix(dot + 1U);
        }
        return std::string { text };
    }

    [[nodiscard]] static std::string without_underscores(
        const std::string_view text)
    {
        std::string result;
        for (const auto character : text) {
            if (character != '_') {
                result.push_back(character);
            }
        }
        return result;
    }

    // A call of a type mark is a type conversion, and an attribute call an
    // attribute name; neither is a function call (Figure 25).
    [[nodiscard]] bool is_function_call(const vhdl::Expression& expression)
    {
        if (expression.marker != support::ExpressionMarker::none
            || expression.text.empty() || expression.text.front() == '@'
            || expression.text.find('\'') != std::string::npos) {
            return false;
        }
        return !is_type_conversion(expression);
    }

    // A call whose name is a type mark (IEEE 1076-2019 9.3.6).
    [[nodiscard]] bool is_type_conversion(const vhdl::Expression& expression)
    {
        if (expression.marker != support::ExpressionMarker::none
            || expression.text.empty() || expression.text.front() == '@'
            || expression.text.find('\'') != std::string::npos) {
            return false;
        }
        if (expression.referenced_name && expression.referenced_name->selected) {
            const auto* const declaration
                = hir_.find_declaration(*expression.referenced_name->selected);
            if (declaration != nullptr
                && (declaration->form == vhdl::DeclarationForm::type
                    || declaration->form == vhdl::DeclarationForm::subtype)) {
                return true;
            }
        }
        // Typing's interpretation (12.5, 9.3.6), or the STANDARD type or
        // subtype name analysis stored on the call's name (12.3, 12.4);
        // never a type found by the name's spelling.
        return expression.interpretation == vhdl::Interpretation::conversion
            || (expression.referenced_name
                && standard_type(expression.referenced_name->standard)
                    != nullptr);
    }

    // The object of an expression that is not a name or an integer literal:
    // an operator or function call (class funcCall; the operator class of
    // earlier revisions is deprecated), an aggregate, a type conversion, a
    // qualified expression, an allocator, an attribute name or another
    // literal. Concatenations have no object.
    [[nodiscard]] Object* expression_class_object(Object& scope,
        const semantic::ExpressionId id, const vhdl::Expression& expression)
    {
        switch (expression.kind) {
        case vhdl::ExpressionKind::real_literal:
        case vhdl::ExpressionKind::string_literal:
        case vhdl::ExpressionKind::boolean_literal:
        case vhdl::ExpressionKind::logic_literal:
            return value_literal_object(id, expression);
        case vhdl::ExpressionKind::unary:
        case vhdl::ExpressionKind::binary:
            return call_object(scope, id, expression);
        case vhdl::ExpressionKind::call:
            if (expression.marker == support::ExpressionMarker::vhdl_physical
                && expression.operands.size() == 1U) {
                const auto* const magnitude
                    = hir_expression(expression.operands.front());
                if (magnitude == nullptr) {
                    return nullptr;
                }
                return physical_literal(without_underscores(magnitude->text),
                    expression.marker_argument);
            }
            if (expression.marker
                == support::ExpressionMarker::vhdl_qualified) {
                return typed_expression(scope, id, expression, vhpiQualifiedExprK,
                    expression.marker_argument);
            }
            if (expression.marker == support::ExpressionMarker::vhdl_new
                || expression.marker
                    == support::ExpressionMarker::vhdl_new_qualified) {
                return typed_expression(
                    scope, id, expression, vhpiAllocatorK, "new");
            }
            if (expression.text.starts_with('\'')) {
                return attribute_name(scope, id, expression);
            }
            if (is_type_conversion(expression)) {
                return typed_expression(
                    scope, id, expression, vhpiTypeConvK, expression.text);
            }
            return is_function_call(expression)
                ? call_object(scope, id, expression)
                : nullptr;
        case vhdl::ExpressionKind::aggregate: {
            const auto key = static_cast<std::uint64_t>(id.value());
            if (const auto found = scope.expression_children.find(key);
                found != scope.expression_children.end()) {
                return found->second;
            }
            auto* const object = make_object(vhpiAggregateK, "", &scope);
            object->expression = &expression;
            object->source = expression.source;
            scope.expression_children.emplace(key, object);
            return object;
        }
        default:
            return nullptr;
        }
    }

    // A funcCall: its Name is the function's, or for an operator its symbol
    // (IEEE 1076-2019 19.4.3); IsOperator tells the two apart.
    [[nodiscard]] Object* call_object(Object& scope,
        const semantic::ExpressionId id, const vhdl::Expression& expression)
    {
        const auto key = static_cast<std::uint64_t>(id.value());
        if (const auto found = scope.expression_children.find(key);
            found != scope.expression_children.end()) {
            return found->second;
        }
        // One call is one object whichever part of its statement a program
        // reached it from (a waveform element, a branch, the statement): the
        // call stack names a running call by that object (IEEE 1076-2019
        // 19.10).
        const Object* statement = &scope;
        while (statement->parent != nullptr && !statement->is_stmt) {
            statement = statement->parent;
        }
        const auto owner_key = std::pair { statement, expression.source.value() };
        if (const auto found = calls_by_statement_.find(owner_key);
            found != calls_by_statement_.end()) {
            scope.expression_children.emplace(key, found->second);
            return found->second;
        }
        const bool symbol = expression.kind != vhdl::ExpressionKind::call;
        std::string name;
        if (symbol) {
            name = "\"" + lower(expression.text) + "\"";
        } else {
            name = simple_name(expression.referenced_name
                        && !expression.referenced_name->spelling.empty()
                    ? std::string_view { expression.referenced_name->spelling }
                    : std::string_view { expression.text });
            if (expression.operator_symbol_call && !name.starts_with('"')) {
                name = "\"" + lower(name) + "\"";
            }
        }
        auto* const object = make_object(vhpiFuncCallK, name, &scope);
        object->expression = &expression;
        object->source = expression.source;
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        scope.expression_children.emplace(key, object);
        calls_by_statement_.emplace(owner_key, object);
        return object;
    }

    // An expression object with an operand list and a type (Figures 24, 25
    // and 29): a type conversion, a qualified expression, an allocator;
    // shared by expression.
    [[nodiscard]] Object* typed_expression(Object& scope,
        const semantic::ExpressionId id, const vhdl::Expression& expression,
        const vhpiClassKindT kind, const std::string_view name)
    {
        const auto key = static_cast<std::uint64_t>(id.value());
        if (const auto found = scope.expression_children.find(key);
            found != scope.expression_children.end()) {
            return found->second;
        }
        auto* const object = make_object(kind, name, &scope);
        object->expression = &expression;
        object->source = expression.source;
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        scope.expression_children.emplace(key, object);
        return object;
    }

    // The attributes that take no parameter, which have class simpAttrName
    // when predefined (Figure 24); one with parameters is a paramAttrName,
    // any other a userAttrName.
    [[nodiscard]] static vhpiClassKindT attribute_kind(
        const vhdl::Expression& expression)
    {
        static constexpr std::array<std::string_view, 24> simple {
            "event", "active", "last_event", "last_active", "last_value",
            "driving", "driving_value", "left", "right", "high", "low",
            "ascending", "length", "range", "reverse_range", "stable",
            "quiet", "transaction", "base", "subtype", "element", "path_name",
            "instance_name", "simple_name"
        };
        if (expression.operands.size() > 1U) {
            return vhpiParamAttrNameK;
        }
        const std::string_view designator
            = std::string_view { expression.text }.substr(1U);
        return std::ranges::find(simple, designator) != simple.end()
            ? vhpiSimpAttrNameK
            : vhpiUserAttrNameK;
    }

    // An attribute name `prefix'designator`; its Name is the prefix's with
    // the attribute's (IEEE 1076-2019 19.4.3).
    [[nodiscard]] Object* attribute_name(Object& scope,
        const semantic::ExpressionId id, const vhdl::Expression& expression)
    {
        const auto key = static_cast<std::uint64_t>(id.value());
        if (const auto found = scope.expression_children.find(key);
            found != scope.expression_children.end()) {
            return found->second;
        }
        std::string prefix;
        if (!expression.operands.empty()) {
            if (const auto* const object
                = expression_object(scope, expression.operands.front())) {
                prefix = object->name;
            } else {
                prefix = source_text(expression.operands.front());
            }
        }
        auto* const object = make_object(
            attribute_kind(expression), prefix + expression.text, &scope);
        object->expression = &expression;
        object->source = expression.source;
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        scope.expression_children.emplace(key, object);
        return object;
    }

    // A text for an expression that has no object of its own, written as
    // the source does for the common forms.
    [[nodiscard]] std::string source_text(
        const semantic::ExpressionId id, const std::size_t depth = 0U) const
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return { };
        }
        const auto operand = [&](const std::size_t index) {
            return index < expression->operands.size()
                ? source_text(expression->operands[index], depth + 1U)
                : std::string { };
        };
        switch (expression->kind) {
        case vhdl::ExpressionKind::binary:
            return operand(0U) + " " + expression->text + " " + operand(1U);
        case vhdl::ExpressionKind::unary:
            return expression->text + " " + operand(0U);
        default:
            return expression->text;
        }
    }

    // An indexed or slice name whose index or bounds are no literals: it
    // denotes an element or slice only while the design runs, so it has no
    // value object (IEEE 1076-2019 22.5.1); the index expressions are
    // vhpiIndexExprs.
    [[nodiscard]] Object* dynamic_name(Object& scope,
        const semantic::ExpressionId id, const vhdl::Expression& expression,
        Object& prefix)
    {
        const auto key = static_cast<std::uint64_t>(id.value());
        if (const auto found = scope.expression_children.find(key);
            found != scope.expression_children.end()) {
            return found->second;
        }
        const bool slice = expression.kind == vhdl::ExpressionKind::slice;
        std::string text = prefix.name + "(";
        for (std::size_t index = 1U; index < expression.operands.size();
             ++index) {
            if (index > 1U) {
                text += slice ? " " + expression.text + " " : ",";
            }
            text += source_text(expression.operands[index]);
        }
        text += ")";
        auto* const object = make_object(
            slice ? vhpiSliceNameK : vhpiIndexedNameK, text, &prefix);
        object->expression = &expression;
        object->dynamic_scope = &scope;
        object->source = expression.source;
        object->full_name = text;
        object->full_case_name = text;
        if (prefix.type != nullptr && prefix.type->type_data != nullptr) {
            const auto& data = *prefix.type->type_data;
            object->type = slice ? prefix.type : data.element;
        }
        scope.expression_children.emplace(key, object);
        return object;
    }

    // Whether a subtype indication is a locally static subtype (IEEE
    // 1076-2019 9.4.2): its own constraints have static bounds, and so does
    // every subtype its type mark denotes, down to the type declaration.
    [[nodiscard]] bool locally_static_subtype(
        const vhdl::SubtypeIndication& subtype, const std::size_t depth = 0U) const
    {
        const auto static_bounds = [](const vhdl::RangeConstraint& constraint) {
            return constraint.null || (constraint.left && constraint.right);
        };
        if (!std::ranges::all_of(subtype.constraints, static_bounds)) {
            return false;
        }
        if (!subtype.type_mark.target.valid()) {
            return true;
        }
        const auto* const definition = hir_.find_type(subtype.type_mark.target);
        if (definition == nullptr) {
            return true;
        }
        if (definition->scalar_range && !static_bounds(*definition->scalar_range)) {
            return false;
        }
        if (definition->base.type_mark.target.valid()
            && definition->base.type_mark.target != subtype.type_mark.target
            && !locally_static_subtype(definition->base, depth + 1U)) {
            return false;
        }
        // A subtype declaration holds the indication it names.
        if (const auto* const declaration
            = hir_.find_declaration(definition->declaration);
            declaration != nullptr && declaration->subtype
            && declaration->form == vhdl::DeclarationForm::subtype
            && !locally_static_subtype(*declaration->subtype, depth + 1U)) {
            return false;
        }
        return true;
    }

    // The value of an integer expression that is locally static (9.4.2):
    // a literal, a constant of known value, and the predefined arithmetic
    // operators over those.
    [[nodiscard]] std::optional<std::int64_t> static_integer(Object& scope,
        const semantic::ExpressionId id, const std::size_t depth = 0U)
    {
        if (const auto literal = integer_literal(id)) {
            return literal;
        }
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return std::nullopt;
        }
        using P = vhdl::PredefinedOperation;
        // An operator is locally static only as a predefined operation
        // (9.4.2): the one typing stored.
        const auto op = predefined_operator(*expression);
        if (expression->kind == vhdl::ExpressionKind::binary
            && expression->operands.size() == 2U) {
            if (op == P::none) {
                return std::nullopt;
            }
            const auto left = static_integer(scope, expression->operands[0], depth + 1U);
            const auto right = static_integer(scope, expression->operands[1], depth + 1U);
            if (!left || !right) {
                return std::nullopt;
            }
            if (op == P::add) {
                return *left + *right;
            }
            if (op == P::subtract) {
                return *left - *right;
            }
            if (op == P::multiply) {
                return *left * *right;
            }
            if (*right == 0) {
                return std::nullopt;
            }
            if (op == P::divide) {
                return *left / *right;
            }
            if (op == P::remainder) {
                return *left % *right;
            }
            if (op == P::modulus) {
                const auto remainder = *left % *right;
                return remainder != 0 && ((remainder < 0) != (*right < 0))
                    ? remainder + *right
                    : remainder;
            }
            return std::nullopt;
        }
        if (expression->kind == vhdl::ExpressionKind::unary
            && expression->operands.size() == 1U) {
            if (op != P::negation && op != P::identity && op != P::absolute) {
                return std::nullopt;
            }
            const auto operand
                = static_integer(scope, expression->operands[0], depth + 1U);
            if (!operand) {
                return std::nullopt;
            }
            if (op == P::negation) {
                return -*operand;
            }
            return op == P::absolute && *operand < 0 ? -*operand : *operand;
        }
        auto* const object = expression_object(scope, id);
        // A constant is a locally static primary when it has a known value
        // and its subtype is locally static (9.4.2); a constant of a
        // subprogram is no globally static primary, which may not denote a
        // dynamically elaborated entity (9.4.3, 14.6), so nothing else of
        // the enclosing subprogram counts.
        if (object == nullptr
            || primary_staticness(*object) != std::optional<vhpiIntT> { vhpiLocallyStatic }
            || (object->declaration != nullptr && object->declaration->subtype
                && !locally_static_subtype(*object->declaration->subtype))) {
            // A name of a block configuration's generate specification
            // denotes a declaration visible where the enclosing block
            // configuration's items are (3.4.2, 12.3), which analysis
            // stored; no object of the static model is in that scope: a
            // constant with a static initializer is evaluated from it
            // (IEEE 1076-2019 9.4.2).
            if (scope.kind == vhpiBlockConfigK
                && expression->kind == vhdl::ExpressionKind::name
                && expression->referenced_name && expression->referenced_name->analyzed
                && expression->referenced_name->selected
                && expression->referenced_name->selected_parts == 0U) {
                const auto* const found
                    = hir_.find_declaration(*expression->referenced_name->selected);
                if (found != nullptr
                    && (found->form == vhdl::DeclarationForm::constant
                        || found->form == vhdl::DeclarationForm::generic_constant)
                    && found->initializer) {
                    return static_integer(
                        scope, *found->initializer, depth + 1U);
                }
            }
            return std::nullopt;
        }
        vhpiValueT value { };
        value.format = vhpiLongIntVal;
        if (read_value(*object, value) != 0) {
            return std::nullopt;
        }
        return value.value.longintg;
    }

    // The indexed or slice name with literal operands that a name with
    // locally static operands denotes (22.3: only a locally static name has
    // a value); none when an operand is not locally static.
    [[nodiscard]] Object* resolve_dynamic_name(Object& name)
    {
        if (name.dynamic_scope == nullptr || name.expression == nullptr
            || name.parent == nullptr) {
            return &name;
        }
        Object* prefix = name.parent;
        if (prefix->dynamic_scope != nullptr) {
            prefix = resolve_dynamic_name(*prefix);
            if (prefix == nullptr) {
                return nullptr;
            }
        }
        const auto& expression = *name.expression;
        auto& scope = *name.dynamic_scope;
        if (name.kind == vhpiIndexedNameK) {
            std::vector<std::int64_t> indexes;
            for (std::size_t operand = 1U; operand < expression.operands.size();
                 ++operand) {
                const auto index = static_integer(scope, expression.operands[operand]);
                if (!index) {
                    return nullptr;
                }
                indexes.push_back(*index);
            }
            return indexed(*prefix, indexes);
        }
        if (name.kind == vhpiSliceNameK && expression.operands.size() >= 3U) {
            const auto left = static_integer(scope, expression.operands[1]);
            const auto right = static_integer(scope, expression.operands[2]);
            if (!left || !right) {
                return nullptr;
            }
            return sliced(*prefix, Range { *left, *right, expression.range_direction == semantic::vhdl::WrittenRangeDirection::downto });
        }
        return nullptr;
    }

    // The range of a slice name whose bounds are expressions (vhpiConstraint
    // of a sliceName, Figure 25): its bounds are the bound expressions.
    [[nodiscard]] Object* slice_constraint(Object& slice)
    {
        if (slice.kind != vhpiSliceNameK || slice.dynamic_scope == nullptr
            || slice.expression == nullptr || slice.expression->operands.size() < 3U) {
            return nullptr;
        }
        if (slice.slice_range != nullptr) {
            return slice.slice_range;
        }
        Object* index_type = nullptr;
        if (slice.parent != nullptr && slice.parent->type != nullptr
            && slice.parent->type->type_data != nullptr
            && !slice.parent->type->type_data->index_types.empty()) {
            index_type = slice.parent->type->type_data->index_types.front();
        }
        auto* const range = range_object(Range { }, index_type);
        range->type_data->range.reset();
        range->parent = &slice;
        range->dynamic_scope = slice.dynamic_scope;
        range->bound_left = slice.expression->operands[1];
        range->bound_right = slice.expression->operands[2];
        slice.slice_range = range;
        return range;
    }

    // The value of a type conversion with a locally static operand (22.3):
    // the operand's bits, converted between integer and floating point
    // types (9.3.6).
    [[nodiscard]] std::optional<PackedLogic4> conversion_bits(Object& conversion)
    {
        if (conversion.expression == nullptr || conversion.parent == nullptr
            || conversion.expression->operands.empty()) {
            return std::nullopt;
        }
        const auto staticness = expression_staticness(conversion);
        if (!staticness
            || (*staticness != vhpiLocallyStatic && *staticness != vhpiGloballyStatic)) {
            return std::nullopt;
        }
        auto* const operand = expression_object(
            *conversion.parent, conversion.expression->operands.front());
        if (operand == nullptr) {
            return std::nullopt;
        }
        const auto bits = element_bits(*operand);
        auto* const target = conversion.type != nullptr ? conversion.type
                                                        : expression_type(conversion);
        if (!bits || target == nullptr || target->type_data == nullptr
            || operand->type == nullptr || operand->type->type_data == nullptr) {
            return bits;
        }
        const auto to = target->type_data->storage;
        const auto from = operand->type->type_data->storage;
        const auto width = bits->width();
        if (to == Storage::real && from == Storage::integer) {
            const auto value = static_cast<double>(
                signed_bits(*bits, 0U, std::min<std::size_t>(width, 64U)));
            return PackedLogic4::from_aval_bval(
                64U, std::bit_cast<std::uint64_t>(value), 0U);
        }
        if (to == Storage::integer && from == Storage::real) {
            // A real converts to the nearest integer, halfway cases away
            // from zero (9.3.6).
            const auto value = std::bit_cast<double>(unsigned_bits(*bits, 0U, 64U));
            const auto converted = static_cast<std::int64_t>(std::llround(value));
            return PackedLogic4::from_aval_bval(
                std::max<std::size_t>(width_of(*target), 1U),
                static_cast<std::uint64_t>(converted), 0U);
        }
        return bits;
    }

    // The type a stored type mark denotes (IEEE 1076-2019 12.3, 12.4): the
    // type or subtype declaration analysis selected, or the STD.STANDARD
    // type or subtype row it stored; null for any other name.
    [[nodiscard]] Object* type_of_mark(const vhdl::Name& mark)
    {
        if (mark.selected) {
            const auto* const declaration = hir_.find_declaration(*mark.selected);
            if (declaration != nullptr
                && (declaration->form == vhdl::DeclarationForm::type
                    || declaration->form == vhdl::DeclarationForm::subtype)) {
                return type_of_declaration(*declaration);
            }
        }
        return standard_type(mark.standard);
    }

    // The type a type mark names: the mark analysis stored on the node (its
    // name, or the type mark of a qualified expression, 12.3); none where
    // no stored mark denotes one (never a type found by its spelling).
    [[nodiscard]] Object* type_by_mark(const vhdl::Expression& expression)
    {
        if (expression.referenced_name) {
            if (auto* const type = type_of_mark(*expression.referenced_name)) {
                return type;
            }
        }
        if (expression.qualified_type_mark) {
            if (auto* const type = type_of_mark(*expression.qualified_type_mark)) {
                return type;
            }
        }
        return nullptr;
    }

    // The subprogram a call expression calls, when the design's resolution
    // pass found it.
    [[nodiscard]] const vhdl::Declaration* callee_of(
        const vhdl::Expression& expression) const
    {
        if (expression.resolved_declaration) {
            return hir_.find_declaration(*expression.resolved_declaration);
        }
        if (expression.referenced_name && expression.referenced_name->selected) {
            return hir_.find_declaration(*expression.referenced_name->selected);
        }
        return nullptr;
    }

    // The type of an expression object whose class has no type of its own
    // (vhpiType, IEEE 1076-2019 19.8): the result type of the function a call
    // calls or of a predefined operator, an aggregate's type when the design's
    // resolution pass gave it a predefined one, the type a conversion,
    // qualification or allocator names.
    [[nodiscard]] Object* expression_type(Object& object)
    {
        const auto* const expression = object.expression;
        if (expression == nullptr) {
            return nullptr;
        }
        switch (object.kind) {
        case vhpiTypeConvK:
        case vhpiQualifiedExprK:
            return type_by_mark(*expression);
        case vhpiAllocatorK: {
            if (expression->operands.empty()) {
                return nullptr;
            }
            const auto* const subtype = hir_expression(expression->operands.front());
            return subtype == nullptr ? nullptr : type_by_mark(*subtype);
        }
        case vhpiFuncCallK: {
            if (const auto* const callee = callee_of(*expression);
                callee != nullptr && callee->callable
                && callee->callable->return_type) {
                if (auto* const type
                    = subtype_object(*callee->callable->return_type, nullptr)) {
                    return type;
                }
            }
            break;
        }
        default:
            break;
        }
        // A predefined relational operator yields BOOLEAN (9.2.3).
        if (object.kind == vhpiFuncCallK
            && expression->kind != vhdl::ExpressionKind::call) {
            using P = vhdl::PredefinedOperation;
            const auto op = predefined_operator(*expression);
            if (op >= P::eq && op <= P::ge) {
                return standard_type(support::StandardDeclaration::boolean);
            }
        }
        if (auto* const type = stored_standard_type(expression->type)) {
            return type;
        }
        // The declared type typing stored for the expression (12.5), not a
        // type found by the spelling of its nominal type.
        if (expression->type.kind == vhdl::TypeIdentity::Kind::declared) {
            if (const auto* const definition
                = hir_.find_type(expression->type.declared)) {
                if (const auto* const declaration
                    = hir_.find_declaration(definition->declaration)) {
                    if (auto* const type = type_of_declaration(*declaration)) {
                        return type;
                    }
                }
            }
        }
        // Another predefined operator has the type of its operand.
        if (object.kind == vhpiFuncCallK
            && expression->kind != vhdl::ExpressionKind::call
            && !expression->operands.empty()) {
            if (auto* const operand
                = expression_object(object, expression->operands.front())) {
                return operand->type;
            }
        }
        return nullptr;
    }

    // The staticness of an expression object (IEEE 1076-2019 9.4, 19.8): a
    // literal is locally static; a call, aggregate, conversion or
    // qualification has the weakest staticness of its operands, and a call
    // of a function that is no predefined operator is at best globally
    // static, and only when it is pure.
    [[nodiscard]] std::optional<vhpiIntT> expression_staticness(
        Object& object, const std::size_t depth = 0U)
    {
        switch (object.kind) {
        case vhpiIntLiteralK:
        case vhpiRealLiteralK:
        case vhpiStringLiteralK:
        case vhpiBitStringLiteralK:
        case vhpiPhysLiteralK:
        case vhpiNullLiteralK:
        case vhpiEnumLiteralK:
            return vhpiLocallyStatic;
        case vhpiAggregateK:
        case vhpiFuncCallK:
        case vhpiTypeConvK:
        case vhpiQualifiedExprK:
            break;
        default:
            return staticness(object);
        }
        if (object.expression == nullptr) {
            return std::nullopt;
        }
        const auto& expression = *object.expression;
        vhpiIntT result = vhpiLocallyStatic;
        const auto fold = [&](const semantic::ExpressionId id) {
            auto* const operand = expression_object(object, id);
            std::optional<vhpiIntT> value;
            if (operand != nullptr) {
                value = expression_staticness(*operand, depth + 1U);
                if (!value) {
                    value = primary_staticness(*operand);
                }
            }
            result = std::max(result, value.value_or(vhpiDynamic));
        };
        if (object.kind == vhpiAggregateK) {
            for (const auto& association : expression.associations) {
                fold(association.value);
                for (const auto choice : association.choices) {
                    fold(choice);
                }
            }
        } else {
            for (const auto operand : expression.operands) {
                fold(operand);
            }
        }
        // An operator that no function of a package or the design resolves is
        // predefined, also where the linker's annotation is missing (a call
        // the normalization folded keeps its unfolded form).
        const bool predefined_operator
            = expression.kind != vhdl::ExpressionKind::call
            && ((expression.builtin_operator
                        != vhdl::BuiltinOperatorIdentity::none
                    && !is_native_declaration(callee_of(expression)))
                || callee_of(expression) == nullptr);
        if (object.kind == vhpiFuncCallK && !predefined_operator) {
            const auto* const callee = callee_of(expression);
            const bool pure = callee != nullptr && callee->callable
                && callee->callable->pure;
            result = pure ? std::max<vhpiIntT>(result, vhpiGloballyStatic)
                          : vhpiDynamic;
        }
        return result;
    }

    // The literal classes other than integer (Figure 26): real, string and
    // enumeration literals, a character literal being an enumeration literal.
    [[nodiscard]] Object* value_literal_object(
        const semantic::ExpressionId id, const vhdl::Expression& expression)
    {
        if (const auto found = literal_objects_.find(id.value());
            found != literal_objects_.end()) {
            return found->second;
        }
        Object* object = nullptr;
        switch (expression.kind) {
        case vhdl::ExpressionKind::real_literal: {
            const auto digits = without_underscores(expression.text);
            object = make_object(vhpiRealLiteralK, digits, nullptr);
            object->type = standard_type(support::StandardDeclaration::real);
            double value { };
            const auto* const end = digits.data() + digits.size();
            if (const auto [last, failure]
                = std::from_chars(digits.data(), end, value);
                failure == std::errc { } && last == end) {
                object->constant = PackedLogic4::from_aval_bval(
                    64U, std::bit_cast<std::uint64_t>(value), 0U);
            }
            break;
        }
        case vhdl::ExpressionKind::string_literal: {
            const std::string text = expression.decoded_string
                ? *expression.decoded_string
                : expression.text;
            object = make_object(vhpiStringLiteralK, text, nullptr);
            if (auto value = string_constant(
                    standard_type(support::StandardDeclaration::string), text)) {
                object->type = value->first;
                object->constant = std::move(value->second);
            }
            break;
        }
        case vhdl::ExpressionKind::boolean_literal: {
            // BOOLEAN's literal as typing decided it (5.2.2.1); the name
            // is the literal's (vhpiNameP, 19.4.5).
            if (!expression.boolean_value) {
                return nullptr;
            }
            const bool value = *expression.boolean_value;
            object = make_object(
                vhpiEnumLiteralK, value ? "TRUE" : "FALSE", nullptr);
            object->position = value ? 1 : 0;
            object->type = standard_type(support::StandardDeclaration::boolean);
            if (object->type != nullptr && object->type->type_data != nullptr) {
                object->constant = PackedLogic4::from_aval_bval(
                    width_of(*object->type), value ? 1U : 0U, 0U);
            }
            break;
        }
        default: {
            // A character literal keeps its quotes; its type is the one the
            // design's resolution gave it, when that is a predefined one.
            auto text = expression.text;
            if (text.size() == 1U) {
                text = "'" + text + "'";
            }
            object = make_object(vhpiEnumLiteralK, text, nullptr);
            auto* const type = stored_standard_type(expression.type);
            if (type != nullptr && type->type_data != nullptr) {
                const auto& literals = type->type_data->literals;
                if (const auto found = std::ranges::find(literals, text);
                    found != literals.end()) {
                    object->type = type;
                    object->position = found - literals.begin();
                }
            }
            break;
        }
        }
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        literal_objects_.emplace(id.value(), object);
        return object;
    }

    // A physical literal such as `5 ns` (class physLiteral), shared by value.
    [[nodiscard]] Object* physical_literal(
        const std::string_view digits, const std::string_view unit)
    {
        const auto name = std::string { digits } + " " + lower(unit);
        if (const auto found = physical_literals_.find(name);
            found != physical_literals_.end()) {
            return found->second;
        }
        auto* const object = make_object(vhpiPhysLiteralK, name, nullptr);
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        object->type = standard_type(support::StandardDeclaration::time);
        std::int64_t magnitude { };
        const auto* const end = digits.data() + digits.size();
        const auto parsed = std::from_chars(digits.data(), end, magnitude);
        if (object->type != nullptr && object->type->type_data != nullptr
            && parsed.ec == std::errc { } && parsed.ptr == end) {
            for (const auto& candidate : object->type->type_data->units) {
                if (same_name(candidate.name, unit)) {
                    object->position = candidate.scale;
                    object->constant = PackedLogic4::from_aval_bval(64U,
                        static_cast<std::uint64_t>(magnitude * candidate.scale),
                        0U);
                    break;
                }
            }
        }
        physical_literals_.emplace(name, object);
        return object;
    }

    // The time a delay holds, when the frontend kept only its parts and no
    // expression.
    [[nodiscard]] Object* delay_literal(const vhdl::Delay& delay)
    {
        const auto& value = delay.primary;
        if (value.divisor != 1U) {
            return nullptr;
        }
        if (!value.unit.empty()) {
            return physical_literal(std::to_string(value.magnitude), value.unit);
        }
        // Elaboration normalized the delay to resolution ticks; the literal
        // is written in the largest unit of TIME that holds it exactly.
        if (value.magnitude != 0U
            && value.magnitude
                > std::numeric_limits<std::uint64_t>::max() / femtoseconds_per_tick_) {
            return nullptr;
        }
        const auto femtoseconds = value.magnitude * femtoseconds_per_tick_;
        static constexpr std::array<std::pair<std::uint64_t, std::string_view>, 8>
            units { { { 3'600'000'000'000'000'000ULL, "hr" },
                { 60'000'000'000'000'000ULL, "min" },
                { 1'000'000'000'000'000ULL, "sec" },
                { 1'000'000'000'000ULL, "ms" }, { 1'000'000'000ULL, "us" },
                { 1'000'000ULL, "ns" }, { 1'000ULL, "ps" }, { 1ULL, "fs" } } };
        for (const auto& [scale, unit] : units) {
            if (femtoseconds == 0U ? scale == 1U : femtoseconds % scale == 0U) {
                return physical_literal(
                    std::to_string(femtoseconds / scale), unit);
            }
        }
        return nullptr;
    }

    // The delay a time relation of a statement object leads to.
    [[nodiscard]] const vhdl::Delay* statement_delay(
        const Object& object, const vhpiOneToOneT relation) const
    {
        const auto* const statement = object.statement;
        if (statement == nullptr) {
            return nullptr;
        }
        switch (relation) {
        case vhpiTimeOutExpr:
            return object.kind == vhpiWaitStmtK && statement->delay
                ? &*statement->delay
                : nullptr;
        case vhpiRejectTime:
            if (is_signal_assignment(object)) {
                const auto& assignment = assignment_of(*statement);
                return assignment.rejection_limit ? &*assignment.rejection_limit
                                                  : nullptr;
            }
            return nullptr;
        case vhpiTimeExpr:
            if (object.kind == vhpiWaveformElemK
                && object.part < statement->waveform.size()
                && statement->waveform[object.part].delay) {
                return &*statement->waveform[object.part].delay;
            }
            return nullptr;
        default:
            return nullptr;
        }
    }

    // The association elements of a function or procedure call
    // (vhpiParamAssocs, Figure 35), in the order of the actuals.
    [[nodiscard]] std::vector<Object*>& parameter_associations(Object& call)
    {
        auto& result = call.lists[ListKind::param_assocs];
        if (!result.empty()) {
            return result;
        }
        const auto add = [&](const std::optional<semantic::ExpressionId> actual,
                             const bool named) {
            auto* const object = make_object(vhpiAssocElemK, "", &call);
            object->position = static_cast<std::int64_t>(result.size());
            object->actual = actual;
            object->named = named;
            result.push_back(object);
        };
        if (call.expression != nullptr) {
            const auto& names = call.expression->argument_names;
            for (std::size_t index = 0U; index < call.expression->operands.size();
                 ++index) {
                add(call.expression->operands[index],
                    index < names.size() && !names[index].empty());
            }
        } else if (call.statement != nullptr) {
            for (const auto& argument : call.statement->procedure_arguments) {
                add(argument.actual,
                    argument.formal && !argument.formal->spelling.empty());
            }
        }
        return result;
    }

    // The index expressions of an indexed name (vhpiIndexExprs, Figure 25):
    // those of the expression, or for a name with literal indexes the
    // literals.
    [[nodiscard]] std::vector<Object*> index_expressions(Object& name)
    {
        std::vector<Object*> result;
        if (name.expression != nullptr) {
            const auto& operands = name.expression->operands;
            for (std::size_t index = 1U; index < operands.size(); ++index) {
                if (auto* const operand = expression_object(name, operands[index])) {
                    result.push_back(operand);
                }
            }
            return result;
        }
        for (const auto index : name.indexes) {
            result.push_back(integer_value_object(index));
        }
        return result;
    }

    // The integer literal object of a value.
    [[nodiscard]] Object* integer_value_object(const std::int64_t value)
    {
        if (const auto found = integer_objects_.find(value);
            found != integer_objects_.end()) {
            return found->second;
        }
        auto* const object = make_object(vhpiIntLiteralK, std::to_string(value), nullptr);
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        object->type = standard_type(support::StandardDeclaration::integer);
        const auto width = object->type != nullptr
                && object->type->type_data != nullptr
                && object->type->type_data->width != 0U
            ? object->type->type_data->width
            : 32U;
        object->constant = PackedLogic4::from_aval_bval(
            width, static_cast<std::uint64_t>(value), 0U);
        integer_objects_.emplace(value, object);
        return object;
    }

    // The range of a for loop (vhpiConstraint, Figure 40); only a range
    // whose bounds are literals has an object.
    [[nodiscard]] Object* loop_range(Object& loop)
    {
        if (loop.loop_range_object != nullptr) {
            return loop.loop_range_object;
        }
        if (loop.statement == nullptr || !loop.statement->loop_initial
            || !loop.statement->loop_limit) {
            return nullptr;
        }
        const auto left = integer_literal(*loop.statement->loop_initial);
        const auto right = integer_literal(*loop.statement->loop_limit);
        if (!left || !right) {
            return nullptr;
        }
        auto* const range = range_object(
            Range { *left, *right, loop.statement->loop_descending });
        loop.loop_range_object = range;
        return range;
    }

    // The formal parameter of the called subprogram that an association
    // element associates (vhpiFormal, Figure 35): the one named when the
    // association is named, else the one at its position.
    [[nodiscard]] Object* formal_of(Object& association)
    {
        if (association.kind != vhpiAssocElemK || association.parent == nullptr) {
            return nullptr;
        }
        const auto& call = *association.parent;
        const auto index = static_cast<std::size_t>(association.position);
        const vhdl::Declaration* callee = nullptr;
        std::string formal_name;
        if (call.expression != nullptr) {
            callee = callee_of(*call.expression);
            const auto& names = call.expression->argument_names;
            if (association.named && index < names.size()) {
                formal_name = names[index];
            }
        } else if (call.statement != nullptr) {
            const auto& statement = *call.statement;
            callee = procedure_callee(statement);
            if (association.named && index < statement.procedure_arguments.size()
                && statement.procedure_arguments[index].formal) {
                formal_name = statement.procedure_arguments[index].formal->spelling;
            }
        }
        if (callee == nullptr || !callee->callable) {
            return nullptr;
        }
        const auto& formals = callee->callable->formals;
        const vhdl::Declaration* formal = nullptr;
        if (!formal_name.empty()) {
            for (const auto id : formals) {
                const auto* const candidate = hir_.find_declaration(id);
                if (candidate != nullptr && same_name(candidate->name, formal_name)) {
                    formal = candidate;
                    break;
                }
            }
        } else if (index < formals.size()) {
            formal = hir_.find_declaration(formals[index]);
        }
        return formal == nullptr ? nullptr : param_object(*formal, nullptr);
    }

    // The element associations of an aggregate (vhpiElemAssocs, Figure 23).
    [[nodiscard]] std::vector<Object*>& element_associations(Object& aggregate)
    {
        auto& result = aggregate.lists[ListKind::elem_assocs];
        if (!result.empty() || aggregate.expression == nullptr) {
            return result;
        }
        for (const auto& association : aggregate.expression->associations) {
            auto* const object = make_object(vhpiElemAssocK, "", &aggregate);
            object->association = &association;
            object->named = !association.positional();
            object->source = association.source;
            result.push_back(object);
        }
        return result;
    }

    // The choices of an element association (vhpiChoices); a choice that is
    // a record element name has no object.
    [[nodiscard]] std::vector<Object*>& association_choices(Object& owner)
    {
        auto& result = owner.lists[ListKind::choices];
        if (!result.empty() || owner.association == nullptr) {
            return result;
        }
        for (const auto choice : owner.association->choices) {
            if (auto* const object = expression_object(owner, choice)) {
                result.push_back(object);
            }
        }
        if (owner.association->choice_marker
            == support::ExpressionMarker::vhdl_others_choice) {
            auto* const others = make_object(vhpiOthersK, "others", &owner);
            others->source = owner.association->source;
            result.push_back(others);
        }
        return result;
    }

    // The process equivalent to a concurrent assertion, procedure call or
    // signal assignment (vhpiEqProcessStmt, IEEE 1076-2019 11.4 to 11.7,
    // Figure 38). It shares the statement's label, position and
    // sensitivities and has no sequential statements of its own.
    [[nodiscard]] Object* equivalent_process(Object& statement)
    {
        if (!statement.is_stmt || statement.sequential || statement.equivalent
            || statement.process != nullptr || statement.statement == nullptr
            || !concurrent_kind(*statement.statement)) {
            return nullptr;
        }
        if (statement.equivalent_process_object != nullptr) {
            return statement.equivalent_process_object;
        }
        auto* const object
            = make_object(vhpiProcessStmtK, statement.name, statement.parent);
        object->case_name = statement.case_name;
        object->full_name = statement.full_name;
        object->full_case_name = statement.full_case_name;
        object->path = statement.path;
        object->statement = statement.statement;
        object->is_stmt = true;
        object->equivalent = true;
        object->label_name = statement.label_name;
        object->source = statement.source;
        statement.equivalent_process_object = object;
        return object;
    }

    [[nodiscard]] std::optional<vhpiIntT> span_line(
        const std::optional<semantic::SourceSpanId> source, const bool end) const
    {
        const auto& spans = semantics_.source_spans();
        if (!source || !source->valid() || source->value() >= spans.size()) {
            return std::nullopt;
        }
        const auto& span = spans.at(source->value());
        return static_cast<vhpiIntT>(end ? span.end.line : span.begin.line);
    }

    // --- collections (IEEE 1076-2019 19.15, 23.6) ------------------------------------

    [[nodiscard]] static bool is_collection(const Object& object) noexcept
    {
        return object.kind == vhpiAnyCollectionK
            || object.kind == vhpiDriverCollectionK;
    }

    // vhpi_create of a collection: a new one holding the object, or the
    // members of the collection, handle2 names, or `handle1` extended by
    // them; or of a foreign process or driver.
    [[nodiscard]] vhpiHandleT create(const vhpiClassKindT kind,
        const vhpiHandleT first, const vhpiHandleT second)
    {
        if (kind == vhpiProcessStmtK || kind == vhpiDriverK) {
            return create_foreign(kind, first, second);
        }
        if (kind != vhpiAnyCollectionK && kind != vhpiDriverCollectionK) {
            error(vhpiError, "vhpi_create does not create objects of class "
                    + kind_name(kind));
            return nullptr;
        }
        const bool drivers = kind == vhpiDriverCollectionK;
        Object* collection = nullptr;
        if (first != nullptr) {
            collection = object_of(first);
            if (collection == nullptr) {
                return nullptr;
            }
            if (collection->kind != kind) {
                error(vhpiError, "vhpi_create: handle1 is not an object of class "
                        + kind_name(kind));
                return nullptr;
            }
        }
        if (second == nullptr) {
            error(vhpiError, "vhpi_create: handle2 is missing");
            return nullptr;
        }
        auto* const member = object_of(second);
        if (member == nullptr) {
            return nullptr;
        }
        // A collection contributes its members, in order; copied first, as
        // it may be the one being extended.
        std::vector<Object*> added;
        if (is_collection(*member)) {
            if (drivers && member->kind != vhpiDriverCollectionK) {
                error(vhpiError, "vhpi_create: handle2 is neither a driver nor "
                                 "a driverCollection");
                return nullptr;
            }
            added = member->lists[ListKind::members];
        } else {
            added.push_back(member);
        }
        // The members of a driverCollection are drivers of subelements of
        // one declared signal (IEEE 1076-2019 23.6).
        if (drivers
            && std::ranges::any_of(added, [](const Object* const candidate) {
                   return candidate->kind != vhpiDriverK;
               })) {
            error(vhpiError, "vhpi_create: handle2 is neither a driver nor "
                             "a driverCollection");
            return nullptr;
        }
        if (drivers && !added.empty()) {
            const auto* const first_member = collection != nullptr
                    && !collection->lists[ListKind::members].empty()
                ? collection->lists[ListKind::members].front()
                : added.front();
            if (std::ranges::any_of(added,
                    [&](const Object* const candidate) {
                        return !same_declared_signal(
                            *first_member, *candidate);
                    })) {
                error(vhpiError, "vhpi_create: the members of a "
                                 "driverCollection are not all drivers of "
                                 "subelements of one declared signal");
                return nullptr;
            }
        }
        if (collection == nullptr) {
            collection = make_object(kind, "", nullptr);
        }
        auto& members = collection->lists[ListKind::members];
        members.insert(members.end(), added.begin(), added.end());
        return to_handle(collection);
    }

    // --- protected types (IEEE 1076-2019 23.26) --------------------------------------

    // Whether a variable declaration is of a protected type (IsProtectedType).
    [[nodiscard]] bool protected_variable(const Object& object) const
    {
        if (object.kind != vhpiVarDeclK || object.declaration == nullptr
            || !object.declaration->subtype) {
            return false;
        }
        const auto& mark = object.declaration->subtype->type_mark;
        if (!mark.target.valid()) {
            return false;
        }
        const auto* const definition = hir_.find_type(mark.target);
        return definition != nullptr
            && definition->form == vhdl::TypeForm::protected_type;
    }

    // vhpi_protected_call. A VHPI routine runs on the thread of the callback
    // or foreign subprogram that called it, at a point where the simulation
    // does not advance (callbacks run from the scheduler's safe points), so
    // no VHDL process can hold the variable meanwhile and exclusive access
    // is given. A nested call for a variable already held would wait forever
    // for itself in VHDL (4.3), so it is an error.
    [[nodiscard]] int protected_call(const vhpiHandleT variable,
        const vhpiUserFctT function, void* const data)
    {
        auto* const object = object_of(variable);
        if (object == nullptr) {
            return 1;
        }
        if (function == nullptr) {
            error(vhpiError, "vhpi_protected_call has no function");
            return 1;
        }
        if (object->kind != vhpiVarDeclK || object->declaration == nullptr
            || !object->declaration->shared || !protected_variable(*object)) {
            error(vhpiError, "vhpi_protected_call needs a shared variable of a "
                             "protected type");
            return 1;
        }
        if (!protected_held_.insert(object).second) {
            error(vhpiError, object->full_name
                    + " is held by an enclosing vhpi_protected_call");
            return 1;
        }
        struct Release {
            std::set<const Object*>& held;
            const Object* object;
            ~Release() { held.erase(object); }
        } const release { protected_held_, object };
        // The function takes the handle and the data (23.26); the header
        // declares it without parameters.
        using Function = int (*)(vhpiHandleT, void*);
        const auto callable = reinterpret_cast<Function>(
            reinterpret_cast<std::uintptr_t>(function));
        const auto result = callable(variable, data);
        // The routine itself succeeded, whatever the function's own calls
        // reported.
        clear_error();
        return result;
    }

    [[nodiscard]] static std::optional<semantic::ExpressionId> delay_expression(
        const std::optional<vhdl::Delay>& delay)
    {
        return delay ? delay->primary.expression : std::nullopt;
    }

    // The HIR expression a relation of a statement object leads to.
    [[nodiscard]] std::optional<semantic::ExpressionId> statement_expression(
        const Object& object, const vhpiOneToOneT relation) const
    {
        const auto* const statement = object.statement;
        if (statement == nullptr) {
            return std::nullopt;
        }
        switch (relation) {
        case vhpiCondExpr:
            switch (object.kind) {
            case vhpiBranchK:
            case vhpiCondWaveformK:
                return object.condition;
            case vhpiWhileLoopK:
            case vhpiExitStmtK:
            case vhpiNextStmtK:
            case vhpiWaitStmtK:
            case vhpiSeqAssertStmtK:
            case vhpiConcAssertStmtK:
                return statement->condition;
            default:
                return std::nullopt;
            }
        case vhpiLhsExpr:
            switch (object.kind) {
            case vhpiSimpleSigAssignStmtK:
            case vhpiCondSigAssignStmtK:
            case vhpiSelectSigAssignStmtK:
            case vhpiSeqSigAssignStmtK:
            case vhpiVarAssignStmtK:
                return assignment_of(*statement).target;
            default:
                return std::nullopt;
            }
        case vhpiRhsExpr:
            return object.kind == vhpiVarAssignStmtK
                ? assignment_of(*statement).value
                : std::nullopt;
        case vhpiCaseExpr:
            return object.kind == vhpiCaseStmtK ? statement->condition
                                                : std::nullopt;
        case vhpiSelectExpr:
            return object.kind == vhpiSelectSigAssignStmtK ? statement->condition
                                                           : std::nullopt;
        case vhpiReturnExpr:
            return object.kind == vhpiReturnStmtK ? statement->value
                                                  : std::nullopt;
        case vhpiTimeOutExpr:
            return object.kind == vhpiWaitStmtK
                ? delay_expression(statement->delay)
                : std::nullopt;
        case vhpiReportExpr:
            return object.kind == vhpiReportStmtK
                    || object.kind == vhpiSeqAssertStmtK
                    || object.kind == vhpiConcAssertStmtK
                ? statement->report
                : std::nullopt;
        case vhpiSeverityExpr:
            return object.kind == vhpiReportStmtK
                    || object.kind == vhpiSeqAssertStmtK
                    || object.kind == vhpiConcAssertStmtK
                ? statement->severity
                : std::nullopt;
        case vhpiRejectTime:
            switch (object.kind) {
            case vhpiSimpleSigAssignStmtK:
            case vhpiCondSigAssignStmtK:
            case vhpiSelectSigAssignStmtK:
            case vhpiSeqSigAssignStmtK:
                return delay_expression(
                    assignment_of(*statement).rejection_limit);
            default:
                return std::nullopt;
            }
        case vhpiTimeExpr:
            if (object.kind == vhpiWaveformElemK
                && object.part < statement->waveform.size()) {
                return delay_expression(statement->waveform[object.part].delay);
            }
            return std::nullopt;
        case vhpiValExpr:
            if (object.kind == vhpiWaveformElemK && !statement->unaffected
                && object.part < statement->waveform.size()) {
                return statement->waveform[object.part].value;
            }
            return std::nullopt;
        default:
            return std::nullopt;
        }
    }

    [[nodiscard]] static bool is_signal_assignment(const Object& object) noexcept
    {
        switch (object.kind) {
        case vhpiSimpleSigAssignStmtK:
        case vhpiCondSigAssignStmtK:
        case vhpiSelectSigAssignStmtK:
        case vhpiSeqSigAssignStmtK:
            return object.statement != nullptr;
        default:
            return false;
        }
    }

    // Whether a process, or the statements below, assign a signal or call
    // a procedure; a procedure may assign signals, so a call is taken to.
    void scan_activity(const std::vector<semantic::StatementId>& statements,
        bool& active) const
    {
        if (!fsim::support::stack_growth_detail::has_room()) {
            return fsim::support::with_stack(
                [&] { return scan_activity(statements, active); });
        }
        for (const auto id : statements) {
            const auto* const statement = hir_statement(id);
            if (statement == nullptr) {
                continue;
            }
            switch (statement->kind) {
            case vhdl::StatementKind::signal_assignment:
            case vhdl::StatementKind::force:
            case vhdl::StatementKind::release:
            case vhdl::StatementKind::procedure_call:
                active = true;
                break;
            default:
                break;
            }
            scan_activity(statement->statements, active);
            scan_activity(statement->else_statements, active);
            for (const auto& alternative : statement->alternatives) {
                scan_activity(alternative.statements, active);
            }
        }
    }

    // The IsPassive property of a process or concurrent statement.
    [[nodiscard]] vhpiIntT passive(const Object& object) const
    {
        if (object.process != nullptr) {
            bool active { };
            scan_activity(object.process->statements, active);
            return active ? 0 : 1;
        }
        if (object.equivalent && object.statement != nullptr) {
            return object.statement->kind == vhdl::StatementKind::assertion ? 1
                                                                            : 0;
        }
        return object.kind == vhpiConcAssertStmtK ? 1 : 0;
    }

    // The label of the loop an exit or next statement leaves (vhpiLoopLabelNameP).
    [[nodiscard]] std::string loop_label_of(const Object& object) const
    {
        if (object.statement != nullptr
            && !object.statement->loop_control_label.empty()) {
            return object.statement->loop_control_label;
        }
        for (const auto* current = object.parent; current != nullptr;
             current = current->parent) {
            if (current->kind == vhpiForLoopK || current->kind == vhpiWhileLoopK
                || current->kind == vhpiForeverLoopK) {
                return current->name;
            }
        }
        return { };
    }

    // A declared object of a region, created on first use.
    [[nodiscard]] Object* declared(Object& region,
        const vhdl::Declaration& declaration)
    {
        if (const auto kind = item_kind(declaration.form)) {
            return declared_item(region, declaration, *kind);
        }
        // The formals of a subprogram are its parameters, shared with the
        // subprogram declaration (IEEE 1076-2019 19.10).
        if (region.kind == vhpiSubpBodyK
            && declaration.form == vhdl::DeclarationForm::port) {
            Object* const subprogram
                = region.parent != nullptr && region.declaration != nullptr
                ? declared(*region.parent, *region.declaration)
                : nullptr;
            return param_object(
                declaration, subprogram != nullptr ? subprogram : &region);
        }
        const auto key = lower(declared_name(declaration));
        if (const auto found = region.children.find(key);
            found != region.children.end()) {
            return found->second;
        }
        if (declaration.form == vhdl::DeclarationForm::alias) {
            return declared_alias(region, declaration, key);
        }
        auto kind = vhpiConstDeclK;
        switch (declaration.form) {
        case vhdl::DeclarationForm::port:
            kind = vhpiPortDeclK;
            break;
        case vhdl::DeclarationForm::signal:
            kind = vhpiSigDeclK;
            break;
        case vhdl::DeclarationForm::generic_constant:
            kind = vhpiGenericDeclK;
            break;
        case vhdl::DeclarationForm::variable:
            kind = vhpiVarDeclK;
            break;
        case vhdl::DeclarationForm::constant:
            kind = vhpiConstDeclK;
            break;
        case vhdl::DeclarationForm::type:
        case vhdl::DeclarationForm::subtype: {
            auto* const type = type_of_declaration(declaration);
            if (type != nullptr) {
                region.children.emplace(key, type);
            }
            return type;
        }
        default:
            return nullptr;
        }
        auto* const object = make_declared_object(kind, declaration, &region);
        object->declaration = &declaration;
        object->full_name = region.full_name + ":" + object->name;
        object->full_case_name = region.full_case_name + ":" + object->case_name;
        if (declaration.subtype) {
            object->type = subtype_object(*declaration.subtype, nullptr);
        }
        if (!region.path.empty()) {
            object->signal = simulation_.find_signal(
                region.path + "." + declared_path_part(declaration));
        }
        // A generic takes the value elaboration gave it (an actual or an
        // override) before its default expression.
        if (!object->signal
            && declaration.form == vhdl::DeclarationForm::generic_constant) {
            elaborated_generic(region, *object);
        }
        if (!object->signal && !object->constant && declaration.initializer
            && (declaration.form == vhdl::DeclarationForm::constant
                || declaration.form
                    == vhdl::DeclarationForm::generic_constant)) {
            literal_constant(*object, *declaration.initializer);
        }
        if (object->signal) {
            if (const auto* const info = signal_info(*object->signal)) {
                object->type = refine(object->type, *info);
                // A scalar type's storage width is the simulator's layout of
                // every object of that type.
                if (auto* const type = object->type; type != nullptr
                    && type->type_data != nullptr && info->width != 0U
                    && (type->type_data->storage == Storage::integer
                        || type->type_data->storage == Storage::physical
                        || type->type_data->storage == Storage::enumeration)) {
                    type->type_data->width = info->width;
                }
            }
        }
        region.children.emplace(key, object);
        return object;
    }

    // The class of a file, subprogram, component, attribute or group
    // declaration, or of an attribute specification (IEEE 1076-2019 19.4,
    // Figure 14).
    [[nodiscard]] static std::optional<vhpiClassKindT> item_kind(
        const vhdl::DeclarationForm form)
    {
        switch (form) {
        case vhdl::DeclarationForm::file:
            return vhpiFileDeclK;
        case vhdl::DeclarationForm::function:
            return vhpiFuncDeclK;
        case vhdl::DeclarationForm::procedure:
            return vhpiProcDeclK;
        case vhdl::DeclarationForm::component:
            return vhpiCompDeclK;
        case vhdl::DeclarationForm::attribute_declaration:
            return vhpiAttrDeclK;
        case vhdl::DeclarationForm::attribute_specification:
            return vhpiAttrSpecK;
        case vhdl::DeclarationForm::group_template:
            return vhpiGroupTempDeclK;
        case vhdl::DeclarationForm::group_instance:
            return vhpiGroupDeclK;
        default:
            return std::nullopt;
        }
    }

    // One object per such declaration: subprograms overload and attribute
    // specifications repeat names, so these are keyed by declaration.
    [[nodiscard]] Object* declared_item(Object& region,
        const vhdl::Declaration& declaration, const vhpiClassKindT kind)
    {
        const auto key = std::pair { TaggedChild::declared_item,
            std::to_string(reinterpret_cast<std::uintptr_t>(&declaration)) };
        if (const auto found = region.tagged_children.find(key);
            found != region.tagged_children.end()) {
            return found->second;
        }
        auto* const object = make_declared_object(kind, declaration, &region);
        object->declaration = &declaration;
        object->full_name = region.full_name + ":" + object->name;
        object->full_case_name = region.full_case_name + ":" + object->case_name;
        if (kind == vhpiFileDeclK && declaration.subtype) {
            object->type = subtype_object(*declaration.subtype, nullptr);
        }
        // The generics and ports of a component (IEEE 1076-2019 19.4,
        // Figure 14).
        if (kind == vhpiCompDeclK && declaration.component) {
            for (const auto* const ids : { &declaration.component->generics,
                     &declaration.component->ports }) {
                for (const auto id : *ids) {
                    if (const auto* const item = hir_.find_declaration(id)) {
                        object->region_declarations.push_back(item);
                    }
                }
            }
        }
        region.tagged_children.emplace(key, object);
        return object;
    }

    // --- subprograms (IEEE 1076-2019 19.10) -----------------------------------------

    // The class of a formal parameter (Figure 34).
    [[nodiscard]] static vhpiClassKindT param_kind(
        const vhdl::Declaration& formal) noexcept
    {
        switch (formal.object_class) {
        case vhdl::ObjectClass::signal:
            return vhpiSigParamDeclK;
        case vhdl::ObjectClass::variable:
            return vhpiVarParamDeclK;
        case vhdl::ObjectClass::file:
            return vhpiFileParamDeclK;
        case vhdl::ObjectClass::constant:
            break;
        }
        return vhpiConstParamDeclK;
    }

    // The object of a formal parameter; the subprogram declaration, its body
    // and the association elements of its calls share it.
    [[nodiscard]] Object* param_object(
        const vhdl::Declaration& formal, Object* const parent)
    {
        if (const auto found = params_.find(&formal); found != params_.end()) {
            return found->second;
        }
        auto* const object = make_object(param_kind(formal), formal.name, parent);
        object->declaration = &formal;
        if (parent != nullptr) {
            object->full_name = parent->full_name + ":" + object->name;
            object->full_case_name = parent->full_case_name + ":" + object->case_name;
        }
        if (formal.subtype) {
            object->type = subtype_object(*formal.subtype, nullptr);
        }
        params_.emplace(&formal, object);
        return object;
    }

    // The formal parameters of a subprogram declaration (vhpiParamDecls).
    [[nodiscard]] std::vector<Object*>& parameter_declarations(Object& subprogram)
    {
        auto& result = subprogram.lists[ListKind::param_decls];
        if (!result.empty() || subprogram.declaration == nullptr
            || !subprogram.declaration->callable) {
            return result;
        }
        for (const auto id : subprogram.declaration->callable->formals) {
            if (const auto* const formal = hir_.find_declaration(id)) {
                result.push_back(param_object(*formal, &subprogram));
            }
        }
        return result;
    }

    // The body of a subprogram declaration (class subpBody, Figure 34):
    // its declarations and statements. A declaration that holds no body has
    // none; a specification whose body is declared apart gets that body.
    // The declaration that holds the body of a subprogram declaration: the
    // declaration itself when it has one, else the body declared apart in
    // the same declarative part or, for a package, in its package body
    // (IEEE 1076-2019 4.2.1, 4.8, Figure 34). Overloads are told apart by
    // the formal count, the formal names and, when both specifications
    // repeat them, the lexical elements.
    [[nodiscard]] const vhdl::Declaration* body_declaration(
        const Object& owner, const vhdl::Declaration& declaration) const
    {
        if (!declaration.callable) {
            return nullptr;
        }
        if (declaration.callable->defined) {
            return &declaration;
        }
        std::vector<const vhdl::Declaration*> candidates;
        const auto collect = [&](const vhdl::Declaration* const candidate) {
            if (candidate != nullptr && candidate != &declaration
                && candidate->callable && candidate->callable->defined
                && candidate->form == declaration.form
                && same_name(candidate->name, declaration.name)
                && candidate->callable->formals.size()
                    == declaration.callable->formals.size()) {
                candidates.push_back(candidate);
            }
        };
        for (const auto* const sibling : owner.region_declarations) {
            collect(sibling);
        }
        if (owner.unit != nullptr && owner.unit->kind == vhdl::UnitKind::package
            && owner.unit->primary_name.empty()) {
            for (const auto* const body :
                units_with_primary_name(owner.unit->name)) {
                const auto& unit = *body;
                if (unit.kind != vhdl::UnitKind::package
                    || unit.primary_name.empty()
                    || !same_name(unit.library, owner.unit->library)
                    || !same_name(unit.primary_name, owner.unit->name)) {
                    continue;
                }
                for (const auto id : unit.declarations) {
                    collect(hir_.find_declaration(id));
                }
            }
        }
        const auto formal_names_match = [&](const vhdl::Declaration& body) {
            const auto& left = declaration.callable->formals;
            const auto& right = body.callable->formals;
            for (std::size_t index = 0; index < left.size(); ++index) {
                const auto* const a = hir_.find_declaration(left[index]);
                const auto* const b = hir_.find_declaration(right[index]);
                if (a == nullptr || b == nullptr
                    || !same_name(a->name, b->name)) {
                    return false;
                }
            }
            return true;
        };
        const vhdl::Declaration* found { };
        for (const auto* const candidate : candidates) {
            if (!formal_names_match(*candidate)) {
                continue;
            }
            const auto& lexemes = candidate->callable->specification_lexemes;
            if (!lexemes.empty()
                && lexemes == declaration.callable->specification_lexemes) {
                return candidate;
            }
            if (found == nullptr) {
                found = candidate;
            }
        }
        return found;
    }

    [[nodiscard]] Object* body_object(
        Object& owner, const vhdl::Declaration& specification)
    {
        const auto* const resolved = body_declaration(owner, specification);
        if (resolved == nullptr) {
            return nullptr;
        }
        const auto& declaration = *resolved;
        const auto key = std::pair { TaggedChild::subprogram_body,
            std::to_string(reinterpret_cast<std::uintptr_t>(&declaration)) };
        if (const auto found = owner.tagged_children.find(key);
            found != owner.tagged_children.end()) {
            return found->second;
        }
        auto* const object = make_declared_object(vhpiSubpBodyK, declaration, &owner);
        // The object stands for the specification: formals and the result
        // type are the subprogram declaration's (Figure 34).
        object->declaration = &specification;
        object->body_declaration = &declaration;
        object->body = &declaration.statements;
        object->source = declaration.source;
        object->full_name = owner.full_name + ":" + object->name;
        object->full_case_name = owner.full_case_name + ":" + object->case_name;
        const auto& callable = *declaration.callable;
        for (const auto id : declaration.children) {
            if (callable.return_identifier
                && callable.return_identifier->value() == id.value()) {
                continue;
            }
            if (const auto* const child = hir_.find_declaration(id)) {
                object->region_declarations.push_back(child);
            }
        }
        std::size_t next_loop { };
        number_loops(declaration.statements, next_loop);
        owner.tagged_children.emplace(key, object);
        return object;
    }

    // The subprogram bodies of the design: those declared in a region, a
    // process or another body, found once.
    [[nodiscard]] const std::vector<Object*>& all_bodies()
    {
        if (all_bodies_) {
            return *all_bodies_;
        }
        all_bodies_.emplace();
        std::vector<Object*> owners;
        if (auto* const top = root()) {
            owners.push_back(top);
        }
        for (auto* const package : package_instances()) {
            owners.push_back(package);
        }
        std::set<const Object*> seen;
        while (!owners.empty()) {
            auto* const owner = owners.back();
            owners.pop_back();
            if (!seen.insert(owner).second) {
                continue;
            }
            for (const auto* const declaration : owner->region_declarations) {
                if (declaration->form != vhdl::DeclarationForm::function
                    && declaration->form != vhdl::DeclarationForm::procedure) {
                    continue;
                }
                if (auto* const body = body_object(*owner, *declaration)) {
                    // A specification and a body declared apart share one
                    // object.
                    if (std::ranges::find(*all_bodies_, body)
                        == all_bodies_->end()) {
                        all_bodies_->push_back(body);
                        owners.push_back(body);
                    }
                }
            }
            if (is_region(*owner)) {
                for (auto* const item : region_statements(*owner)) {
                    if (item->kind == vhpiProcessStmtK || is_region(*item)) {
                        owners.push_back(item);
                    }
                }
            }
        }
        return *all_bodies_;
    }

    // The file, line and column where an object begins.
    struct ObjectLocation {
        std::string file;
        std::uint32_t line { };
        std::uint32_t column { };
    };

    // Where an object is: its own statement, its declaration, its block or
    // generate statement, or its design unit (IEEE 1076-2019 Figure 14).
    [[nodiscard]] std::optional<ObjectLocation>
    source_location(const Object& object) const
    {
        auto source = object.source;
        if (!source && object.declaration != nullptr) {
            source = object.declaration->source;
        }
        if (!source && object.generate != nullptr) {
            source = object.generate->source;
        }
        if (!source && object.unit != nullptr
            && (is_design_unit(object) || object.kind == vhpiRootInstK
                || object.kind == vhpiPackInstK)) {
            source = object.unit->source;
        }
        const auto& semantics = semantics_;
        if (!source || !source->valid()
            || source->value() >= semantics.source_spans().size()) {
            return std::nullopt;
        }
        const auto& span = semantics.source_spans().at(source->value());
        if (!span.logical_name.empty()) {
            return ObjectLocation {
                span.logical_name, span.begin.line, span.begin.column };
        }
        if (span.file.valid()
            && span.file.value() < semantics.source_files().size()) {
            return ObjectLocation {
                semantics.source_files().at(span.file.value()).physical_name,
                span.begin.line, span.begin.column };
        }
        return std::nullopt;
    }

    // An alias of an object, which reads and indexes as the object does and
    // has the alias's own subtype when that has the same extent (IEEE
    // 1076-2019 6.6.2, 19.4.3 vhpiAliasedName). An alias of anything but
    // an object has no VHPI object.
    [[nodiscard]] Object* declared_alias(Object& region,
        const vhdl::Declaration& declaration, const std::string& key)
    {
        if (!declaration.alias_target
            || !resolving_aliases_.insert(&declaration).second) {
            return nullptr;
        }
        const auto handle = handle_by_name(
            std::string { declaration.alias_target->spelling }.c_str(),
            to_handle(&region));
        resolving_aliases_.erase(&declaration);
        if (handle == nullptr) {
            return nullptr;
        }
        auto* target = object_of(handle);
        // An alias of an element or a slice names that part of the object
        // (IEEE 1076-2019 6.6.2); its expression keeps the selection.
        if (target != nullptr && declaration.initializer) {
            target = aliased_part(*target, *declaration.initializer, 0U);
        }
        if (target == nullptr || is_type(*target) || is_region(*target)
            || target->type == nullptr || target->type->type_data == nullptr) {
            return nullptr;
        }
        auto* const object
            = make_declared_object(vhpiAliasDeclK, declaration, &region);
        object->declaration = &declaration;
        object->aliased = target;
        object->full_name = region.full_name + ":" + object->name;
        object->full_case_name = region.full_case_name + ":" + object->case_name;
        object->signal = target->signal;
        object->constant = target->constant;
        object->offset = target->offset;
        object->call_slot = target->call_slot;
        object->call_result = target->call_result;
        object->type = target->type;
        if (declaration.subtype) {
            auto* const subtype = subtype_object(*declaration.subtype, nullptr);
            if (subtype != nullptr && subtype->type_data != nullptr
                && width_of(*subtype) == width_of(*target->type)) {
                object->type = subtype;
            }
        }
        region.children.emplace(key, object);
        return object;
    }

    // The part of an alias's named object that its index or slice name
    // selects, with literal indexes and bounds.
    [[nodiscard]] Object* aliased_part(Object& named,
        const semantic::ExpressionId id, const std::size_t depth)
    {
        const auto* const expression = hir_expression(id);
        if (expression == nullptr) {
            return nullptr;
        }
        switch (expression->kind) {
        case vhdl::ExpressionKind::name:
            return &named;
        case vhdl::ExpressionKind::slice: {
            if (expression->operands.size() != 3U) {
                return nullptr;
            }
            auto* const prefix
                = aliased_part(named, expression->operands[0], depth + 1U);
            const auto left = integer_literal(expression->operands[1]);
            const auto right = integer_literal(expression->operands[2]);
            if (prefix == nullptr || !left || !right) {
                return nullptr;
            }
            return sliced(*prefix,
                Range { *left, *right, expression->range_direction == semantic::vhdl::WrittenRangeDirection::downto });
        }
        case vhdl::ExpressionKind::index: {
            if (expression->operands.size() < 2U) {
                return nullptr;
            }
            auto* const prefix
                = aliased_part(named, expression->operands[0], depth + 1U);
            std::vector<std::int64_t> indexes;
            for (std::size_t operand = 1U;
                operand < expression->operands.size(); ++operand) {
                const auto index
                    = integer_literal(expression->operands[operand]);
                if (!index) {
                    return nullptr;
                }
                indexes.push_back(*index);
            }
            return prefix == nullptr ? nullptr : indexed(*prefix, indexes);
        }
        default:
            return nullptr;
        }
    }

    [[nodiscard]] const vhdl::Expression* hir_expression(
        const semantic::ExpressionId id) const
    {
        const auto& expressions = hir_.expressions();
        const auto index = static_cast<std::size_t>(id.value());
        if (index < expressions.size() && expressions[index].id == id) {
            return &expressions[index];
        }
        // Expression ids are shared across languages, so a VHDL
        // expression's position need not be its id.
        return hir_.find_expression(id);
    }

    // An integer literal, optionally negated.
    [[nodiscard]] std::optional<std::int64_t> integer_literal(
        const semantic::ExpressionId id) const
    {
        const auto* expression = hir_expression(id);
        bool negative = false;
        if (expression != nullptr && predefined_negation(*expression)) {
            negative = true;
            expression = hir_expression(expression->operands.front());
        }
        if (expression == nullptr
            || expression->kind != vhdl::ExpressionKind::integer_literal) {
            return std::nullopt;
        }
        std::string digits;
        for (const auto character : expression->text) {
            if (character != '_') {
                digits.push_back(character);
            }
        }
        std::int64_t value { };
        const auto* const end = digits.data() + digits.size();
        if (const auto [last, failure]
            = std::from_chars(digits.data(), end, value);
            failure != std::errc { } || last != end) {
            return std::nullopt;
        }
        return negative ? -value : value;
    }

    // A real literal, optionally negated.
    [[nodiscard]] std::optional<double> real_literal(
        const std::optional<semantic::ExpressionId> id) const
    {
        const auto* expression = id ? hir_expression(*id) : nullptr;
        bool negative = false;
        if (expression != nullptr && predefined_negation(*expression)) {
            negative = true;
            expression = hir_expression(expression->operands.front());
        }
        if (expression == nullptr
            || expression->kind != vhdl::ExpressionKind::real_literal) {
            return std::nullopt;
        }
        std::string digits;
        for (const auto character : expression->text) {
            if (character != '_') {
                digits.push_back(character);
            }
        }
        double value { };
        const auto* const end = digits.data() + digits.size();
        if (const auto [last, failure]
            = std::from_chars(digits.data(), end, value);
            failure != std::errc { } || last != end) {
            return std::nullopt;
        }
        return negative ? -value : value;
    }

    // The bounds of a floating point range written with real literals
    // (IEEE 1076-2019 5.2.5.1); none for any other range.
    [[nodiscard]] std::optional<std::pair<double, double>> real_bounds(
        const vhdl::RangeConstraint& constraint) const
    {
        const auto left = real_static(constraint.left_expression);
        const auto right = real_static(constraint.right_expression);
        if (!left || !right) {
            return std::nullopt;
        }
        return std::pair { *left, *right };
    }

    // The value of a static real expression a floating point bound can be
    // written with (IEEE 1076-2019 5.2.5.1, 9.4): a real literal, a constant
    // of the design with that unique name and a static initializer, and the
    // predefined sign, `+`, `-`, `*` and `/` over those. None for anything
    // else (the bound then is the predefined REAL's).
    [[nodiscard]] std::optional<double> real_static(
        const std::optional<semantic::ExpressionId> id,
        const std::size_t depth = 0U) const
    {
        if (const auto literal = real_literal(id)) {
            return literal;
        }
        const auto* const expression = id ? hir_expression(*id) : nullptr;
        if (expression == nullptr) {
            return std::nullopt;
        }
        const auto operand = [&](const std::size_t index) {
            return index < expression->operands.size()
                ? real_static(expression->operands[index], depth + 1U)
                : std::nullopt;
        };
        if (expression->kind == vhdl::ExpressionKind::unary
            && expression->operands.size() == 1U) {
            const auto value = operand(0U);
            if (!value) {
                return std::nullopt;
            }
            const auto op = predefined_operator(*expression);
            if (op == vhdl::PredefinedOperation::negation) {
                return -*value;
            }
            return op == vhdl::PredefinedOperation::identity ? value : std::nullopt;
        }
        if (expression->kind == vhdl::ExpressionKind::binary
            && expression->operands.size() == 2U) {
            using P = vhdl::PredefinedOperation;
            const auto op = predefined_operator(*expression);
            if (op == P::none) {
                return std::nullopt;
            }
            const auto left = operand(0U);
            const auto right = operand(1U);
            if (!left || !right) {
                return std::nullopt;
            }
            if (op == P::add) {
                return *left + *right;
            }
            if (op == P::subtract) {
                return *left - *right;
            }
            if (op == P::multiply) {
                return *left * *right;
            }
            if (op == P::divide && *right != 0.0) {
                return *left / *right;
            }
            return std::nullopt;
        }
        // A constant name: the declaration analysis stored for it (12.3,
        // 12.4; gate BD2 K3), or the full declaration that completes a
        // deferred one (4.8), with its initializer.
        if (expression->kind == vhdl::ExpressionKind::name
            && expression->referenced_name
            && expression->referenced_name->selected
            && expression->referenced_name->selected_parts == 0U) {
            const auto* declaration
                = hir_.find_declaration(*expression->referenced_name->selected);
            if (declaration != nullptr && declaration->deferred
                && declaration->completion) {
                declaration = hir_.find_declaration(*declaration->completion);
            }
            return declaration != nullptr
                    && declaration->form == vhdl::DeclarationForm::constant
                    && declaration->initializer
                ? real_static(declaration->initializer, depth + 1U)
                : std::nullopt;
        }
        return std::nullopt;
    }

    // The value elaboration gave a generic of an instance (IEEE 1076-2019
    // 14.3.2): an integer, or a string shown as its literal.
    void elaborated_generic(const Object& region, Object& object)
    {
        if (region.specialization == nullptr || object.type == nullptr
            || object.type->type_data == nullptr) {
            return;
        }
        const auto& parameters = region.specialization->parameters;
        const auto found = std::ranges::find_if(parameters,
            [&](const auto& parameter) {
                return same_name(parameter.name, object.case_name);
            });
        if (found == parameters.end()) {
            return;
        }
        const std::string_view display = found->value;
        const auto& data = *object.type->type_data;
        if (display.size() >= 2U && display.front() == '"'
            && display.back() == '"') {
            std::string text;
            for (std::size_t position = 1U; position + 1U < display.size();
                 ++position) {
                text.push_back(display[position]);
                if (display[position] == '"') {
                    ++position;
                }
            }
            if (auto value = string_constant(object.type, text)) {
                object.type = value->first;
                object.constant = std::move(value->second);
            }
            return;
        }
        if (data.storage == Storage::enumeration
            || data.storage == Storage::logic9) {
            // The identity of an enumeration value is its position number;
            // the display may be the literal.
            const std::string_view identity = found->identity;
            std::size_t position { };
            const auto* const last = identity.data() + identity.size();
            if (const auto [end, failure]
                = std::from_chars(identity.data(), last, position);
                !identity.empty() && failure == std::errc { } && end == last
                && position < data.literals.size()) {
                object.constant
                    = enumeration_constant(data, data.literals[position]);
            } else if (auto value = enumeration_constant(data, display)) {
                object.constant = std::move(*value);
            }
            return;
        }
        if (data.storage != Storage::integer) {
            return;
        }
        std::int64_t value { };
        const auto* const end = display.data() + display.size();
        if (const auto [last, failure]
            = std::from_chars(display.data(), end, value);
            failure != std::errc { } || last != end) {
            return;
        }
        object.constant = PackedLogic4::from_aval_bval(
            data.width != 0U ? data.width : 32U,
            static_cast<std::uint64_t>(value), 0U);
    }

    // The value of a constant whose initializer is a literal (IEEE 1076-2019
    // 22.5): an integer, a negated integer, a string, which also constrains
    // an unconstrained string type by its length (5.3.2.2), or a record
    // aggregate of those.
    void literal_constant(Object& object, const semantic::ExpressionId id)
    {
        if (auto value = literal_value(object.type, id, 0U)) {
            object.type = value->first;
            object.constant = std::move(value->second);
        }
    }

    [[nodiscard]] std::optional<std::pair<Object*, PackedLogic4>>
    literal_value(Object* const type, const semantic::ExpressionId id,
        const std::size_t depth)
    {
        const auto find = [&](const semantic::ExpressionId expression) {
            return hir_expression(expression);
        };
        const auto* expression = find(id);
        if (expression == nullptr || type == nullptr
            || type->type_data == nullptr) {
            return std::nullopt;
        }
        const auto& data = *type->type_data;
        // A type no signal lays out has the 32-bit INTEGER representation.
        const auto integer_width = data.width != 0U ? data.width : 32U;
        if (data.storage == Storage::integer && integer_width <= 64U) {
            bool negative = false;
            if (predefined_negation(*expression)) {
                negative = true;
                expression = find(expression->operands.front());
            }
            if (expression == nullptr
                || expression->kind != vhdl::ExpressionKind::integer_literal) {
                return std::nullopt;
            }
            std::string digits;
            for (const auto character : expression->text) {
                if (character != '_') {
                    digits.push_back(character);
                }
            }
            std::int64_t value { };
            const auto* const end = digits.data() + digits.size();
            if (const auto [last, failure]
                = std::from_chars(digits.data(), end, value);
                failure != std::errc { } || last != end) {
                return std::nullopt;
            }
            return std::pair { type, PackedLogic4::from_aval_bval(
                integer_width,
                static_cast<std::uint64_t>(negative ? -value : value), 0U) };
        }
        if (data.storage == Storage::record
            && expression->kind == vhdl::ExpressionKind::aggregate
            && expression->associations.size() == data.fields.size()) {
            // Each element association names one element, positionally or
            // by its simple name (IEEE 1076-2019 9.3.3.2).
            auto fields = data.fields;
            std::vector<std::optional<PackedLogic4>> values(fields.size());
            for (std::size_t index = 0U;
                 index < expression->associations.size(); ++index) {
                const auto& association = expression->associations[index];
                auto position = index;
                if (!association.positional()) {
                    // The element the choice names, at the position typing
                    // stored for it by the element's lexical identity
                    // (15.4; vhdl::Name::element_positions).
                    const auto* const choice = association.choices.size() == 1U
                        ? find(association.choices.front())
                        : nullptr;
                    if (choice == nullptr
                        || choice->kind != vhdl::ExpressionKind::name
                        || !choice->referenced_name
                        || choice->referenced_name->element_positions.size()
                            != 1U) {
                        return std::nullopt;
                    }
                    position = choice->referenced_name->element_positions.front();
                }
                if (position >= values.size() || values[position]) {
                    return std::nullopt;
                }
                auto element = literal_value(
                    fields[position].type, association.value, depth + 1U);
                if (!element) {
                    return std::nullopt;
                }
                fields[position].type = element->first;
                values[position] = std::move(element->second);
            }
            // The first element is the most significant (as selected names
            // read it).
            std::size_t width { };
            for (const auto& value : values) {
                width += value->width();
            }
            PackedLogic4 bits(width, Logic4::zero);
            auto lsb = width;
            for (const auto& value : values) {
                lsb -= value->width();
                for (std::size_t bit = 0U; bit < value->width(); ++bit) {
                    bits.set(lsb + bit, value->get(bit));
                }
            }
            bool refined = false;
            for (std::size_t index = 0U; index < fields.size(); ++index) {
                refined = refined
                    || fields[index].type != data.fields[index].type;
            }
            auto* value_type = type;
            if (refined) {
                value_type = constrained(*type);
                value_type->type_data->fields = std::move(fields);
            }
            return std::pair { value_type, std::move(bits) };
        }
        if (data.storage == Storage::real
            && expression->kind == vhdl::ExpressionKind::real_literal) {
            std::string digits;
            for (const auto character : expression->text) {
                if (character != '_') {
                    digits.push_back(character);
                }
            }
            double value { };
            const auto* const end = digits.data() + digits.size();
            if (const auto [last, failure]
                = std::from_chars(digits.data(), end, value);
                failure != std::errc { } || last != end) {
                return std::nullopt;
            }
            return std::pair { type, PackedLogic4::from_aval_bval(64U,
                std::bit_cast<std::uint64_t>(value), 0U) };
        }
        if ((data.storage == Storage::enumeration
                || data.storage == Storage::logic9)
            && (expression->kind == vhdl::ExpressionKind::boolean_literal
                || expression->kind == vhdl::ExpressionKind::logic_literal
                || expression->kind == vhdl::ExpressionKind::name)) {
            if (expression->kind == vhdl::ExpressionKind::boolean_literal) {
                // BOOLEAN's literal as typing decided it (5.2.2.1): its
                // position in the type (FALSE 0, TRUE 1).
                const auto position = expression->boolean_value
                    ? static_cast<std::size_t>(*expression->boolean_value ? 1U : 0U)
                    : data.literals.size();
                if (position >= data.literals.size()) {
                    return std::nullopt;
                }
                if (auto value = enumeration_constant(data, data.literals[position])) {
                    return std::pair { type, std::move(*value) };
                }
                return std::nullopt;
            }
            auto text = expression->text;
            if (expression->kind == vhdl::ExpressionKind::logic_literal
                && text.size() == 1U) {
                text = "'" + text + "'";
            }
            if (auto value = enumeration_constant(data, text)) {
                return std::pair { type, std::move(*value) };
            }
            return std::nullopt;
        }
        if (expression->kind != vhdl::ExpressionKind::string_literal
            || !expression->decoded_string) {
            return std::nullopt;
        }
        return string_constant(type, *expression->decoded_string);
    }

    // The value of an enumeration literal of a type: a character literal
    // matches exactly, an identifier without regard to case (IEEE 1076-2019
    // 15.4).
    [[nodiscard]] static std::optional<PackedLogic4> enumeration_constant(
        const TypeData& data, const std::string_view text)
    {
        const auto found = std::ranges::find_if(data.literals,
            [&](const std::string& literal) {
                return text.starts_with('\'') ? literal == text
                                               : same_name(literal, text);
            });
        if (found == data.literals.end()) {
            return std::nullopt;
        }
        PackedLogic4 bits(std::max<std::size_t>(data.width, 1U), Logic4::zero);
        store_scalar(bits, data, 0U, found - data.literals.begin());
        return bits;
    }

    // The value of a string literal of a one-dimensional array of a type with
    // character literals (STRING, STD_LOGIC_VECTOR), which also constrains an
    // unconstrained array type by its length (IEEE 1076-2019 5.3.2.2,
    // 15.7).
    [[nodiscard]] std::optional<std::pair<Object*, PackedLogic4>>
    string_constant(Object* const type, const std::string_view text)
    {
        if (type == nullptr || type->type_data == nullptr) {
            return std::nullopt;
        }
        const auto& data = *type->type_data;
        if (data.storage != Storage::array || data.element == nullptr
            || data.element->type_data == nullptr || text.empty()) {
            return std::nullopt;
        }
        const auto& element = *data.element->type_data;
        if (element.storage != Storage::enumeration
            && element.storage != Storage::logic9) {
            return std::nullopt;
        }
        std::vector<std::int64_t> positions;
        for (const auto character : text) {
            // CHARACTER's position is the character code (16.3).
            if (element.literals.size() == 256U) {
                positions.push_back(static_cast<unsigned char>(character));
                continue;
            }
            const std::string literal { '\'', character, '\'' };
            const auto found = std::ranges::find(element.literals, literal);
            if (found == element.literals.end()) {
                return std::nullopt;
            }
            positions.push_back(found - element.literals.begin());
        }
        auto* value_type = type;
        if (data.unconstrained || data.dimensions.empty()) {
            const auto* const index = data.index_types.empty()
                ? nullptr
                : data.index_types.front();
            const auto left = index != nullptr && index->type_data != nullptr
                    && index->type_data->range
                ? index->type_data->range->left
                : 1;
            value_type = constrained(*type);
            value_type->type_data->dimensions = { Range { left,
                left + static_cast<std::int64_t>(text.size()) - 1, false } };
            value_type->type_data->unconstrained = false;
        }
        if (value_type->type_data->dimensions.size() != 1U
            || static_cast<std::size_t>(
                   value_type->type_data->dimensions.front().length())
                != text.size()) {
            return std::nullopt;
        }
        // The leftmost element is the most significant.
        const auto width = std::max<std::size_t>(element.width, 1U);
        PackedLogic4 bits(text.size() * width, Logic4::zero);
        for (std::size_t index = 0U; index < positions.size(); ++index) {
            store_scalar(bits, element,
                (positions.size() - 1U - index) * width, positions[index]);
        }
        return std::pair { value_type, std::move(bits) };
    }

    // The declaration a name denotes in a region; a type name denotes the
    // full declaration of an incomplete type (IEEE 1076-2019 5.4.2).
    [[nodiscard]] Object* find_declared(Object& region, std::string_view name)
    {
        const vhdl::Declaration* match = nullptr;
        for (const auto* const declaration : region.region_declarations) {
            if (!same_name(declared_name(*declaration), name)) {
                continue;
            }
            if (match == nullptr) {
                match = declaration;
            } else if (declaration->form == vhdl::DeclarationForm::type
                && match->form == vhdl::DeclarationForm::type) {
                match = declaration;
            }
        }
        if (match != nullptr) {
            return declared(region, *match);
        }
        if (region.parameter_child != nullptr
            && same_name(region.parameter_child->case_name, name)) {
            return region.parameter_child;
        }
        for (auto* const child : child_instances(region)) {
            if (same_name(child->case_name, name)) {
                return child;
            }
        }
        const auto* const generates = region.generate != nullptr
            ? &region.generate->nested
            : region.unit != nullptr && region.kind != vhpiPackInstK
            ? &region.unit->generates
            : nullptr;
        if (generates != nullptr) {
            for (const auto& generate : *generates) {
                if (!same_name(generate.label, name)) {
                    continue;
                }
                if (generate.kind == vhdl::GenerateKind::iterative) {
                    return generate_object(region, generate, std::nullopt);
                }
                const auto occurrences = generate_occurrences(region, generate);
                return occurrences.empty() ? nullptr : occurrences.front();
            }
        }
        // A process or a concurrent statement, by its label.
        if (is_region(region)) {
            for (auto* const statement : concurrent_statements(region)) {
                if (same_name(statement->case_name, name)) {
                    return statement;
                }
            }
        }
        return nullptr;
    }

    // --- elaborated subtypes ---------------------------------------------------------

    [[nodiscard]] const elaboration::SignalInfo* signal_info(
        const SignalId signal)
    {
        if (signal_infos_.empty()) {
            for (const auto& info : simulation_.design().signals()) {
                signal_infos_.emplace(info.id, &info);
            }
        }
        const auto found = signal_infos_.find(signal);
        return found == signal_infos_.end() ? nullptr : found->second;
    }

    // A subtype of `type` with the constraints elaboration resolved for an
    // object (IEEE 1076-2019 14.4.2.2); `type` itself when it already has
    // them.
    template <typename Metadata>
    [[nodiscard]] Object* refine(Object* const type, const Metadata& metadata)
    {
        if (type == nullptr || type->type_data == nullptr) {
            return type;
        }
        const auto& data = *type->type_data;
        if (data.storage == Storage::array && metadata.vhdl_array) {
            const auto& array = *metadata.vhdl_array;
            std::vector<Range> dimensions;
            for (const auto& dimension : array.dimensions) {
                if (!dimension.range) {
                    return type;
                }
                dimensions.push_back(Range { dimension.range->left,
                    dimension.range->right, dimension.range->descending });
            }
            auto* element = data.element;
            if (element != nullptr && !array.element_types.empty()) {
                element = refine(element, array.element_types.front());
            }
            if (dimensions.empty()
                || (dimensions == data.dimensions && element == data.element)) {
                return type;
            }
            auto* const result = constrained(*type);
            result->type_data->dimensions = std::move(dimensions);
            result->type_data->element = element;
            result->type_data->unconstrained = false;
            return result;
        }
        // A one-dimensional array that elaboration lays out as a packed
        // vector (numeric_std UNSIGNED and SIGNED) carries its constraint
        // only as the packed range.
        if constexpr (requires { metadata.packed_range; }) {
            if (data.storage == Storage::array && !metadata.vhdl_array
                && metadata.packed_range && data.dimensions.size() <= 1U) {
                const auto& packed = *metadata.packed_range;
                std::vector<Range> dimensions { Range {
                    packed.left, packed.right, packed.descending } };
                if (dimensions == data.dimensions) {
                    return type;
                }
                auto* const result = constrained(*type);
                result->type_data->dimensions = std::move(dimensions);
                result->type_data->unconstrained = false;
                return result;
            }
        }
        // Elaboration lays out one member per record element, in the
        // record's element order (5.3.3), so a field's member is the one at
        // its position.
        if (data.storage == Storage::record && !metadata.packed_members.empty()
            && metadata.packed_members.size() == data.fields.size()) {
            auto fields = data.fields;
            bool changed = false;
            for (std::size_t index = 0U; index < fields.size(); ++index) {
                auto& field = fields[index];
                const auto& member = metadata.packed_members[index];
                if (member.nested_types.empty()) {
                    continue;
                }
                auto* const refined
                    = refine(field.type, member.nested_types.front());
                changed = changed || refined != field.type;
                field.type = refined;
            }
            if (!changed) {
                return type;
            }
            auto* const result = constrained(*type);
            result->type_data->fields = std::move(fields);
            return result;
        }
        return type;
    }

    // An anonymous subtype of `type` that adds constraints.
    [[nodiscard]] Object* constrained(Object& type)
    {
        auto* const result = make_object(vhpiSubtypeDeclK, "", nullptr);
        result->type_data = std::make_unique<TypeData>(*type.type_data);
        result->type_data->parent = &type;
        result->type_data->anonymous = true;
        result->name = type.name;
        result->case_name = type.case_name;
        result->full_name = type.full_name;
        result->full_case_name = type.full_case_name;
        return result;
    }

    // The element declarations of a record type, shared by its subtypes.
    [[nodiscard]] std::vector<Object*>& element_declarations(Object& type)
    {
        auto* const base = type.type_data != nullptr
                && type.type_data->base != nullptr
            ? type.type_data->base
            : &type;
        auto& list = base->lists[ListKind::record_elems];
        if (list.empty() && base->type_data != nullptr) {
            const auto& fields = base->type_data->fields;
            for (std::size_t index = 0U; index < fields.size(); ++index) {
                auto* const element
                    = make_object(vhpiElemDeclK, fields[index].case_name, base);
                // Element names keep their declared spelling.
                element->name = fields[index].case_name;
                element->type = fields[index].type;
                element->position = static_cast<std::int64_t>(index);
                element->full_name = base->full_name + "." + element->name;
                element->full_case_name
                    = base->full_case_name + "." + element->case_name;
                list.push_back(element);
            }
        }
        return list;
    }

    // --- names -----------------------------------------------------------------------

    // The element of a record object a foreign name's suffix `element`
    // denotes (vhpi_handle_by_name, IEEE 1076-2019 23.3: the name is text
    // the foreign program wrote); the element itself is selected by its
    // position.
    [[nodiscard]] Object* selected(Object& prefix, std::string_view element)
    {
        auto* const type = prefix.type;
        if (type == nullptr || type->type_data == nullptr
            || type->type_data->storage != Storage::record) {
            return nullptr;
        }
        const auto& fields = type->type_data->fields;
        for (std::size_t index = 0U; index < fields.size(); ++index) {
            if (same_name(fields[index].name, element)) {
                return selected_at(prefix, index);
            }
        }
        return nullptr;
    }

    // The element at `position` of a record object (8.3: the element a
    // selected name's suffix selects, by the position typing stored for
    // it; 5.3.3: the elements in declaration order).
    [[nodiscard]] Object* selected_at(Object& prefix, const std::size_t position)
    {
        auto* const type = prefix.type;
        if (type == nullptr || type->type_data == nullptr
            || type->type_data->storage != Storage::record
            || position >= type->type_data->fields.size()) {
            return nullptr;
        }
        const auto key = ".#" + std::to_string(position);
        if (const auto found = prefix.children.find(key);
            found != prefix.children.end()) {
            return found->second;
        }
        const auto& fields = type->type_data->fields;
        auto& declarations = element_declarations(*type);
        std::size_t lsb = prefix.offset + width_of(*type);
        for (std::size_t index = 0U; index < position; ++index) {
            lsb -= width_of(*fields[index].type);
        }
        const auto& field = fields[position];
        lsb -= width_of(*field.type);
        auto* const object
            = make_object(vhpiSelectedNameK, field.case_name, &prefix);
        object->name = prefix.name + "." + field.case_name;
        object->case_name = prefix.case_name + "." + field.case_name;
        object->full_name = prefix.full_name + "." + field.case_name;
        object->full_case_name
            = prefix.full_case_name + "." + field.case_name;
        object->signal = prefix.signal;
        object->constant = prefix.constant;
        object->call_slot = prefix.call_slot;
        object->call_result = prefix.call_result;
        object->offset = lsb;
        object->type = field.type;
        object->declaration = prefix.declaration;
        if (position < declarations.size()) {
            object->suffix = declarations[position];
        }
        prefix.children.emplace(key, object);
        return object;
    }

    // `left downto right` or `left to right` with literal bounds.
    [[nodiscard]] static std::optional<Range> parse_slice(
        std::string_view text)
    {
        const auto skip = [&] {
            while (!text.empty() && text.front() == ' ') {
                text.remove_prefix(1U);
            }
        };
        const auto number = [&]() -> std::optional<std::int64_t> {
            skip();
            std::int64_t value { };
            const auto parsed
                = std::from_chars(text.data(), text.data() + text.size(), value);
            if (parsed.ec != std::errc { }) {
                return std::nullopt;
            }
            text.remove_prefix(static_cast<std::size_t>(parsed.ptr - text.data()));
            return value;
        };
        const auto left = number();
        if (!left) {
            return std::nullopt;
        }
        skip();
        bool descending = false;
        if (text.size() >= 6U && same_name(text.substr(0U, 6U), "downto")) {
            descending = true;
            text.remove_prefix(6U);
        } else if (text.size() >= 2U && same_name(text.substr(0U, 2U), "to")) {
            text.remove_prefix(2U);
        } else {
            return std::nullopt;
        }
        const auto right = number();
        skip();
        if (!right || !text.empty()) {
            return std::nullopt;
        }
        return Range { *left, *right, descending };
    }

    // The slice of a one-dimensional array object whose index range lies
    // within the object's and runs in the same direction (IEEE 1076-2019
    // 8.5, 19.4.3 sliceName); its type is an anonymous subtype of the
    // prefix's type constrained to the slice.
    [[nodiscard]] Object* sliced(Object& prefix, const Range& slice)
    {
        auto* const type = prefix.type;
        if (type == nullptr || type->type_data == nullptr
            || type->type_data->storage != Storage::array
            || type->type_data->dimensions.size() != 1U
            || type->type_data->element == nullptr) {
            return nullptr;
        }
        const auto& data = *type->type_data;
        const auto& whole = data.dimensions.front();
        if (slice.descending != whole.descending) {
            return nullptr;
        }
        const auto left = whole.position(slice.left);
        const auto right = whole.position(slice.right);
        if (!left || !right || *left > *right) {
            return nullptr;
        }
        const auto suffix = "(" + std::to_string(slice.left)
            + (slice.descending ? " downto " : " to ")
            + std::to_string(slice.right) + ")";
        if (const auto found = prefix.children.find(suffix);
            found != prefix.children.end()) {
            return found->second;
        }
        const auto count = static_cast<std::size_t>(whole.length());
        auto* const object = make_object(vhpiSliceNameK, "", &prefix);
        object->name = prefix.name + suffix;
        object->case_name = prefix.case_name + suffix;
        object->full_name = prefix.full_name + suffix;
        object->full_case_name = prefix.full_case_name + suffix;
        object->signal = prefix.signal;
        object->constant = prefix.constant;
        object->call_slot = prefix.call_slot;
        object->call_result = prefix.call_result;
        object->declaration = prefix.declaration;
        object->offset = prefix.offset
            + (count - 1U - static_cast<std::size_t>(*right))
                * width_of(*data.element);
        object->position = *left;
        auto* const subtype = constrained(*type);
        subtype->type_data->dimensions = { slice };
        subtype->type_data->unconstrained = false;
        object->type = subtype;
        prefix.children.emplace(suffix, object);
        return object;
    }

    // The element of an array object at one index value per dimension.
    [[nodiscard]] Object* indexed(Object& prefix,
        const std::span<const std::int64_t> indexes)
    {
        if (prefix.kind == vhpiForGenerateK && !prefix.generate_index
            && prefix.generate != nullptr && prefix.parent != nullptr) {
            if (indexes.size() != 1U) {
                return nullptr;
            }
            for (auto* const occurrence :
                generate_occurrences(*prefix.parent, *prefix.generate)) {
                if (occurrence->generate_index == indexes.front()) {
                    return occurrence;
                }
            }
            return nullptr;
        }
        auto* const type = prefix.type;
        if (type == nullptr || type->type_data == nullptr
            || type->type_data->dimensions.size() != indexes.size()
            || type->type_data->element == nullptr) {
            return nullptr;
        }
        const auto& data = *type->type_data;
        std::size_t position = 0U;
        std::size_t count = 1U;
        std::string suffix = "(";
        for (std::size_t dimension = 0U; dimension < indexes.size();
             ++dimension) {
            const auto& range = data.dimensions[dimension];
            const auto offset = range.position(indexes[dimension]);
            if (!offset) {
                return nullptr;
            }
            const auto length = static_cast<std::size_t>(range.length());
            position = position * length + static_cast<std::size_t>(*offset);
            count *= length;
            if (dimension != 0U) {
                suffix += ',';
            }
            suffix += std::to_string(indexes[dimension]);
        }
        suffix += ')';
        if (const auto found = prefix.children.find(suffix);
            found != prefix.children.end()) {
            return found->second;
        }
        const auto element_width = width_of(*data.element);
        auto* const object = make_object(vhpiIndexedNameK, "", &prefix);
        object->name = prefix.name + suffix;
        object->case_name = prefix.case_name + suffix;
        object->full_name = prefix.full_name + suffix;
        object->full_case_name = prefix.full_case_name + suffix;
        object->signal = prefix.signal;
        object->constant = prefix.constant;
        object->call_slot = prefix.call_slot;
        object->call_result = prefix.call_result;
        object->offset = prefix.offset + (count - 1U - position) * element_width;
        object->type = data.element;
        object->declaration = prefix.declaration;
        object->indexes.assign(indexes.begin(), indexes.end());
        object->position = static_cast<std::int64_t>(position);
        prefix.children.emplace(suffix, object);
        return object;
    }

    // Resolve `name` relative to `scope`, or as a path from the root
    // instance when there is no scope (IEEE 1076-2019 23.21).
    [[nodiscard]] vhpiHandleT handle_by_name(const char* const text,
        const vhpiHandleT scope_handle)
    {
        if (text == nullptr) {
            error(vhpiError, "missing name");
            return nullptr;
        }
        if (phase_ == vhpiRegistrationPhase) {
            error(vhpiError,
                "names are not available during the registration phase");
            return nullptr;
        }
        std::string_view name { text };
        Object* scope = nullptr;
        if (scope_handle != nullptr) {
            scope = object_of(scope_handle);
            if (scope == nullptr) {
                return nullptr;
            }
        } else {
            scope = root();
            if (scope == nullptr) {
                return nullptr;
            }
            const bool absolute = name.starts_with(':');
            if (absolute) {
                name.remove_prefix(1U);
            }
            const auto split = name_separator(name);
            const auto first = name.substr(0U, split);
            Object* top = nullptr;
            if (same_name(first, scope->case_name)) {
                top = scope;
            } else if (auto* const package = package_instance(first)) {
                top = package;
            } else if (auto* const other = other_root(first)) {
                top = other;
            }
            if (top != nullptr) {
                scope = top;
                if (split == std::string_view::npos) {
                    return to_handle(scope);
                }
                name.remove_prefix(split + 1U);
            } else if (absolute) {
                return nullptr;
            }
        }
        auto* current = scope;
        while (!name.empty() && current != nullptr) {
            if (name.front() == '(') {
                const auto close = name.find(')');
                if (close == std::string_view::npos) {
                    return nullptr;
                }
                std::vector<std::int64_t> indexes;
                auto inner = name.substr(1U, close - 1U);
                // A slice name `(left downto right)` (IEEE 1076-2019 8.5).
                if (const auto slice = parse_slice(inner)) {
                    current = sliced(*current, *slice);
                    name.remove_prefix(close + 1U);
                    if (!name.empty()
                        && (name.front() == '.' || name.front() == ':')) {
                        name.remove_prefix(1U);
                    }
                    continue;
                }
                while (true) {
                    while (!inner.empty() && inner.front() == ' ') {
                        inner.remove_prefix(1U);
                    }
                    std::int64_t index { };
                    const auto parsed = std::from_chars(
                        inner.data(), inner.data() + inner.size(), index);
                    if (parsed.ec != std::errc { }) {
                        return nullptr;
                    }
                    indexes.push_back(index);
                    inner.remove_prefix(
                        static_cast<std::size_t>(parsed.ptr - inner.data()));
                    while (!inner.empty() && inner.front() == ' ') {
                        inner.remove_prefix(1U);
                    }
                    if (inner.empty()) {
                        break;
                    }
                    if (inner.front() != ',') {
                        return nullptr;
                    }
                    inner.remove_prefix(1U);
                }
                current = indexed(*current, indexes);
                name.remove_prefix(close + 1U);
                if (!name.empty() && (name.front() == '.' || name.front() == ':')) {
                    name.remove_prefix(1U);
                }
                continue;
            }
            const auto split = name_separator(name);
            auto part = name.substr(0U, split);
            while (!part.empty() && part.back() == ' ') {
                part.remove_suffix(1U);
            }
            if (is_declarative(*current)) {
                current = find_declared(*current, part);
            } else {
                current = selected(*current, part);
            }
            if (split == std::string_view::npos) {
                name = { };
            } else {
                name.remove_prefix(split);
                if (name.front() != '(') {
                    name.remove_prefix(1U);
                }
            }
            // A for generate statement's name denotes no object: its
            // occurrences are `label(value)` (IEEE 1076-2019 19.4.2), and the
            // lookup matches full names (23.22).
            if (current != nullptr && current->kind == vhpiForGenerateK
                && !current->generate_index
                && (name.empty() || name.front() != '(')) {
                return nullptr;
            }
        }
        return current == nullptr ? nullptr : to_handle(current);
    }

    [[nodiscard]] static bool is_region(const Object& object) noexcept
    {
        switch (object.kind) {
        case vhpiRootInstK:
        case vhpiCompInstStmtK:
        case vhpiBlockStmtK:
        case vhpiForGenerateK:
        case vhpiIfGenerateK:
        case vhpiPackInstK:
            return true;
        default:
            return false;
        }
    }

    // A region, a design unit, a process, a for loop or a subprogram body,
    // and a component declaration for its interface: the objects whose
    // declarative part holds declarations that names can denote.
    [[nodiscard]] static bool is_declarative(const Object& object) noexcept
    {
        return is_region(object) || is_design_unit(object)
            || object.kind == vhpiProcessStmtK || object.kind == vhpiForLoopK
            || object.kind == vhpiSubpBodyK || object.kind == vhpiCompDeclK
            || object.kind == vhpiProtectedTypeDeclK
            || object.kind == vhpiProtectedTypeBodyK;
    }

    [[nodiscard]] static bool is_type(const Object& object) noexcept
    {
        return object.type_data != nullptr;
    }

    // --- relations -------------------------------------------------------------------

    [[nodiscard]] vhpiHandleT one(const vhpiOneToOneT relation,
        const vhpiHandleT reference)
    {
        if (relation == vhpiRootInst) {
            // The root instance is outside the tool and argv classes, the
            // only objects of the registration phase (IEEE 1076-2019 20.2.1).
            if (phase_ == vhpiRegistrationPhase) {
                error(vhpiError,
                    "vhpiRootInst is not available during the registration "
                    "phase");
                return nullptr;
            }
            return to_handle(root());
        }
        if (relation == vhpiTool) {
            return to_handle(tool());
        }
        // The callback whose routine is running, none otherwise
        // (IEEE 1076-2019 19.13, Figure 50).
        if (relation == vhpiCurCallback) {
            return current_callback_;
        }
        // An iterator's +Use association leads to the base object it
        // iterates from (Figure 55, class iterator; 19.16): the reference of
        // the vhpi_iterator call, the root instance when that was NULL for an
        // association of the design hierarchy, and no object for the
        // associations that start at the tool or at no object.
        if (relation == vhpiUse) {
            auto* const base = handle_of(reference);
            if (base == nullptr || base->tag != HandleTag::iterator) {
                error(vhpiError, "vhpiUse needs an iterator");
                return nullptr;
            }
            const auto& iterator = static_cast<const Iterator&>(*base);
            return iterator.from == nullptr ? nullptr : to_handle(iterator.from);
        }
        auto* const object = object_of(reference);
        if (object == nullptr) {
            return nullptr;
        }
        switch (relation) {
        case vhpiProtectedTypeBody:
        case vhpiProtectedTypeDecl: {
            // A protected type body completes the protected type its
            // designator denotes (IEEE 1076-2019 5.6.3, Figure 21): analysis
            // stores that type as the body's base type mark
            // (Analysis::link_protected_bodies), the pair this relation
            // follows, never two declarations found by their names.
            const bool wanted_body = relation == vhpiProtectedTypeBody;
            if (object->kind
                != (wanted_body ? vhpiProtectedTypeDeclK
                                : vhpiProtectedTypeBodyK)) {
                return nullptr;
            }
            const auto* definition = object->protected_definition;
            if (definition == nullptr && object->declaration != nullptr
                && object->declaration->declared_type) {
                definition = hir_.find_type(*object->declaration->declared_type);
            }
            if (definition == nullptr) {
                return nullptr;
            }
            const vhdl::TypeDefinition* other = nullptr;
            if (wanted_body) {
                if (definition->form != vhdl::TypeForm::protected_type) {
                    return nullptr;
                }
                other = protected_body_of(definition->id);
            } else if (definition->form == vhdl::TypeForm::protected_body
                && definition->base.type_mark.target.valid()) {
                other = hir_.find_type(definition->base.type_mark.target);
                if (other != nullptr
                    && other->form != vhdl::TypeForm::protected_type) {
                    other = nullptr;
                }
            }
            const auto* const declaration = other != nullptr
                ? hir_.find_declaration(other->declaration)
                : nullptr;
            auto* const found = declaration != nullptr
                ? type_of_declaration(*declaration)
                : nullptr;
            return found == nullptr ? nullptr : to_handle(found);
        }
        case vhpiProtectedTypeInst: {
            // The elaboration of a variable of a protected type, a region
            // named like the variable (19.4.3, Figure 15).
            if (!protected_variable(*object)) {
                return nullptr;
            }
            if (const auto found = object->children.find("@protected");
                found != object->children.end()) {
                return to_handle(found->second);
            }
            auto* const instance = make_object(
                vhpiProtectedTypeInstK, object->name, object->parent);
            instance->case_name = object->case_name;
            instance->full_name = object->full_name;
            instance->full_case_name = object->full_case_name;
            instance->declaration = object->declaration;
            instance->source = object->source;
            instance->type = object->type;
            object->children.emplace("@protected", instance);
            return to_handle(instance);
        }
        case vhpiDerefObj: {
            // The dereference of an access value, `p.all` (class derefObj,
            // IEEE 1076-2019 19.8, Figures 7, 17 and 25): a variable, a
            // variable parameter, or an indexed or selected name of access
            // type. The designated object exists only while the design
            // runs, so the model's object has the designated subtype and no
            // value (22.3: a name that is not locally static has none), and
            // its names are errors in the design hierarchy model (19.4.3).
            if ((object->kind != vhpiVarDeclK && object->kind != vhpiVarParamDeclK
                    && object->kind != vhpiIndexedNameK
                    && object->kind != vhpiSelectedNameK)
                || object->type == nullptr || !is_access_type(*object->type)) {
                return nullptr;
            }
            if (object->dereference_child != nullptr) {
                return to_handle(object->dereference_child);
            }
            const auto* designated = object->type->type_data->designated;
            if (designated == nullptr && object->type->type_data->base != nullptr
                && object->type->type_data->base->type_data != nullptr) {
                designated = object->type->type_data->base->type_data->designated;
            }
            if (designated == nullptr) {
                return nullptr;
            }
            auto* const dereference
                = make_object(vhpiDerefObjK, "", object);
            dereference->type = subtype_object(*designated, nullptr);
            object->dereference_child = dereference;
            return to_handle(dereference);
        }
        case DEPRECATED_vhpiValSubtype:
        case vhpiValType:
            // An access or file type's values are of its designated type
            // (IEEE 1076-2019 5.4.1, 5.5.1).
            if (is_type(*object) && object->type_data->designated != nullptr) {
                if (object->type == nullptr) {
                    object->type = subtype_object(
                        *object->type_data->designated, nullptr);
                }
                return object->type == nullptr ? nullptr
                                               : to_handle(object->type);
            }
            [[fallthrough]];
        case DEPRECATED_vhpiSubtype:
        case vhpiType:
            if (object->disconnection != nullptr) {
                // The type a disconnection specification applies to
                // (Figure 32).
                const auto& mark = object->disconnection->type_mark;
                Object* type = nullptr;
                const auto id = mark.selected
                    ? mark.selected
                    : (mark.overloads.empty()
                              ? std::nullopt
                              : std::optional { mark.overloads.front() });
                if (const auto* const declaration
                    = id ? hir_.find_declaration(*id) : nullptr) {
                    type = type_of_declaration(*declaration);
                }
                if (type == nullptr) {
                    type = standard_type(mark.standard);
                }
                return type == nullptr ? nullptr : to_handle(type);
            }
            if (object->type == nullptr && object->expression != nullptr) {
                object->type = expression_type(*object);
            }
            return object->type == nullptr ? nullptr : to_handle(object->type);
        case vhpiBaseType: {
            auto* const type = is_type(*object) ? object : object->type;
            if (type == nullptr || type->type_data == nullptr) {
                return nullptr;
            }
            return to_handle(type->type_data->base);
        }
        case DEPRECATED_vhpiElemSubtype:
        case vhpiElemType: {
            auto* type = is_type(*object) ? object : object->type;
            if (type == nullptr || type->type_data == nullptr) {
                return nullptr;
            }
            if (type->type_data->element == nullptr
                && type->type_data->base != nullptr) {
                type = type->type_data->base;
            }
            return type->type_data->element == nullptr
                ? nullptr
                : to_handle(type->type_data->element);
        }
        case vhpiPrefix:
            if (object->kind == vhpiSelectedNameK
                || object->kind == vhpiIndexedNameK
                || object->kind == vhpiSliceNameK
                || object->kind == vhpiDerefObjK) {
                return to_handle(object->parent);
            }
            if (!object->implicit_attribute.empty()) {
                return to_handle(object->parent);
            }
            if ((object->kind == vhpiSimpAttrNameK
                    || object->kind == vhpiParamAttrNameK
                    || object->kind == vhpiUserAttrNameK)
                && object->expression != nullptr
                && !object->expression->operands.empty()) {
                auto* const prefix = expression_object(
                    *object, object->expression->operands.front());
                return prefix == nullptr ? nullptr : to_handle(prefix);
            }
            return nullptr;
        case vhpiCurStackFrame: {
            // The frame of a call while it runs (IEEE 1076-2019 19.10,
            // Figure 35).
            if (!is_subprogram_call(*object)) {
                error(vhpiError, "vhpiCurStackFrame needs a subprogram call");
                return nullptr;
            }
            auto* const frame = current_frame(*object);
            return frame == nullptr ? nullptr : to_handle(frame);
        }
        case vhpiUpStack:
        case vhpiDownStack: {
            // The frame of the caller, or of the call the frame's call makes.
            if (!object->stack_frame) {
                error(vhpiError, "stack relations need a stack frame");
                return nullptr;
            }
            if (!frame_alive(*object)) {
                error(vhpiError, "the stack frame no longer exists");
                return nullptr;
            }
            const auto depth = frames_.at(object->frame_process).size();
            if (relation == vhpiUpStack) {
                return object->frame_level == 0U
                    ? nullptr
                    : to_handle(frame_object(
                          object->frame_process, object->frame_level - 1U));
            }
            return object->frame_level + 1U >= depth
                ? nullptr
                : to_handle(frame_object(
                      object->frame_process, object->frame_level + 1U));
        }
        case vhpiSubpBody: {
            // The body of a subprogram declaration (Figure 34).
            auto* const body
                = (object->kind == vhpiFuncDeclK || object->kind == vhpiProcDeclK)
                    && object->parent != nullptr && object->declaration != nullptr
                ? body_object(*object->parent, *object->declaration)
                : nullptr;
            return body == nullptr ? nullptr : to_handle(body);
        }
        case vhpiReturnType: {
            // The result type of a function declaration.
            if (object->predefined_subprogram) {
                return object->type == nullptr ? nullptr
                                               : to_handle(object->type);
            }
            if (object->kind != vhpiFuncDeclK || object->declaration == nullptr
                || !object->declaration->callable
                || !object->declaration->callable->return_type) {
                return nullptr;
            }
            auto* const type = subtype_object(
                *object->declaration->callable->return_type, nullptr);
            return type == nullptr ? nullptr : to_handle(type);
        }
        case vhpiSuffix:
            return object->suffix == nullptr ? nullptr
                                             : to_handle(object->suffix);
        case vhpiDesignUnit: {
            auto* const unit = design_unit_object(*object);
            return unit == nullptr ? nullptr : to_handle(unit);
        }
        case vhpiPrimaryUnit: {
            // The entity declaration an architecture body is of (IEEE
            // 1076-2019 19.4.5).
            auto* const entity = primary_unit_object(*object);
            return entity == nullptr ? nullptr : to_handle(entity);
        }
        case vhpiEntityDecl: {
            // The entity declaration of an architecture body or of an
            // instance's design unit (IEEE 1076-2019 19.4.2).
            auto* const unit
                = is_region(*object) ? design_unit_object(*object) : object;
            auto* const entity = unit == nullptr || unit->kind == vhpiPackBodyK
                ? nullptr
                : primary_unit_object(*unit);
            return entity == nullptr ? nullptr : to_handle(entity);
        }
        case vhpiAliasedName:
            return object->aliased == nullptr ? nullptr
                                              : to_handle(object->aliased);
        case vhpiSignal:
        case DEPRECATED_vhpiBasicSignal:
            // The signal a driver drives (IEEE 1076-2019 19.12.1, Figure 48):
            // the deprecated BasicSignal association of Annex B is the one
            // `vhpiSignal` replaces, as `vhpiType` replaces `vhpiSubtype`.
            return object->kind == vhpiDriverK && object->basic != nullptr
                ? to_handle(object->basic)
                : nullptr;
        case vhpiEqProcessStmt: {
            // The process, or the concurrent statement equivalent to one,
            // that holds a driver; a concurrent statement's equivalent
            // process.
            if (object->kind == vhpiDriverK) {
                return object->parent != nullptr ? to_handle(object->parent)
                                                 : nullptr;
            }
            auto* const process = equivalent_process(*object);
            return process == nullptr ? nullptr : to_handle(process);
        }
        case vhpiSimNet:
            // No net is collapsed, so every signal is the representative of
            // its own simulated net (19.12.2.4).
            return is_signal_object(*object) ? to_handle(object) : nullptr;
        case vhpiAttrDecl: {
            // The attribute an attribute specification gives a value to
            // (Figure 30): the declaration of that name in the regions around.
            if (object->kind != vhpiAttrSpecK || object->declaration == nullptr) {
                return nullptr;
            }
            const auto wanted = declared_name(*object->declaration);
            for (auto* scope = object->parent; scope != nullptr;
                 scope = scope->parent) {
                if (!is_declarative(*scope)) {
                    continue;
                }
                for (const auto* const declaration : scope->region_declarations) {
                    if (declaration->form
                            == vhdl::DeclarationForm::attribute_declaration
                        && same_name(declared_name(*declaration), wanted)) {
                        auto* const found = declared(*scope, *declaration);
                        return found == nullptr ? nullptr : to_handle(found);
                    }
                }
            }
            return nullptr;
        }
        case vhpiAttrSpec: {
            // The specification that gives a user-defined attribute name its
            // value (Figure 24): of the prefix, for the attribute named.
            if (object->kind != vhpiUserAttrNameK || object->parent == nullptr) {
                return nullptr;
            }
            const auto tick = object->name.rfind('\'');
            if (tick == std::string::npos) {
                return nullptr;
            }
            const auto attribute = std::string_view { object->name }.substr(tick + 1U);
            for (auto* const specification : attribute_specs_of(*object->parent)) {
                if (specification->declaration != nullptr
                    && same_name(declared_name(*specification->declaration), attribute)) {
                    return to_handle(specification);
                }
            }
            return nullptr;
        }
        case vhpiEntityAspect: {
            auto* const aspect = entity_aspect_of(*object);
            return aspect == nullptr ? nullptr : to_handle(aspect);
        }
        case vhpiLexicalScope: {
            auto* const scope = lexical_scope_of(*object);
            return scope == nullptr ? nullptr : to_handle(scope);
        }
        case vhpiSimpleName: {
            // The simple name a prefixed name is a part of (Figure 25).
            if (object->kind != vhpiIndexedNameK && object->kind != vhpiSelectedNameK
                && object->kind != vhpiSliceNameK) {
                return nullptr;
            }
            auto* root = object;
            while ((root->kind == vhpiIndexedNameK || root->kind == vhpiSelectedNameK
                       || root->kind == vhpiSliceNameK)
                && root->parent != nullptr) {
                root = root->parent;
            }
            return to_handle(root);
        }
        case vhpiUnitDecl: {
            // The unit a physical literal is written in (Figure 26).
            if (object->kind != vhpiPhysLiteralK || object->type == nullptr) {
                return nullptr;
            }
            auto* const unit = unit_with_scale(object->type, object->position);
            return unit == nullptr ? nullptr : to_handle(unit);
        }
        case vhpiPhysLiteral: {
            auto* const definition = unit_definition(*object);
            return definition == nullptr ? nullptr : to_handle(definition);
        }
        case vhpiBaseUnit: {
            // The primary unit of a physical type (Figure 20).
            auto* const unit = object->type_data != nullptr
                    && object->type_data->storage == Storage::physical
                ? unit_with_scale(object, 1)
                : nullptr;
            return unit == nullptr ? nullptr : to_handle(unit);
        }
        case vhpiLogicalExpr: {
            // The expression of the logical file name of a file declaration
            // (6.4.2.5, Figure 10).
            if ((object->kind != vhpiFileDeclK && object->kind != vhpiFileParamDeclK)
                || object->declaration == nullptr
                || !object->declaration->initializer) {
                return nullptr;
            }
            auto* const expression
                = expression_object(*object, *object->declaration->initializer);
            return expression == nullptr ? nullptr : to_handle(expression);
        }
        case vhpiResolFunc: {
            // The resolution function of a subtype declaration (Figure 22),
            // or named in the subtype indication of a signal, port or signal
            // parameter (6.3, Figure 14); a subtype mark that is itself a
            // resolved subtype (STD_LOGIC of the real IEEE.STD_LOGIC_1164)
            // contributes its declared function.
            const vhdl::SubtypeIndication* indication = nullptr;
            const auto has_function = [](const vhdl::SubtypeIndication& item) {
                return item.resolution_function.selected
                    || !item.resolution_function.overloads.empty();
            };
            if (object->kind == vhpiSubtypeDeclK) {
                if (object->declaration != nullptr
                    && object->declaration->subtype) {
                    indication = &*object->declaration->subtype;
                }
            } else if ((object->kind == vhpiSigDeclK
                           || object->kind == vhpiPortDeclK
                           || object->kind == vhpiSigParamDeclK)
                && object->declaration != nullptr
                && object->declaration->subtype) {
                indication = &*object->declaration->subtype;
            }
            if (indication != nullptr && !has_function(*indication)
                && object->kind != vhpiSubtypeDeclK) {
                // The resolution function of the subtype the type mark names.
                indication = nullptr;
                for (const auto* mark = object->type;
                     mark != nullptr && mark->type_data != nullptr;
                     mark = mark->type_data->parent) {
                    if (mark->declaration != nullptr
                        && mark->declaration->subtype
                        && has_function(*mark->declaration->subtype)) {
                        indication = &*mark->declaration->subtype;
                        break;
                    }
                }
            }
            if (indication == nullptr) {
                return nullptr;
            }
            const auto& function = indication->resolution_function;
            const auto id = function.selected
                ? function.selected
                : (function.overloads.empty()
                          ? std::nullopt
                          : std::optional { function.overloads.front() });
            const auto* const found = id ? hir_.find_declaration(*id) : nullptr;
            auto* declaration
                = found == nullptr ? nullptr : declaration_object(*object, *found);
            if (declaration == nullptr && found != nullptr) {
                // A type has no parent region: look in the instances.
                (void)root();
                for (const auto& [path, region] : instances_) {
                    if (is_declarative(*region)
                        && std::ranges::find(region->region_declarations, found)
                            != region->region_declarations.end()) {
                        declaration = declared(*region, *found);
                        break;
                    }
                }
            }
            return declaration == nullptr ? nullptr : to_handle(declaration);
        }
        case vhpiGroupTempDecl: {
            auto* const group_template = group_template_of(*object);
            return group_template == nullptr ? nullptr : to_handle(group_template);
        }
        case vhpiBlockConfig: {
            auto* const block = block_configuration_of(*object);
            return block == nullptr ? nullptr : to_handle(block);
        }
        case vhpiGenIndex: {
            // The generate index a block configuration selects (Figure 3).
            if (object->kind != vhpiBlockConfigK
                || object->block_configuration == nullptr
                || !object->block_configuration->generate_index) {
                return nullptr;
            }
            // A literal, or a locally static expression of constants (the
            // index of a block configuration is a static expression, 3.4.2,
            // so the model evaluates it as the elaborator does).
            const auto index = static_integer(
                *object, *object->block_configuration->generate_index);
            return index ? to_handle(integer_value_object(*index)) : nullptr;
        }
        case vhpiAll:
        case vhpiOthers: {
            // `all` or `others` of a disconnection specification (Figure 32).
            if (object->disconnection == nullptr) {
                return nullptr;
            }
            const auto wanted = relation == vhpiAll
                ? vhdl::DisconnectionSelection::all
                : vhdl::DisconnectionSelection::others;
            if (object->disconnection->selection != wanted) {
                return nullptr;
            }
            const auto key = std::pair { relation == vhpiAll
                    ? TaggedChild::disconnect_all
                    : TaggedChild::disconnect_others,
                std::string { } };
            if (const auto found = object->tagged_children.find(key);
                found != object->tagged_children.end()) {
                return to_handle(found->second);
            }
            auto* const designator = make_object(
                relation == vhpiAll ? vhpiAllK : vhpiOthersK,
                relation == vhpiAll ? "all" : "others", object);
            object->tagged_children.emplace(key, designator);
            return to_handle(designator);
        }
        case vhpiLibraryDecl:
            // The library a design unit is in (Figure 4).
            return object->unit != nullptr && is_design_unit(*object)
                ? to_handle(library_object(object->unit->library))
                : nullptr;
        case vhpiConfigSpec: {
            // The configuration specification that binds a component
            // instantiation (Figure 3).
            auto* const specification = config_spec_of(*object);
            return specification == nullptr ? nullptr
                                            : to_handle(specification);
        }
        case vhpiCompDecl: {
            // The component a component instantiation instantiates
            // (Figure 11).
            auto* const component = component_declaration(*object);
            return component == nullptr ? nullptr : to_handle(component);
        }
        case vhpiFuncDecl:
        case vhpiSubpDecl: {
            // The declaration of the subprogram a call calls (Figure 35);
            // a function call has a funcDecl, a procedure call a procDecl.
            if (!is_subprogram_call(*object)
                || (relation == vhpiFuncDecl && object->kind != vhpiFuncCallK)) {
                return nullptr;
            }
            const auto* const callee = called_declaration(*object);
            auto* const declaration = callee == nullptr
                ? nullptr
                : declaration_object(*object, *callee);
            return declaration == nullptr ? nullptr : to_handle(declaration);
        }
        case vhpiLeftExpr:
        case vhpiRightExpr:
            // The bound expressions of the range of a slice name.
            if (object->dynamic_scope != nullptr && object->bound_left
                && object->bound_right) {
                auto* const bound = expression_object(*object->dynamic_scope,
                    relation == vhpiLeftExpr ? *object->bound_left
                                             : *object->bound_right);
                return bound == nullptr ? nullptr : to_handle(bound);
            }
            // The bounds of an integer range (Figure 7) as literals.
            if (object->kind == vhpiIntRangeK && object->type_data != nullptr
                && object->type_data->range) {
                const auto& range = *object->type_data->range;
                return to_handle(integer_value_object(
                    relation == vhpiLeftExpr ? range.left : range.right));
            }
            // Enumeration, physical and floating point bounds (Figure 7).
            if (object->kind == vhpiEnumRangeK || object->kind == vhpiPhysRangeK
                || object->kind == vhpiFloatRangeK) {
                auto* const bound
                    = range_bound_object(*object, relation == vhpiLeftExpr);
                return bound == nullptr ? nullptr : to_handle(bound);
            }
            return nullptr;
        case vhpiConstraint: {
            if (object->kind == vhpiForLoopK) {
                auto* const range = loop_range(*object);
                return range == nullptr ? nullptr : to_handle(range);
            }
            if (auto* const range = slice_constraint(*object)) {
                return to_handle(range);
            }
            // The first constraint of a type (IEEE 1076-2019 19.4.3).
            const auto constraints = type_list(vhpiConstraints, object);
            return constraints.empty() ? nullptr : to_handle(constraints.front());
        }
        case DEPRECATED_vhpiDecl: {
            // The declared object a name denotes a part of.
            auto* declaration = object;
            while ((declaration->kind == vhpiIndexedNameK
                       || declaration->kind == vhpiSelectedNameK
                       || declaration->kind == vhpiSliceNameK)
                && declaration->parent != nullptr) {
                declaration = declaration->parent;
            }
            return to_handle(declaration);
        }
        case vhpiCurRegion:
        case vhpiImmRegion: {
            // The innermost region that contains the object (IEEE 1076-2019
            // 19.4.2).
            for (auto* region = object->parent; region != nullptr;
                 region = region->parent) {
                if (is_region(*region)) {
                    return to_handle(region);
                }
            }
            return nullptr;
        }
        case vhpiParamDecl: {
            return object->parameter_child == nullptr
                ? nullptr
                : to_handle(object->parameter_child);
        }
        case vhpiCondExpr:
        case vhpiLhsExpr:
        case vhpiRhsExpr:
        case vhpiCaseExpr:
        case vhpiSelectExpr:
        case vhpiReturnExpr:
        case vhpiTimeOutExpr:
        case vhpiReportExpr:
        case vhpiSeverityExpr:
        case vhpiRejectTime:
        case vhpiTimeExpr:
        case vhpiValExpr: {
            // The expression of a statement, branch or waveform (IEEE
            // 1076-2019 19.11); one with no object leads to none. The time
            // expression of a disconnection specification is its delay
            // (Figure 32).
            if (object->disconnection != nullptr) {
                auto* const delay = relation == vhpiTimeExpr
                    ? delay_literal(object->disconnection->delay)
                    : nullptr;
                return delay == nullptr ? nullptr : to_handle(delay);
            }
            const auto id = statement_expression(*object, relation);
            auto* expression = id ? expression_object(*object, *id) : nullptr;
            if (!id) {
                if (const auto* const delay = statement_delay(*object, relation)) {
                    expression = delay_literal(*delay);
                }
            }
            return expression == nullptr ? nullptr : to_handle(expression);
        }
        case vhpiGuardExpr: {
            // The guard condition of a guarded block statement (IEEE
            // 1076-2019 11.2, Figure 23); none for an unguarded block.
            if (object->kind != vhpiBlockStmtK || object->generate == nullptr
                || !object->generate->condition) {
                return nullptr;
            }
            auto* const guard
                = expression_object(*object, *object->generate->condition);
            return guard == nullptr ? nullptr : to_handle(guard);
        }
        case vhpiGuardSig: {
            // The implicit signal GUARD of a guarded block, and of a guarded
            // signal assignment the one of the block that guards it (IEEE
            // 1076-2019 11.2, 11.6, Figure 23, Figure 39).
            auto* const guard = is_signal_assignment(*object)
                ? assignment_guard_signal(*object, *object->statement)
                : block_guard_signal(*object);
            return guard == nullptr ? nullptr : to_handle(guard);
        }
        case vhpiInPort:
        case vhpiOutPort: {
            // The aspects of a port that are read and driven from inside
            // (IEEE 1076-2019 19.12.1, Figure 46).
            const auto* const port = object->declaration;
            if (!object->signal || object->kind == vhpiDriverK
                || !(relation == vhpiInPort ? port_reads(port)
                                            : port_drives(port))) {
                return nullptr;
            }
            return to_handle(port_view(
                *object, relation == vhpiInPort ? vhpiInPortK : vhpiOutPortK));
        }
        case vhpiActual: {
            // The actual of an association element (Figure 35); a conversion
            // of a port association's actual part stands for the part.
            if (object->kind == vhpiAssocElemK
                && object->port_association != nullptr) {
                const auto& connection = port_connection(*object);
                auto* const part = connection.actual_conversion != nullptr
                    ? connection.actual_conversion
                    : connection.actual;
                return part == nullptr ? nullptr : to_handle(part);
            }
            auto* const actual = object->kind == vhpiAssocElemK && object->actual
                ? expression_object(*object, *object->actual)
                : nullptr;
            return actual == nullptr ? nullptr : to_handle(actual);
        }
        case vhpiFormal: {
            // The port a port association's formal part designates, or the
            // formal parameter a call's association element is for
            // (Figure 35); a conversion of a port association's formal part
            // stands for the part, as one of the actual part does.
            if (object->kind == vhpiAssocElemK
                && object->port_association != nullptr) {
                const auto& connection = port_connection(*object);
                auto* const part = connection.formal_conversion != nullptr
                    ? connection.formal_conversion
                    : connection.formal;
                return part == nullptr ? nullptr : to_handle(part);
            }
            auto* const formal = formal_of(*object);
            return formal == nullptr ? nullptr : to_handle(formal);
        }
        case vhpiExpr: {
            // The value of an element association (Figure 23), the operand
            // of a type conversion or qualified expression (Figure 25).
            Object* value = nullptr;
            if (object->kind == vhpiElemAssocK && object->association != nullptr) {
                value = expression_object(*object, object->association->value);
            } else if (object->kind == vhpiAttrSpecK
                && object->declaration != nullptr && object->declaration->attribute
                && object->declaration->attribute->value && object->parent != nullptr) {
                // The value of an attribute specification (Figure 30).
                value = expression_object(
                    *object->parent, *object->declaration->attribute->value);
            } else if ((object->kind == vhpiTypeConvK
                           || object->kind == vhpiQualifiedExprK)
                && object->expression != nullptr
                && !object->expression->operands.empty()) {
                value = expression_object(
                    *object, object->expression->operands.front());
            }
            return value == nullptr ? nullptr : to_handle(value);
        }
        case vhpiInitExpr: {
            // The initial value of an allocator (Figure 29).
            auto* const value = object->kind == vhpiAllocatorK
                    && object->expression != nullptr
                    && object->expression->operands.size() > 1U
                ? expression_object(*object, object->expression->operands[1])
                : nullptr;
            return value == nullptr ? nullptr : to_handle(value);
        }
        case vhpiUpperRegion:
            // The region of a sequential statement is the region of its
            // process, not the enclosing statement.
            if (object->sequential) {
                for (auto* region = object->parent; region != nullptr;
                     region = region->parent) {
                    if (is_region(*region)) {
                        return to_handle(region);
                    }
                }
                return nullptr;
            }
            [[fallthrough]];
        case vhpiParent:
            return object->parent == nullptr ? nullptr
                                             : to_handle(object->parent);
        default:
            error(vhpiError,
                "unsupported relation " + std::to_string(relation));
            return nullptr;
        }
    }

    // Whether an object belongs to the library information model: it is a
    // declaration of a design unit object (IEEE 1076-2019 19.4.5).
    [[nodiscard]] static bool in_library_model(const Object& object) noexcept
    {
        for (const auto* current = &object; current != nullptr;
             current = current->parent) {
            switch (current->kind) {
            case vhpiEntityDeclK:
            case vhpiArchBodyK:
            case vhpiPackDeclK:
            case vhpiPackBodyK:
            case vhpiConfigDeclK:
                return true;
            default:
                break;
            }
        }
        return false;
    }

    // The design unit object of a region (IEEE 1076-2019 19.4.2).
    [[nodiscard]] Object* design_unit_object(Object& region)
    {
        if (!is_region(region) || region.unit == nullptr) {
            return nullptr;
        }
        if (region.unit_child != nullptr) {
            return region.unit_child;
        }
        const auto kind = region.unit->kind == vhdl::UnitKind::package
            ? vhpiPackDeclK
            : vhpiArchBodyK;
        auto* const unit = make_object(kind, region.unit->name, nullptr);
        unit->full_name = upper(region.unit->library) + "." + unit->name;
        unit->full_case_name = region.unit->library + "." + unit->case_name;
        unit->unit = region.unit;
        unit->entity = region.entity;
        unit->instance = &region;
        region.unit_child = unit;
        return unit;
    }

    // The package declaration unit of a package body unit, or the unit of
    // the entity a unit belongs to; null where the design does not hold it.
    [[nodiscard]] const vhdl::Unit* package_declaration_unit(
        const vhdl::Unit& body) const
    {
        for (const auto* const unit : units_named(body.primary_name)) {
            if (unit->kind == vhdl::UnitKind::package
                && unit->primary_name.empty()
                && same_name(unit->library, body.library)
                && same_name(unit->name, body.primary_name)) {
                return unit;
            }
        }
        // A package declaration only the library catalog lists.
        for (const auto* const unit : catalog_units_named(body.primary_name)) {
            if (unit->kind == vhdl::UnitKind::package
                && unit->primary_name.empty()
                && same_name(unit->library, body.library)
                && same_name(unit->name, body.primary_name)) {
                return unit;
            }
        }
        return nullptr;
    }

    // The package declaration a use clause name `lib.pkg[.item|.all]` selects
    // from, and the item (empty for `all`); `unit` supplies the library `work`
    // stands for (IEEE 1076-2019 12.4).
    [[nodiscard]] const vhdl::Unit* use_clause_package(
        const vhdl::Unit& unit, const std::string_view text,
        std::string& item) const
    {
        std::vector<std::string> parts;
        std::size_t start { };
        while (start <= text.size()) {
            const auto dot = text.find('.', start);
            parts.emplace_back(text.substr(start,
                dot == std::string_view::npos ? std::string_view::npos
                                              : dot - start));
            if (dot == std::string_view::npos) {
                break;
            }
            start = dot + 1U;
        }
        if (parts.size() < 2U) {
            return nullptr;
        }
        const auto library = same_name(parts[0], "work") ? unit.library : parts[0];
        item = parts.size() > 2U && !same_name(parts[2], "all") ? parts[2]
                                                               : std::string {};
        for (const auto* const candidate : units_named(parts[1])) {
            if (candidate->kind == vhdl::UnitKind::package
                && candidate->primary_name.empty()
                && same_name(candidate->library, library)
                && same_name(candidate->name, parts[1])) {
                return candidate;
            }
        }
        return nullptr;
    }

    // The design units a unit depends on (vhpiDepUnits, Figure 4): the
    // primary unit of a secondary unit or configuration, and the packages its
    // use clauses name, each once and not the unit itself.
    [[nodiscard]] std::vector<Object*> dependent_units(Object& unit)
    {
        std::vector<Object*> result;
        if (unit.unit == nullptr || !is_design_unit(unit)) {
            return result;
        }
        const auto add = [&](const vhdl::Unit* const dependency) {
            if (dependency == nullptr || dependency == unit.unit) {
                return;
            }
            if (auto* const object = library_unit_object(*dependency);
                object != nullptr
                && std::ranges::find(result, object) == result.end()) {
                result.push_back(object);
            }
        };
        // Every design unit implicitly has `library STD, WORK; use
        // STD.STANDARD.all;` in front of its context clause (12.4), so
        // STD.STANDARD is among the units it depends on (Figure 4 `DepUnits`
        // 1..*); STANDARD itself has no such clause.
        add(&standard_package_unit());
        if (unit.kind == vhpiPackBodyK) {
            add(package_declaration_unit(*unit.unit));
        } else if ((unit.kind == vhpiArchBodyK || unit.kind == vhpiConfigDeclK)
            && unit.entity != nullptr) {
            add(unit.entity);
        }
        for (const auto& item : unit.unit->context) {
            if (item.kind != vhdl::ContextKind::use_clause) {
                continue;
            }
            for (const auto& name : item.selected_names) {
                std::string selected;
                add(use_clause_package(*unit.unit, name.text(), selected));
            }
        }
        return result;
    }

    // The declarations a unit's use clauses make visible (vhpiUses, Figure 4):
    // all declarations of the package for `.all`, the named one otherwise.
    [[nodiscard]] std::vector<Object*> used_declarations(Object& unit)
    {
        std::vector<Object*> result;
        if (unit.unit == nullptr || !is_design_unit(unit)) {
            return result;
        }
        // The implicit `use STD.STANDARD.all;` in front of every design unit
        // but STANDARD itself (12.4).
        if (!is_standard_package(unit)) {
            if (auto* const standard
                = library_unit_object(standard_package_unit())) {
                result = standard_declarations(*standard);
            }
        }
        for (const auto& item : unit.unit->context) {
            if (item.kind != vhdl::ContextKind::use_clause) {
                continue;
            }
            for (const auto& name : item.selected_names) {
                std::string selected;
                const auto* const package
                    = use_clause_package(*unit.unit, name.text(), selected);
                auto* const holder = package == nullptr
                    ? nullptr
                    : library_unit_object(*package);
                if (holder == nullptr) {
                    continue;
                }
                for (const auto* const declaration : holder->region_declarations) {
                    if (!selected.empty()
                        && !same_name(declared_name(*declaration), selected)) {
                        continue;
                    }
                    auto* const object = declared(*holder, *declaration);
                    if (object != nullptr
                        && std::ranges::find(result, object) == result.end()) {
                        result.push_back(object);
                    }
                }
            }
        }
        return result;
    }

    // The entity declaration an architecture body object is of.
    [[nodiscard]] Object* primary_unit_object(Object& architecture)
    {
        if (architecture.kind == vhpiPackBodyK && architecture.unit != nullptr) {
            // The package declaration a package body completes (Figure 4).
            const auto* const declaration
                = package_declaration_unit(*architecture.unit);
            return declaration == nullptr ? nullptr
                                          : library_unit_object(*declaration);
        }
        if ((architecture.kind != vhpiArchBodyK
                && architecture.kind != vhpiConfigDeclK)
            || architecture.entity == nullptr) {
            return nullptr;
        }
        // The entity declaration is the one object of the library model, so
        // its declarations and statements are the same for every reader.
        return library_unit_object(*architecture.entity);
    }

    // The library declaration of a library (IEEE 1076-2019 19.4.5, Figure
    // 4), created on first use.
    [[nodiscard]] Object* library_object(const std::string_view library)
    {
        const auto key = lower(library);
        if (const auto found = library_decls_.find(key);
            found != library_decls_.end()) {
            return found->second;
        }
        auto* const object
            = make_object(vhpiLibraryDeclK, upper(library), nullptr);
        object->case_name = std::string { library };
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        library_decls_.emplace(key, object);
        return object;
    }

    // The libraries of the design's units, in the order they first appear.
    [[nodiscard]] std::vector<Object*> library_objects()
    {
        std::vector<Object*> result;
        for (const auto& unit : hir_.units()) {
            auto* const library = library_object(unit.library);
            if (std::ranges::find(result, library) == result.end()) {
                result.push_back(library);
            }
        }
        // The library STD holds STANDARD in every design (12.4).
        if (auto* const standard = library_object("std");
            std::ranges::find(result, standard) == result.end()) {
            result.push_back(standard);
        }
        return result;
    }

    // The vhpiEntityClassT constant of an entity class spelling (IEEE
    // 1076-2019 7.2, 23.10), with or without the box of a group template
    // entry.
    [[nodiscard]] static std::optional<vhpiIntT> entity_class_value(
        std::string_view spelling)
    {
        if (spelling.ends_with("<>")) {
            spelling.remove_suffix(2U);
        }
        static constexpr std::pair<std::string_view, vhpiIntT> classes[] {
            { "entity", vhpiEntityEC },
            { "architecture", vhpiArchitectureEC },
            { "configuration", vhpiConfigurationEC },
            { "procedure", vhpiProcedureEC },
            { "function", vhpiFunctionEC },
            { "package", vhpiPackageEC },
            { "type", vhpiTypeEC },
            { "subtype", vhpiSubtypeEC },
            { "constant", vhpiConstantEC },
            { "signal", vhpiSignalEC },
            { "variable", vhpiVariableEC },
            { "component", vhpiComponentEC },
            { "label", vhpiLabelEC },
            { "literal", vhpiLiteralEC },
            { "units", vhpiUnitsEC },
            { "file", vhpiFileEC },
            { "group", vhpiGroupEC },
        };
        for (const auto& [name, value] : classes) {
            if (same_name(spelling, name)) {
                return value;
            }
        }
        return std::nullopt;
    }

    // The entity class entries of a group template, in order (vhpiEntityClassEntries,
    // Figure 12); an entry with a box allows any number of constituents.
    [[nodiscard]] std::vector<Object*> entity_class_entries(Object& group)
    {
        auto& result = group.lists[ListKind::entity_class_entries];
        if (!result.empty() || group.kind != vhpiGroupTempDeclK
            || group.declaration == nullptr || !group.declaration->group) {
            return result;
        }
        for (const auto& entry : group.declaration->group->entries) {
            auto* const object = make_object(vhpiEntityClassEntryK, "", &group);
            object->entity_class_text = std::string { entry.text() };
            if (object->entity_class_text.ends_with("<>")) {
                object->entity_class_text.resize(object->entity_class_text.size() - 2U);
                object->entry_unconstrained = true;
            }
            result.push_back(object);
        }
        return result;
    }

    // The group template a group declaration is of (vhpiGroupTempDecl).
    [[nodiscard]] Object* group_template_of(Object& group)
    {
        if (group.kind != vhpiGroupDeclK || group.declaration == nullptr
            || !group.declaration->group
            || !group.declaration->group->template_name) {
            return nullptr;
        }
        const auto& template_name = *group.declaration->group->template_name;
        if (template_name.selected) {
            if (const auto* const found
                = hir_.find_declaration(*template_name.selected)) {
                return declaration_object(group, *found);
            }
        }
        // Otherwise the template of that name in the regions around.
        for (auto* scope = group.parent; scope != nullptr; scope = scope->parent) {
            for (const auto* const candidate : scope->region_declarations) {
                if (candidate->form == vhdl::DeclarationForm::group_template
                    && same_name(declared_name(*candidate), template_name.text())) {
                    return declared(*scope, *candidate);
                }
            }
        }
        return nullptr;
    }

    // The entity designators of an attribute specification, or the
    // constituents of a group declaration, in order (vhpiEntityDesignators,
    // Figures 12 and 30). Class entityDesignator is the superclass of decl,
    // all, others, stmt, literal and designUnit, so a designator is the
    // object its name denotes in the region that holds the specification,
    // `all` and `others` the objects of those classes. A name that denotes
    // no object of the model (a label of a statement the model does not
    // keep, a signature-qualified subprogram) is an object of no class
    // kind that carries the name and the entity class (Annex B gives the
    // abstract class no class kind), with the one property
    // vhpiEntityClassP. For a group, the class is that of the template's
    // entry at its position, the last entry's class repeating when that has
    // a box (6.9).
    [[nodiscard]] std::vector<Object*> entity_designators(Object& owner)
    {
        auto& result = owner.lists[ListKind::entity_designators];
        if (!result.empty() || owner.declaration == nullptr
            || owner.parent == nullptr) {
            return result;
        }
        const auto add = [&](const vhdl::Name& name, std::string entity_class) {
            const auto text = name.text();
            // A signature after the name selects overloads of one name.
            const auto bracket = text.find('[');
            Object* object = lookup_name(*owner.parent,
                bracket == std::string_view::npos ? text
                                                  : text.substr(0U, bracket));
            if (object == nullptr) {
                object = make_object(static_cast<vhpiClassKindT>(0), text, &owner);
                object->entity_designator = true;
                object->entity_class_text = std::move(entity_class);
            }
            result.push_back(object);
        };
        if (owner.kind == vhpiAttrSpecK && owner.declaration->attribute) {
            const auto& attribute = *owner.declaration->attribute;
            if (attribute.name_list != support::VhdlEntityNameList::designators) {
                auto* const object = attribute.name_list
                        == support::VhdlEntityNameList::all
                    ? make_object(vhpiAllK, "all", &owner)
                    : make_object(vhpiOthersK, "others", &owner);
                result.push_back(object);
            }
            for (const auto& name : attribute.entity_names) {
                add(name, attribute.entity_class);
            }
        } else if (owner.kind == vhpiGroupDeclK && owner.declaration->group) {
            const auto classes = [&] {
                std::vector<std::string> list;
                if (auto* const group_template = group_template_of(owner)) {
                    for (auto* const entry : entity_class_entries(*group_template)) {
                        list.push_back(entry->entity_class_text);
                    }
                }
                return list;
            }();
            std::size_t position { };
            for (const auto& name : owner.declaration->group->entries) {
                add(name,
                    classes.empty()
                        ? std::string { }
                        : classes[std::min(position, classes.size() - 1U)]);
                ++position;
            }
        }
        return result;
    }

    // Whether an attribute specification names the object (7.2): the name,
    // without a signature, is the object's name.
    [[nodiscard]] static bool specification_names(
        const vhdl::Declaration& specification, const Object& target)
    {
        if (specification.form != vhdl::DeclarationForm::attribute_specification
            || !specification.attribute) {
            return false;
        }
        return std::ranges::any_of(specification.attribute->entity_names,
            [&](const vhdl::Name& name) {
                const auto text = name.text();
                return same_name(text.substr(0U, text.find('[')), target.name);
            });
    }

    // The attribute specifications that apply to a declared object
    // (vhpiAttrSpecs, Figure 31): those of its declarative region that name
    // it. A name of `all` or `others` is not followed.
    [[nodiscard]] std::vector<Object*> attribute_specs_of(Object& target)
    {
        std::vector<Object*> result;
        if (target.parent == nullptr || !is_declarative(*target.parent)
            || is_region(target) || target.name.empty()) {
            return result;
        }
        auto& scope = *target.parent;
        for (const auto* const declaration : scope.region_declarations) {
            if (specification_names(*declaration, target)) {
                if (auto* const object = declared(scope, *declaration)) {
                    result.push_back(object);
                }
            }
        }
        return result;
    }

    // The specifications of a region or design unit (vhpiSpecs, Figure 33):
    // its attribute specifications and, for an architecture body, its
    // configuration specifications.
    [[nodiscard]] std::vector<Object*> specs_of(Object& owner)
    {
        std::vector<Object*> result;
        if (is_design_unit(owner) && owner.unit != nullptr) {
            // A design unit holds the specifications of its own declarative
            // part (7.2: an entity's specification is in the entity
            // declarative part). The instance region merges the entity's and
            // the architecture's declarations, so they are taken from the
            // unit's own list; the holder is the instance region when the
            // object belongs to one, else the unit object.
            Object* const holder
                = owner.instance != nullptr ? owner.instance : &owner;
            for (const auto id : owner.unit->declarations) {
                const auto* const declaration = hir_.find_declaration(id);
                if (declaration != nullptr
                    && declaration->form
                        == vhdl::DeclarationForm::attribute_specification) {
                    if (auto* const object = declared(*holder, *declaration)) {
                        result.push_back(object);
                    }
                }
            }
        } else if (is_declarative(owner)) {
            for (const auto* const declaration : owner.region_declarations) {
                if (declaration->form
                    == vhdl::DeclarationForm::attribute_specification) {
                    if (auto* const object = declared(owner, *declaration)) {
                        result.push_back(object);
                    }
                }
            }
        }
        if (owner.kind == vhpiArchBodyK) {
            for (auto* const item : config_specs(owner)) {
                result.push_back(item);
            }
        }
        for (auto* const item : disconnect_specs(owner)) {
            result.push_back(item);
        }
        return result;
    }

    // The disconnection specifications of a region or design unit (class
    // disconnectSpec, IEEE 1076-2019 7.4, Figures 32 and 33): those of the
    // generate or block statement, of the entity and architecture an
    // instance elaborates, or of the design unit itself.
    [[nodiscard]] std::vector<Object*> disconnect_specs(Object& owner)
    {
        std::vector<Object*> result;
        Object* scope = &owner;
        std::vector<const std::vector<vhdl::DisconnectionSpecification>*> sources;
        if (is_design_unit(owner)) {
            if (owner.unit != nullptr) {
                sources.push_back(&owner.unit->disconnection_specifications);
            }
            if (owner.instance != nullptr) {
                scope = owner.instance;
            }
        } else if (is_declarative(owner)) {
            if (owner.generate != nullptr) {
                sources.push_back(&owner.generate->disconnection_specifications);
            } else {
                if (owner.entity != nullptr) {
                    sources.push_back(&owner.entity->disconnection_specifications);
                }
                if (owner.unit != nullptr) {
                    sources.push_back(&owner.unit->disconnection_specifications);
                }
            }
        }
        for (const auto* const specifications : sources) {
            for (const auto& specification : *specifications) {
                const auto key = std::pair { TaggedChild::disconnection,
                    std::to_string(
                        reinterpret_cast<std::uintptr_t>(&specification)) };
                if (const auto found = owner.tagged_children.find(key);
                    found != owner.tagged_children.end()) {
                    result.push_back(found->second);
                    continue;
                }
                auto* const object
                    = make_object(vhpiDisconnectSpecK, "", scope);
                object->disconnection = &specification;
                object->source = specification.source;
                owner.tagged_children.emplace(key, object);
                result.push_back(object);
            }
        }
        return result;
    }

    // The signals a disconnection specification names (vhpiSignals,
    // Figure 32); `all` and `others` name none of their own.
    [[nodiscard]] std::vector<Object*> disconnected_signals(Object& spec)
    {
        std::vector<Object*> result;
        if (spec.disconnection == nullptr || spec.parent == nullptr) {
            return result;
        }
        for (const auto& name : spec.disconnection->signals) {
            if (auto* const signal = lookup_name(*spec.parent, name.text())) {
                result.push_back(signal);
            }
        }
        return result;
    }

    // The use clauses of a design unit's context (vhpiUseClauses, Figure 5):
    // one object per selected name, named for it.
    [[nodiscard]] std::vector<Object*> use_clauses_of(Object& unit)
    {
        auto& result = unit.lists[ListKind::use_clauses];
        if (!result.empty() || unit.unit == nullptr || !is_design_unit(unit)) {
            return result;
        }
        for (const auto& item : unit.unit->context) {
            if (item.kind != vhdl::ContextKind::use_clause) {
                continue;
            }
            for (const auto& name : item.selected_names) {
                result.push_back(make_object(vhpiUseClauseK, name.text(), &unit));
            }
        }
        return result;
    }

    // The lexical scope a declaration or specification is in (vhpiLexicalScope,
    // Figure 5): the nearest enclosing design unit, block, generate, loop,
    // subprogram body or component declaration.
    [[nodiscard]] Object* lexical_scope_of(Object& object)
    {
        for (auto* scope = object.parent; scope != nullptr; scope = scope->parent) {
            switch (scope->kind) {
            case vhpiRootInstK:
            case vhpiCompInstStmtK:
            case vhpiPackInstK:
                // A region that instantiates a design unit: its scope is
                // the unit.
                return design_unit_object(*scope);
            case vhpiBlockStmtK:
            case vhpiForGenerateK:
            case vhpiIfGenerateK:
            case vhpiForLoopK:
            case vhpiSubpBodyK:
            case vhpiCompDeclK:
            case vhpiBlockConfigK:
            case vhpiCompConfigK:
                return scope;
            default:
                break;
            }
        }
        return nullptr;
    }

    // The unit declaration of a physical type that has a scale (Figure 20).
    [[nodiscard]] Object* unit_with_scale(Object* type, const std::int64_t scale)
    {
        for (auto* const unit : type_list(vhpiUnitDecls, type)) {
            if (unit->position == scale) {
                return unit;
            }
        }
        return nullptr;
    }

    // The physical literal that defines a secondary unit (`cm = 10 mm`,
    // vhpiPhysLiteral, Figure 20): its scale in primary units.
    [[nodiscard]] Object* unit_definition(Object& unit)
    {
        if (unit.kind != vhpiUnitDeclK || unit.type == nullptr
            || unit.type->type_data == nullptr || unit.position <= 1) {
            return nullptr;
        }
        if (unit.definition_child != nullptr) {
            return unit.definition_child;
        }
        const auto& units = unit.type->type_data->units;
        if (units.empty()) {
            return nullptr;
        }
        auto* const object = make_object(vhpiPhysLiteralK,
            std::to_string(unit.position) + " " + lower(units.front().name),
            nullptr);
        object->full_name = object->name;
        object->full_case_name = object->case_name;
        object->type = unit.type;
        object->position = 1;
        object->constant = PackedLogic4::from_aval_bval(
            64U, static_cast<std::uint64_t>(unit.position), 0U);
        unit.definition_child = object;
        return object;
    }

    // The entity aspect of a component configuration's binding indication:
    // the entity declaration, the architecture body or the configuration
    // declaration it names (vhpiEntityAspect, Figure 3); none when open.
    [[nodiscard]] Object* entity_aspect_of(Object& configuration)
    {
        if (configuration.kind != vhpiCompConfigK
            || configuration.component_config == nullptr) {
            return nullptr;
        }
        const auto& binding = configuration.component_config->binding;
        const auto leaf = [](const std::string_view text) {
            const auto dot = text.rfind('.');
            return dot == std::string_view::npos ? text : text.substr(dot + 1U);
        };
        if (binding.kind == vhdl::BindingKind::configuration) {
            const vhdl::Unit* found { };
            for (const auto* const c : units_named(leaf(binding.configuration.text()))) {
                if (c->kind == vhdl::UnitKind::configuration
                    && same_name(c->name, leaf(binding.configuration.text()))) {
                    found = c;
                    break;
                }
            }
            return found == nullptr ? nullptr : library_unit_object(*found);
        }
        const auto* const entity = binding_entity(binding);
        if (entity == nullptr) {
            return nullptr;
        }
        if (!binding.architecture.empty()) {
            for (const auto* const c : units_named(binding.architecture)) {
                if (c->kind == vhdl::UnitKind::architecture
                    && same_name(c->name, binding.architecture)
                    && same_name(c->primary_name, entity->name)
                    && same_name(c->library, entity->library)) {
                    return library_unit_object(*c);
                }
            }
        }
        return library_unit_object(*entity);
    }

    // The entity declaration a configuration declaration configures (7.3.1).
    [[nodiscard]] const vhdl::Unit* configured_entity(
        const vhdl::Unit& configuration) const
    {
        for (const auto* const c : units_named(configuration.primary_name)) {
            if (c->kind == vhdl::UnitKind::entity
                && same_name(c->name, configuration.primary_name)
                && same_name(c->library, configuration.library)) {
                return c;
            }
        }
        return nullptr;
    }

    // The block configuration of a configuration declaration or of a
    // component configuration (vhpiBlockConfig, 19.5, Figure 3).
    [[nodiscard]] Object* block_configuration_of(Object& owner)
    {
        const vhdl::BlockConfiguration* node = nullptr;
        if (owner.kind == vhpiConfigDeclK && owner.unit != nullptr
            && owner.unit->configuration) {
            node = &*owner.unit->configuration;
        } else if (owner.kind == vhpiCompConfigK
            && owner.component_config != nullptr
            && owner.component_config->block_configuration) {
            node = &*owner.component_config->block_configuration;
        }
        return node == nullptr ? nullptr : block_configuration_object(owner, *node);
    }

    // One block configuration object per HIR node, a child of the object
    // that holds it.
    [[nodiscard]] Object* block_configuration_object(
        Object& owner, const vhdl::BlockConfiguration& node)
    {
        const auto key = std::pair { TaggedChild::block_configuration,
            std::to_string(reinterpret_cast<std::uintptr_t>(&node)) };
        if (const auto found = owner.tagged_children.find(key);
            found != owner.tagged_children.end()) {
            return found->second;
        }
        auto* const object = make_object(vhpiBlockConfigK, "", &owner);
        object->block_configuration = &node;
        object->unit = owner.unit;
        owner.tagged_children.emplace(key, object);
        return object;
    }

    // The items of a block configuration, component configurations first and
    // then the nested block configurations (vhpiConfigItems).
    [[nodiscard]] std::vector<Object*> config_items(Object& block)
    {
        std::vector<Object*> result;
        if (block.kind != vhpiBlockConfigK || block.block_configuration == nullptr) {
            return result;
        }
        for (const auto& component : block.block_configuration->components) {
            result.push_back(config_spec_object(block, component));
        }
        for (const auto& nested : block.block_configuration->blocks) {
            result.push_back(block_configuration_object(block, nested));
        }
        return result;
    }

    // The design unit object of an entity, architecture or package of a
    // library (vhpiDesignUnits); other units have none.
    [[nodiscard]] Object* library_unit_object(const vhdl::Unit& unit)
    {
        if (const auto found = library_units_.find(&unit);
            found != library_units_.end()) {
            return found->second;
        }
        auto kind = vhpiEntityDeclK;
        switch (unit.kind) {
        case vhdl::UnitKind::entity:
            break;
        case vhdl::UnitKind::architecture:
            kind = vhpiArchBodyK;
            break;
        case vhdl::UnitKind::package:
            // A package body is a design unit of its own, the secondary unit
            // of its package declaration (IEEE 1076-2019 19.4.5, Figure 4);
            // the HIR keeps it apart with the package's name in
            // `primary_name`.
            kind = unit.primary_name.empty() ? vhpiPackDeclK : vhpiPackBodyK;
            break;
        case vhdl::UnitKind::configuration:
            // A configuration declaration is a design unit of its own
            // (IEEE 1076-2019 19.5, Figure 3).
            kind = vhpiConfigDeclK;
            break;
        default:
            return nullptr;
        }
        auto* const object = make_object(kind, unit.name, nullptr);
        object->full_name = upper(unit.library) + "." + object->name;
        object->full_case_name = unit.library + "." + object->case_name;
        object->unit = &unit;
        object->entity = unit.kind == vhdl::UnitKind::configuration
            ? configured_entity(unit)
            : entity_of(unit);
        object->uninstantiated = true;
        // The declarations of the unit, for vhpiDecls and the relations that
        // name them (vhpiUses, Figure 4). An architecture body sees the
        // declarations of its entity first, which are not its own.
        const auto add = [&](const vhdl::Unit& source) {
            for (const auto id : source.declarations) {
                if (const auto* const declaration = hir_.find_declaration(id);
                    declaration != nullptr) {
                    object->region_declarations.push_back(declaration);
                }
            }
        };
        if (unit.kind == vhdl::UnitKind::architecture
            && object->entity != nullptr) {
            add(*object->entity);
            object->inherited_declarations = object->region_declarations.size();
        }
        add(unit);
        library_units_.emplace(&unit, object);
        return object;
    }

    // The design units of a library (vhpiDesignUnits).
    //
    // IEEE 1076-2019 19.4.5 gives a library the design units analyzed into
    // it, not only those of the elaborated design, so the units the
    // workspace catalog lists that the artifact lacks follow, as objects with
    // no elaborated children (owner decision 2026-11-07). The catalog is read
    // once per library and only when a program lists that library.
    [[nodiscard]] std::vector<Object*> library_units(const Object& library)
    {
        std::vector<Object*> result;
        for (const auto* const unit : units_in_library(library.case_name)) {
            if (auto* const object = library_unit_object(*unit)) {
                result.push_back(object);
            }
        }
        // The catalog is read the first time the library is listed; the
        // synthetic units of the library are listed after the artifact's own,
        // in catalog order, every time.
        const bool read = catalog_source_
            && catalog_read_.emplace(lower(library.case_name)).second;
        append_catalog_units(library, result, read);
        // STD.STANDARD is predefined: no analysis put it into the library.
        if (same_name(library.case_name, "std")
            && std::ranges::none_of(result, [](const Object* const item) {
                   return item->kind == vhpiPackDeclK
                       && same_name(item->name, "standard");
               })) {
            if (auto* const object = library_unit_object(standard_package_unit())) {
                result.push_back(object);
            }
        }
        return result;
    }

    void append_catalog_units(
        const Object& library, std::vector<Object*>& result, const bool read)
    {
        if (read) {
            for (auto& entry : catalog_source_(library.case_name)) {
                vhdl::Unit unit;
                if (entry.kind == "entity") {
                    unit.kind = vhdl::UnitKind::entity;
                } else if (entry.kind == "architecture") {
                    unit.kind = vhdl::UnitKind::architecture;
                } else if (entry.kind == "package"
                    || entry.kind == "package_body") {
                    unit.kind = vhdl::UnitKind::package;
                } else if (entry.kind == "configuration") {
                    unit.kind = vhdl::UnitKind::configuration;
                } else {
                    continue;
                }
                unit.library = library.case_name;
                unit.name = entry.name;
                unit.primary_name = entry.primary_name;
                if (entry.kind == "package_body" && unit.primary_name.empty()) {
                    unit.primary_name = unit.name;
                }
                // A unit the artifact holds is listed once, from the HIR.
                const bool held = std::ranges::any_of(
                    units_named(unit.name), [&](const vhdl::Unit* known) {
                        return known->kind == unit.kind
                            && same_name(known->library, unit.library)
                            && same_name(known->name, unit.name)
                            && same_name(known->primary_name, unit.primary_name);
                    });
                if (held) {
                    continue;
                }
                catalog_units_.push_back(std::move(unit));
            }
        }
        for (const auto& unit : catalog_units_) {
            if (same_name(unit.library, library.case_name)) {
                if (auto* const object = library_unit_object(unit)) {
                    result.push_back(object);
                }
            }
        }
    }

    // The component declaration a component instantiation names, found in
    // the declarative parts of the regions around it; none for an entity or
    // configuration instantiation, and for a component a package declares.
    [[nodiscard]] Object* component_declaration(Object& instance)
    {
        const auto* const source = instantiation_of(instance);
        if (source == nullptr || !source->component) {
            return nullptr;
        }
        const auto name = source->target.text();
        for (auto* scope = instance.parent; scope != nullptr;
             scope = scope->parent) {
            if (!is_declarative(*scope)) {
                continue;
            }
            for (const auto* const declaration : scope->region_declarations) {
                if (declaration->form == vhdl::DeclarationForm::component
                    && same_name(declared_name(*declaration), name)) {
                    return declared(*scope, *declaration);
                }
            }
        }
        return nullptr;
    }

    // The instantiation statement a component instantiation object is for.
    [[nodiscard]] const vhdl::Instance* instantiation_of(
        const Object& instance) const
    {
        if (instance.static_instance != nullptr) {
            return instance.static_instance;
        }
        if (instance.kind != vhpiCompInstStmtK || instance.occurrence == nullptr
            || !instance.occurrence->source_instance) {
            return nullptr;
        }
        return hir_.find_instance(*instance.occurrence->source_instance);
    }

    // The object of a declaration that a call names: the declaration in the
    // region around the call, or in a package instance.
    [[nodiscard]] Object* declaration_object(
        Object& from, const vhdl::Declaration& declaration)
    {
        for (auto* scope = &from; scope != nullptr; scope = scope->parent) {
            if (is_declarative(*scope)
                && std::ranges::find(scope->region_declarations, &declaration)
                    != scope->region_declarations.end()) {
                return declared(*scope, declaration);
            }
        }
        for (auto* const package : package_instances()) {
            if (std::ranges::find(package->region_declarations, &declaration)
                != package->region_declarations.end()) {
                return declared(*package, declaration);
            }
        }
        return nullptr;
    }

    [[nodiscard]] Object* tool()
    {
        if (tool_ == nullptr) {
            tool_ = make_object(vhpiToolK, "fsim", nullptr);
            tool_->full_name = tool_->name;
            tool_->full_case_name = tool_->case_name;
        }
        return tool_;
    }

    // Whether a unit is one only the workspace library catalog lists, which
    // has no HIR in the elaborated design.
    [[nodiscard]] bool is_catalog_unit(const vhdl::Unit& unit) const
    {
        sync_catalog_index();
        const bool result = cix_.addresses.contains(&unit);
        return result;
    }

    // The relations whose targets a unit's own HIR holds: its declarations,
    // statements, use clauses and what they name (IEEE 1076-2019 19.4.5,
    // Figures 4, 5, 14 and 33).
    [[nodiscard]] static bool unit_content_relation(
        const vhpiOneToManyT relation) noexcept
    {
        switch (relation) {
        case vhpiDecls:
        case vhpiGenericDecls:
        case vhpiPortDecls:
        case vhpiSigDecls:
        case vhpiConstDecls:
        case vhpiVarDecls:
        case vhpiAliasDecls:
        case vhpiAttrDecls:
        case vhpiStmts:
        case vhpiUses:
        case vhpiUseClauses:
        case vhpiDepUnits:
        case vhpiSpecs:
        case vhpiConfigSpecs:
            return true;
        default:
            return false;
        }
    }

    // The unit object, in the side host over a design linked from the
    // unit's library object, of a unit the elaborated design lacks. The
    // design is read the first time a program asks for the unit's contents;
    // none when the unit cannot be loaded.
    [[nodiscard]] Object* side_unit(Object& unit)
    {
        if (side_ || !library_design_ || unit.unit == nullptr) {
            return nullptr;
        }
        const auto& source = *unit.unit;
        const auto key = lower(source.library) + "/"
            + std::to_string(static_cast<int>(source.kind)) + "/"
            + lower(source.name) + "/" + lower(source.primary_name);
        if (const auto found = side_units_.find(key);
            found != side_units_.end()) {
            return found->second;
        }
        Object* result = nullptr;
        std::string kind;
        switch (source.kind) {
        case vhdl::UnitKind::entity:
            kind = "entity";
            break;
        case vhdl::UnitKind::architecture:
            kind = "architecture";
            break;
        case vhdl::UnitKind::package:
            kind = source.primary_name.empty() ? "package" : "package_body";
            break;
        case vhdl::UnitKind::configuration:
            kind = "configuration";
            break;
        default:
            break;
        }
        if (!kind.empty()) {
            const VhpiCatalogUnit entry { kind, source.name, source.primary_name };
            if (auto design = library_design_(source.library, entry)) {
                side_designs_.push_back(design);
                auto host = std::make_unique<LiveService>(simulation_,
                    design->vhdl_hir, design->semantics, PrintSink { },
                    std::span<const std::string> { });
                host->side_ = true;
                const vhdl::Unit* found { };
                for (const auto* const candidate : host->units_named(source.name)) {
                    if (candidate->kind == source.kind
                        && same_name(candidate->library, source.library)
                        && same_name(candidate->name, source.name)
                        && same_name(
                            candidate->primary_name, source.primary_name)) {
                        found = candidate;
                        break;
                    }
                }
                if (found != nullptr) {
                    result = host->library_unit_object(*found);
                }
                side_hosts_.push_back(std::move(host));
            }
        }
        side_units_.emplace(key, result);
        return result;
    }

    // The object of this host for a unit object a side host made, where the
    // elaborated design or the catalog holds the unit: a unit has one object
    // for every reader.
    [[nodiscard]] Object* main_unit_object(Object* const object)
    {
        if (object == nullptr || !is_design_unit(*object)
            || object->unit == nullptr) {
            return object;
        }
        const auto& source = *object->unit;
        const auto same = [&](const vhdl::Unit& candidate) {
            return candidate.kind == source.kind
                && same_name(candidate.library, source.library)
                && same_name(candidate.name, source.name)
                && same_name(candidate.primary_name, source.primary_name);
        };
        if (same_name(source.library, "std") && same_name(source.name, "standard")
            && source.kind == vhdl::UnitKind::package) {
            return library_unit_object(standard_package_unit());
        }
        for (const auto* const found : units_named(source.name)) {
            if (same(*found)) {
                return library_unit_object(*found);
            }
        }
        for (const auto* const found : catalog_units_named(source.name)) {
            if (same(*found)) {
                return library_unit_object(*found);
            }
        }
        return object;
    }

    [[nodiscard]] std::vector<Object*> list(const vhpiOneToManyT relation,
        Object* const object)
    {
        // The contents of a unit only the catalog lists come from its side
        // host; the units a relation names are the main host's where it has
        // them.
        if (object != nullptr && !side_ && unit_content_relation(relation)
            && is_design_unit(*object) && object->unit != nullptr
            && is_catalog_unit(*object->unit)) {
            if (auto* const unit = side_unit(*object)) {
                auto& host = unit->owner != nullptr ? *unit->owner : *this;
                host.phase_ = phase_;
                auto items = host.list(relation, unit);
                if (relation == vhpiDepUnits) {
                    for (auto& item : items) {
                        item = main_unit_object(item);
                    }
                }
                return items;
            }
        }
        std::vector<Object*> result;
        const auto declarations = [&](auto&& accept) {
            if (object == nullptr || !is_declarative(*object)) {
                return;
            }
            // A design unit lists the declarations of its own declarative
            // part (IEEE 1076-2019 19.4.5, Figure 4), not an entity's the
            // architecture body sees.
            Object* holder = object;
            std::vector<const vhdl::Declaration*> own;
            if (is_design_unit(*object)) {
                own = unit_declarations(*object, holder);
            } else {
                own = object->region_declarations;
            }
            for (const auto* const declaration : own) {
                if (!accept(*declaration)) {
                    continue;
                }
                if (auto* const declared_object = declared(*holder, *declaration)) {
                    result.push_back(declared_object);
                }
            }
        };
        // The parameter of a for-generate occurrence is a constant implicitly
        // declared in its declarative region (IEEE 1076-2019 11.8), the first
        // of its declarations.
        const auto generate_parameter = [&] {
            if (object != nullptr && object->kind == vhpiForGenerateK
                && object->generate_index) {
                if (object->parameter_child != nullptr) {
                    result.push_back(object->parameter_child);
                }
            }
        };
        using Form = vhdl::DeclarationForm;
        // A call that is running has elaborated its formals and the
        // declarations of its body (IEEE 1076-2019 14.6 b).
        if (object != nullptr && is_subprogram_call(*object)
            && (relation == vhpiParamDecls || relation == vhpiDecls
                || relation == vhpiVarDecls || relation == vhpiConstDecls)) {
            if (auto* const frame = current_frame(*object)) {
                return frame_declarations(relation, *frame);
            }
        }
        switch (relation) {
        case vhpiDecls:
            if (object != nullptr && object->kind == vhpiPackDeclK
                && object->unit != nullptr
                && object->region_declarations.empty()
                && same_name(object->unit->library, "std")
                && same_name(object->unit->name, "standard")) {
                result = standard_declarations(*object);
                break;
            }
            generate_parameter();
            declarations([&](const vhdl::Declaration& d) {
                // The formals of a subprogram are its declaration's
                // parameters, not declarations of its body.
                if (object->kind == vhpiSubpBodyK && d.form == Form::port) {
                    return false;
                }
                return d.form == Form::port || d.form == Form::signal
                    || d.form == Form::generic_constant
                    || d.form == Form::constant || d.form == Form::variable
                    || d.form == Form::type || d.form == Form::subtype
                    || d.form == Form::alias || item_kind(d.form);
            });
            break;
        case vhpiAliasDecls:
            declarations([](const vhdl::Declaration& d) {
                return d.form == Form::alias;
            });
            break;
        case vhpiSigDecls:
            declarations([](const vhdl::Declaration& d) {
                return d.form == Form::signal;
            });
            break;
        case vhpiPortDecls:
            declarations([](const vhdl::Declaration& d) {
                return d.form == Form::port;
            });
            break;
        case vhpiGenericDecls:
            declarations([](const vhdl::Declaration& d) {
                return d.form == Form::generic_constant;
            });
            break;
        case vhpiConstDecls:
            generate_parameter();
            declarations([](const vhdl::Declaration& d) {
                return d.form == Form::constant;
            });
            break;
        case vhpiVarDecls:
            declarations([](const vhdl::Declaration& d) {
                return d.form == Form::variable;
            });
            break;
        case vhpiCompInstStmts:
            if (object != nullptr && is_region(*object)) {
                result = object->uninstantiated
                    ? uninstantiated_children(*object, true, false, false)
                    : child_instances(*object);
            }
            break;
        case vhpiInternalRegions:
            if (object != nullptr && is_region(*object)
                && object->uninstantiated) {
                result = uninstantiated_children(*object, true, true, true);
            } else if (object != nullptr && is_region(*object)) {
                result = child_instances(*object);
                const auto statements = child_statements(*object);
                result.insert(result.end(), statements.begin(),
                    statements.end());
            }
            break;
        case vhpiBlockStmts:
        case vhpiGenerateStmts:
            if (object != nullptr && is_region(*object)) {
                for (auto* const statement : object->uninstantiated
                         ? uninstantiated_children(*object, false, true, true)
                         : child_statements(*object)) {
                    if ((statement->kind == vhpiBlockStmtK)
                        == (relation == vhpiBlockStmts)) {
                        result.push_back(statement);
                    }
                }
            }
            break;
        case vhpiStmts:
            if (object != nullptr && is_region(*object)) {
                result = region_statements(*object);
            } else if (object != nullptr && is_design_unit(*object)) {
                result = unit_statements(*object);
            }
            break;
        case vhpiSeqStmts:
            if (object != nullptr && object->body != nullptr) {
                result = sequential_statements(*object);
            }
            break;
        case vhpiBranchs:
            if (object != nullptr
                && (object->kind == vhpiIfStmtK || object->kind == vhpiCaseStmtK)) {
                result = branch_objects(*object, ListKind::branches);
            }
            break;
        case vhpiCondWaveforms:
            if (object != nullptr && object->kind == vhpiCondSigAssignStmtK) {
                result = branch_objects(*object, ListKind::cond_waveforms);
            }
            break;
        case vhpiSelectWaveforms:
            if (object != nullptr && object->kind == vhpiSelectSigAssignStmtK) {
                result = branch_objects(*object, ListKind::select_waveforms);
            }
            break;
        case vhpiWaveformElems:
            if (object != nullptr
                && (object->kind == vhpiSimpleSigAssignStmtK
                    || object->kind == vhpiSeqSigAssignStmtK
                    || object->kind == vhpiCondWaveformK
                    || object->kind == vhpiSelectWaveformK)) {
                result = waveform_elements(*object);
            }
            break;
        case vhpiChoices:
            if (object != nullptr
                && (object->kind == vhpiBranchK
                    || object->kind == vhpiSelectWaveformK)) {
                result = choice_objects(*object);
            } else if (object != nullptr && object->kind == vhpiElemAssocK) {
                result = association_choices(*object);
            }
            break;
        case vhpiParamAssocs:
            if (object != nullptr
                && (object->kind == vhpiFuncCallK
                    || object->kind == vhpiSeqProcCallStmtK
                    || object->kind == vhpiConcProcCallStmtK)) {
                result = parameter_associations(*object);
            }
            break;
        case vhpiElemAssocs:
            if (object != nullptr && object->kind == vhpiAggregateK) {
                result = element_associations(*object);
            }
            break;
        case vhpiMembers:
            if (object != nullptr && is_collection(*object)) {
                result = object->lists[ListKind::members];
            }
            break;
        case vhpiEqProcessStmts:
            if (object != nullptr) {
                if (auto* const process = equivalent_process(*object)) {
                    result.push_back(process);
                }
            }
            break;
        case DEPRECATED_vhpiSensitivitys:
        case vhpiSensitivities:
        case vhpiSigNames:
            if (object != nullptr) {
                result = sensitivity_objects(*object);
            }
            break;
        case vhpiIndexedNames:
            result = indexed_names(object);
            break;
        case vhpiSelectedNames:
            result = selected_names(object);
            break;
        case vhpiRecordElems:
        case vhpiEnumLiterals:
        case vhpiConstraints:
        case vhpiUnitDecls:
            result = type_list(relation, object);
            break;
        case vhpiPackInsts:
            result = package_instances();
            break;
        case vhpiParamDecls:
            if (object != nullptr
                && (object->kind == vhpiFuncDeclK || object->kind == vhpiProcDeclK)) {
                result = parameter_declarations(*object);
            } else if (object != nullptr) {
                result = object->lists[ListKind::param_decls];
            }
            break;
        case vhpiIndexExprs:
            if (object != nullptr && object->kind == vhpiIndexedNameK) {
                result = index_expressions(*object);
            }
            break;
        case vhpiParamExprs:
            if (object != nullptr && object->kind == vhpiParamAttrNameK
                && object->expression != nullptr) {
                const auto& operands = object->expression->operands;
                for (std::size_t index = 1U; index < operands.size(); ++index) {
                    if (auto* const operand
                        = expression_object(*object, operands[index])) {
                        result.push_back(operand);
                    }
                }
            }
            break;
        case vhpiDrivers:
            if (object != nullptr
                && (object->kind == vhpiProcessStmtK || is_signal_object(*object)
                    || (object->is_stmt && !object->sequential))) {
                result = drivers_of(*object);
            }
            break;
        case vhpiTransactions:
            if (object != nullptr && object->kind == vhpiDriverK) {
                result = driver_transactions(*object);
            }
            break;
        case vhpiBasicSignals:
            if (object != nullptr && is_signal_object(*object)) {
                result = basic_signals(*object);
            }
            break;
        case vhpiSigAttrs:
            if (object != nullptr) {
                result = implicit_signals(*object);
            }
            break;
        case vhpiPortAssocs:
            if (object != nullptr
                && (is_region(*object) || object->kind == vhpiCompConfigK)) {
                result = port_associations(*object);
            }
            break;
        case vhpiGenericAssocs:
            if (object != nullptr
                && (is_region(*object) || object->kind == vhpiCompConfigK)) {
                result = associations(*object, true);
            }
            break;
        case vhpiConfigSpecs:
            if (object != nullptr) {
                result = config_specs(*object);
            }
            break;
        case vhpiConfigItems:
            if (object != nullptr) {
                result = config_items(*object);
            }
            break;
        case vhpiEntityDesignators:
            if (object != nullptr) {
                result = entity_designators(*object);
            }
            break;
        case vhpiAttrSpecs:
            if (object != nullptr) {
                result = attribute_specs_of(*object);
            }
            break;
        case vhpiAttrDecls:
            declarations([](const vhdl::Declaration& d) {
                return d.form == Form::attribute_declaration;
            });
            break;
        case vhpiSignals:
            if (object != nullptr && object->kind == vhpiDisconnectSpecK) {
                result = disconnected_signals(*object);
            }
            break;
        case vhpiSpecs:
            if (object != nullptr) {
                result = specs_of(*object);
            }
            break;
        case vhpiUseClauses:
            if (object != nullptr) {
                result = use_clauses_of(*object);
            }
            break;
        case vhpiDepUnits:
            if (object != nullptr) {
                result = dependent_units(*object);
            }
            break;
        case vhpiUses:
            if (object != nullptr) {
                result = used_declarations(*object);
            }
            break;
        case DEPRECATED_vhpiEntityClassEntrys:
        case vhpiEntityClassEntries:
            if (object != nullptr) {
                result = entity_class_entries(*object);
            }
            break;
        case DEPRECATED_vhpiContributors:
        case vhpiLocalContributors:
            // The drivers, the ports and conversions associated with the
            // signal, and a default expression when it has no source
            // (IEEE 1076-2019 19.12.2.2).
            if (object != nullptr && is_signal_object(*object)) {
                for (auto* const basic : basic_signals(*object)) {
                    local_contributors(*basic, result);
                }
            }
            break;
        case vhpiLocalLoads:
            // The processes that read the signal, the ports and conversions
            // it is associated with (19.12.2.3).
            if (object != nullptr && is_signal_object(*object)) {
                for (auto* const basic : basic_signals(*object)) {
                    // The model gives a formal signal parameter no load of
                    // its own: the subprogram body is no process of it.
                    if (signal_parameter_root(*basic) != nullptr) {
                        continue;
                    }
                    for (auto* const load : signal_loads(*basic)) {
                        if (std::ranges::find(result, load) == result.end()) {
                            result.push_back(load);
                        }
                    }
                    for (auto* const load : connection_objects(*basic, false)) {
                        if (std::ranges::find(result, load) == result.end()) {
                            result.push_back(load);
                        }
                    }
                }
            }
            break;
        case vhpiOptimizedContributors:
        case vhpiOptimizedLoads:
            // No contributor or load is optimized away (19.12.2.1).
            break;
        case vhpiDrivenSigs:
            // The signals a procedure call drives through its out and inout
            // signal parameters, as signal declarations (Figure 35).
            if (object != nullptr
                && (object->kind == vhpiSeqProcCallStmtK
                    || object->kind == vhpiConcProcCallStmtK)
                && object->statement != nullptr) {
                auto* scope = object->parent;
                while (scope != nullptr && !is_declarative(*scope)) {
                    scope = scope->parent;
                }
                if (scope == nullptr) {
                    break;
                }
                std::vector<Object*> leaves;
                collect_call_targets(*scope, *object->statement, leaves);
                for (auto* signal : leaves) {
                    while ((signal->kind == vhpiIndexedNameK
                               || signal->kind == vhpiSelectedNameK
                               || signal->kind == vhpiSliceNameK)
                        && signal->parent != nullptr) {
                        signal = signal->parent;
                    }
                    if (signal->kind == vhpiSigDeclK
                        && std::ranges::find(result, signal) == result.end()) {
                        result.push_back(signal);
                    }
                }
            }
            break;
        case vhpiLibraryDecls:
            result = library_objects();
            break;
        case vhpiDesignUnits:
            if (object != nullptr && object->kind == vhpiLibraryDeclK) {
                result = library_units(*object);
            }
            break;
        case vhpiArgvs:
            result = argv_objects();
            break;
        default:
            error(vhpiError, "unsupported iteration " + std::to_string(relation));
            break;
        }
        return result;
    }

    // The instances of the design's packages, STANDARD first (IEEE
    // 1076-2019 19.4.2).
    [[nodiscard]] std::vector<Object*> package_instances()
    {
        std::vector<Object*> result;
        if (side_) {
            return result;
        }
        if (auto* const standard = package_instance("standard")) {
            result.push_back(standard);
        }
        for (const auto& unit : hir_.units()) {
            if (unit.kind != vhdl::UnitKind::package
                || same_name(unit.name, "standard")) {
                continue;
            }
            if (auto* const package = package_instance(unit.name);
                package != nullptr
                && std::ranges::find(result, package) == result.end()) {
                result.push_back(package);
            }
        }
        return result;
    }

    [[nodiscard]] std::vector<Object*> argv_objects()
    {
        if (argvs_.empty()) {
            for (const auto& argument : arguments_) {
                auto* const object = make_object(vhpiArgvK, argument, tool());
                object->name = argument;
                object->full_name = argument;
                argvs_.push_back(object);
            }
        }
        return argvs_;
    }

    // Every element name of a composite object, in left-to-right order
    // (IEEE 1076-2019 19.4.3).
    [[nodiscard]] std::vector<Object*> selected_names(Object* const object)
    {
        std::vector<Object*> result;
        if (object == nullptr || object->type == nullptr
            || object->type->type_data == nullptr
            || object->type->type_data->storage != Storage::record) {
            return result;
        }
        const auto count = object->type->type_data->fields.size();
        for (std::size_t index = 0U; index < count; ++index) {
            if (auto* const element = selected_at(*object, index)) {
                result.push_back(element);
            }
        }
        return result;
    }

    // Every element of an array object, the rightmost index varying
    // fastest (IEEE 1076-2019 19.4.3).
    [[nodiscard]] std::vector<Object*> indexed_names(Object* const object)
    {
        std::vector<Object*> result;
        if (object == nullptr || object->type == nullptr
            || object->type->type_data == nullptr
            || object->type->type_data->dimensions.empty()) {
            return result;
        }
        const auto dimensions = object->type->type_data->dimensions;
        std::size_t count = 1U;
        for (const auto& range : dimensions) {
            count *= static_cast<std::size_t>(range.length());
        }
        std::vector<std::int64_t> indexes(dimensions.size());
        for (std::size_t position = 0U;
             position < count && result.size() < maximum_list_size;
             ++position) {
            auto rest = position;
            for (std::size_t dimension = dimensions.size(); dimension-- > 0U;) {
                const auto length
                    = static_cast<std::size_t>(dimensions[dimension].length());
                indexes[dimension] = dimensions[dimension].index(
                    static_cast<std::int64_t>(rest % length));
                rest /= length;
            }
            if (auto* const element = indexed(*object, indexes)) {
                result.push_back(element);
            }
        }
        return result;
    }

    // The registered foreign models and applications, in registration order
    // (IEEE 1076-2019 23.24, Figure 52).
    [[nodiscard]] std::vector<Handle*> foreign_handles() const
    {
        std::vector<Handle*> result;
        result.reserve(foreign_models_.size());
        for (const auto& model : foreign_models_) {
            result.push_back(model.get());
        }
        return result;
    }

    [[nodiscard]] vhpiHandleT iterator(const vhpiOneToManyT relation,
        const vhpiHandleT reference)
    {
        if (relation == vhpiForeignfs) {
            if (reference != nullptr) {
                error(vhpiError, "vhpiForeignfs is iterated from no handle");
                return nullptr;
            }
            auto foreign = foreign_handles();
            if (foreign.empty()) {
                return nullptr;
            }
            auto stored = std::make_unique<Iterator>();
            stored->items = std::move(foreign);
            stored->relation = relation;
            iterators_.push_back(std::move(stored));
            return to_handle(iterators_.back().get());
        }
        Object* object = nullptr;
        if (reference != nullptr) {
            object = object_of(reference);
            if (object == nullptr) {
                return nullptr;
            }
        } else if (relation != vhpiArgvs && relation != vhpiLibraryDecls) {
            if (phase_ == vhpiRegistrationPhase) {
                error(vhpiError,
                    "only vhpiArgvs and vhpiForeignfs are iterated during the "
                    "registration phase");
                return nullptr;
            }
            object = root();
        } else if (relation == vhpiLibraryDecls
            && phase_ == vhpiRegistrationPhase) {
            error(vhpiError,
                "library declarations are not available during the "
                "registration phase");
            return nullptr;
        }
        auto items = list(relation, object);
        // An association with no target objects, like an unsupported one,
        // has no iterator (IEEE 1076-2019 23.24).
        if (has_error_ || items.empty()) {
            return nullptr;
        }
        auto stored = std::make_unique<Iterator>();
        stored->items = std::vector<Handle*>(items.begin(), items.end());
        stored->relation = relation;
        stored->from = object;
        if (side_) {
            stored->owner = this;
        }
        iterators_.push_back(std::move(stored));
        return to_handle(iterators_.back().get());
    }

    [[nodiscard]] vhpiHandleT scan(const vhpiHandleT handle)
    {
        auto* const base = handle_of(handle);
        if (base == nullptr || base->tag != HandleTag::iterator) {
            error(vhpiError, "handle is not an iterator");
            return nullptr;
        }
        auto& iterator = static_cast<Iterator&>(*base);
        if (iterator.next >= iterator.items.size()) {
            return nullptr;
        }
        return to_handle(iterator.items[iterator.next++]);
    }

    [[nodiscard]] vhpiHandleT handle_by_index(const vhpiOneToManyT relation,
        const vhpiHandleT parent, const int32_t index)
    {
        if (relation == vhpiForeignfs) {
            const auto foreign = foreign_handles();
            if (parent != nullptr || index < 0
                || static_cast<std::size_t>(index) >= foreign.size()) {
                return nullptr;
            }
            return to_handle(foreign[static_cast<std::size_t>(index)]);
        }
        // Package instances and tool arguments have no reference object.
        const bool rootless = relation == vhpiPackInsts || relation == vhpiArgvs
            || relation == vhpiLibraryDecls;
        if (rootless && relation != vhpiArgvs && parent == nullptr
            && phase_ == vhpiRegistrationPhase) {
            error(vhpiError,
                "only vhpiArgvs and vhpiForeignfs are indexed during the "
                "registration phase");
            return nullptr;
        }
        auto* const object
            = parent == nullptr && rootless ? nullptr : object_of(parent);
        if (object == nullptr && parent != nullptr) {
            return nullptr;
        }
        if (object == nullptr && !rootless) {
            return nullptr;
        }
        const auto items = list(relation, object);
        if (index < 0 || static_cast<std::size_t>(index) >= items.size()) {
            return nullptr;
        }
        return to_handle(items[static_cast<std::size_t>(index)]);
    }

    // --- types ---------------------------------------------------------------------

    [[nodiscard]] static std::size_t width_of(const Object& type)
    {
        if (type.type_data == nullptr) {
            return 0U;
        }
        const auto& data = *type.type_data;
        switch (data.storage) {
        case Storage::array: {
            if (data.element == nullptr || data.dimensions.empty()) {
                return 0U;
            }
            std::size_t count = 1U;
            for (const auto& range : data.dimensions) {
                count *= static_cast<std::size_t>(range.length());
            }
            return count * width_of(*data.element);
        }
        case Storage::record: {
            std::size_t total = 0U;
            for (const auto& field : data.fields) {
                total += width_of(*field.type);
            }
            return total;
        }
        // INTEGER and TIME representations where no object lays the type
        // out (a generic or constant).
        case Storage::integer:
            return data.width != 0U ? data.width : 32U;
        case Storage::physical:
            return data.width != 0U ? data.width : 64U;
        default:
            return data.width;
        }
    }

    [[nodiscard]] static std::size_t enumeration_width(const std::size_t count)
    {
        std::size_t width = 1U;
        while ((std::size_t { 1 } << width) < count) {
            ++width;
        }
        return width;
    }

    // Whether `declaration` is the native declaration of IEEE.STD_LOGIC_1164's
    // STD_ULOGIC (IEEE 1076-2019 16.7), whose nine literals have the logic9
    // storage: identified by native identity, never by spelling.
    [[nodiscard]] static bool is_native_std_ulogic(
        const vhdl::Declaration* const declaration) noexcept
    {
        if (declaration == nullptr) {
            return false;
        }
        const auto* const entry = semantic::vhdl_native_of(*declaration);
        return entry != nullptr && entry->kind == semantic::VhdlNativeKind::type
            && entry->package_id
            == semantic::VhdlNativePackage::ieee_std_logic_1164
            && entry->name == semantic::VhdlNativeName::std_ulogic;
    }

    // Whether `declaration` is a declaration of a precompiled standard
    // package (native identity).
    [[nodiscard]] static bool is_native_declaration(
        const vhdl::Declaration* const declaration) noexcept
    {
        return declaration != nullptr
            && semantic::vhdl_native_of(*declaration) != nullptr;
    }

    [[nodiscard]] Object* make_type(const vhpiClassKindT kind,
        const std::string_view name, const std::string_view library,
        const std::string_view package)
    {
        auto* const object = make_object(kind, name, nullptr);
        object->type_data = std::make_unique<TypeData>();
        object->type_data->library = upper(library);
        object->type_data->package = upper(package);
        object->type_data->base = object;
        object->full_name = "@" + upper(library) + ":" + upper(package) + ":"
            + object->name;
        object->full_case_name = "@" + lower(library) + ":" + lower(package)
            + ":" + object->case_name;
        return object;
    }

    // The STD.STANDARD or universal type an expression's stored type
    // (Expression::type, 9.3, 12.5) is; null for a declared type.
    [[nodiscard]] Object* stored_standard_type(const vhdl::TypeIdentity& type)
    {
        using Kind = vhdl::TypeIdentity::Kind;
        switch (type.kind) {
        case Kind::standard:
            return standard_type(type.standard);
        case Kind::universal_integer:
            return universal_type(UniversalType::integer);
        case Kind::universal_real:
            return universal_type(UniversalType::real);
        case Kind::none:
        case Kind::declared:
        case Kind::served:
        case Kind::anonymous: // typing's alone, never stored (vhdl_hir.hpp)
            break;
        }
        return nullptr;
    }

    // The anonymous universal types (IEEE 1076-2019 5.2.3.1, 5.2.5.1),
    // which have no declaration and so no StandardDeclaration row.
    enum class UniversalType : std::uint8_t { integer, real };

    // The key of a predefined type object: a STD.STANDARD declaration's
    // value (support::StandardDeclaration, 1 to standard_declaration_count)
    // or a universal type's value past them.
    [[nodiscard]] static std::uint32_t standard_type_key(
        const support::StandardDeclaration declaration) noexcept
    {
        return static_cast<std::uint32_t>(declaration);
    }

    [[nodiscard]] static std::uint32_t universal_type_key(
        const UniversalType universal) noexcept
    {
        return static_cast<std::uint32_t>(support::standard_declaration_count())
            + 1U + static_cast<std::uint32_t>(universal);
    }

    // The predefined type a type name of the STANDARD catalog's own rows
    // denotes (a function's result, a formal's type, a range record's
    // scalar type; IEEE 1076-2019 16.3): the catalog's type and subtype rows
    // and the universal types, read from the catalog once. The catalog
    // names its rows in its own spelling; no design text is looked up here.
    [[nodiscard]] static std::optional<std::uint32_t> catalog_type_key(
        const std::string_view catalog_name)
    {
        static const auto table = [] {
            std::unordered_map<std::string_view, std::uint32_t> rows;
            const auto catalog = semantic::vhdl_standard_catalog();
            for (std::size_t row = 0U; row < catalog.size(); ++row) {
                if (catalog[row].kind == 't') {
                    rows.emplace(catalog[row].name,
                        static_cast<std::uint32_t>(row + 1U));
                }
            }
            rows.emplace("universal_integer",
                universal_type_key(UniversalType::integer));
            rows.emplace("universal_real",
                universal_type_key(UniversalType::real));
            return rows;
        }();
        if (const auto found = table.find(catalog_name); found != table.end()) {
            return found->second;
        }
        return std::nullopt;
    }

    [[nodiscard]] Object* catalog_type(const std::string_view catalog_name)
    {
        const auto key = catalog_type_key(catalog_name);
        return key ? standard_type_object(*key) : nullptr;
    }

    // The STD.STANDARD type or subtype `declaration` (16.3), a range
    // record type included; null for a row that is no type (an operation,
    // an attribute) and for none.
    [[nodiscard]] Object* standard_type(
        const support::StandardDeclaration declaration)
    {
        if (declaration == support::StandardDeclaration::none) {
            return nullptr;
        }
        const auto& entry
            = semantic::vhdl_standard_catalog()[support::catalog_row(declaration)];
        if (entry.kind == 'r') {
            return standard_range_record(declaration, entry.name);
        }
        return entry.kind == 't'
            ? standard_type_object(standard_type_key(declaration))
            : nullptr;
    }

    [[nodiscard]] Object* universal_type(const UniversalType universal)
    {
        return standard_type_object(universal_type_key(universal));
    }

    // The predefined types of STD.STANDARD (IEEE 1076-2019 16.3) and the
    // universal types, which compiled HIR does not retain, by key.
    [[nodiscard]] Object* standard_type_object(const std::uint32_t key)
    {
        if (const auto found = standard_types_.find(key);
            found != standard_types_.end()) {
            return found->second;
        }
        using SD = support::StandardDeclaration;
        Object* type = nullptr;
        const auto enumeration = [&](const std::string_view name,
                                     std::vector<std::string> literals,
                                     const Storage storage,
                                     const std::string_view library,
                                     const std::string_view package) {
            auto* const object
                = make_type(vhpiEnumTypeDeclK, name, library, package);
            auto& data = *object->type_data;
            data.storage = storage;
            data.width = storage == Storage::logic9
                ? 1U
                : enumeration_width(literals.size());
            data.range = Range { 0,
                static_cast<std::int64_t>(literals.size()) - 1, false };
            data.literals = std::move(literals);
            return object;
        };
        // INTEGER covers 64 bits from VHDL-2019 on (IEEE 1076-2019
        // 5.2.3.1), as the elaborated design lays it out. A design mixes
        // VHDL units of one package family (FSIM-ART-VHDEP-001 refuses the
        // others) and has one STD.STANDARD: when any unit is VHDL-2019,
        // INTEGER is 64 bits for every unit, VHDL-2008 ones included (their
        // standard only sets a minimum range, 1076-2008 5.2.3.1). One
        // width therefore holds for the whole design.
        const auto any_long_integers = [&] {
            return std::ranges::any_of(hir_.units(),
                [](const vhdl::Unit& unit) {
                    return unit.standard.ends_with("2019")
                        || unit.standard.ends_with("-19")
                        || unit.standard == "19";
                });
        };
        // The memo is compared with a fresh pass over the units (verify
        // mode).
        const bool long_integers = semantic::checked_find(
            "application_vhpi_foreign.cpp:standard_type: long integers",
            [&] {
                if (!long_integers_) {
                    long_integers_ = any_long_integers();
                }
                return *long_integers_;
            },
            any_long_integers);
        const auto integer_low = long_integers
            ? std::numeric_limits<std::int64_t>::min()
            : std::int64_t { std::numeric_limits<std::int32_t>::min() };
        const auto integer_high = long_integers
            ? std::numeric_limits<std::int64_t>::max()
            : std::int64_t { std::numeric_limits<std::int32_t>::max() };
        const auto integer_width = long_integers ? 64U : 32U;
        const auto integer = [&](const std::string_view name,
                                 const std::int64_t left,
                                 const std::int64_t right) {
            auto* const object
                = make_type(vhpiIntTypeDeclK, name, "std", "standard");
            auto& data = *object->type_data;
            data.storage = Storage::integer;
            data.width = integer_width;
            data.range = Range { left, right, false };
            return object;
        };
        const auto array = [&](const std::string_view name, Object* element,
                               const std::string_view library,
                               const std::string_view package,
                               Object* index) {
            auto* const object
                = make_type(vhpiArrayTypeDeclK, name, library, package);
            auto& data = *object->type_data;
            data.storage = Storage::array;
            data.element = element;
            data.unconstrained = true;
            data.dimension_count = 1U;
            data.index_types = { index };
            return object;
        };
        const auto time = [&] {
            auto* const object
                = make_type(vhpiPhysTypeDeclK, "TIME", "std", "standard");
            auto& data = *object->type_data;
            data.storage = Storage::physical;
            data.width = 64U;
            data.range = Range { std::numeric_limits<std::int64_t>::min(),
                std::numeric_limits<std::int64_t>::max(), false };
            data.units = { { "FS", 1 }, { "PS", 1000 }, { "NS", 1000000 },
                { "US", 1000000000LL }, { "MS", 1000000000000LL },
                { "SEC", 1000000000000000LL }, { "MIN", 60000000000000000LL },
                { "HR", 3600000000000000000LL } };
            return object;
        };
        if (key == universal_type_key(UniversalType::integer)) {
            type = integer("universal_integer", integer_low, integer_high);
        } else if (key == universal_type_key(UniversalType::real)) {
            type = make_type(
                vhpiFloatTypeDeclK, "universal_real", "std", "standard");
            type->type_data->storage = Storage::real;
            type->type_data->width = 64U;
        } else if (key != 0U && key <= support::standard_declaration_count()) {
            const auto declaration = static_cast<SD>(key);
            switch (declaration) {
            case SD::integer:
                type = integer("INTEGER", integer_low, integer_high);
                break;
            case SD::natural:
            case SD::positive: {
                auto* const base = standard_type(SD::integer);
                type = make_type(vhpiSubtypeDeclK, support::name(declaration),
                    "std", "standard");
                auto& data = *type->type_data;
                data.storage = Storage::integer;
                data.width = integer_width;
                data.range = Range { declaration == SD::natural ? 0 : 1,
                    integer_high, false };
                data.base = base;
                data.parent = base;
                break;
            }
            case SD::bit:
                type = enumeration("BIT", { "'0'", "'1'" },
                    Storage::enumeration, "std", "standard");
                break;
            case SD::boolean:
                type = enumeration("BOOLEAN", { "FALSE", "TRUE" },
                    Storage::enumeration, "std", "standard");
                break;
            case SD::severity_level:
                type = enumeration("SEVERITY_LEVEL",
                    { "NOTE", "WARNING", "ERROR", "FAILURE" },
                    Storage::enumeration, "std", "standard");
                break;
            case SD::range_direction:
                type = enumeration("RANGE_DIRECTION",
                    { "ASCENDING", "DESCENDING" }, Storage::enumeration, "std",
                    "standard");
                break;
            case SD::file_open_state:
                type = enumeration("FILE_OPEN_STATE",
                    { "STATE_OPEN", "STATE_CLOSED" }, Storage::enumeration,
                    "std", "standard");
                break;
            case SD::file_origin_kind:
                type = enumeration("FILE_ORIGIN_KIND",
                    { "FILE_ORIGIN_BEGIN", "FILE_ORIGIN_CURRENT",
                        "FILE_ORIGIN_END" },
                    Storage::enumeration, "std", "standard");
                break;
            case SD::file_open_kind: {
                // READ_WRITE_MODE came with VHDL-2019 (IEEE 1076-2019
                // 16.3; 1076-2008 16.3 has three literals; found F-BE-19).
                std::vector<std::string> modes { "READ_MODE", "WRITE_MODE",
                    "APPEND_MODE" };
                if (standard_revision() >= 2019) {
                    modes.emplace_back("READ_WRITE_MODE");
                }
                type = enumeration("FILE_OPEN_KIND", std::move(modes),
                    Storage::enumeration, "std", "standard");
                break;
            }
            case SD::file_open_status:
                type = enumeration("FILE_OPEN_STATUS",
                    { "OPEN_OK", "STATUS_ERROR", "NAME_ERROR", "MODE_ERROR" },
                    Storage::enumeration, "std", "standard");
                break;
            case SD::character: {
                std::vector<std::string> literals;
                for (int code = 0; code < 256; ++code) {
                    literals.push_back(std::string { '\'' }
                        + static_cast<char>(code) + '\'');
                }
                type = enumeration("CHARACTER", std::move(literals),
                    Storage::enumeration, "std", "standard");
                break;
            }
            case SD::real:
                type = make_type(vhpiFloatTypeDeclK, "REAL", "std", "standard");
                type->type_data->storage = Storage::real;
                type->type_data->width = 64U;
                break;
            case SD::time:
                type = time();
                break;
            case SD::delay_length: {
                // TIME range 0 fs to TIME'HIGH (16.3).
                auto* const base = time();
                type = make_type(vhpiSubtypeDeclK, "delay_length", "std",
                    "standard");
                *type->type_data = *base->type_data;
                type->type_data->range->left = 0;
                type->type_data->base = base;
                type->type_data->parent = base;
                break;
            }
            case SD::string:
                type = array("STRING", standard_type(SD::character), "std",
                    "standard", standard_type(SD::positive));
                break;
            case SD::bit_vector:
                type = array("BIT_VECTOR", standard_type(SD::bit), "std",
                    "standard", standard_type(SD::natural));
                break;
            case SD::boolean_vector:
                type = array("BOOLEAN_VECTOR", standard_type(SD::boolean),
                    "std", "standard", standard_type(SD::natural));
                break;
            case SD::integer_vector:
                type = array("INTEGER_VECTOR", standard_type(SD::integer),
                    "std", "standard", standard_type(SD::natural));
                break;
            case SD::real_vector:
                type = array("REAL_VECTOR", standard_type(SD::real), "std",
                    "standard", standard_type(SD::natural));
                break;
            case SD::time_vector:
                type = array("TIME_VECTOR", standard_type(SD::time), "std",
                    "standard", standard_type(SD::natural));
                break;
            default:
                break;
            }
        }
        standard_types_.emplace(key, type);
        return type;
    }

    // Evaluate a range bound from the HIR. Bounds of an enumeration or
    // physical subtype of `mark` that the HIR keeps only as expressions
    // are read from their literals.
    [[nodiscard]] std::optional<Range> range_of(
        const vhdl::RangeConstraint& constraint,
        const Object* const mark = nullptr) const
    {
        const auto left = constraint.left
            ? constraint.left
            : literal_bound(constraint.left_expression, mark);
        const auto right = constraint.right
            ? constraint.right
            : literal_bound(constraint.right_expression, mark);
        if (!left || !right) {
            return std::nullopt;
        }
        return Range { *left, *right, constraint.descending };
    }

    // The position of an enumeration literal, or the value of a physical
    // literal in the primary unit (IEEE 1076-2019 5.2.2.1, 5.2.4.1), that
    // bounds a range of `mark`.
    [[nodiscard]] std::optional<std::int64_t> literal_bound(
        const std::optional<semantic::ExpressionId> id,
        const Object* const mark) const
    {
        const auto* const source = scalar_source(mark);
        const auto* const expression = id ? hir_expression(*id) : nullptr;
        if (source == nullptr || expression == nullptr) {
            return std::nullopt;
        }
        const auto unit_scale = [&](const std::string_view name)
            -> std::optional<std::int64_t> {
            for (const auto& unit : source->units) {
                if (same_name(unit.name, name)) {
                    return unit.scale;
                }
            }
            return std::nullopt;
        };
        if (expression->kind == vhdl::ExpressionKind::name) {
            std::string_view name = expression->text;
            if (const auto dot = name.rfind('.');
                dot != std::string_view::npos && !name.starts_with('\\')) {
                name.remove_prefix(dot + 1U);
            }
            for (std::size_t position = 0U;
                 position < source->literals.size(); ++position) {
                if (same_name(source->literals[position], name)) {
                    return static_cast<std::int64_t>(position);
                }
            }
            return unit_scale(name);
        }
        if (expression->kind == vhdl::ExpressionKind::call
            && expression->marker == support::ExpressionMarker::vhdl_physical
            && expression->operands.size() == 1U) {
            const auto magnitude = integer_literal(expression->operands.front());
            const auto scale = unit_scale(
                std::string_view { expression->marker_argument });
            if (magnitude && scale) {
                return *magnitude * *scale;
            }
        }
        return std::nullopt;
    }

    // The object of a declared type or subtype.
    [[nodiscard]] Object* type_of_declaration(
        const vhdl::Declaration& declaration)
    {
        if (const auto found = declared_types_.find(declaration.id.value());
            found != declared_types_.end()) {
            return found->second;
        }
        Object* result = nullptr;
        if (declaration.form == vhdl::DeclarationForm::subtype
            && declaration.subtype) {
            auto* const parent = subtype_object(*declaration.subtype, nullptr);
            if (parent != nullptr) {
                result = make_type(vhpiSubtypeDeclK, declaration.name, "work",
                    "");
                *result->type_data = *parent->type_data;
                result->type_data->parent = parent;
                result->type_data->base = parent->type_data->base;
                // The declaration names the subtype; a resolution function
                // in its indication resolves it (IEEE 1076-2019 6.3).
                result->type_data->anonymous = false;
                result->type_data->resolved = result->type_data->resolved
                    || !declaration.subtype->resolution_function.spelling
                            .empty();
                // `type T is range L to R` is kept as a subtype of INTEGER
                // or REAL, but declares an integer or floating type
                // (IEEE 1076-2019 5.2.3.1, 5.2.5.1).
                const auto* const definition = declaration.declared_type
                    ? hir_.find_type(*declaration.declared_type)
                    : nullptr;
                if (definition != nullptr && definition->scalar_type) {
                    const bool real
                        = result->type_data->storage == Storage::real;
                    result->kind
                        = real ? vhpiFloatTypeDeclK : vhpiIntTypeDeclK;
                    result->type_data->parent = nullptr;
                    result->type_data->base = result;
                }
            }
        } else if (declaration.declared_type) {
            if (const auto* const definition
                = hir_.find_type(*declaration.declared_type)) {
                result = type_of_definition(*definition, declaration.name);
            }
        }
        if (result != nullptr && result->declaration == nullptr) {
            result->declaration = &declaration;
            name_type(*result, declaration);
        }
        declared_types_.emplace(declaration.id.value(), result);
        return result;
    }

    [[nodiscard]] const vhdl::Unit* owning_unit(
        const vhdl::Declaration& declaration)
    {
        if (declaration_units_.empty()) {
            for (const auto& unit : hir_.units()) {
                for (const auto id : unit.declarations) {
                    declaration_units_.emplace(id.value(), &unit);
                }
            }
        }
        const auto found = declaration_units_.find(declaration.id.value());
        return found == declaration_units_.end() ? nullptr : found->second;
    }

    // A type declared in a package is named from its library and package;
    // one declared in a design entity from that region (IEEE 1076-2019
    // 19.4.3 vhpiFullNameP).
    void name_type(Object& type, const vhdl::Declaration& declaration)
    {
        const auto* const unit = owning_unit(declaration);
        if (unit == nullptr) {
            return;
        }
        if (unit->kind == vhdl::UnitKind::package) {
            type.type_data->library = upper(unit->library);
            type.type_data->package = upper(unit->name);
            type.full_name = "@" + type.type_data->library + ":"
                + type.type_data->package + ":" + type.name;
            type.full_case_name = "@" + lower(unit->library) + ":"
                + lower(unit->name) + ":" + type.case_name;
            return;
        }
        Object* region = nullptr;
        if (auto* const top = root();
            top != nullptr && (top->unit == unit || top->entity == unit)) {
            region = top;
        }
        for (const auto& [path, instance] : instances_) {
            if (region == nullptr
                && (instance->unit == unit || instance->entity == unit)) {
                region = instance;
            }
        }
        if (region != nullptr) {
            type.full_name = region->full_name + ":" + type.name;
            type.full_case_name = region->full_case_name + ":" + type.case_name;
        }
    }

    [[nodiscard]] Object* type_of_definition(
        const vhdl::TypeDefinition& definition, const std::string_view name)
    {
        if (const auto found = defined_types_.find(definition.id.value());
            found != defined_types_.end()) {
            return found->second;
        }
        // The design holds no definition of a STD.STANDARD type: those are
        // served from the catalog (standard_type), never by a definition's
        // name.
        Object* result = nullptr;
        switch (definition.form) {
        case vhdl::TypeForm::enumeration: {
            result = make_type(vhpiEnumTypeDeclK, name, "work", "");
            auto& data = *result->type_data;
            for (const auto& literal : definition.enumeration_literals) {
                data.literals.push_back(upper(literal.spelling));
            }
            data.storage = Storage::enumeration;
            data.width = enumeration_width(data.literals.size());
            if (is_native_std_ulogic(
                    hir_.find_declaration(definition.declaration))) {
                // The nine values of IEEE.STD_LOGIC_1164.STD_ULOGIC are one
                // logic value each (16.7).
                data.storage = Storage::logic9;
                data.width = 1U;
            }
            data.range = Range { 0,
                static_cast<std::int64_t>(data.literals.size()) - 1, false };
            break;
        }
        case vhdl::TypeForm::scalar: {
            // A range with real literal bounds defines a floating point
            // type (IEEE 1076-2019 5.2.5.1).
            const auto real = definition.scalar_range
                ? real_bounds(*definition.scalar_range)
                : std::nullopt;
            result = make_type(
                real ? vhpiFloatTypeDeclK : vhpiIntTypeDeclK, name, "work", "");
            auto& data = *result->type_data;
            data.storage = real ? Storage::real : Storage::integer;
            data.width = real ? 64U : 32U;
            if (real) {
                data.real_range = real;
            } else if (definition.scalar_range) {
                data.range = range_of(*definition.scalar_range);
            }
            break;
        }
        case vhdl::TypeForm::physical: {
            result = make_type(vhpiPhysTypeDeclK, name, "work", "");
            auto& data = *result->type_data;
            data.storage = Storage::physical;
            data.width = 64U;
            if (definition.scalar_range) {
                data.range = range_of(*definition.scalar_range);
            }
            for (const auto& unit : definition.physical_units) {
                data.units.push_back({ upper(unit.name),
                    unit_scale(unit, data.units) });
            }
            break;
        }
        case vhdl::TypeForm::array: {
            result = make_type(vhpiArrayTypeDeclK, name, "work", "");
            auto& data = *result->type_data;
            data.storage = Storage::array;
            data.dimension_count = definition.array_dimensions.size();
            bool constrained = true;
            for (const auto& dimension : definition.array_dimensions) {
                data.index_types.push_back(
                    type_of_mark(dimension.index_subtype));
                if (dimension.unconstrained || !dimension.constraint) {
                    constrained = false;
                    continue;
                }
                if (const auto range = range_of(*dimension.constraint)) {
                    data.dimensions.push_back(*range);
                } else {
                    constrained = false;
                }
            }
            data.unconstrained = !constrained;
            if (!constrained) {
                data.dimensions.clear();
            }
            if (definition.element_subtype) {
                data.element
                    = subtype_object(*definition.element_subtype, nullptr);
            }
            // A constrained array type declaration declares an anonymous
            // array type and a named subtype of it (IEEE 1076-2019 5.3.2.1).
            if (constrained) {
                auto* const base
                    = make_type(vhpiArrayTypeDeclK, name, "work", "");
                *base->type_data = data;
                base->type_data->base = base;
                base->type_data->unconstrained = true;
                base->type_data->anonymous = true;
                base->type_data->dimensions.clear();
                result->kind = vhpiSubtypeDeclK;
                data.parent = base;
                data.base = base;
            }
            break;
        }
        case vhdl::TypeForm::record: {
            result = make_type(vhpiRecordTypeDeclK, name, "work", "");
            auto& data = *result->type_data;
            data.storage = Storage::record;
            for (const auto& element : definition.record_elements) {
                // The element's identifier in its lexical form (IEEE
                // 1076-2019 15.4.3): a basic identifier names the field in
                // upper case (vhpiNameP, 19.4.3), an extended one as
                // written, backslashes included, in both names; the
                // decoded RecordElement::name names f and \F\ alike.
                const auto identifier
                    = vhdl::record_element_identifier(element);
                const bool extended
                    = !identifier.empty() && identifier.front() == '\\';
                data.fields.push_back(Field {
                    extended ? std::string { identifier } : upper(identifier),
                    std::string { identifier },
                    subtype_object(element.subtype, nullptr) });
            }
            break;
        }
        case vhdl::TypeForm::access:
            result = make_type(vhpiAccessTypeDeclK, name, "work", "");
            if (definition.designated_subtype) {
                result->type_data->designated = &*definition.designated_subtype;
            }
            break;
        case vhdl::TypeForm::file:
            result = make_type(vhpiFileTypeDeclK, name, "work", "");
            if (definition.element_subtype) {
                result->type_data->designated = &*definition.element_subtype;
            }
            break;
        case vhdl::TypeForm::protected_type:
        case vhdl::TypeForm::protected_body:
            // Lexical scopes holding the methods and, in the body, the
            // private declarations (IEEE 1076-2019 5.6, Figure 5).
            result = make_type(
                definition.form == vhdl::TypeForm::protected_body
                    ? vhpiProtectedTypeBodyK
                    : vhpiProtectedTypeDeclK,
                name, "work", "");
            result->type_data->storage = Storage::other;
            result->protected_definition = &definition;
            for (const auto id : definition.protected_members) {
                if (const auto* const member = hir_.find_declaration(id)) {
                    result->region_declarations.push_back(member);
                }
            }
            break;
        default:
            break;
        }
        defined_types_.emplace(definition.id.value(), result);
        return result;
    }

    // The protected type body that completes the protected type `type`:
    // the body whose stored completed type (base.type_mark.target, set by
    // Analysis::link_protected_bodies, IEEE 1076-2019 5.6.3) is `type`,
    // by an index of those links built once.
    [[nodiscard]] const vhdl::TypeDefinition* protected_body_of(
        const semantic::TypeId type)
    {
        if (!protected_bodies_) {
            protected_bodies_.emplace();
            for (const auto& definition : hir_.types()) {
                if (definition.form == vhdl::TypeForm::protected_body
                    && definition.base.type_mark.target.valid()) {
                    protected_bodies_->try_emplace(
                        definition.base.type_mark.target.value(), &definition);
                }
            }
        }
        const auto found = protected_bodies_->find(type.value());
        return found == protected_bodies_->end() ? nullptr : found->second;
    }

    // A secondary unit's position in primary units: its declaration
    // `name = N unit` scales a unit declared before it (IEEE 1076-2019
    // 5.2.4.1).
    [[nodiscard]] std::int64_t unit_scale(const vhdl::PhysicalUnit& unit,
        const std::vector<PhysicalUnit>& earlier) const
    {
        // Analysis folds a static scale to primary units.
        if (unit.scale_factor || !unit.scale) {
            return unit.scale_factor.value_or(1);
        }
        const auto* const expression = hir_.find_expression(*unit.scale);
        if (expression == nullptr) {
            return unit.scale_factor.value_or(1);
        }
        // A physical literal `N unit` is the unit name with the abstract
        // literal N as its operand.
        if (expression->marker != support::ExpressionMarker::vhdl_physical) {
            return 1;
        }
        const auto base_name
            = std::string_view { expression->marker_argument };
        std::int64_t count { 1 };
        if (!expression->operands.empty()) {
            const auto* const operand = hir_.find_expression(expression->operands.front());
            if (operand != nullptr) {
                std::string digits;
                for (const auto character : operand->text) {
                    if (character != '_') {
                        digits += character;
                    }
                }
                std::int64_t parsed_count { };
                const auto parsed = std::from_chars(
                    digits.data(), digits.data() + digits.size(), parsed_count);
                if (parsed.ec == std::errc { }) {
                    count = parsed_count;
                }
            }
        }
        const auto base = std::ranges::find_if(earlier, [&](const auto& candidate) {
            return same_name(candidate.name, base_name);
        });
        return base == earlier.end() ? count : count * base->scale;
    }

    // The STD.STANDARD type or subtype (IEEE 1076-2019 16.3) a subtype
    // indication's mark denotes, which has no declaration in the design:
    // the row name analysis stored on the written mark (12.3, 12.4), else
    // the provided type the resolution pass stamped, else the compiler-owned
    // array identity; none for any other mark. Never the mark's spelling.
    [[nodiscard]] static support::StandardDeclaration mark_standard(
        const vhdl::SubtypeIndication& subtype) noexcept
    {
        using SD = support::StandardDeclaration;
        if (subtype.written_type_mark
            && subtype.written_type_mark->standard != SD::none) {
            return subtype.written_type_mark->standard;
        }
        if (const auto provided
            = semantic::standard_declaration_of(subtype.provided_type)) {
            return *provided;
        }
        using Builtin = vhdl::BuiltinTypeIdentity;
        switch (subtype.builtin_type) {
        case Builtin::std_standard_string: return SD::string;
        case Builtin::std_standard_bit_vector: return SD::bit_vector;
        case Builtin::std_standard_boolean_vector: return SD::boolean_vector;
        case Builtin::std_standard_integer_vector: return SD::integer_vector;
        case Builtin::std_standard_real_vector: return SD::real_vector;
        case Builtin::std_standard_time_vector: return SD::time_vector;
        default: return SD::none;
        }
    }

    // The type object of a subtype indication: its type mark, or an
    // anonymous subtype when it adds a constraint.
    [[nodiscard]] Object* subtype_object(
        const vhdl::SubtypeIndication& subtype, Object* const)
    {
        Object* mark = nullptr;
        if (subtype.type_mark.target.valid()) {
            if (const auto* const definition
                = hir_.find_type(subtype.type_mark.target)) {
                const auto* const declaration
                    = hir_.find_declaration(definition->declaration);
                mark = declaration != nullptr
                    ? type_of_declaration(*declaration)
                    : type_of_definition(*definition,
                          subtype.type_mark.spelling);
            }
        }
        if (mark == nullptr) {
            // A predefined type has no declaration in the design: the
            // STD.STANDARD row the mark denotes (mark_standard), else a
            // package type.
            mark = standard_type(mark_standard(subtype));
            // The declaration analysis stored on the written mark (12.3),
            // never a type found by the mark's spelling.
            if (mark == nullptr && subtype.written_type_mark
                && subtype.written_type_mark->selected) {
                if (const auto* const declaration = hir_.find_declaration(
                        *subtype.written_type_mark->selected)) {
                    mark = type_of_declaration(*declaration);
                }
            }
        }
        if (mark == nullptr || subtype.constraints.empty()
            || mark->type_data == nullptr) {
            return mark;
        }
        // A constraint on a real type bounds it with real literals.
        if (subtype.constraints.size() == 1U
            && mark->type_data->storage == Storage::real) {
            const auto real = real_bounds(subtype.constraints.front());
            if (!real || real == mark->type_data->real_range) {
                return mark;
            }
            auto* const constrained_real
                = make_object(vhpiSubtypeDeclK, "", nullptr);
            constrained_real->type_data
                = std::make_unique<TypeData>(*mark->type_data);
            auto& real_data = *constrained_real->type_data;
            real_data.parent = mark;
            real_data.base = mark->type_data->base;
            real_data.anonymous = true;
            real_data.real_range = real;
            constrained_real->name = mark->name;
            constrained_real->case_name = mark->case_name;
            constrained_real->full_name = mark->full_name;
            constrained_real->full_case_name = mark->full_case_name;
            return constrained_real;
        }
        // A constraint that repeats the type mark's adds nothing.
        if (subtype.constraints.size() == 1U
            && mark->type_data->storage != Storage::array) {
            const auto range = range_of(subtype.constraints.front(), mark);
            if (!range || range == mark->type_data->range) {
                return mark;
            }
        }
        // An anonymous constrained subtype.
        auto* const result = make_object(vhpiSubtypeDeclK, "", nullptr);
        result->type_data = std::make_unique<TypeData>(*mark->type_data);
        auto& data = *result->type_data;
        data.parent = mark;
        data.anonymous = true;
        data.resolved = data.resolved
            || !subtype.resolution_function.spelling.empty();
        data.base = mark->type_data->base;
        result->name = mark->name;
        result->case_name = mark->case_name;
        result->full_name = mark->full_name;
        result->full_case_name = mark->full_case_name;
        if (data.storage == Storage::array) {
            data.dimensions.clear();
            for (const auto& constraint : subtype.constraints) {
                if (const auto range = range_of(constraint)) {
                    data.dimensions.push_back(*range);
                }
            }
            data.unconstrained
                = data.dimensions.size() != std::max<std::size_t>(
                      data.dimension_count, 1U);
        } else if (const auto range
                   = range_of(subtype.constraints.front(), mark)) {
            data.range = range;
        }
        return result;
    }

    [[nodiscard]] std::vector<Object*> type_list(
        const vhpiOneToManyT relation, Object* const object)
    {
        std::vector<Object*> result;
        if (object == nullptr) {
            return result;
        }
        auto* const type = is_type(*object) ? object : object->type;
        if (type == nullptr || type->type_data == nullptr) {
            return result;
        }
        auto& data = *type->type_data;
        // The same list for every iteration, so handles compare equal.
        const auto kind = relation == vhpiRecordElems ? ListKind::record_elems
            : relation == vhpiEnumLiterals            ? ListKind::enum_literals
            : relation == vhpiConstraints             ? ListKind::constraints
                                                      : ListKind::unit_decls;
        if (kind == ListKind::record_elems) {
            return data.storage == Storage::record
                ? element_declarations(*type)
                : result;
        }
        auto& list = type->lists[kind];
        if (!list.empty()) {
            return list;
        }
        switch (relation) {
        case vhpiEnumLiterals:
            for (std::size_t position = 0U; position < data.literals.size();
                 ++position) {
                auto* const literal = make_object(
                    vhpiEnumLiteralK, data.literals[position], type);
                literal->position = static_cast<std::int64_t>(position);
                literal->type = type;
                list.push_back(literal);
            }
            break;
        case vhpiConstraints:
            for (std::size_t dimension = 0U; dimension < data.dimensions.size();
                 ++dimension) {
                list.push_back(range_object(data.dimensions[dimension],
                    dimension < data.index_types.size()
                        ? data.index_types[dimension]
                        : nullptr));
            }
            if (data.dimensions.empty() && data.range
                && data.storage != Storage::array) {
                list.push_back(range_object(*data.range, type));
            }
            if (data.real_range && data.storage == Storage::real) {
                list.push_back(float_range_object(*data.real_range));
            }
            break;
        case vhpiUnitDecls:
            for (const auto& unit : data.units) {
                auto* const declaration
                    = make_object(vhpiUnitDeclK, unit.name, type);
                declaration->position = unit.scale;
                declaration->type = type->type_data->base != nullptr
                    ? type->type_data->base
                    : type;
                list.push_back(declaration);
            }
            break;
        default:
            break;
        }
        return list;
    }

    // A range object; its class follows the type of the range's values
    // (IEEE 1076-2019 19.4.3).
    [[nodiscard]] Object* range_object(
        const Range& range, Object* const index_type = nullptr)
    {
        auto kind = vhpiIntRangeK;
        if (index_type != nullptr && index_type->type_data != nullptr) {
            switch (index_type->type_data->storage) {
            case Storage::enumeration:
            case Storage::logic9:
                kind = vhpiEnumRangeK;
                break;
            case Storage::physical:
                kind = vhpiPhysRangeK;
                break;
            case Storage::real:
                kind = vhpiFloatRangeK;
                break;
            default:
                break;
            }
        }
        auto* const object = make_object(kind, "", nullptr);
        object->type_data = std::make_unique<TypeData>();
        object->type_data->range = range;
        // The type whose values the bounds are (vhpiLeftExpr, vhpiRightExpr).
        object->type = index_type;
        return object;
    }

    // The type that holds the literals or units of a scalar (sub)type.
    [[nodiscard]] static const TypeData* scalar_source(const Object* type)
    {
        std::vector<const Object*> followed;
        while (type != nullptr) {
            if (type->type_data != nullptr
                && (!type->type_data->literals.empty()
                    || !type->type_data->units.empty())) {
                return type->type_data.get();
            }
            // A base/parent chain that returns to an object already visited
            // ends the walk.
            if (std::ranges::find(followed, type) != followed.end()) {
                return nullptr;
            }
            followed.push_back(type);
            type = type->type_data != nullptr
                ? (type->type_data->base != nullptr && type->type_data->base != type
                        ? type->type_data->base
                        : type->type_data->parent)
                : nullptr;
        }
        return nullptr;
    }

    // A bound of an enumeration, physical or floating point range as an
    // expression object (IEEE 1076-2019 19.4.3, Figure 7): an enumeration
    // literal, a physical literal written in the largest unit of its type
    // that holds it exactly, or a real literal.
    [[nodiscard]] Object* range_bound_object(
        const Object& range, const bool left)
    {
        if (range.type_data == nullptr) {
            return nullptr;
        }
        const auto& data = *range.type_data;
        if (range.kind == vhpiFloatRangeK && data.real_range) {
            const double value = left ? data.real_range->first
                                      : data.real_range->second;
            char text[40];
            std::snprintf(text, sizeof text, "%.17g", value);
            if (const auto found = real_bound_objects_.find(text);
                found != real_bound_objects_.end()) {
                return found->second;
            }
            auto* const object = make_object(vhpiRealLiteralK, text, nullptr);
            object->full_name = object->name;
            object->full_case_name = object->case_name;
            object->type = standard_type(support::StandardDeclaration::real);
            object->constant = PackedLogic4::from_aval_bval(
                64U, std::bit_cast<std::uint64_t>(value), 0U);
            real_bound_objects_.emplace(text, object);
            return object;
        }
        if (!data.range) {
            return nullptr;
        }
        const auto value = left ? data.range->left : data.range->right;
        const auto* const source = scalar_source(range.type);
        if (range.kind == vhpiEnumRangeK && source != nullptr && value >= 0
            && static_cast<std::size_t>(value) < source->literals.size()) {
            const auto key = std::pair { range.type, value };
            if (const auto found = enum_bound_objects_.find(key);
                found != enum_bound_objects_.end()) {
                return found->second;
            }
            auto* const object = make_object(vhpiEnumLiteralK,
                source->literals[static_cast<std::size_t>(value)], range.type);
            object->full_name = object->name;
            object->full_case_name = object->case_name;
            object->position = value;
            object->type = range.type;
            enum_bound_objects_.emplace(key, object);
            return object;
        }
        if (range.kind == vhpiPhysRangeK && source != nullptr
            && !source->units.empty()) {
            // The largest unit that divides the value (the primary unit
            // has scale 1, so one always does).
            const PhysicalUnit* chosen = nullptr;
            for (const auto& unit : source->units) {
                if (unit.scale > 0 && value % unit.scale == 0
                    && (chosen == nullptr || unit.scale > chosen->scale)) {
                    chosen = &unit;
                }
            }
            if (chosen == nullptr) {
                return nullptr;
            }
            const auto name
                = std::to_string(value / chosen->scale) + " " + lower(chosen->name);
            const auto key = std::pair { range.type, value };
            if (const auto found = phys_bound_objects_.find(key);
                found != phys_bound_objects_.end()) {
                return found->second;
            }
            auto* const object = make_object(vhpiPhysLiteralK, name, nullptr);
            object->full_name = object->name;
            object->full_case_name = object->case_name;
            object->type = range.type;
            object->position = chosen->scale;
            object->constant = PackedLogic4::from_aval_bval(
                64U, static_cast<std::uint64_t>(value), 0U);
            phys_bound_objects_.emplace(key, object);
            return object;
        }
        return nullptr;
    }

    // The range of a real type or subtype (IEEE 1076-2019 19.4.3).
    [[nodiscard]] Object* float_range_object(
        const std::pair<double, double>& bounds)
    {
        auto* const object = make_object(vhpiFloatRangeK, "", nullptr);
        object->type_data = std::make_unique<TypeData>();
        object->type_data->storage = Storage::real;
        object->type_data->real_range = bounds;
        return object;
    }

    // --- properties ------------------------------------------------------------------

    // A resolved subtype, or a composite whose every subelement subtype is
    // (IEEE 1076-2019 6.3, 19.4.3 vhpiIsResolvedP).
    [[nodiscard]] static bool type_resolved(const Object& type)
    {
        if (type.type_data == nullptr) {
            return false;
        }
        const auto& data = *type.type_data;
        if (data.resolved) {
            return true;
        }
        if (data.storage == Storage::array) {
            return data.element != nullptr && type_resolved(*data.element);
        }
        if (data.storage == Storage::record) {
            return !data.fields.empty()
                && std::ranges::all_of(data.fields, [](const Field& field) {
                       return field.type != nullptr
                           && type_resolved(*field.type);
                   });
        }
        return false;
    }

    // A component instantiation whose binding is the default binding
    // indication: no configuration specification or declaration names it
    // (IEEE 1076-2019 7.3.3, 19.4.2 vhpiIsDefaultP).
    [[nodiscard]] bool default_binding(const Object& instance) const
    {
        if (!instance.occurrence->source_instance) {
            return false;
        }
        const auto* const source = hir_.find_instance(*instance.occurrence->source_instance);
        if (source == nullptr || !source->component || source->configuration) {
            return false;
        }
        for (const auto* region = instance.parent; region != nullptr;
             region = region->parent) {
            if (region->unit == nullptr) {
                continue;
            }
            return !std::ranges::any_of(region->unit->component_configurations,
                [&](const vhdl::ComponentConfiguration& specification) {
                    return specification_applies(specification, *source);
                });
        }
        return true;
    }

    // The classes derived from decl (IEEE 1076-2019 19.4, Figure 9).
    [[nodiscard]] static bool is_declaration_class(
        const Object& object) noexcept
    {
        switch (object.kind) {
        case vhpiAliasDeclK:
        case vhpiAttrDeclK:
        case vhpiCompDeclK:
        case vhpiConstDeclK:
        case vhpiConstParamDeclK:
        case vhpiElemDeclK:
        case vhpiEnumLiteralK:
        case vhpiCharLiteralK:
        case vhpiFileDeclK:
        case vhpiFileParamDeclK:
        case vhpiFuncDeclK:
        case vhpiGenericDeclK:
        case vhpiGroupDeclK:
        case vhpiGroupTempDeclK:
        case vhpiLibraryDeclK:
        case vhpiPortDeclK:
        case vhpiProcDeclK:
        case vhpiSigDeclK:
        case vhpiSigParamDeclK:
        case vhpiSubpBodyK:
        case vhpiUnitDeclK:
        case vhpiVarDeclK:
        case vhpiVarParamDeclK:
        case vhpiProtectedTypeBodyK:
            return true;
        default:
            return object.type_data != nullptr && !is_range(object);
        }
    }

    // The parameter of a for generate or for loop is a constant the
    // statement declares implicitly (IEEE 1076-2019 11.8, 10.10).
    [[nodiscard]] static bool implicit_parameter(const Object& object)
    {
        if (object.parent == nullptr
            || (object.parent->kind != vhpiForGenerateK
                && object.parent->kind != vhpiForLoopK)) {
            return false;
        }
        return object.parent->parameter_child == &object;
    }

    // The classes derived from objDecl (IEEE 1076-2019 19.4.3, Figure 13).
    [[nodiscard]] static bool is_object_declaration(
        const Object& object) noexcept
    {
        switch (object.kind) {
        case vhpiConstDeclK:
        case vhpiConstParamDeclK:
        case vhpiFileDeclK:
        case vhpiFileParamDeclK:
        case vhpiGenericDeclK:
        case vhpiPortDeclK:
        case vhpiSigDeclK:
        case vhpiSigParamDeclK:
        case vhpiVarDeclK:
        case vhpiVarParamDeclK:
            return true;
        default:
            return false;
        }
    }

    // Subprogram parameters and locals and for-loop parameters are
    // dynamically elaborated; process declarations are not (IEEE 1076-2019
    // 14.6, 14.5.5).
    [[nodiscard]] static bool declared_at_run_time(const Object& object) noexcept
    {
        if (object.activation != nullptr) {
            return true;
        }
        if (object.parent == nullptr) {
            return false;
        }
        switch (object.parent->kind) {
        case vhpiSubpBodyK:
        case vhpiFuncDeclK:
        case vhpiProcDeclK:
        case vhpiForLoopK:
            return true;
        default:
            return false;
        }
    }

    // The open mode of a file object (IEEE 1076-2019 5.5.2, 19.4.3): the
    // one its declaration names, else the one its mode gives, else
    // READ_MODE; a file parameter has the in or out mode of its interface.
    [[nodiscard]] vhpiIntT open_mode(const Object& object) const
    {
        const auto& declaration = *object.declaration;
        if (declaration.file_open_kind) {
            if (const auto* const kind
                = hir_expression(*declaration.file_open_kind)) {
                const auto text = lower(kind->text);
                if (text.ends_with("write_mode")) {
                    return vhpiWriteOpen;
                }
                if (text.ends_with("append_mode")) {
                    return vhpiAppendOpen;
                }
                if (text.ends_with("read_mode")) {
                    return vhpiReadOpen;
                }
            }
        }
        const bool parameter = object.kind == vhpiFileParamDeclK;
        if (declaration.direction == vhdl::Direction::output) {
            return parameter ? vhpiOutOpen : vhpiWriteOpen;
        }
        return parameter ? vhpiInOpen : vhpiReadOpen;
    }

    struct PredefinedAttribute {
        std::string_view designator;
        vhpiAttrKindT kind;
        vhpiPredefAttrT attribute;
    };

    // The predefined attribute an attribute name denotes and its kind
    // (IEEE 1076-2019 16.2, 19.8 Figure 24); none for 'SUBTYPE, 'ELEMENT
    // and the others vhpiPredefAttrT does not list.
    [[nodiscard]] static const PredefinedAttribute* predefined_attribute(
        const std::string_view designator)
    {
        static constexpr std::array<PredefinedAttribute, 31> table { {
            { "active", vhpiValueAK, vhpiActivePA },
            { "ascending", vhpiValueAK, vhpiAscendingPA },
            { "base", vhpiTypeAK, vhpiBasePA },
            { "delayed", vhpiSignalAK, vhpiDelayedPA },
            { "driving", vhpiValueAK, vhpiDrivingPA },
            { "driving_value", vhpiValueAK, vhpiDriving_valuePA },
            { "event", vhpiValueAK, vhpiEventPA },
            { "high", vhpiValueAK, vhpiHighPA },
            { "image", vhpiFunctionAK, vhpiImagePA },
            { "instance_name", vhpiValueAK, vhpiInstance_namePA },
            { "last_active", vhpiValueAK, vhpiLast_activePA },
            { "last_event", vhpiValueAK, vhpiLast_eventPA },
            { "last_value", vhpiValueAK, vhpiLast_valuePA },
            { "left", vhpiValueAK, vhpiLeftPA },
            { "leftof", vhpiFunctionAK, vhpiLeftofPA },
            { "length", vhpiValueAK, vhpiLengthPA },
            { "low", vhpiValueAK, vhpiLowPA },
            { "path_name", vhpiValueAK, vhpiPath_namePA },
            { "pos", vhpiFunctionAK, vhpiPosPA },
            { "pred", vhpiFunctionAK, vhpiPredPA },
            { "quiet", vhpiSignalAK, vhpiQuietPA },
            { "range", vhpiRangeAK, vhpiRangePA },
            { "reverse_range", vhpiRangeAK, vhpiReverse_rangePA },
            { "right", vhpiValueAK, vhpiRightPA },
            { "rightof", vhpiFunctionAK, vhpiRightofPA },
            { "simple_name", vhpiValueAK, vhpiSimple_namePA },
            { "stable", vhpiSignalAK, vhpiStablePA },
            { "succ", vhpiFunctionAK, vhpiSuccPA },
            { "transaction", vhpiSignalAK, vhpiTransactionPA },
            { "val", vhpiFunctionAK, vhpiValPA },
            { "value", vhpiFunctionAK, vhpiValuePA },
        } };
        const auto found = std::ranges::find(
            table, designator, &PredefinedAttribute::designator);
        return found == table.end() ? nullptr : &*found;
    }

    [[nodiscard]] static const PredefinedAttribute* predefined_attribute(
        const vhdl::Expression& expression)
    {
        const auto lowered = lower(std::string_view { expression.text }.substr(
            expression.text.starts_with('\'') ? 1U : 0U));
        return predefined_attribute(std::string_view { lowered });
    }

    [[nodiscard]] vhpiIntT get(const vhpiIntPropertyT property,
        const vhpiHandleT handle)
    {
        if (property == vhpiPhaseP) {
            return phase_;
        }
        // Each call returns a new nonzero identification number for a
        // saved data set (IEEE 1076-2019 23.27).
        if (property == vhpiIdP) {
            issued_ids_.insert(++last_id_);
            return last_id_;
        }
        auto* const base = handle_of(handle);
        if (base == nullptr) {
            error(vhpiError, "missing handle");
            return vhpiUndefined;
        }
        if (base->tag == HandleTag::callback) {
            const auto& callback = static_cast<Callback&>(*base);
            if (property == vhpiStateP) {
                return callback.state;
            }
            if (property == vhpiKindP) {
                return vhpiCallbackK;
            }
            if (property == vhpiReasonP) {
                return callback.data.reason;
            }
            error(vhpiError, "unsupported callback property");
            return vhpiUndefined;
        }
        if (base->tag == HandleTag::iterator) {
            if (property == vhpiKindP) {
                return vhpiIteratorK;
            }
            // The association the iterator scans (IEEE 1076-2019 19.16).
            if (property == vhpiIteratorTypeP) {
                return static_cast<vhpiIntT>(
                    static_cast<Iterator&>(*base).relation);
            }
            error(vhpiError, "unsupported iterator property");
            return vhpiUndefined;
        }
        if (base->tag == HandleTag::foreign) {
            if (property == vhpiKindP) {
                return vhpiForeignfK;
            }
            // Whether it is a foreign architecture, function, procedure or
            // application (IEEE 1076-2019 19.17).
            if (property == vhpiForeignKindP) {
                return static_cast<vhpiIntT>(
                    static_cast<ForeignModel&>(*base).data.kind);
            }
            error(vhpiError, "unsupported foreign model property");
            return vhpiUndefined;
        }
        if (base->tag != HandleTag::object) {
            error(vhpiError, "invalid handle");
            return vhpiUndefined;
        }
        auto& object = static_cast<Object&>(*base);
        // vhpiLevelP and vhpiIsInvalidP are deprecated Annex B constants
        // that no clause defines, so reading either is an error on every
        // object (B.1).
        if (property == DEPRECATED_vhpiIsInvalidP
            || property == DEPRECATED_vhpiLevelP) {
            error(vhpiError,
                "the deprecated property has no definition in IEEE 1076-2019");
            return vhpiUndefined;
        }
        if (object.entity_designator) {
            // The properties the model gives an entity designator.
            if (property == vhpiEntityClassP) {
                if (const auto value = entity_class_value(object.entity_class_text)) {
                    return *value;
                }
            }
            error(vhpiError, "an entity designator has only vhpiEntityClassP");
            return vhpiUndefined;
        }
        if (object.stack_frame) {
            // Annex B gives class stackFrame no class kind and the model
            // gives it the one property.
            if (property != vhpiFrameLevelP) {
                error(vhpiError,
                    "a stack frame has only the vhpiFrameLevelP property");
                return vhpiUndefined;
            }
            if (!frame_alive(object)) {
                error(vhpiError, "the stack frame no longer exists");
                return vhpiUndefined;
            }
            return static_cast<vhpiIntT>(object.frame_level);
        }
        auto* const type = is_type(object) ? &object : object.type;
        // The process and drivers vhpi_create made (IEEE 1076-2019 23.6).
        if (object.foreign_process || object.created_driver) {
            switch (property) {
            case vhpiIsForeignP:
                return 1;
            case vhpiIsPassiveP:
            case vhpiIsPostponedP:
                if (object.foreign_process) {
                    return 0;
                }
                break;
            case vhpiAccessP:
                if (object.created_driver) {
                    return vhpiRead | vhpiWrite | vhpiConnectivity;
                }
                break;
            default:
                break;
            }
        }
        switch (property) {
        case vhpiKindP:
            return object.kind;
        case vhpiCapabilitiesP:
            // Only the capability sets that are fully provided (17.3).
            return vhpiProvidesHierarchy | vhpiProvidesStaticAccess
                | vhpiProvidesConnectivity | vhpiProvidesPostAnalysis
                | vhpiProvidesForeignModel | vhpiProvidesAdvancedForeignModel;
        // No part of a foreign program's state is saved or restored for it:
        // its handles, callbacks and private data go through vhpi_put_data
        // and vhpi_get_data (IEEE 1076-2019 20.7, 20.8).
        case vhpiAutomaticRestoreP:
            return 0;
        case vhpiArgcP:
            return static_cast<vhpiIntT>(arguments_.size());
        case vhpiLineNoP:
            if (const auto location = source_location(object)) {
                return static_cast<vhpiIntT>(location->line);
            }
            return vhpiUndefined;
        // The characters before the object on its line: 0 at the start of
        // a line (IEEE 1076-2019 19.6, 19.11 LineOffset; source columns count
        // from 1).
        case vhpiLineOffsetP:
            if (const auto location = source_location(object);
                location && location->column != 0U) {
                return static_cast<vhpiIntT>(location->column - 1U);
            }
            return vhpiUndefined;
        case vhpiIsUpP:
        case vhpiLeftBoundP:
        case vhpiRightBoundP:
            // The range of a constraint, of a scalar type, or of the first
            // index of a constrained array (IEEE 1076-2019 19.4.3); the
            // other dimensions are the ranges of vhpiConstraints.
            if (const auto* const range = range_for(object)) {
                if (property == vhpiIsUpP) {
                    return range->descending ? 0 : 1;
                }
                return static_cast<vhpiIntT>(
                    property == vhpiLeftBoundP ? range->left : range->right);
            }
            break;
        case vhpiStaticnessP:
            if (const auto value = expression_staticness(object)) {
                return *value;
            }
            break;
        case vhpiNumLiteralsP:
            if (type != nullptr && type->type_data
                && (type->type_data->storage == Storage::enumeration
                    || type->type_data->storage == Storage::logic9)) {
                return static_cast<vhpiIntT>(type->type_data->literals.size());
            }
            break;
        case vhpiSigKindP: {
            // A guarded signal is a bus or a register (IEEE 1076-2019 6.4.2.3).
            const auto* const declaration = object.aliased != nullptr
                ? object.aliased->declaration
                : object.declaration;
            if (declaration != nullptr
                && (declaration->form == vhdl::DeclarationForm::signal
                    || declaration->form == vhdl::DeclarationForm::port)) {
                return declaration->guarded_kind == 1U ? vhpiBus
                    : declaration->guarded_kind == 2U  ? vhpiRegister
                                                       : vhpiNormal;
            }
            break;
        }
        case vhpiAccessP:
            // An ordinary process driver can be read and navigated, not
            // written: only vhpi_create'd drivers take vhpiWrite (IEEE
            // 1076-2019 22.6).
            if (object.kind == vhpiDriverK) {
                return vhpiRead | vhpiConnectivity;
            }
            break;
        case vhpiIsBasicP:
            if (is_signal_object(object)) {
                const auto storage = type->type_data->storage;
                return storage != Storage::array && storage != Storage::record
                    ? 1
                    : 0;
            }
            break;
        case vhpiIsForcedP:
            if (object.signal && object.kind != vhpiDriverK) {
                return simulation_.signal_is_forced(*object.signal) ? 1 : 0;
            }
            break;
        case vhpiSizeP:
            if (type != nullptr && type->type_data) {
                return static_cast<vhpiIntT>(element_count(*type));
            }
            if (is_range(object) && object.type_data->range) {
                return static_cast<vhpiIntT>(object.type_data->range->length());
            }
            break;
        case vhpiIsScalarP:
            if (type != nullptr && type->type_data) {
                const auto storage = type->type_data->storage;
                return storage != Storage::array && storage != Storage::record
                        && storage != Storage::other
                    ? 1
                    : 0;
            }
            break;
        case vhpiIsCompositeP:
            if (type != nullptr && type->type_data) {
                const auto storage = type->type_data->storage;
                return storage == Storage::array || storage == Storage::record
                    ? 1
                    : 0;
            }
            break;
        case vhpiIsUnconstrainedP:
            // An entity class entry with a box (Figure 12).
            if (object.kind == vhpiEntityClassEntryK) {
                return object.entry_unconstrained ? 1 : 0;
            }
            if (type != nullptr && type->type_data) {
                return type->type_data->unconstrained ? 1 : 0;
            }
            break;
        case vhpiNumDimensionsP:
            if (type != nullptr && type->type_data) {
                return static_cast<vhpiIntT>(std::max(
                    type->type_data->dimension_count,
                    type->type_data->dimensions.size()));
            }
            break;
        case vhpiNumFieldsP:
            if (type != nullptr && type->type_data) {
                const auto* const record = type->type_data->base;
                return static_cast<vhpiIntT>(record != nullptr
                        ? record->type_data->fields.size()
                        : type->type_data->fields.size());
            }
            break;
        case vhpiPositionP:
            return static_cast<vhpiIntT>(object.position);
        case vhpiBaseIndexP:
            // The element's offset from the left of its prefix, the
            // indexes taken in row-major order (IEEE 1076-2019 19.5.3).
            if (object.kind == vhpiIndexedNameK) {
                return static_cast<vhpiIntT>(object.position);
            }
            break;
        case vhpiModeP:
            // The formals of a predefined function are of mode in (16.3).
            if (object.parent != nullptr && object.parent->predefined_subprogram
                && (object.kind == vhpiConstParamDeclK
                    || object.kind == vhpiSigParamDeclK)) {
                return vhpiInMode;
            }
            if (object.declaration != nullptr) {
                switch (object.declaration->direction) {
                case vhdl::Direction::input:
                    return vhpiInMode;
                case vhdl::Direction::output:
                    return vhpiOutMode;
                case vhdl::Direction::inout:
                    return vhpiInoutMode;
                case vhdl::Direction::buffer:
                    return vhpiBufferMode;
                default:
                    break;
                }
            }
            break;
        case vhpiIsLocalP:
            return 0;
        case vhpiIsSeqStmtP:
            if (object.is_stmt) {
                return object.sequential ? 1 : 0;
            }
            if (is_region(object) && object.kind != vhpiRootInstK
                && object.kind != vhpiPackInstK) {
                return 0;
            }
            break;
        case vhpiIsPostponedP:
            // A process or a concurrent statement (IEEE 1076-2019 11.3).
            if (object.process != nullptr) {
                return object.process->postponed ? 1 : 0;
            }
            if (object.is_stmt && !object.sequential
                && object.statement != nullptr) {
                return object.statement->postponed ? 1 : 0;
            }
            break;
        case vhpiIsPassiveP:
            if (object.is_stmt && !object.sequential) {
                return passive(object);
            }
            break;
        case vhpiIsForeignP:
            // An architecture decorated with the 'FOREIGN attribute in a
            // form 20.2.4 allows, and an instance of one.
            if (object.kind == vhpiArchBodyK
                || (is_region(object) && object.generate == nullptr
                    && object.kind != vhpiPackInstK)) {
                return foreign_binding(object.unit) != nullptr ? 1 : 0;
            }
            // A subprogram body is foreign when a FOREIGN attribute
            // specification in its declarative region names the body or its
            // declaration (IEEE 1076-2019 20.4.2; the HIR keeps the flag in
            // the callable profile).
            if (object.kind == vhpiSubpBodyK) {
                const auto foreign_of = [](const vhdl::Declaration* const d) {
                    return d != nullptr && d->callable && d->callable->foreign;
                };
                return foreign_of(object.body_declaration)
                        || foreign_of(object.declaration)
                    ? 1
                    : 0;
            }
            if (object.process != nullptr || object.kind == vhpiDriverK
                || object.equivalent) {
                return 0;
            }
            break;
        case vhpiIsPureP:
            if (object.predefined_subprogram) {
                return object.predefined_impure ? 0 : 1;
            }
            if (object.kind == vhpiFuncDeclK && object.declaration != nullptr
                && object.declaration->callable) {
                return object.declaration->callable->pure ? 1 : 0;
            }
            break;
        case vhpiIsBuiltInP:
            // A predefined operator, not a function a package or the design
            // declares (IEEE 1076-2019 19.10, Figure 35).
            if (object.kind == vhpiFuncCallK && object.expression != nullptr) {
                const auto kind = object.expression->kind;
                return (kind == vhdl::ExpressionKind::unary
                           || kind == vhdl::ExpressionKind::binary)
                        && callee_of(*object.expression) == nullptr
                    ? 1
                    : 0;
            }
            if (object.kind == vhpiSeqProcCallStmtK
                || object.kind == vhpiConcProcCallStmtK) {
                return 0;
            }
            break;
        case vhpiIsTransportP:
            if (is_signal_assignment(object)) {
                const auto& assignment = assignment_of(*object.statement);
                return assignment.delay_mechanism
                        && *assignment.delay_mechanism
                            == vhdl::DelayMechanism::transport
                    ? 1
                    : 0;
            }
            break;
        case vhpiIsUnaffectedP:
            if (object.kind == vhpiWaveformElemK && object.statement != nullptr) {
                return object.statement->unaffected ? 1 : 0;
            }
            break;
        case vhpiIsGuardedP:
            if (is_signal_assignment(object)) {
                const auto& assignment = assignment_of(*object.statement);
                return object.statement->guarded_assignment
                        || assignment.guarded_assignment
                    ? 1
                    : 0;
            }
            // A guarded block declares the implicit signal GUARD (IEEE
            // 1076-2019 11.2).
            if (object.kind == vhpiBlockStmtK) {
                return simulation_.find_signal(object.path + ".guard") ? 1 : 0;
            }
            break;
        case vhpiGenerateIndexP:
            if (object.generate_index) {
                return static_cast<vhpiIntT>(*object.generate_index);
            }
            break;
        case vhpiIsOperatorP:
            if (object.kind == vhpiFuncCallK && object.expression != nullptr) {
                return object.expression->kind != vhdl::ExpressionKind::call
                        || object.expression->operator_symbol_call
                    ? 1
                    : 0;
            }
            break;
        case vhpiNumParamsP:
            if (object.kind == vhpiFuncDeclK || object.kind == vhpiProcDeclK) {
                return static_cast<vhpiIntT>(parameter_declarations(object).size());
            }
            if (object.kind == vhpiFuncCallK || object.kind == vhpiSeqProcCallStmtK
                || object.kind == vhpiConcProcCallStmtK) {
                // A call of a foreign subprogram lists its formals.
                const auto count = object.expression == nullptr
                        && object.statement == nullptr
                    ? object.lists[ListKind::param_decls].size()
                    : parameter_associations(object).size();
                return static_cast<vhpiIntT>(count);
            }
            break;
        case vhpiIsNamedP:
            if (object.kind == vhpiAssocElemK || object.kind == vhpiElemAssocK) {
                return object.named ? 1 : 0;
            }
            break;
        case vhpiIsOpenP:
            if (object.kind == vhpiCompConfigK
                && object.component_config != nullptr) {
                return object.component_config->binding.kind
                        == vhdl::BindingKind::open
                    ? 1
                    : 0;
            }
            if (object.kind == vhpiAssocElemK) {
                return object.port_association != nullptr
                        && port_connection(object).open
                    ? 1
                    : 0;
            }
            break;
        case vhpiNumMembersP:
            if (is_collection(object)) {
                return static_cast<vhpiIntT>(
                    object.lists[ListKind::members].size());
            }
            break;
        case vhpiBeginLineNoP:
        case vhpiEndLineNoP:
            // A process, and the process equivalent to a concurrent
            // statement (Figure 38), and a subprogram body (Figure 34).
            if (object.kind == vhpiProcessStmtK || object.kind == vhpiSubpBodyK) {
                if (const auto line
                    = span_line(object.source, property == vhpiEndLineNoP)) {
                    return *line;
                }
                return vhpiUndefined;
            }
            break;
        case vhpiIsSharedP:
            if (object.kind == vhpiVarDeclK && object.declaration != nullptr) {
                return object.declaration->shared ? 1 : 0;
            }
            break;
        case vhpiIsProtectedTypeP:
            if (object.kind == vhpiVarDeclK) {
                return protected_variable(object) ? 1 : 0;
            }
            break;
        case vhpiIntValP:
            if (object.kind == vhpiIntLiteralK) {
                vhpiValueT value { };
                value.format = vhpiIntVal;
                return read_value(object, value) == 0 ? value.value.intg
                                                       : vhpiUndefined;
            }
            break;
        case vhpiIsNullP:
            if (object.kind == vhpiTransactionK) {
                return object.transaction_null ? 1 : 0;
            }
            if (is_range(object) && object.type_data
                && object.type_data->range) {
                return object.type_data->range->length() == 0 ? 1 : 0;
            }
            break;
        case vhpiIsDiscreteP:
            if (object.kind == vhpiIntRangeK || object.kind == vhpiEnumRangeK) {
                return 1;
            }
            if (type != nullptr && type->type_data) {
                const auto storage = type->type_data->storage;
                return storage == Storage::integer
                        || storage == Storage::enumeration
                        || storage == Storage::logic9
                    ? 1
                    : 0;
            }
            break;
        case vhpiVHDLversionP:
            // The revision of the standard the tool implements.
            if (object.kind == vhpiToolK) {
                return vhdl_version;
            }
            break;
        case vhpiIsPLIP:
            // The simulator arguments all go to the VHPI programs; the tool
            // consumes none of them.
            if (object.kind == vhpiArgvK) {
                return 1;
            }
            break;
        case vhpiIsResolvedP:
            if (object.kind == vhpiSubtypeDeclK && object.type_data != nullptr) {
                return type_resolved(object) ? 1 : 0;
            }
            if (object.kind == vhpiSigParamDeclK) {
                const auto* const subtype = object.declaration != nullptr
                        && object.declaration->subtype
                    ? &*object.declaration->subtype
                    : nullptr;
                return (subtype != nullptr
                           && !subtype->resolution_function.spelling.empty())
                        || (type != nullptr && type_resolved(*type))
                    ? 1
                    : 0;
            }
            break;
        case vhpiCompInstKindP:
            if (const auto* const source = instantiation_of(object)) {
                return source->component    ? vhpiComp
                    : source->configuration ? vhpiConfig
                                            : vhpiDirect;
            }
            break;
        case vhpiIsDefaultP:
            // A component configuration with no binding indication of its
            // own takes the default one (7.3.3, Figure 3).
            if (object.kind == vhpiCompConfigK
                && object.component_config != nullptr) {
                const auto& binding = object.component_config->binding;
                return binding.kind == vhdl::BindingKind::entity
                        && binding.entity.text().empty()
                    ? 1
                    : 0;
            }
            if (object.kind == vhpiCompInstStmtK
                && object.occurrence != nullptr) {
                return default_binding(object) ? 1 : 0;
            }
            break;
        case vhpiIsDeferredP:
            if (object.kind == vhpiConstDeclK && object.declaration != nullptr) {
                return object.declaration->deferred ? 1 : 0;
            }
            break;
        case vhpiIsImplicitDeclP:
            if (is_declaration_class(object)) {
                return implicit_parameter(object) ? 1 : 0;
            }
            break;
        case vhpiIsAnonymousP:
            if (is_type(object) && !is_range(object)) {
                return object.type_data->anonymous ? 1 : 0;
            }
            break;
        case vhpiIsVitalP:
            // The VITAL attributes are not interpreted.
            if (object.kind == vhpiGenericDeclK) {
                return 0;
            }
            break;
        case vhpiIsUninstantiatedP:
            // Every object of the elaborated design is instantiated.
            return 0;
        case vhpiIsDynamicP:
            if (is_object_declaration(object)) {
                return declared_at_run_time(object) ? 1 : 0;
            }
            break;
        case vhpiNumPortsP:
        case vhpiNumGensP:
            if (object.kind == vhpiRootInstK
                || object.kind == vhpiCompInstStmtK
                || object.kind == vhpiBlockStmtK
                || object.kind == vhpiCompDeclK) {
                const auto relation = property == vhpiNumPortsP
                    ? vhpiPortDecls
                    : vhpiGenericDecls;
                return static_cast<vhpiIntT>(list(relation, &object).size());
            }
            break;
        case vhpiOpenModeP:
            if ((object.kind == vhpiFileDeclK
                    || object.kind == vhpiFileParamDeclK)
                && object.declaration != nullptr) {
                return open_mode(object);
            }
            break;
        case vhpiEntityClassP:
            // The entity class of an attribute specification (IEEE
            // 1076-2019 7.2, 23.10; the vhpiEntityClassT constants).
            if (object.kind == vhpiAttrSpecK && object.declaration != nullptr
                && object.declaration->attribute) {
                if (const auto value = entity_class_value(
                        object.declaration->attribute->entity_class)) {
                    return *value;
                }
            }
            // An entity class entry of a group template (Figure 12).
            if (object.kind == vhpiEntityClassEntryK) {
                if (const auto value = entity_class_value(object.entity_class_text)) {
                    return *value;
                }
            }
            break;
        case vhpiAttrKindP:
        case vhpiPredefAttrP:
            if (!object.implicit_attribute.empty()) {
                if (const auto* const attribute
                    = predefined_attribute(object.implicit_attribute)) {
                    return static_cast<vhpiIntT>(property == vhpiAttrKindP
                            ? static_cast<int>(attribute->kind)
                            : static_cast<int>(attribute->attribute));
                }
            }
            if ((object.kind == vhpiSimpAttrNameK
                    || object.kind == vhpiParamAttrNameK)
                && object.expression != nullptr) {
                if (const auto* const attribute
                    = predefined_attribute(*object.expression)) {
                    return static_cast<vhpiIntT>(property == vhpiAttrKindP
                            ? static_cast<int>(attribute->kind)
                            : static_cast<int>(attribute->attribute));
                }
            }
            break;
        default:
            break;
        }
        error(vhpiError, "unsupported property " + std::to_string(property)
                + " of " + object.full_name);
        return vhpiUndefined;
    }

    [[nodiscard]] static bool is_range(const Object& object) noexcept
    {
        return object.kind == vhpiIntRangeK || object.kind == vhpiEnumRangeK
            || object.kind == vhpiPhysRangeK || object.kind == vhpiFloatRangeK;
    }

    // The range a bound property reads: a range object's, a scalar type's,
    // or the first index range of an array object's type.
    [[nodiscard]] static const Range* range_for(const Object& object) noexcept
    {
        if (object.type_data != nullptr && object.type_data->range) {
            return &*object.type_data->range;
        }
        const auto* const type = object.type_data != nullptr
            ? &object
            : object.type;
        if (type != nullptr && type->type_data != nullptr
            && !type->type_data->dimensions.empty()) {
            return &type->type_data->dimensions.front();
        }
        return nullptr;
    }

    // The staticness of an expression or range (IEEE 1076-2019 9.4; the
    // property belongs to the expr and range classes, 19.13, 19.16): a
    // range or literal of the elaborated design is locally static, and a
    // name has the staticness of the object it denotes as a primary: a
    // constant of a locally static value is locally static, another
    // constant or a generic globally static, a signal or variable dynamic.
    // A declaration is not an expression and has no staticness.
    [[nodiscard]] static std::optional<vhpiIntT> staticness(
        const Object& object)
    {
        if (is_range(object) || object.kind == vhpiEnumLiteralK) {
            return vhpiLocallyStatic;
        }
        switch (object.kind) {
        case vhpiIndexedNameK:
        case vhpiSelectedNameK:
        case vhpiSliceNameK:
            return object.parent != nullptr ? primary_staticness(*object.parent)
                                            : std::nullopt;
        default:
            return std::nullopt;
        }
    }

    [[nodiscard]] static std::optional<vhpiIntT> primary_staticness(
        const Object& object)
    {
        switch (object.kind) {
        case vhpiConstDeclK:
            return object.constant ? vhpiLocallyStatic : vhpiGloballyStatic;
        case vhpiGenericDeclK:
            return vhpiGloballyStatic;
        case vhpiSigDeclK:
        case vhpiPortDeclK:
        case vhpiVarDeclK:
            return vhpiDynamic;
        case vhpiIndexedNameK:
        case vhpiSelectedNameK:
        case vhpiSliceNameK:
            return object.parent != nullptr ? primary_staticness(*object.parent)
                                            : std::nullopt;
        case vhpiAliasDeclK:
            return object.aliased != nullptr
                ? primary_staticness(*object.aliased)
                : std::nullopt;
        default:
            return std::nullopt;
        }
    }

    // The number of scalar subelements: one for a scalar, the product of
    // the index ranges for an array (IEEE 1076-2019 19.4.3 vhpiSizeP).
    [[nodiscard]] static std::int64_t element_count(const Object& type)
    {
        const auto& data = *type.type_data;
        switch (data.storage) {
        case Storage::array: {
            std::int64_t count = data.dimensions.empty() ? 0 : 1;
            for (const auto& range : data.dimensions) {
                count *= range.length();
            }
            if (data.element != nullptr && data.element->type_data) {
                count *= element_count(*data.element);
            }
            return count;
        }
        case Storage::record: {
            std::int64_t count = 0;
            for (const auto& field : data.fields) {
                if (field.type != nullptr && field.type->type_data) {
                    count += element_count(*field.type);
                }
            }
            return count;
        }
        case Storage::other:
            return data.range ? data.range->length() : 1;
        default:
            return 1;
        }
    }

    [[nodiscard]] const vhpiCharT* get_str(const vhpiStrPropertyT property,
        const vhpiHandleT handle)
    {
        // The save/restart location exists during the save and restart
        // phases only (IEEE 1076-2019 19.14).
        if (property == vhpiSaveRestartLocationP) {
            if (phase_ != vhpiSavePhase && phase_ != vhpiRestartPhase) {
                error(vhpiError, "vhpiSaveRestartLocationP is available only "
                                 "during the save and restart phases");
                return nullptr;
            }
            strings_.push_back(save_location_);
            return reinterpret_cast<const vhpiCharT*>(
                strings_.back().c_str());
        }
        auto* const base = handle_of(handle);
        if (base == nullptr || base->tag != HandleTag::object) {
            error(vhpiError, "missing object handle");
            return nullptr;
        }
        auto& object = static_cast<Object&>(*base);
        if (registration_restricted(object)) {
            return nullptr;
        }
        const std::string* text = nullptr;
        std::string scratch;
        // The names of a derefObj are errors in the design hierarchy
        // information model; in the library information model its Name is
        // that of the access value followed by `.all` (IEEE 1076-2019
        // 19.4.3, the names of derefObj).
        if (object.kind == vhpiDerefObjK
            && (property == vhpiNameP || property == vhpiCaseNameP
                || property == vhpiFullNameP || property == vhpiFullCaseNameP
                || property == vhpiDefNameP)) {
            const auto* const prefix = object.parent;
            if (prefix == nullptr || !in_library_model(*prefix)
                || property == vhpiDefNameP) {
                error(vhpiError,
                    "the names of a derefObj are errors in the design "
                    "hierarchy model");
                return nullptr;
            }
            scratch = (property == vhpiCaseNameP ? prefix->case_name
                              : property == vhpiFullNameP
                          ? prefix->full_name
                          : property == vhpiFullCaseNameP
                          ? prefix->full_case_name
                          : prefix->name)
                + ".all";
            strings_.push_back(std::move(scratch));
            return reinterpret_cast<const vhpiCharT*>(
                strings_.back().c_str());
        }
        switch (property) {
        case vhpiNameP:
            text = &object.name;
            break;
        case vhpiCaseNameP:
            text = &object.case_name;
            break;
        case vhpiFullNameP:
            text = &object.full_name;
            break;
        case vhpiFullCaseNameP:
            text = &object.full_case_name;
            break;
        case vhpiLabelNameP:
            if (object.kind == vhpiCompInstStmtK
                || object.kind == vhpiBlockStmtK
                || object.kind == vhpiForGenerateK
                || object.kind == vhpiIfGenerateK) {
                if (object.generate_statement != nullptr) {
                    scratch = object.generate_statement->label;
                } else if (object.generate != nullptr) {
                    scratch = object.generate->label;
                } else {
                    text = &object.case_name;
                }
            } else if (object.is_stmt) {
                // The explicit label; an unlabeled statement has none.
                text = &object.label_name;
            }
            break;
        case vhpiLoopLabelNameP:
            if (object.kind == vhpiExitStmtK || object.kind == vhpiNextStmtK) {
                scratch = loop_label_of(object);
                break;
            }
            error(vhpiError, "vhpiLoopLabelNameP needs an exit or next statement");
            return nullptr;
        case vhpiKindStrP:
            scratch = kind_name(object.kind);
            break;
        case vhpiFileNameP:
            if (const auto location = source_location(object)) {
                scratch = location->file;
                break;
            }
            return nullptr;
        case vhpiLogicalNameP:
            // The file logical name of a file declaration (IEEE 1076-2019
            // 6.4.2.5, 19.4.3 Figure 10). The name is an expression the
            // elaboration evaluates; the runtime keeps no handle from a
            // declaration to its open file here, so the value is the literal
            // of the declaration or the string value of the constant or
            // generic it names, and any other name reads as the empty string
            // (no error).
            if (object.kind != vhpiFileDeclK
                && object.kind != vhpiFileParamDeclK) {
                error(vhpiError, "vhpiLogicalNameP needs a file declaration");
                return nullptr;
            }
            if (object.declaration != nullptr
                && object.declaration->initializer) {
                if (const auto* const name
                    = hir_expression(*object.declaration->initializer);
                    name != nullptr && name->decoded_string) {
                    scratch = *name->decoded_string;
                } else if (name != nullptr && object.parent != nullptr) {
                    if (auto* const named = expression_object(
                            *object.parent, *object.declaration->initializer)) {
                        std::string buffer(4096U, '\0');
                        vhpiValueT value { };
                        value.format = vhpiStrVal;
                        value.bufSize = static_cast<std::uint32_t>(buffer.size());
                        value.value.str
                            = reinterpret_cast<vhpiCharT*>(buffer.data());
                        if (read_value(*named, value) == 0) {
                            scratch = buffer.c_str();
                        }
                    }
                }
            }
            break;
        case vhpiToolVersionP:
            scratch = std::string { fsim::version };
            break;
        case vhpiStrValP:
            scratch = object.case_name;
            break;
        case vhpiLibLogicalNameP:
            // A design unit's library (IEEE 1076-2019 19.4.5).
            if (object.kind == vhpiLibraryDeclK) {
                scratch = object.name;
            } else if (object.unit != nullptr && is_design_unit(object)) {
                scratch = upper(object.unit->library);
            } else {
                scratch = object.type_data ? object.type_data->library : "WORK";
            }
            break;
        case vhpiLibPhysicalNameP: {
            // The directory the workspace maps the library to.
            std::string library;
            if (object.kind == vhpiLibraryDeclK) {
                library = object.name;
            } else if (object.unit != nullptr && is_design_unit(object)) {
                library = object.unit->library;
            } else if (object.type_data != nullptr) {
                library = object.type_data->library;
            }
            if (const auto* const directory = library_directory(library)) {
                scratch = support::path_to_utf8(*directory);
                break;
            }
            error(vhpiError, "no directory for library '" + library + "'");
            return nullptr;
        }
        case vhpiSignatureNameP:
            // A subprogram, a call or an enumeration literal (IEEE 1076-2019
            // 19.4.4).
            if (auto signature = signature_name(object)) {
                scratch = std::move(*signature);
                break;
            }
            error(vhpiError, "no signature for " + object.full_name);
            return nullptr;
        case vhpiCompNameP: {
            // The name of the component a component instantiation
            // instantiates (Figure 11).
            if (object.kind == vhpiCompConfigK
                && object.component_config != nullptr) {
                scratch = std::string {
                    object.component_config->component.text()
                };
                break;
            }
            const auto* const source = instantiation_of(object);
            if (source == nullptr || !source->component) {
                error(vhpiError,
                    "vhpiCompNameP needs a component instantiation of a "
                    "component or a component configuration");
                return nullptr;
            }
            scratch = std::string { source->target.text() };
            break;
        }
        case vhpiSpecNameP:
            // The block a block configuration configures (Figure 3).
            if (object.kind == vhpiBlockConfigK
                && object.block_configuration != nullptr) {
                scratch = std::string { object.block_configuration->block.text() };
                break;
            }
            error(vhpiError, "vhpiSpecNameP needs a block configuration");
            return nullptr;
        case vhpiInstNamesP: {
            // The instance list of a component configuration: its labels
            // separated by commas, or `all` or `others` (7.3.1).
            if (object.kind != vhpiCompConfigK
                || object.component_config == nullptr) {
                error(vhpiError, "vhpiInstNamesP needs a component configuration");
                return nullptr;
            }
            const auto& configuration = *object.component_config;
            if (configuration.selection == vhdl::InstanceSelection::all) {
                scratch = "all";
            } else if (configuration.selection == vhdl::InstanceSelection::others) {
                scratch = "others";
            } else {
                for (const auto& label : configuration.labels) {
                    scratch += scratch.empty() ? "" : ", ";
                    scratch += label;
                }
            }
            break;
        }
        case DEPRECATED_vhpiOpNameP:
            // The symbol of an operator call (19.4.3).
            if (object.kind == vhpiFuncCallK
                && get(vhpiIsOperatorP, handle) == 1) {
                text = &object.name;
                break;
            }
            error(vhpiError, "vhpiOpNameP needs an operator call");
            return nullptr;
        case vhpiUnitNameP:
            // `library.unit[:body]` (IEEE 1076-2019 19.4.5).
            if (object.unit == nullptr || !is_design_unit(object)) {
                error(vhpiError, "vhpiUnitNameP needs a design unit");
                return nullptr;
            }
            scratch = unit_name(*object.unit);
            break;
        case vhpiDefNameP:
            // `@unit{.scope}[.name]` (IEEE 1076-2019 19.4.6).
            if (const auto name = def_name(object)) {
                scratch = *name;
                break;
            }
            error(vhpiError, "no definition name for " + object.full_name);
            return nullptr;
        default:
            error(vhpiError, "unsupported string property "
                    + std::to_string(property));
            return nullptr;
        }
        if (text == nullptr) {
            strings_.push_back(std::move(scratch));
            text = &strings_.back();
        }
        return reinterpret_cast<const vhpiCharT*>(text->c_str());
    }

    // The directory a library of the workspace is in, found on first use.
    [[nodiscard]] const std::filesystem::path* library_directory(
        const std::string_view name)
    {
        if (!library_directories_) {
            library_directories_.emplace();
            if (library_source_) {
                for (auto& [library, directory] : library_source_()) {
                    library_directories_->emplace(
                        lower(library), std::move(directory));
                }
            }
        }
        const auto found = library_directories_->find(lower(name));
        return found == library_directories_->end() ? nullptr : &found->second;
    }

    // The name of the base type of a type, as a type mark in a signature.
    [[nodiscard]] static std::string base_type_mark(const Object& type)
    {
        const auto* base = &type;
        if (type.type_data != nullptr && type.type_data->base != nullptr) {
            base = type.type_data->base;
        }
        return upper(base->name);
    }

    // `[type_mark {, type_mark} return type_mark]`: the base types of the
    // parameters and of the result (IEEE 1076-2019 4.5.3, 19.4.4).
    [[nodiscard]] std::optional<std::string> signature_name(const Object& object)
    {
        const auto mark = [&](const vhdl::SubtypeIndication& subtype) {
            if (const auto* const type = subtype_object(subtype, nullptr)) {
                return base_type_mark(*type);
            }
            return upper(subtype.type_mark.spelling);
        };
        if (object.kind == vhpiEnumLiteralK || object.kind == vhpiCharLiteralK) {
            if (object.type == nullptr) {
                return std::nullopt;
            }
            return "[return " + base_type_mark(*object.type) + "]";
        }
        const vhdl::Declaration* subprogram = nullptr;
        if (object.kind == vhpiFuncDeclK || object.kind == vhpiProcDeclK) {
            subprogram = object.declaration;
        } else if (object.kind == vhpiFuncCallK
            || object.kind == vhpiSeqProcCallStmtK
            || object.kind == vhpiConcProcCallStmtK) {
            subprogram = called_declaration(object);
        }
        if (subprogram == nullptr || !subprogram->callable) {
            return std::nullopt;
        }
        const auto& callable = *subprogram->callable;
        std::string result { "[" };
        bool first = true;
        for (const auto id : callable.formals) {
            const auto* const formal = hir_.find_declaration(id);
            if (formal == nullptr || !formal->subtype) {
                return std::nullopt;
            }
            if (!first) {
                result += ", ";
            }
            result += mark(*formal->subtype);
            first = false;
        }
        if (callable.function && callable.return_type) {
            result += first ? "return " : " return ";
            result += mark(*callable.return_type);
        }
        return result + "]";
    }

    [[nodiscard]] static bool is_design_unit(const Object& object) noexcept
    {
        return object.kind == vhpiArchBodyK || object.kind == vhpiEntityDeclK
            || object.kind == vhpiPackDeclK || object.kind == vhpiPackBodyK
            || object.kind == vhpiConfigDeclK;
    }

    // The UnitName of a design unit: `library.unit`, and for an
    // architecture body `library.entity:architecture` (IEEE 1076-2019
    // 19.4.5).
    [[nodiscard]] static std::string unit_name(const vhdl::Unit& unit)
    {
        const auto library = upper(unit.library);
        if (unit.kind == vhdl::UnitKind::architecture) {
            return library + "." + unit.primary_name + ":" + unit.name;
        }
        return library + "." + unit.name;
    }

    // The DefName of a region, declaration or predefined type: the unit
    // name of the declaring design unit, the labels of the enclosing
    // generate and block statements, then the object's own name (IEEE
    // 1076-2019 19.4.6).
    [[nodiscard]] static std::optional<std::string> def_name(
        const Object& object)
    {
        const auto label = [](const Object& scope) {
            return scope.generate_statement != nullptr
                ? scope.generate_statement->label
                : scope.generate != nullptr ? scope.generate->label
                                            : scope.case_name;
        };
        if (is_type(object)) {
            const auto& data = *object.type_data;
            if (data.package.empty()) {
                return std::nullopt;
            }
            return "@" + data.library + "." + data.package + "." + object.name;
        }
        if (object.kind == vhpiRootInstK) {
            return object.entity != nullptr
                ? std::optional<std::string> { "@" + unit_name(*object.entity) }
                : std::nullopt;
        }
        if (object.kind == vhpiPackInstK) {
            return object.unit != nullptr
                ? std::optional<std::string> { "@" + unit_name(*object.unit) }
                : std::nullopt;
        }
        // The labels from the enclosing instance down to the object.
        std::vector<std::string> scopes;
        const Object* region = nullptr;
        switch (object.kind) {
        case vhpiCompInstStmtK:
        case vhpiBlockStmtK:
        case vhpiForGenerateK:
        case vhpiIfGenerateK:
            scopes.push_back(label(object));
            region = object.parent;
            break;
        case vhpiSigDeclK:
        case vhpiPortDeclK:
        case vhpiGenericDeclK:
        case vhpiConstDeclK:
        case vhpiVarDeclK:
        case vhpiProtectedTypeInstK:
        case vhpiAliasDeclK:
            scopes.push_back(object.name);
            region = object.parent;
            break;
        default:
            return std::nullopt;
        }
        while (region != nullptr && region->generate != nullptr) {
            scopes.push_back(label(*region));
            region = region->parent;
        }
        if (region == nullptr || region->unit == nullptr) {
            return std::nullopt;
        }
        const vhdl::Unit* unit = region->unit;
        // The generics and ports are the entity's declarations.
        if (object.declaration != nullptr && region->entity != nullptr
            && std::ranges::any_of(region->entity->declarations,
                [&](const auto id) {
                    return id.value() == object.declaration->id.value();
                })) {
            unit = region->entity;
        }
        auto result = "@" + unit_name(*unit);
        for (auto name = scopes.rbegin(); name != scopes.rend(); ++name) {
            result += "." + *name;
        }
        return result;
    }

    [[nodiscard]] static std::string kind_name(const vhpiClassKindT kind)
    {
        switch (kind) {
        case vhpiAccessTypeDeclK:
            return "vhpiAccessTypeDeclK";
        case vhpiAggregateK:
            return "vhpiAggregateK";
        case vhpiAliasDeclK:
            return "vhpiAliasDeclK";
        case vhpiAllK:
            return "vhpiAllK";
        case vhpiAllocatorK:
            return "vhpiAllocatorK";
        case vhpiAnyCollectionK:
            return "vhpiAnyCollectionK";
        case vhpiArchBodyK:
            return "vhpiArchBodyK";
        case vhpiArgvK:
            return "vhpiArgvK";
        case vhpiArrayTypeDeclK:
            return "vhpiArrayTypeDeclK";
        case vhpiAssocElemK:
            return "vhpiAssocElemK";
        case vhpiAttrDeclK:
            return "vhpiAttrDeclK";
        case vhpiAttrSpecK:
            return "vhpiAttrSpecK";
        case vhpiBitStringLiteralK:
            return "vhpiBitStringLiteralK";
        case vhpiBlockConfigK:
            return "vhpiBlockConfigK";
        case vhpiBlockStmtK:
            return "vhpiBlockStmtK";
        case vhpiBranchK:
            return "vhpiBranchK";
        case vhpiCallbackK:
            return "vhpiCallbackK";
        case vhpiCaseStmtK:
            return "vhpiCaseStmtK";
        case vhpiCharLiteralK:
            return "vhpiCharLiteralK";
        case vhpiCompConfigK:
            return "vhpiCompConfigK";
        case vhpiCompDeclK:
            return "vhpiCompDeclK";
        case vhpiCompInstStmtK:
            return "vhpiCompInstStmtK";
        case vhpiCondSigAssignStmtK:
            return "vhpiCondSigAssignStmtK";
        case vhpiCondWaveformK:
            return "vhpiCondWaveformK";
        case vhpiConfigDeclK:
            return "vhpiConfigDeclK";
        case vhpiConstDeclK:
            return "vhpiConstDeclK";
        case vhpiConstParamDeclK:
            return "vhpiConstParamDeclK";
        case vhpiConvFuncK:
            return "vhpiConvFuncK";
        case vhpiDerefObjK:
            return "vhpiDerefObjK";
        case vhpiDisconnectSpecK:
            return "vhpiDisconnectSpecK";
        case vhpiDriverK:
            return "vhpiDriverK";
        case vhpiDriverCollectionK:
            return "vhpiDriverCollectionK";
        case vhpiElemAssocK:
            return "vhpiElemAssocK";
        case vhpiElemDeclK:
            return "vhpiElemDeclK";
        case vhpiEntityClassEntryK:
            return "vhpiEntityClassEntryK";
        case vhpiEntityDeclK:
            return "vhpiEntityDeclK";
        case vhpiEnumLiteralK:
            return "vhpiEnumLiteralK";
        case vhpiEnumRangeK:
            return "vhpiEnumRangeK";
        case vhpiEnumTypeDeclK:
            return "vhpiEnumTypeDeclK";
        case vhpiExitStmtK:
            return "vhpiExitStmtK";
        case vhpiFileDeclK:
            return "vhpiFileDeclK";
        case vhpiFileParamDeclK:
            return "vhpiFileParamDeclK";
        case vhpiFileTypeDeclK:
            return "vhpiFileTypeDeclK";
        case vhpiFloatRangeK:
            return "vhpiFloatRangeK";
        case vhpiFloatTypeDeclK:
            return "vhpiFloatTypeDeclK";
        case vhpiForGenerateK:
            return "vhpiForGenerateK";
        case vhpiForLoopK:
            return "vhpiForLoopK";
        case vhpiForeignfK:
            return "vhpiForeignfK";
        case vhpiFuncCallK:
            return "vhpiFuncCallK";
        case vhpiFuncDeclK:
            return "vhpiFuncDeclK";
        case vhpiGenericDeclK:
            return "vhpiGenericDeclK";
        case vhpiGroupDeclK:
            return "vhpiGroupDeclK";
        case vhpiGroupTempDeclK:
            return "vhpiGroupTempDeclK";
        case vhpiIfGenerateK:
            return "vhpiIfGenerateK";
        case vhpiIfStmtK:
            return "vhpiIfStmtK";
        case vhpiInPortK:
            return "vhpiInPortK";
        case vhpiIndexedNameK:
            return "vhpiIndexedNameK";
        case vhpiIntLiteralK:
            return "vhpiIntLiteralK";
        case vhpiIntRangeK:
            return "vhpiIntRangeK";
        case vhpiIntTypeDeclK:
            return "vhpiIntTypeDeclK";
        case vhpiIteratorK:
            return "vhpiIteratorK";
        case vhpiLibraryDeclK:
            return "vhpiLibraryDeclK";
        case vhpiNextStmtK:
            return "vhpiNextStmtK";
        case vhpiNullLiteralK:
            return "vhpiNullLiteralK";
        case vhpiNullStmtK:
            return "vhpiNullStmtK";
        case vhpiOthersK:
            return "vhpiOthersK";
        case vhpiOutPortK:
            return "vhpiOutPortK";
        case vhpiPackBodyK:
            return "vhpiPackBodyK";
        case vhpiPackDeclK:
            return "vhpiPackDeclK";
        case vhpiPackInstK:
            return "vhpiPackInstK";
        case vhpiParamAttrNameK:
            return "vhpiParamAttrNameK";
        case vhpiPhysLiteralK:
            return "vhpiPhysLiteralK";
        case vhpiPhysRangeK:
            return "vhpiPhysRangeK";
        case vhpiPhysTypeDeclK:
            return "vhpiPhysTypeDeclK";
        case vhpiPortDeclK:
            return "vhpiPortDeclK";
        case vhpiProcDeclK:
            return "vhpiProcDeclK";
        case vhpiProcessStmtK:
            return "vhpiProcessStmtK";
        case vhpiProtectedTypeBodyK:
            return "vhpiProtectedTypeBodyK";
        case vhpiProtectedTypeDeclK:
            return "vhpiProtectedTypeDeclK";
        case vhpiRealLiteralK:
            return "vhpiRealLiteralK";
        case vhpiRecordTypeDeclK:
            return "vhpiRecordTypeDeclK";
        case vhpiReportStmtK:
            return "vhpiReportStmtK";
        case vhpiReturnStmtK:
            return "vhpiReturnStmtK";
        case vhpiRootInstK:
            return "vhpiRootInstK";
        case vhpiSelectSigAssignStmtK:
            return "vhpiSelectSigAssignStmtK";
        case vhpiSelectWaveformK:
            return "vhpiSelectWaveformK";
        case vhpiSelectedNameK:
            return "vhpiSelectedNameK";
        case vhpiSigDeclK:
            return "vhpiSigDeclK";
        case vhpiSigParamDeclK:
            return "vhpiSigParamDeclK";
        case vhpiSimpAttrNameK:
            return "vhpiSimpAttrNameK";
        case vhpiSimpleSigAssignStmtK:
            return "vhpiSimpleSigAssignStmtK";
        case vhpiSliceNameK:
            return "vhpiSliceNameK";
        case vhpiStringLiteralK:
            return "vhpiStringLiteralK";
        case vhpiSubpBodyK:
            return "vhpiSubpBodyK";
        case vhpiSubtypeDeclK:
            return "vhpiSubtypeDeclK";
        case vhpiToolK:
            return "vhpiToolK";
        case vhpiTransactionK:
            return "vhpiTransactionK";
        case vhpiTypeConvK:
            return "vhpiTypeConvK";
        case vhpiUnitDeclK:
            return "vhpiUnitDeclK";
        case vhpiUserAttrNameK:
            return "vhpiUserAttrNameK";
        case vhpiVarAssignStmtK:
            return "vhpiVarAssignStmtK";
        case vhpiVarDeclK:
            return "vhpiVarDeclK";
        case vhpiVarParamDeclK:
            return "vhpiVarParamDeclK";
        case vhpiWaitStmtK:
            return "vhpiWaitStmtK";
        case vhpiWaveformElemK:
            return "vhpiWaveformElemK";
        case vhpiWhileLoopK:
            return "vhpiWhileLoopK";
        case vhpiQualifiedExprK:
            return "vhpiQualifiedExprK";
        case vhpiUseClauseK:
            return "vhpiUseClauseK";
        case vhpiConcAssertStmtK:
            return "vhpiConcAssertStmtK";
        case vhpiConcProcCallStmtK:
            return "vhpiConcProcCallStmtK";
        case vhpiForeverLoopK:
            return "vhpiForeverLoopK";
        case vhpiSeqAssertStmtK:
            return "vhpiSeqAssertStmtK";
        case vhpiSeqProcCallStmtK:
            return "vhpiSeqProcCallStmtK";
        case vhpiSeqSigAssignStmtK:
            return "vhpiSeqSigAssignStmtK";
        case vhpiProtectedTypeInstK:
            return "vhpiProtectedTypeInstK";
        default:
            return "vhpiUndefined";
        }
    }

    [[nodiscard]] vhpiRealT get_real(const vhpiRealPropertyT property,
        const vhpiHandleT handle)
    {
        auto* const object = object_of(handle);
        if (object == nullptr) {
            return 0.0;
        }
        switch (property) {
        case vhpiFloatLeftBoundP:
        case vhpiFloatRightBoundP: {
            // The bounds of a real type or subtype, or of a real range
            // (IEEE 1076-2019 19.4.3); the predefined REAL spans the
            // representable doubles.
            const auto* const type = is_type(*object) ? object : object->type;
            if (type == nullptr || type->type_data == nullptr
                || type->type_data->storage != Storage::real) {
                break;
            }
            const auto& data = *type->type_data;
            const auto largest = std::numeric_limits<double>::max();
            if (data.real_range) {
                return property == vhpiFloatLeftBoundP ? data.real_range->first
                                                       : data.real_range->second;
            }
            return property == vhpiFloatLeftBoundP ? -largest : largest;
        }
        case vhpiRealValP: {
            // The value of a real object (IEEE 1076-2019 19.4.3).
            vhpiValueT value { };
            value.format = vhpiRealVal;
            if (read_value(*object, value) == 0) {
                return value.value.real;
            }
            return 0.0;
        }
        default:
            break;
        }
        error(vhpiError, "unsupported real property "
                + std::to_string(property) + " of " + object->full_name);
        return 0.0;
    }

    [[nodiscard]] vhpiPhysT get_phys(const vhpiPhysPropertyT property,
        const vhpiHandleT handle)
    {
        const auto physical = [](const std::int64_t value) {
            return vhpiPhysT { static_cast<int32_t>(value >> 32U),
                static_cast<uint32_t>(value) };
        };
        if (property == vhpiResolutionLimitP) {
            return physical(static_cast<std::int64_t>(femtoseconds_per_tick_));
        }
        auto* const object = object_of(handle);
        if (object == nullptr) {
            return vhpiPhysT { 0, 0 };
        }
        auto* const type = is_type(*object) ? object : object->type;
        switch (property) {
        case vhpiTimeP:
            // The time component of a transaction (IEEE 1076-2019 10.5.2.1,
            // 19.12.1), absolute, in femtoseconds.
            if (object->kind == vhpiTransactionK) {
                return physical(static_cast<std::int64_t>(
                    object->transaction_ticks * femtoseconds_per_tick_));
            }
            break;
        case vhpiPhysValP: {
            vhpiValueT value { };
            value.format = vhpiPhysVal;
            if (read_value(*object, value) == 0) {
                return value.value.phys;
            }
            return vhpiPhysT { 0, 0 };
        }
        case vhpiPhysPositionP:
            return physical(object->position);
        case vhpiPhysLeftBoundP:
        case vhpiPhysRightBoundP:
            if (type != nullptr && type->type_data && type->type_data->range) {
                const auto& range = *type->type_data->range;
                return physical(
                    property == vhpiPhysLeftBoundP ? range.left : range.right);
            }
            break;
        default:
            break;
        }
        error(vhpiError, "unsupported physical property "
                + std::to_string(property));
        return vhpiPhysT { 0, 0 };
    }

    // --- values ----------------------------------------------------------------------

    // The debug local that holds a variable declared in a process (IEEE
    // 1076-2019 22.5.2): the design process that owns it and the index of
    // its debug local, found by name. The names of the locals are prefixed
    // with the scopes of their statements; a variable of the process itself
    // has none or the process's.
    [[nodiscard]] std::optional<std::pair<runtime::simir::ProcessId, std::size_t>>
    variable_local(const Object& object) const
    {
        // An element or slice of a variable: the variable's local, whose
        // bits from the element's offset it denotes.
        if ((object.kind == vhpiIndexedNameK || object.kind == vhpiSelectedNameK
                || object.kind == vhpiSliceNameK)
            && !object.signal && object.expression == nullptr
            && object.parent != nullptr) {
            const Object* root = &object;
            while ((root->kind == vhpiIndexedNameK
                       || root->kind == vhpiSelectedNameK
                       || root->kind == vhpiSliceNameK)
                && root->parent != nullptr) {
                root = root->parent;
            }
            return root == &object ? std::nullopt : variable_local(*root);
        }
        // A variable a running call elaborated (14.6 b): its debug local, when
        // the activation is the newest of its subprogram, which the write
        // reaches; an outer activation of a recursive call has its registers
        // saved on the frame stack, where a deposit has no access (22.5.2).
        if (object.activation != nullptr) {
            if ((object.kind != vhpiVarDeclK && object.kind != vhpiVarParamDeclK)
                || !frame_alive(*object.activation)
                || object.activation->frame_callee == nullptr) {
                return std::nullopt;
            }
            (void)activation_value(object);
            const auto identity = frame_identity(*object.activation);
            // The frame-local table has no write access: a local of a
            // function is read through it only. A shared subprogram
            // program's frame (gate BF P1) holds the local in its own
            // registers: a deposit names that program (local_frame_program).
            if (!object.local || !identity || identity->newer != 0U
                || object.local_in_frame_table) {
                return std::nullopt;
            }
            return object.local;
        }
        if (object.local_resolved) {
            return object.local;
        }
        object.local_resolved = true;
        if (object.kind != vhpiVarDeclK || object.declaration == nullptr
            || object.declaration->shared || object.parent == nullptr
            || object.parent->kind != vhpiProcessStmtK) {
            return std::nullopt;
        }
        const auto design = design_process_of(*object.parent);
        if (!design) {
            return std::nullopt;
        }
        try {
            const auto& locals = simulation_.process_program(*design).debug_locals;
            const auto name = lower(object.declaration->name);
            std::optional<std::size_t> suffix;
            for (std::size_t index = 0U; index < locals.size(); ++index) {
                const auto local_name = lower(locals[index].name);
                if (local_name == name) {
                    object.local = std::pair { *design, index };
                    return object.local;
                }
                if (!suffix && local_name.size() > name.size()
                    && local_name.ends_with(name)
                    && local_name[local_name.size() - name.size() - 1U] == '.') {
                    suffix = index;
                }
            }
            if (suffix) {
                object.local = std::pair { *design, *suffix };
            }
        } catch (const std::exception&) {
            object.local.reset();
        }
        return object.local;
    }

    // The debug local of a variable of an outer activation of a recursive
    // call, and the number of activations of the subprogram entered after it.
    [[nodiscard]] std::optional<std::pair<
        std::pair<runtime::simir::ProcessId, std::size_t>, std::size_t>>
    outer_activation_local(const Object& object) const
    {
        const Object* root = &object;
        while ((root->kind == vhpiIndexedNameK || root->kind == vhpiSelectedNameK
                   || root->kind == vhpiSliceNameK)
            && root->parent != nullptr) {
            root = root->parent;
        }
        if (root->activation == nullptr
            || (root->kind != vhpiVarDeclK && root->kind != vhpiVarParamDeclK)
            || !frame_alive(*root->activation)
            || root->activation->frame_callee == nullptr) {
            return std::nullopt;
        }
        (void)activation_value(*root);
        const auto identity = frame_identity(*root->activation);
        if (!root->local || !identity || identity->newer == 0U
            || root->local_in_frame_table) {
            return std::nullopt;
        }
        return std::pair { *root->local, identity->newer };
    }

    // The program whose registers hold the debug local variable_local or
    // outer_activation_local found for `object`: the shared subprogram
    // program of the running call's frame (gate BF P1), or the process's
    // own program (the default).
    [[nodiscard]] runtime::simir::DebugFrameProgram local_frame_program(
        const Object& object) const
    {
        const Object* root = &object;
        while ((root->kind == vhpiIndexedNameK || root->kind == vhpiSelectedNameK
                   || root->kind == vhpiSliceNameK)
            && root->parent != nullptr) {
            root = root->parent;
        }
        return root->activation != nullptr && root->local
            ? root->local_program
            : runtime::simir::DebugFrameProgram { };
    }

    [[nodiscard]] std::optional<PackedLogic4> read_local(
        const std::pair<runtime::simir::ProcessId, std::size_t>& local,
        const std::size_t newer = 0U,
        const runtime::simir::DebugFrameProgram& program = { }) const
    {
        try {
            return simulation_.read_process_local(local.first, local.second,
                newer, program);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }

    // The value of the parameter of a `for` loop in the body of a subprogram
    // that is running: the parameter a running call's frame elaborated
    // (IEEE 1076-2019 14.6 a), read from the frame-local table. The newest
    // running call of the subprogram that holds the loop gives the frame.
    [[nodiscard]] std::optional<PackedLogic4> loop_parameter_bits(Object& parameter)
    {
        Object* body = parameter.parent;
        while (body != nullptr && body->kind != vhpiSubpBodyK) {
            body = body->parent;
        }
        if (body == nullptr) {
            // The loop belongs to a process: no call elaborates its
            // parameter, which the lowering keeps in the process's own
            // frame (Process::call_frames, frame 0).
            if (parameter.declaration == nullptr) {
                return std::nullopt;
            }
            const auto* owner = parameter.parent;
            while (owner != nullptr && owner->kind != vhpiProcessStmtK
                && !(owner->is_stmt && !owner->sequential)) {
                owner = owner->parent;
            }
            const auto design = owner != nullptr
                ? design_process_of(*owner) : std::nullopt;
            if (!design) {
                return std::nullopt;
            }
            try {
                const auto& locals
                    = simulation_.process_program(*design).call_frames.locals;
                const auto bound = std::ranges::find_if(locals,
                    [&](const runtime::simir::FrameLocalBinding& binding) {
                        return binding.frame == 0U && binding.frame_table
                            && binding.declaration
                            == parameter.declaration->id.value();
                    });
                return bound != locals.end()
                    ? std::optional { simulation_.read_process_frame_local(
                          *design, bound->index, 0U) }
                    : std::nullopt;
            } catch (const std::exception&) {
                return std::nullopt;
            }
        }
        if (body->declaration == nullptr) {
            return std::nullopt;
        }
        for (const auto& [process, stack] : frames_) {
            for (auto level = stack.size(); level > 0U; --level) {
                const auto* const callee = stack[level - 1U].callee;
                if (callee == nullptr
                    || (callee->id != body->declaration->id
                        && (body->body_declaration == nullptr
                            || callee->id != body->body_declaration->id))) {
                    continue;
                }
                auto* const frame = frame_object(process, level - 1U);
                auto* const bound = bound_declaration(*frame, parameter);
                return bound != nullptr ? activation_value(*bound) : std::nullopt;
            }
        }
        return std::nullopt;
    }

    // The bits of an object's value: the element of its signal, or its
    // constant value.
    [[nodiscard]] std::optional<PackedLogic4> element_bits(const Object& object)
    {
        std::optional<PackedLogic4> whole;
        if (object.kind == vhpiTypeConvK) {
            return conversion_bits(const_cast<Object&>(object));
        }
        if (object.activation != nullptr) {
            whole = activation_value(object);
        } else if (object.kind == vhpiConstDeclK && !object.constant
            && object.parent != nullptr && object.parent->kind == vhpiForLoopK) {
            whole = loop_parameter_bits(const_cast<Object&>(object));
        } else if (object.kind == vhpiDriverK) {
            whole = driver_bits(object);
        } else if (object.signal) {
            whole = simulation_.read_signal_snapshot(*object.signal);
        } else if (object.constant) {
            whole = *object.constant;
        } else if (object.call_slot || object.call_result) {
            whole = call_value(object);
        } else if (const auto local = variable_local(object)) {
            whole = read_local(*local);
        }
        if (!whole || object.type == nullptr) {
            return whole;
        }
        const auto width = width_of(*object.type);
        if (width == 0U || object.offset + width > whole->width()) {
            return whole;
        }
        if (object.offset == 0U && width == whole->width()) {
            return whole;
        }
        PackedLogic4 result(width, Logic4::zero);
        if (whole->is_logic9()) {
            for (std::size_t bit = 0U; bit < width; ++bit) {
                result.set_logic9(bit, whole->get_logic9(object.offset + bit));
            }
        } else {
            for (std::size_t bit = 0U; bit < width; ++bit) {
                result.set(bit, whole->get(object.offset + bit));
            }
        }
        return result;
    }

    [[nodiscard]] static std::uint64_t unsigned_bits(const PackedLogic4& value,
        const std::size_t offset, const std::size_t width)
    {
        std::uint64_t result { };
        for (std::size_t bit = 0U; bit < width && bit < 64U; ++bit) {
            if (value.get(offset + bit) == Logic4::one) {
                result |= std::uint64_t { 1 } << bit;
            }
        }
        return result;
    }

    [[nodiscard]] static std::int64_t signed_bits(const PackedLogic4& value,
        const std::size_t offset, const std::size_t width)
    {
        auto result = unsigned_bits(value, offset, width);
        if (width < 64U && width > 0U
            && (result & (std::uint64_t { 1 } << (width - 1U))) != 0U) {
            result |= ~((std::uint64_t { 1 } << width) - 1U);
        }
        return static_cast<std::int64_t>(result);
    }

    [[nodiscard]] static Logic9 logic9_at(const PackedLogic4& value,
        const std::size_t offset)
    {
        if (value.is_logic9()) {
            return value.get_logic9(offset);
        }
        switch (value.get(offset)) {
        case Logic4::zero:
            return Logic9::zero;
        case Logic4::one:
            return Logic9::one;
        case Logic4::z:
            return Logic9::z;
        case Logic4::x:
            return Logic9::x;
        }
        return Logic9::x;
    }

    // The scalar format of a type's values (IEEE 1076-2019 22.4).
    // Whether an integer type's range needs vhpiLongIntT: the native format
    // must represent every position of the type (IEEE 1076-2019 22.4), and
    // INTEGER is 64 bits wide from VHDL-2019 on (5.2.3.1).
    [[nodiscard]] static bool long_integer(const TypeData& data)
    {
        constexpr auto low = std::int64_t {
            std::numeric_limits<std::int32_t>::min() };
        constexpr auto high = std::int64_t {
            std::numeric_limits<std::int32_t>::max() };
        if (!data.range) {
            return data.width > 32U;
        }
        const auto [least, most] = std::minmax(
            data.range->left, data.range->right);
        return least < low || most > high;
    }

    [[nodiscard]] static vhpiFormatT scalar_format(const TypeData& data)
    {
        switch (data.storage) {
        case Storage::integer:
            return long_integer(data) ? vhpiLongIntVal : vhpiIntVal;
        case Storage::logic9:
            return vhpiLogicVal;
        case Storage::enumeration:
            if (data.literals.size() == 256U) {
                return vhpiCharVal;
            }
            return data.literals.size() <= 256U ? vhpiSmallEnumVal
                                                : vhpiEnumVal;
        case Storage::real:
            return vhpiRealVal;
        case Storage::physical:
            return vhpiPhysVal;
        default:
            return vhpiRawDataVal;
        }
    }

    [[nodiscard]] static vhpiFormatT object_format(const Object& type)
    {
        const auto& data = *type.type_data;
        if (is_access_type(type)) {
            return vhpiPtrVal;
        }
        if (data.storage != Storage::array) {
            return scalar_format(data);
        }
        if (data.element == nullptr || data.element->type_data == nullptr) {
            return vhpiRawDataVal;
        }
        const auto& element = *data.element->type_data;
        switch (element.storage) {
        case Storage::integer:
            return long_integer(element) ? vhpiLongIntVecVal : vhpiIntVecVal;
        case Storage::logic9:
            return vhpiLogicVecVal;
        case Storage::enumeration:
            if (element.literals.size() == 256U) {
                return vhpiStrVal;
            }
            return element.literals.size() <= 256U ? vhpiSmallEnumVecVal
                                                   : vhpiEnumVecVal;
        case Storage::real:
            return vhpiRealVecVal;
        case Storage::physical:
            return vhpiPhysVecVal;
        default:
            return vhpiRawDataVal;
        }
    }

    [[nodiscard]] static bool fits_int(const std::int64_t value) noexcept
    {
        return value >= std::numeric_limits<vhpiIntT>::min()
            && value <= std::numeric_limits<vhpiIntT>::max();
    }

    // The scalar value at `offset` as an integer of the type's position.
    [[nodiscard]] static std::int64_t scalar_at(const TypeData& data,
        const PackedLogic4& value, const std::size_t offset)
    {
        switch (data.storage) {
        case Storage::integer:
        case Storage::physical:
            return signed_bits(value, offset, data.width);
        case Storage::logic9:
            return static_cast<std::int64_t>(logic9_at(value, offset));
        default:
            return static_cast<std::int64_t>(
                unsigned_bits(value, offset, data.width));
        }
    }

    // A scalar in a string format: its position number in that radix
    // (IEEE 1076-2019 22.2.8). A STD_ULOGIC value in vhpiBinStrVal reads as
    // its character, as it does for logic arrays; the format is optional
    // (22.4), and VHPI programs compare it against "0" and "1".
    [[nodiscard]] std::optional<std::string> scalar_text(const TypeData& data,
        const PackedLogic4& bits, const vhpiFormatT format) const
    {
        unsigned radix = 0U;
        switch (format) {
        case vhpiBinStrVal:
            radix = 2U;
            break;
        case vhpiOctStrVal:
            radix = 8U;
            break;
        case vhpiDecStrVal:
            radix = 10U;
            break;
        case vhpiHexStrVal:
            radix = 16U;
            break;
        default:
            return std::nullopt;
        }
        if (data.storage == Storage::real || data.storage == Storage::other) {
            return std::nullopt;
        }
        const auto position = scalar_at(data, bits, 0U);
        if (format == vhpiBinStrVal && data.storage == Storage::logic9) {
            return std::string(
                1U, runtime::to_char(static_cast<Logic9>(position)));
        }
        std::array<char, 72> digits { };
        const auto result = std::to_chars(digits.data(),
            digits.data() + digits.size(), position, static_cast<int>(radix));
        auto text = std::string { digits.data(), result.ptr };
        if (radix == 16U) {
            std::ranges::transform(text, text.begin(), [](const char c) {
                return static_cast<char>(
                    std::toupper(static_cast<unsigned char>(c)));
            });
        }
        return text;
    }

    // The value of a vector of BIT or STD_ULOGIC elements, leftmost
    // first, as binary digit characters (IEEE 1076-2019 22.2.8).
    [[nodiscard]] static std::optional<std::string> logic_chars(
        const TypeData& element, const PackedLogic4& bits,
        const std::size_t count, const std::size_t element_width)
    {
        if (element_width != 1U
            || !(element.storage == Storage::logic9
                || (element.storage == Storage::enumeration
                    && element.literals.size() == 2U))) {
            return std::nullopt;
        }
        std::string chars;
        for (std::size_t position = 0U; position < count; ++position) {
            const auto offset = count - 1U - position;
            if (element.storage == Storage::logic9) {
                chars.push_back(runtime::to_char(logic9_at(bits, offset)));
            } else {
                chars.push_back(
                    scalar_at(element, bits, offset) != 0 ? '1' : '0');
            }
        }
        return chars;
    }

    // The value of a vector in the octal, decimal or hexadecimal string
    // format. A digit whose bits are not all 0 or 1 reads as the common
    // character of its bits, or X when they differ; a decimal string needs
    // known bits and at most 64 of them.
    [[nodiscard]] static std::optional<std::string> vector_text(
        const TypeData& element, const PackedLogic4& bits,
        const std::size_t count, const std::size_t element_width,
        const vhpiFormatT format)
    {
        const auto chars = logic_chars(element, bits, count, element_width);
        if (!chars) {
            return std::nullopt;
        }
        return radix_text(*chars, format);
    }

    // `chars`, binary digit characters, in an octal, decimal or hexadecimal
    // string.
    [[nodiscard]] static std::optional<std::string> radix_text(
        const std::string_view chars, const vhpiFormatT format)
    {
        const auto known = [](const char c) {
            return c == '0' || c == '1' || c == 'L' || c == 'H';
        };
        const auto bit = [](const char c) {
            return c == '1' || c == 'H' ? 1U : 0U;
        };
        if (format == vhpiDecStrVal) {
            if (chars.size() > 64U || !std::ranges::all_of(chars, known)) {
                return std::nullopt;
            }
            std::uint64_t number { };
            for (const auto c : chars) {
                number = (number << 1U) | bit(c);
            }
            std::array<char, 24> digits { };
            const auto result = std::to_chars(
                digits.data(), digits.data() + digits.size(), number);
            return std::string { digits.data(), result.ptr };
        }
        const std::size_t group = format == vhpiOctStrVal ? 3U : 4U;
        const std::size_t groups = (chars.size() + group - 1U) / group;
        std::string text;
        for (std::size_t index = 0U; index < groups; ++index) {
            // The digit's bits, the first group padded with zero bits.
            std::string digit;
            const auto first = index * group;
            const auto pad = groups * group - chars.size();
            for (std::size_t offset = 0U; offset < group; ++offset) {
                const auto place = first + offset;
                digit.push_back(place < pad ? '0' : chars[place - pad]);
            }
            if (std::ranges::all_of(digit, known)) {
                unsigned number { };
                for (const auto c : digit) {
                    number = (number << 1U) | bit(c);
                }
                text.push_back("0123456789ABCDEF"[number]);
            } else if (std::ranges::all_of(digit, [&](const char c) {
                           return c == digit.front();
                       })) {
                text.push_back(digit.front());
            } else {
                text.push_back('X');
            }
        }
        return text;
    }

    [[nodiscard]] int read_value(const Object& object, vhpiValueT& value)
    {
        if (object.type == nullptr || object.type->type_data == nullptr) {
            error(vhpiError, "object has no value");
            return -1;
        }
        const auto bits = element_bits(object);
        if (!bits) {
            error(vhpiError, object.full_name + " has no value");
            return -1;
        }
        const auto& type = *object.type;
        const auto& data = *type.type_data;
        if (value.format == vhpiObjTypeVal) {
            value.format = object_format(type);
        }
        // An access value is an opaque handle: null reads as a null pointer
        // (IEEE 1076-2019 22.4).
        if (value.format == vhpiPtrVal) {
            if (!is_access_type(type)) {
                error(vhpiError, object.full_name + " is not of an access type");
                return -1;
            }
            const auto handle = bits->known_unsigned_value();
            value.value.ptr = handle && *handle != 0U
                ? reinterpret_cast<void*>(static_cast<std::uintptr_t>(*handle))
                : nullptr;
            value.numElems = 1;
            return 0;
        }
        // The implementation-defined internal representation (IEEE
        // 1076-2019 22.2.8): one byte per scalar bit, the least
        // significant first, holding the bit's logic code.
        if (value.format == vhpiRawDataVal) {
            const auto size = bits->width();
            value.numElems = static_cast<int32_t>(size);
            if (value.bufSize < size || value.value.ptr == nullptr) {
                return static_cast<int>(size);
            }
            auto* const bytes = static_cast<std::uint8_t*>(value.value.ptr);
            for (std::size_t bit = 0U; bit < size; ++bit) {
                bytes[bit] = bits->is_logic9()
                    ? static_cast<std::uint8_t>(bits->get_logic9(bit))
                    : static_cast<std::uint8_t>(
                          bits->get(bit) == Logic4::one ? 1U : 0U);
            }
            return 0;
        }
        const auto store_scalar = [&](const TypeData& scalar,
                                      const std::size_t offset,
                                      const vhpiFormatT format) -> bool {
            const auto position = scalar_at(scalar, *bits, offset);
            switch (format) {
            case vhpiIntVal:
                // A vhpiIntT holds the value itself (IEEE 1076-2019
                // 22.2.3): a 64-bit INTEGER outside its range is not read
                // truncated.
                if (!fits_int(position)) {
                    return false;
                }
                value.value.intg = static_cast<vhpiIntT>(position);
                return true;
            case vhpiLongIntVal:
                value.value.longintg = position;
                return true;
            case vhpiLogicVal:
            case vhpiEnumVal:
                value.value.enumv = static_cast<vhpiEnumT>(position);
                return true;
            case vhpiSmallEnumVal:
                value.value.smallenumv = static_cast<vhpiSmallEnumT>(position);
                return true;
            case vhpiCharVal:
                value.value.ch = static_cast<vhpiCharT>(position);
                return true;
            case vhpiRealVal:
                value.value.real = std::bit_cast<double>(
                    unsigned_bits(*bits, offset, 64U));
                return true;
            case vhpiPhysVal:
            case vhpiTimeVal:
                value.value.phys = vhpiPhysT {
                    static_cast<int32_t>(position >> 32U),
                    static_cast<uint32_t>(position) };
                return true;
            default:
                return false;
            }
        };
        if (data.storage != Storage::array) {
            if (const auto text = scalar_text(data, *bits, value.format)) {
                // The size required, terminator included, when the buffer is
                // too small (IEEE 1076-2019 23.19).
                const auto size = text->size() + 1U;
                value.numElems = 1;
                if (value.bufSize < size || value.value.str == nullptr) {
                    return static_cast<int>(size);
                }
                std::memcpy(value.value.str, text->c_str(), size);
                return 0;
            }
            if (!store_scalar(data, 0U, value.format)) {
                error(vhpiError, value.format == vhpiIntVal
                        ? object.full_name
                            + " has a value outside the range of vhpiIntVal"
                        : "unsupported value format "
                            + std::to_string(value.format));
                return -1;
            }
            value.numElems = 1;
            return 0;
        }
        if (data.element == nullptr || data.element->type_data == nullptr) {
            error(vhpiError, "array element type is unknown");
            return -1;
        }
        const auto& element = *data.element->type_data;
        const auto element_width = width_of(*data.element);
        const auto count = element_width == 0U
            ? 0U
            : bits->width() / element_width;
        const auto offset_of = [&](const std::size_t position) {
            return (count - 1U - position) * element_width;
        };
        const auto need = [&](const std::size_t size) -> bool {
            value.numElems = static_cast<int32_t>(count);
            if (value.bufSize < size) {
                return false;
            }
            return true;
        };
        switch (value.format) {
        case vhpiStrVal:
        case vhpiBinStrVal: {
            const auto size = count + 1U;
            if (!need(size)) {
                return static_cast<int>(size);
            }
            for (std::size_t position = 0U; position < count; ++position) {
                const auto scalar = scalar_at(element, *bits, offset_of(position));
                char character = static_cast<char>(scalar);
                if (value.format == vhpiBinStrVal
                    || element.storage == Storage::logic9) {
                    if (element.storage == Storage::logic9) {
                        character = runtime::to_char(
                            static_cast<Logic9>(scalar));
                    } else {
                        character = scalar != 0 ? '1' : '0';
                    }
                }
                value.value.str[position] = static_cast<vhpiCharT>(character);
            }
            value.value.str[count] = 0;
            return 0;
        }
        case vhpiOctStrVal:
        case vhpiDecStrVal:
        case vhpiHexStrVal: {
            // A vector of BIT or STD_ULOGIC read as one number (IEEE
            // 1076-2019 22.2.8).
            const auto text = vector_text(element, *bits, count,
                element_width, value.format);
            if (!text) {
                error(vhpiError, "unsupported value format "
                        + std::to_string(value.format));
                return -1;
            }
            const auto size = text->size() + 1U;
            value.numElems = static_cast<int32_t>(text->size());
            if (value.bufSize < size || value.value.str == nullptr) {
                return static_cast<int>(size);
            }
            std::memcpy(value.value.str, text->c_str(), size);
            return 0;
        }
        case vhpiPhysVecVal:
        case vhpiTimeVecVal: {
            const auto size = count * sizeof(vhpiPhysT);
            if (!need(size)) {
                return static_cast<int>(size);
            }
            for (std::size_t position = 0U; position < count; ++position) {
                const auto scalar
                    = scalar_at(element, *bits, offset_of(position));
                const vhpiPhysT physical { static_cast<int32_t>(scalar >> 32U),
                    static_cast<uint32_t>(scalar) };
                if (value.format == vhpiPhysVecVal) {
                    value.value.physs[position] = physical;
                } else {
                    value.value.times[position]
                        = vhpiTimeT { physical.high, physical.low };
                }
            }
            return 0;
        }
        case vhpiLogicVecVal:
        case vhpiEnumVecVal: {
            const auto size = count * sizeof(vhpiEnumT);
            if (!need(size)) {
                return static_cast<int>(size);
            }
            for (std::size_t position = 0U; position < count; ++position) {
                value.value.enumvs[position] = static_cast<vhpiEnumT>(
                    scalar_at(element, *bits, offset_of(position)));
            }
            return 0;
        }
        case vhpiSmallEnumVecVal: {
            const auto size = count * sizeof(vhpiSmallEnumT);
            if (!need(size)) {
                return static_cast<int>(size);
            }
            for (std::size_t position = 0U; position < count; ++position) {
                value.value.smallenumvs[position]
                    = static_cast<vhpiSmallEnumT>(
                        scalar_at(element, *bits, offset_of(position)));
            }
            return 0;
        }
        case vhpiIntVecVal: {
            const auto size = count * sizeof(vhpiIntT);
            if (!need(size)) {
                return static_cast<int>(size);
            }
            for (std::size_t position = 0U; position < count; ++position) {
                const auto scalar
                    = scalar_at(element, *bits, offset_of(position));
                if (!fits_int(scalar)) {
                    error(vhpiError, object.full_name
                            + " has an element outside the range of "
                              "vhpiIntVecVal");
                    return -1;
                }
                value.value.intgs[position] = static_cast<vhpiIntT>(scalar);
            }
            return 0;
        }
        case vhpiLongIntVecVal: {
            const auto size = count * sizeof(vhpiLongIntT);
            if (!need(size)) {
                return static_cast<int>(size);
            }
            for (std::size_t position = 0U; position < count; ++position) {
                value.value.longintgs[position]
                    = scalar_at(element, *bits, offset_of(position));
            }
            return 0;
        }
        case vhpiRealVecVal: {
            const auto size = count * sizeof(vhpiRealT);
            if (!need(size)) {
                return static_cast<int>(size);
            }
            for (std::size_t position = 0U; position < count; ++position) {
                value.value.reals[position] = std::bit_cast<double>(
                    unsigned_bits(*bits, offset_of(position), 64U));
            }
            return 0;
        }
        default:
            // A scalar format represents the value of a one-dimensional
            // array only when the array has one element, whose value is the
            // whole value (an implementation may read in formats other than
            // the native one, IEEE 1076-2019 22.4). It cannot represent the
            // values of several elements, or of none: that is an error
            // (23.19, 22.2.8).
            if (count == 1U && store_scalar(element, offset_of(0U), value.format)) {
                value.numElems = 1;
                return 0;
            }
            error(vhpiError, "value format " + std::to_string(value.format)
                    + " cannot represent the array value of "
                    + object.full_name);
            return -1;
        }
    }

    // --- vhpi_format_value (IEEE 1076-2019 23.9) ---------------------------------

    // A value in an intermediate form: a position number, and/or binary
    // digit characters, leftmost first.
    struct Canonical {
        std::optional<std::int64_t> number;
        std::string chars;
    };

    [[nodiscard]] static std::optional<std::int64_t> unit_position(
        const vhpiPhysT& unit) noexcept
    {
        const auto position = (static_cast<std::int64_t>(unit.high) << 32)
            | static_cast<std::int64_t>(unit.low);
        return position > 0 ? std::optional<std::int64_t> { position }
                            : std::nullopt;
    }

    [[nodiscard]] static std::optional<int> logic_code(const char character)
    {
        for (int code = 0; code < 9; ++code) {
            if (runtime::to_char(static_cast<Logic9>(code)) == character) {
                return code;
            }
        }
        return std::nullopt;
    }

    // The unsigned value of binary digit characters.
    [[nodiscard]] static std::optional<std::int64_t> binary_value(
        const std::string_view chars)
    {
        if (chars.empty() || chars.size() > 62U
            || !std::ranges::all_of(chars,
                [](const char c) { return c == '0' || c == '1'; })) {
            return std::nullopt;
        }
        std::int64_t number { };
        for (const auto c : chars) {
            number = (number << 1) | (c == '1' ? 1 : 0);
        }
        return number;
    }

    [[nodiscard]] static std::optional<std::string> binary_chars(
        const std::int64_t number)
    {
        if (number < 0) {
            return std::nullopt;
        }
        std::array<char, 72> digits { };
        const auto result = std::to_chars(
            digits.data(), digits.data() + digits.size(), number, 2);
        return std::string { digits.data(), result.ptr };
    }

    // The input value structure of vhpi_format_value as a Canonical.
    [[nodiscard]] static std::optional<Canonical> canonical_value(
        const vhpiValueT& in)
    {
        Canonical result;
        const auto count = in.numElems > 0
            ? static_cast<std::size_t>(in.numElems)
            : std::size_t { 0 };
        switch (in.format) {
        case vhpiIntVal:
        case vhpiLongIntVal:
        case vhpiEnumVal:
        case vhpiSmallEnumVal:
        case vhpiCharVal:
            result.number = scalar_of(in);
            return result;
        case vhpiLogicVal: {
            const auto code = static_cast<int>(in.value.enumv);
            if (code < 0 || code > 8) {
                return std::nullopt;
            }
            result.number = code;
            result.chars = std::string(
                1U, runtime::to_char(static_cast<Logic9>(code)));
            return result;
        }
        case vhpiPhysVal:
        case vhpiTimeVal:
            result.number = scalar_of(in);
            if (const auto scale = unit_position(in.unit)) {
                *result.number *= *scale;
            }
            return result;
        case vhpiBinStrVal:
        case vhpiOctStrVal:
        case vhpiDecStrVal:
        case vhpiHexStrVal: {
            if (in.value.str == nullptr) {
                return std::nullopt;
            }
            const std::string_view text {
                reinterpret_cast<const char*>(in.value.str) };
            if (text.empty()) {
                return std::nullopt;
            }
            if (in.format == vhpiBinStrVal) {
                result.chars = std::string { text };
                return result;
            }
            const int base = in.format == vhpiOctStrVal ? 8
                : in.format == vhpiHexStrVal            ? 16
                                                        : 10;
            std::int64_t number { };
            const auto parsed = std::from_chars(
                text.data(), text.data() + text.size(), number, base);
            if (parsed.ec != std::errc { }
                || parsed.ptr != text.data() + text.size()) {
                return std::nullopt;
            }
            result.number = number;
            return result;
        }
        case vhpiLogicVecVal:
        case vhpiEnumVecVal:
        case vhpiSmallEnumVecVal: {
            if (in.value.enumvs == nullptr || count == 0U) {
                return std::nullopt;
            }
            for (std::size_t index = 0U; index < count; ++index) {
                const auto code = in.format == vhpiSmallEnumVecVal
                    ? static_cast<std::uint32_t>(in.value.smallenumvs[index])
                    : in.value.enumvs[index];
                if (in.format == vhpiLogicVecVal) {
                    if (code > 8U) {
                        return std::nullopt;
                    }
                    result.chars.push_back(runtime::to_char(
                        static_cast<Logic9>(code)));
                } else if (code > 1U) {
                    return std::nullopt;
                } else {
                    result.chars.push_back(code == 1U ? '1' : '0');
                }
            }
            return result;
        }
        default:
            return std::nullopt;
        }
    }

    // Write `value` in the format of `out`; the return value follows 23.9.
    [[nodiscard]] int store_formatted(const Canonical& value, vhpiValueT& out)
    {
        const auto number = [&]() -> std::optional<std::int64_t> {
            return value.number ? value.number : binary_value(value.chars);
        };
        const auto fail = [&](const char* const reason) {
            error(vhpiError, std::string { "vhpi_format_value: " } + reason);
            return -1;
        };
        // A string or vector result needs a buffer of `size` bytes.
        const auto fits = [&](const std::size_t size, const std::size_t elems,
                              const void* const buffer) {
            out.numElems = static_cast<int32_t>(elems);
            return buffer != nullptr && out.bufSize >= size;
        };
        switch (out.format) {
        case vhpiIntVal:
        case vhpiLongIntVal:
        case vhpiEnumVal:
        case vhpiSmallEnumVal:
        case vhpiCharVal:
        case vhpiLogicVal:
        case vhpiPhysVal:
        case vhpiTimeVal: {
            std::optional<std::int64_t> position = number();
            if (out.format == vhpiLogicVal && !value.number
                && value.chars.size() == 1U) {
                if (const auto code = logic_code(value.chars.front())) {
                    position = *code;
                }
            }
            if (!position) {
                return fail("the value has no numeric form");
            }
            if (out.format == vhpiPhysVal || out.format == vhpiTimeVal) {
                if (const auto scale = unit_position(out.unit)) {
                    position = *position / *scale;
                }
                out.value.phys = vhpiPhysT {
                    static_cast<int32_t>(*position >> 32U),
                    static_cast<uint32_t>(*position) };
                return 0;
            }
            const auto low = out.format == vhpiIntVal
                ? std::int64_t { std::numeric_limits<std::int32_t>::min() }
                : out.format == vhpiLongIntVal
                ? std::numeric_limits<std::int64_t>::min()
                : std::int64_t { 0 };
            const auto high = out.format == vhpiIntVal
                ? std::int64_t { std::numeric_limits<std::int32_t>::max() }
                : out.format == vhpiLongIntVal
                ? std::numeric_limits<std::int64_t>::max()
                : out.format == vhpiSmallEnumVal || out.format == vhpiCharVal
                ? std::int64_t { 255 }
                : out.format == vhpiLogicVal
                ? std::int64_t { 8 }
                : std::int64_t { std::numeric_limits<std::int32_t>::max() };
            if (*position < low || *position > high) {
                return fail("the value is outside the range of the format");
            }
            switch (out.format) {
            case vhpiIntVal:
                out.value.intg = static_cast<vhpiIntT>(*position);
                break;
            case vhpiLongIntVal:
                out.value.longintg = *position;
                break;
            case vhpiSmallEnumVal:
                out.value.smallenumv = static_cast<vhpiSmallEnumT>(*position);
                break;
            case vhpiCharVal:
                out.value.ch = static_cast<vhpiCharT>(*position);
                break;
            default:
                out.value.enumv = static_cast<vhpiEnumT>(*position);
                break;
            }
            return 0;
        }
        case vhpiBinStrVal:
        case vhpiOctStrVal:
        case vhpiDecStrVal:
        case vhpiHexStrVal: {
            std::optional<std::string> text;
            if (out.format == vhpiDecStrVal && value.number) {
                text = std::to_string(*value.number);
            } else {
                auto chars = value.chars;
                if (chars.empty() && value.number) {
                    if (const auto binary = binary_chars(*value.number)) {
                        chars = *binary;
                    }
                }
                if (chars.empty()) {
                    return fail("the value has no digit form");
                }
                text = out.format == vhpiBinStrVal
                    ? std::optional<std::string> { chars }
                    : radix_text(chars, out.format);
            }
            if (!text) {
                return fail("the value cannot be shown in that radix");
            }
            const auto size = text->size() + 1U;
            if (!fits(size, text->size(), out.value.str)) {
                return static_cast<int>(size);
            }
            std::memcpy(out.value.str, text->c_str(), size);
            return 0;
        }
        case vhpiLogicVecVal:
        case vhpiEnumVecVal:
        case vhpiSmallEnumVecVal: {
            auto chars = value.chars;
            if (chars.empty() && value.number) {
                if (const auto binary = binary_chars(*value.number)) {
                    chars = *binary;
                }
            }
            if (chars.empty()) {
                return fail("the value has no vector form");
            }
            const auto small = out.format == vhpiSmallEnumVecVal;
            const auto size
                = chars.size() * (small ? sizeof(vhpiSmallEnumT) : sizeof(vhpiEnumT));
            if (!fits(size, chars.size(), out.value.enumvs)) {
                return static_cast<int>(size);
            }
            for (std::size_t index = 0U; index < chars.size(); ++index) {
                int code = 0;
                if (out.format == vhpiLogicVecVal) {
                    const auto found = logic_code(chars[index]);
                    if (!found) {
                        return fail("not a logic character");
                    }
                    code = *found;
                } else if (chars[index] == '0' || chars[index] == '1') {
                    code = chars[index] == '1' ? 1 : 0;
                } else {
                    return fail("not a bit");
                }
                if (small) {
                    out.value.smallenumvs[index]
                        = static_cast<vhpiSmallEnumT>(code);
                } else {
                    out.value.enumvs[index] = static_cast<vhpiEnumT>(code);
                }
            }
            return 0;
        }
        default:
            return fail("unsupported output format");
        }
    }

    // Convert the value of `in` to the format of `out` (IEEE 1076-2019
    // 23.9); the conversions are among the scalar, string and logic vector
    // formats.
    [[nodiscard]] int format_value(const vhpiValueT* const in,
        vhpiValueT* const out)
    {
        if (in == nullptr || out == nullptr) {
            error(vhpiError, "vhpi_format_value: missing value structure");
            return -1;
        }
        const auto value = canonical_value(*in);
        if (!value) {
            error(vhpiError,
                "vhpi_format_value: unsupported input format "
                    + std::to_string(in->format));
            return -1;
        }
        return store_formatted(*value, *out);
    }

    [[nodiscard]] int get_value(const vhpiHandleT handle, vhpiValueT* const value)
    {
        auto* object = object_of(handle);
        if (object == nullptr || value == nullptr) {
            return -1;
        }
        // An indexed or slice name has a value only when it is locally
        // static (IEEE 1076-2019 22.3): operands that are locally static
        // expressions name a part of the prefix like literal ones do.
        if (object->dynamic_scope != nullptr) {
            auto* const resolved = resolve_dynamic_name(*object);
            if (resolved == nullptr) {
                error(vhpiError,
                    object->full_name + " is not a locally static name");
                return -1;
            }
            object = resolved;
        }
        if (object->kind == vhpiTypeConvK && object->type == nullptr) {
            object->type = expression_type(*object);
        }
        // The designated object of an access value exists at run time only,
        // so a derefObj is no locally static name (IEEE 1076-2019 22.3).
        if (object->kind == vhpiDerefObjK) {
            error(vhpiError, "a derefObj is not a locally static name");
            return -1;
        }
        // A null transaction has no value component (IEEE 1076-2019 10.5.2.2).
        if (object->kind == vhpiTransactionK && object->transaction_null) {
            error(vhpiError, "a null transaction has no value");
            return -1;
        }
        // Nor has a driver a null transaction turned off (14.7.2).
        if (object->kind == vhpiDriverK && driver_off(*object)) {
            error(vhpiError, "a disconnected driver has no value");
            return -1;
        }
        return read_value(*object, *value);
    }

    static void store_unsigned(PackedLogic4& target, const std::size_t offset,
        const std::size_t width, const std::uint64_t value)
    {
        for (std::size_t bit = 0U; bit < width; ++bit) {
            const auto set = bit < 64U
                && ((value >> bit) & std::uint64_t { 1 }) != 0U;
            if (target.is_logic9()) {
                target.set_logic9(offset + bit, set ? Logic9::one : Logic9::zero);
            } else {
                target.set(offset + bit, set ? Logic4::one : Logic4::zero);
            }
        }
    }

    static void store_scalar(PackedLogic4& target, const TypeData& data,
        const std::size_t offset, const std::int64_t position)
    {
        if (data.storage == Storage::logic9) {
            target.set_logic9(offset, static_cast<Logic9>(position));
            return;
        }
        store_unsigned(target, offset, data.width,
            static_cast<std::uint64_t>(position));
    }

    // The position of `value`'s scalar as the element type stores it, or
    // nothing when the format does not denote one scalar.
    [[nodiscard]] static std::optional<std::int64_t> scalar_of(
        const vhpiValueT& value)
    {
        switch (value.format) {
        case vhpiIntVal:
            return value.value.intg;
        case vhpiLongIntVal:
            return value.value.longintg;
        case vhpiLogicVal:
        case vhpiEnumVal:
            return static_cast<std::int64_t>(value.value.enumv);
        case vhpiSmallEnumVal:
            return value.value.smallenumv;
        case vhpiCharVal:
            return static_cast<unsigned char>(value.value.ch);
        case vhpiRealVal:
            return static_cast<std::int64_t>(
                std::bit_cast<std::uint64_t>(value.value.real));
        case vhpiPhysVal:
        case vhpiTimeVal:
            return (static_cast<std::int64_t>(value.value.phys.high) << 32)
                | value.value.phys.low;
        default:
            return std::nullopt;
        }
    }

    // Convert `value` into the bits of the element of `whole` that `object`
    // denotes (IEEE 1076-2019 23.26). The buffer size gives the number of
    // array elements written, from the leftmost. False reports an error.
    [[nodiscard]] bool store_value(Object* const object,
        vhpiValueT* const value, PackedLogic4& whole)
    {
        const auto& data = *object->type->type_data;
        const auto width = width_of(*object->type);
        if (object->offset + width > whole.width()) {
            error(vhpiError, object->full_name + " has an unexpected layout");
            return false;
        }
        if (value->format == vhpiPtrVal) {
            // An access value is an opaque handle; only null can be made
            // (IEEE 1076-2019 22.4).
            if (!is_access_type(*object->type) || value->value.ptr != nullptr) {
                error(vhpiError, object->full_name
                        + ": vhpiPtrVal sets an access object to null only");
                return false;
            }
            store_unsigned(whole, object->offset,
                whole.width() - object->offset, 0U);
        } else if (data.storage != Storage::array) {
            const auto position = scalar_of(*value);
            if (!position) {
                error(vhpiError, "unsupported value format "
                        + std::to_string(value->format));
                return false;
            }
            if (data.range && data.storage == Storage::integer
                && (*position < std::min(data.range->left, data.range->right)
                    || *position
                        > std::max(data.range->left, data.range->right))) {
                error(vhpiError, "value out of range for " + object->full_name);
                return false;
            }
            store_scalar(whole, data, object->offset, *position);
        } else {
            if (data.element == nullptr || data.element->type_data == nullptr) {
                error(vhpiError, "array element type is unknown");
                return false;
            }
            const auto& element = *data.element->type_data;
            const auto element_width = width_of(*data.element);
            const auto count = element_width == 0U ? 0U : width / element_width;
            const auto at = [&](const std::size_t position) {
                return object->offset + (count - 1U - position) * element_width;
            };
            const auto buffer = static_cast<std::size_t>(value->bufSize);
            std::size_t elements = 1U;
            switch (value->format) {
            case vhpiLogicVecVal:
            case vhpiEnumVecVal:
                elements = buffer / sizeof(vhpiEnumT);
                break;
            case vhpiSmallEnumVecVal:
                elements = buffer / sizeof(vhpiSmallEnumT);
                break;
            case vhpiIntVecVal:
                elements = buffer / sizeof(vhpiIntT);
                break;
            case vhpiLongIntVecVal:
                elements = buffer / sizeof(vhpiLongIntT);
                break;
            case vhpiRealVecVal:
                elements = buffer / sizeof(vhpiRealT);
                break;
            case vhpiStrVal:
            case vhpiBinStrVal:
                elements = buffer == 0U ? 0U : buffer - 1U;
                break;
            default:
                if (!scalar_of(*value)) {
                    error(vhpiError, "unsupported value format "
                            + std::to_string(value->format));
                    return false;
                }
                // A scalar format gives the value of a one-element array,
                // its element's; it cannot give the value of several
                // elements or of none (IEEE 1076-2019 22.4, 23.28 NOTE; lead
                // decision on a point the LRM leaves unspecified).
                if (count != 1U) {
                    error(vhpiError, "value format "
                            + std::to_string(value->format)
                            + " cannot represent the array value of "
                            + object->full_name);
                    return false;
                }
                break;
            }
            if (elements > count) {
                error(vhpiError, "too many values ("
                        + std::to_string(elements) + ") for "
                        + object->full_name + " with "
                        + std::to_string(count) + " elements");
                return false;
            }
            for (std::size_t position = 0U; position < elements; ++position) {
                std::int64_t scalar { };
                switch (value->format) {
                case vhpiLogicVecVal:
                case vhpiEnumVecVal:
                    scalar = value->value.enumvs[position];
                    break;
                case vhpiSmallEnumVecVal:
                    scalar = value->value.smallenumvs[position];
                    break;
                case vhpiIntVecVal:
                    scalar = value->value.intgs[position];
                    break;
                case vhpiRealVecVal:
                    scalar = static_cast<std::int64_t>(
                        std::bit_cast<std::uint64_t>(
                            value->value.reals[position]));
                    break;
                case vhpiStrVal:
                case vhpiBinStrVal: {
                    const auto character = static_cast<char>(
                        value->value.str[position]);
                    if (element.storage == Storage::logic9) {
                        const auto parsed = runtime::parse_logic9(character);
                        if (!parsed) {
                            error(vhpiError, std::string { "invalid logic value '" }
                                    + character + "'");
                            return false;
                        }
                        scalar = static_cast<std::int64_t>(*parsed);
                    } else if (value->format == vhpiBinStrVal) {
                        scalar = character == '1' ? 1 : 0;
                    } else {
                        scalar = static_cast<unsigned char>(character);
                    }
                    break;
                }
                default:
                    scalar = *scalar_of(*value);
                    break;
                }
                store_scalar(whole, element, at(position), scalar);
            }
        }
        return true;
    }

    // Write `value` into the element of the signal `object` denotes
    // (IEEE 1076-2019 23.26 vhpi_put_value). The buffer size gives the
    // number of array elements written, from the leftmost.
    [[nodiscard]] int put_value(const vhpiHandleT handle, vhpiValueT* const value,
        const vhpiPutValueModeT requested)
    {
        auto* const object = object_of(handle);
        // A release needs no value structure (IEEE 1076-2019 22.5.1).
        if (object == nullptr || (value == nullptr && requested != vhpiRelease)) {
            return 1;
        }
        // A shared variable that is not of a protected type (VHDL-93, 1076-1993
        // 4.3.1.3) is a variable that the kernel keeps in a signal's storage:
        // it is updated at once, without activity on signals, and the
        // propagating mode is the plain one for a variable (IEEE 1076-2019
        // 22.5.1, 22.5.2).
        const Object* shared_root = object;
        while ((shared_root->kind == vhpiIndexedNameK
                   || shared_root->kind == vhpiSelectedNameK
                   || shared_root->kind == vhpiSliceNameK)
            && shared_root->parent != nullptr) {
            shared_root = shared_root->parent;
        }
        const bool shared_variable = object->signal.has_value()
            && shared_root->kind == vhpiVarDeclK
            && shared_root->declaration != nullptr
            && shared_root->declaration->shared;
        const auto mode = shared_variable && requested == vhpiDepositPropagate
            ? vhpiDeposit
            : requested;
        // A variable of a process is updated at once, without activity on
        // signals, so the phases that refuse that allow it (22.5.2).
        auto local = variable_local(*object);
        // A deposit reaches the variable of an outer activation of a
        // recursive call too, in the registers the newer activations saved
        // (22.5.2); a force or release does not.
        std::size_t newer { };
        if (!local && (mode == vhpiDeposit || mode == vhpiDepositPropagate)) {
            if (const auto outer = outer_activation_local(*object)) {
                local = outer->first;
                newer = outer->second;
            }
        }
        if (!local && !shared_variable && (time_step_ended_ || postponed_)) {
            error(vhpiError,
                "cannot create delta cycle during current simulation phase");
            return 1;
        }
        // No update at the end of simulation (IEEE 1076-2019 21.3.7.6).
        if (simulation_ending_) {
            error(vhpiError,
                "cannot update a value in an end-of-simulation callback");
            return 1;
        }
        if (object->kind == vhpiDriverK) {
            return put_driver_value(*object, value, mode);
        }
        const bool call = object->call_slot || object->call_result;
        if ((!object->signal && !call && !local) || object->type == nullptr
            || object->type->type_data == nullptr) {
            error(vhpiError, object->full_name + " cannot be updated");
            return 1;
        }
        // A variable or a subelement of one is forced, which also updates
        // it, or released (22.5.2); the propagating modes are the plain
        // ones for a variable (22.5.1).
        const bool force_local = local
            && (mode == vhpiForce || mode == vhpiForcePropagate);
        if (local && !force_local && mode != vhpiDeposit
            && mode != vhpiDepositPropagate && mode != vhpiRelease) {
            error(vhpiError, object->full_name + " cannot be updated");
            return 1;
        }
        // The program whose registers hold the local: a deposit reaches a
        // shared subprogram program's frame (gate BF P1); a force or
        // release of a local applies to the process's own registers only.
        const auto local_program = local
            ? local_frame_program(*object)
            : runtime::simir::DebugFrameProgram { };
        if (local && local_program.subprogram
            && (force_local || mode == vhpiRelease)) {
            error(vhpiError, object->full_name + " cannot be updated");
            return 1;
        }
        if (local && mode == vhpiRelease) {
            try {
                const auto bits = width_of(*object->type);
                simulation_.release_process_local(local->first, local->second,
                    object->offset, bits);
            } catch (const std::exception& failure) {
                error(vhpiError, object->full_name + " cannot be released: "
                        + failure.what());
                return 1;
            }
            drop_scoped_forces(*object, *local, object->offset,
                width_of(*object->type));
            local_force_event(*object, *local, true);
            return 0;
        }
        // A foreign subprogram writes its formals of mode out or inout and
        // its function result (IEEE 1076-2019 20.4.2, 22.5.5).
        if (call
            && (active_call_ == nullptr
                || (object->call_slot
                    && (*object->call_slot >= active_call_->directions.size()
                        || (active_call_->directions[*object->call_slot]
                                != static_cast<std::uint8_t>(
                                    frontend::PortDirection::Output)
                            && active_call_->directions[*object->call_slot]
                                != static_cast<std::uint8_t>(
                                    frontend::PortDirection::Inout))))
                || mode == vhpiRelease)) {
            error(vhpiError, object->full_name + " cannot be updated");
            return 1;
        }
        // The bounds of an unconstrained array result (IEEE 1076-2019
        // 22.5.5): numElems elements, defined by the puts that follow.
        if (mode == vhpiSizeConstraint) {
            const auto& result = *object->type->type_data;
            if (object->kind != vhpiFuncCallK
                || result.storage != Storage::array || !result.dimensions.empty()
                || result.dimension_count > 1U || result.element == nullptr
                || value->numElems < 0) {
                error(vhpiError, object->full_name
                        + " has no unconstrained array subtype to constrain");
                return 1;
            }
            object->type = array_of_length(
                *object->type, static_cast<std::size_t>(value->numElems));
            active_call_->result = PackedLogic4 {
                std::max<std::size_t>(width_of(*object->type), 1U),
                Logic4::zero };
            return 0;
        }
        if (mode == vhpiRelease) {
            simulation_.release_signal(*object->signal);
            put_force_event(*object, true, false);
            return 0;
        }
        // Writes to elements of a signal in one cycle merge into the value
        // the next update phase applies.
        const bool propagate
            = mode == vhpiDepositPropagate || mode == vhpiForcePropagate;
        const auto pending = !call && !local && propagate
            ? pending_updates_.find(*object->signal)
            : pending_updates_.end();
        PackedLogic4 whole;
        if (local) {
            auto current = read_local(*local, newer, local_program);
            if (!current) {
                error(vhpiError, object->full_name + " has no value yet");
                return 1;
            }
            whole = std::move(*current);
        } else {
            whole = call
                ? call_value(*object).value_or(PackedLogic4 {})
                : pending != pending_updates_.end()
                ? pending->second.value
                : simulation_.read_signal_snapshot(*object->signal);
        }
        if (!store_value(object, value, whole)) {
            return 1;
        }
        if (call) {
            if (object->call_slot) {
                (*active_call_->actuals)[*object->call_slot] = std::move(whole);
            } else {
                active_call_->result = std::move(whole);
                active_call_->has_result = true;
            }
            return 0;
        }
        if (local) {
            try {
                if (force_local) {
                    const auto bits = width_of(*object->type);
                    simulation_.force_process_local(local->first, local->second,
                        whole, object->offset, bits == 0U ? whole.width() : bits);
                    note_scoped_force(*object, *local, whole, object->offset,
                        bits == 0U ? whole.width() : bits);
                    local_force_event(*object, *local, false);
                } else {
                    simulation_.write_process_local(local->first,
                        local->second, whole, newer, local_program);
                }
            } catch (const std::exception& failure) {
                error(vhpiError, object->full_name + " cannot be updated: "
                        + failure.what());
                return 1;
            }
            return 0;
        }
        // The propagating modes take effect in the next signal update phase
        // (IEEE 1076-2019 22.5.3).
        switch (mode) {
        case vhpiForce:
            simulation_.force_signal(*object->signal, std::move(whole));
            absorb_change(*object->signal);
            put_force_event(*object, false, false);
            break;
        case vhpiForcePropagate:
        case vhpiDepositPropagate:
            schedule_update(*object->signal, std::move(whole),
                mode == vhpiForcePropagate);
            if (mode == vhpiForcePropagate) {
                put_force_event(*object, false, true);
            }
            break;
        default:
            // The current value at once: no transaction, no event
            // (22.5.2), no vhpiCbValueChange trigger (21.3.2.2).
            simulation_.deposit_current_value(*object->signal, std::move(whole));
            absorb_change(*object->signal);
            break;
        }
        return 0;
    }

    // A force or release by vhpi_put_value triggers the callbacks on its
    // object (IEEE 1076-2019 21.3.2.3-4): at once, or after the update
    // that applies a propagating force.
    void put_force_event(
        Object& object, const bool release, const bool propagate)
    {
        if (force_token_ == 0U) {
            return;
        }
        const auto whole = simulation_.read_signal_snapshot(*object.signal);
        const auto width = object.type != nullptr ? width_of(*object.type) : 0U;
        ForceEvent event { *object.signal, object.offset,
            width != 0U ? width : whole.width(), release, &object };
        if (propagate) {
            forces_.push_back(event);
        } else {
            deliver_force(event);
        }
    }

    // A deposit or force without propagation is not a value-change trigger
    // (IEEE 1076-2019 21.3.2.2 NOTE 1): the watchers take the new value as
    // already seen.
    void absorb_change(const SignalId signal)
    {
        for (auto* const callback : callbacks_) {
            if (callback->data.reason == vhpiCbValueChange
                && callback->object != nullptr && callback->object->signal
                && *callback->object->signal == signal) {
                callback->last = element_bits(*callback->object);
            }
        }
    }

    // A force takes precedence over a deposit scheduled for the same update
    // (IEEE 1076-2019 22.5.3 NOTE).
    void schedule_update(
        const SignalId signal, PackedLogic4 value, const bool force)
    {
        auto [found, created] = pending_updates_.try_emplace(signal);
        if (!created && found->second.force && !force) {
            return;
        }
        found->second.value = std::move(value);
        found->second.force = force || found->second.force;
        if (!created) {
            return;
        }
        simulation_.schedule_update_task([this, signal] {
            const auto update = pending_updates_.find(signal);
            if (update == pending_updates_.end()) {
                return;
            }
            auto value = std::move(update->second.value);
            const auto force = update->second.force;
            pending_updates_.erase(update);
            if (force) {
                simulation_.force_signal(signal, std::move(value));
            } else {
                simulation_.deposit_signal(signal, std::move(value));
            }
        });
    }

    // --- foreign architectures (IEEE 1076-2019 14.5.1, 20.2.4, 20.4, 20.5) ---------

    // An instance of an architecture decorated with the 'FOREIGN attribute
    // in the form 20.2.4 describes: the model its attribute value names and
    // the placeholder process that holds the drivers its VHPI program
    // creates.
    struct ForeignInstance {
        std::string path;
        const vhdl::ForeignArchitectureBinding* binding { };
        runtime::simir::ProcessId process { };
        ForeignModel* model { };
        // The processStmts vhpi_create made. The first owns its drivers
        // through the placeholder process; each later one, and each driver
        // made with no process, has a run-time owner of its own.
        std::vector<Object*> created;
        // The (signal, offset) pairs each created process has a driver for.
        std::map<const Object*, std::set<std::pair<SignalId, std::size_t>>>
            driven;
    };

    using ForeignFunction = decltype(vhpiForeignDataT::elabf);

    [[nodiscard]] const vhdl::ForeignArchitectureBinding* foreign_binding(
        const vhdl::Unit* const unit)
    {
        if (unit == nullptr) {
            return nullptr;
        }
        auto [found, inserted] = foreign_bindings_.try_emplace(unit);
        if (inserted) {
            found->second = vhdl::foreign_architecture_binding(*unit);
        }
        return found->second ? &*found->second : nullptr;
    }

    // The instances of foreign architectures, in elaboration order, with
    // the placeholder process elaboration made for each.
    void collect_foreign_instances()
    {
        if (foreign_collected_) {
            return;
        }
        foreign_collected_ = true;
        constexpr std::string_view suffix
            = elaboration::vhdl_foreign_architecture_process_suffix;
        std::unordered_map<std::string, runtime::simir::ProcessId> placeholders;
        for (const auto& occurrence : design_.processes()) {
            if (occurrence.name.size() > suffix.size()
                && occurrence.name.ends_with(suffix)) {
                placeholders.emplace(
                    occurrence.name.substr(
                        0U, occurrence.name.size() - suffix.size()),
                    static_cast<runtime::simir::ProcessId>(
                        occurrence.runtime_index));
            }
        }
        if (placeholders.empty()) {
            return;
        }
        for (const auto& instance : design_.instances()) {
            const std::string path { design_.path(instance.path) };
            const auto placeholder = placeholders.find(path);
            if (placeholder == placeholders.end()) {
                continue;
            }
            const auto& specialization = design_.specializations().at(
                instance.specialization.value());
            const auto* const binding
                = foreign_binding(unit_for(specialization.unit));
            if (binding == nullptr) {
                continue;
            }
            ForeignInstance entry;
            entry.path = path;
            entry.binding = binding;
            entry.process = placeholder->second;
            foreign_instances_.push_back(std::move(entry));
        }
    }

    // Upon completion of registration, each foreign architecture of the
    // design needs the execution function of its model (IEEE 1076-2019
    // 20.2.4.2). The elaboration function is optional.
    [[nodiscard]] bool verify_foreign_architectures(
        diagnostic::Engine& diagnostics)
    {
        collect_foreign_instances();
        bool complete = true;
        for (auto& entry : foreign_instances_) {
            const auto found = std::ranges::find_if(foreign_models_,
                [&](const auto& stored) {
                    return stored->data.kind == vhpiArchF
                        && stored->direct == entry.binding->direct
                        && stored->library == entry.binding->library
                        && stored->model == entry.binding->model
                        && stored->elaboration == entry.binding->elaboration
                        && stored->execution == entry.binding->execution;
                });
            if (found != foreign_models_.end()
                && (*found)->data.execf != nullptr) {
                entry.model = found->get();
                continue;
            }
            complete = false;
            diagnostics.error("FSIM-VHPI-LOAD-001",
                "foreign architecture instance '" + entry.path
                    + "' (attribute FOREIGN \""
                    + entry.binding->value
                    + "\") has no registered foreign architecture with an "
                      "execution function: "
                    + (entry.binding->direct
                            ? std::string { "its VHPIDIRECT entry points "
                                            "were not bound" }
                            : "register vhpiArchF with library '"
                                + entry.binding->library + "' and model '"
                                + entry.binding->model + "' with a "
                                  "--vhpi module"));
        }
        return complete;
    }

    // The symbol of an object library for a standard direct binding
    // (IEEE 1076-2019 20.2.4.3). A path is interpreted as a registry
    // library name is (see registry_library) relative to the working
    // directory; a null specifier finds the symbol in the loaded VHPI
    // libraries, then in the program and its global libraries.
    [[nodiscard]] void* direct_symbol(const std::string& library,
        const std::string& name, std::string& error)
    {
        if (library == "null") {
            for (const auto& [stem, loaded] : module_libraries_) {
                if (auto* const symbol = loaded->symbol(name, error)) {
                    return symbol;
                }
            }
            if (auto* const symbol
                = platform::DynamicLibrary::default_symbol(name)) {
                return symbol;
            }
            error = "not found in the loaded VHPI libraries or the program";
            return nullptr;
        }
        std::error_code status;
        auto* const loaded = registry_library(
            library, std::filesystem::current_path(status), error);
        return loaded != nullptr ? loaded->symbol(name, error) : nullptr;
    }

    // The foreign model of a standard direct binding, registered on first
    // use with the entry points the object library provides; null, with a
    // diagnostic, when one is missing (IEEE 1076-2019 20.2.4.3). The
    // model is identified by its library, model name and functions, as two
    // architectures of one name may bind different functions.
    [[nodiscard]] ForeignModel* bind_direct_model(
        diagnostic::Engine& diagnostics, const vhpiForeignKindT kind,
        const std::string& library, const std::string& model,
        const std::string& elaboration, const std::string& execution,
        const std::string& subject)
    {
        const auto found = std::ranges::find_if(foreign_models_,
            [&](const auto& stored) {
                return stored->direct && stored->data.kind == kind
                    && stored->library == library && stored->model == model
                    && stored->elaboration == elaboration
                    && stored->execution == execution;
            });
        if (found != foreign_models_.end()) {
            return found->get();
        }
        const auto fail = [&](const std::string& what,
                              const std::string& error) -> ForeignModel* {
            diagnostics.error("FSIM-VHPI-LOAD-001",
                "cannot bind " + subject + " to object library '" + library
                    + "' (VHPIDIRECT): " + what + ": " + error);
            return nullptr;
        };
        std::string error;
        auto* const execf = direct_symbol(library, execution, error);
        if (execf == nullptr) {
            return fail("no execution function '" + execution + "'", error);
        }
        void* elabf { };
        if (!elaboration.empty()) {
            elabf = direct_symbol(library, elaboration, error);
            if (elabf == nullptr) {
                return fail(
                    "no elaboration function '" + elaboration + "'", error);
            }
        }
        auto stored = std::make_unique<ForeignModel>();
        stored->library = library;
        stored->model = model;
        stored->direct = true;
        stored->elaboration = elaboration;
        stored->execution = execution;
        stored->data.kind = kind;
        stored->data.libraryName = stored->library.data();
        stored->data.modelName = stored->model.data();
        stored->data.elabf = reinterpret_cast<ForeignFunction>(elabf);
        stored->data.execf = reinterpret_cast<ForeignFunction>(execf);
        foreign_models_.push_back(std::move(stored));
        (void)to_handle(foreign_models_.back().get());
        return foreign_models_.back().get();
    }

    // Bind each standard direct binding of the design: the foreign
    // architectures of its instances and the foreign subprograms it calls
    // (IEEE 1076-2019 20.2.4.3). Their models register with the library
    // path and the architecture or designator name, as a model registered
    // by a VHPI program does (23.14).
    [[nodiscard]] bool bind_direct_foreign(diagnostic::Engine& diagnostics)
    {
        collect_foreign_instances();
        bool complete = true;
        for (const auto& entry : foreign_instances_) {
            if (!entry.binding->direct) {
                continue;
            }
            complete = bind_direct_model(diagnostics, vhpiArchF,
                           entry.binding->library, entry.binding->model,
                           entry.binding->elaboration,
                           entry.binding->execution,
                           "foreign architecture instance '" + entry.path
                               + "' (attribute FOREIGN \""
                               + entry.binding->value + "\")")
                    != nullptr
                && complete;
        }
        // Compiled code is read for call identities only when the analyzed
        // design declares a foreign subprogram.
        std::set<std::string> calls;
        if (design_has_vhdl_foreign_subprogram(simulation_)) {
            visit_foreign_calls(simulation_,
                [&](const std::string_view identity) {
                    const auto fields = split_identity(identity);
                    if (fields.size() > 6U && fields[6].starts_with('=')) {
                        calls.emplace(identity);
                    }
                    return true;
                });
        }
        for (const auto& identity : calls) {
            const auto fields = split_identity(identity);
            std::uint32_t value { };
            const auto declaration = std::from_chars(fields[3].data(),
                fields[3].data() + fields[3].size(), value).ec == std::errc { }
                ? hir_.find_declaration(
                    semantic::DeclarationId::from_index(value))
                : nullptr;
            const auto kind = declaration != nullptr
                    && declaration->form == vhdl::DeclarationForm::procedure
                ? vhpiProcF
                : vhpiFuncF;
            complete = bind_direct_model(diagnostics, kind,
                           std::string { fields[0] }, std::string { fields[1] },
                           { }, std::string { fields[6].substr(1U) },
                           "foreign subprogram '" + std::string { fields[2] }
                               + "'")
                    != nullptr
                && complete;
        }
        return complete;
    }

    // The region object of an elaborated instance, found by its path.
    [[nodiscard]] Object* region_at(const std::string& path)
    {
        // The lookup is the tool's own; it leaves the error state as it was.
        const auto had_error = has_error_;
        const auto severity = error_severity_;
        auto message = error_message_;
        auto* const handle = handle_by_name(path.c_str(), nullptr);
        auto* const found = handle != nullptr ? object_of(handle) : nullptr;
        has_error_ = had_error;
        error_severity_ = severity;
        error_message_ = std::move(message);
        return found;
    }

    // Call the elaboration or execution function of a foreign architecture
    // as a callback for `instance` (IEEE 1076-2019 20.4.1, 20.5).
    void call_foreign(const ForeignFunction function, const int32_t reason,
        Object& instance)
    {
        vhpiCbDataT data { };
        data.reason = reason;
        data.cb_rtn = function;
        data.obj = to_handle(&instance);
        auto* const previous = dispatching_;
        dispatching_ = data.obj;
        {
            Scope scope { *this };
            data.cb_rtn(&data);
        }
        dispatching_ = previous;
    }

    // The elaboration phase (IEEE 1076-2019 20.4.1): the start-of-
    // elaboration callbacks, the elaboration function of each foreign
    // architecture instance where its statement part would be elaborated
    // (14.5.1), then the end-of-elaboration callbacks. fsim elaborates
    // before it loads a tool, so the phase runs again, over the elaborated
    // design, when the simulation starts.
    void elaborate_foreign_architectures()
    {
        phase_ = vhpiElaborationPhase;
        dispatch(vhpiCbStartOfElaboration);
        for (auto& entry : foreign_instances_) {
            if (entry.model == nullptr || entry.model->data.elabf == nullptr) {
                continue;
            }
            if (auto* const region = region_at(entry.path)) {
                call_foreign(entry.model->data.elabf,
                    vhpiCbStartOfElaboration, *region);
            }
        }
        dispatch(vhpiCbEndOfElaboration);
    }

    // Step g) of the initialization phase (IEEE 1076-2019 14.7.5.2).
    void execute_foreign_architectures()
    {
        for (auto& entry : foreign_instances_) {
            if (entry.model == nullptr || entry.model->data.execf == nullptr) {
                continue;
            }
            if (auto* const region = region_at(entry.path)) {
                call_foreign(entry.model->data.execf,
                    vhpiCbStartOfInitialization, *region);
            }
        }
    }

    // The foreign architecture instance an archBody or an instance object
    // stands for.
    [[nodiscard]] std::optional<std::size_t> foreign_index_of(
        const Object& object)
    {
        const Object* const region = object.kind == vhpiArchBodyK
            ? object.instance
            : is_region(object) && object.generate == nullptr ? &object
                                                              : nullptr;
        if (region == nullptr) {
            return std::nullopt;
        }
        for (std::size_t index { }; index < foreign_instances_.size();
             ++index) {
            if (foreign_instances_[index].path == region->path) {
                return index;
            }
        }
        return std::nullopt;
    }

    // The object a name of a part of a signal is a part of: the declared
    // signal.
    [[nodiscard]] static const Object* declared_signal_root(
        const Object& object) noexcept
    {
        const Object* root = object.basic != nullptr ? object.basic : &object;
        while (root->parent != nullptr
            && (root->kind == vhpiIndexedNameK
                || root->kind == vhpiSelectedNameK
                || root->kind == vhpiSliceNameK)) {
            root = root->parent;
        }
        return root;
    }

    // Whether two drivers, or signals, are for subelements of one declared
    // signal (IEEE 1076-2019 23.6).
    [[nodiscard]] static bool same_declared_signal(
        const Object& left, const Object& right) noexcept
    {
        const auto* const first = declared_signal_root(left);
        const auto* const second = declared_signal_root(right);
        return first == second
            || (first->declaration != nullptr
                && first->declaration == second->declaration
                && declaring_region(*first) == declaring_region(*second));
    }

    // vhpi_create of a foreign process or driver (IEEE 1076-2019 23.6).
    [[nodiscard]] vhpiHandleT create_foreign(const vhpiClassKindT kind,
        const vhpiHandleT first, const vhpiHandleT second)
    {
        if (phase_ != vhpiElaborationPhase && phase_ != vhpiInitializationPhase
            && phase_ != vhpiSimulationPhase) {
            error(vhpiError, "vhpi_create of a process or driver is available "
                             "only during the elaboration, initialization and "
                             "simulation phases");
            return nullptr;
        }
        collect_foreign_instances();
        auto* const owner = object_of(first);
        if (owner == nullptr) {
            return nullptr;
        }
        if (kind == vhpiProcessStmtK) {
            if (second != nullptr) {
                error(vhpiError, "vhpi_create: handle2 shall be NULL for a "
                                 "process");
                return nullptr;
            }
            const auto index = foreign_index_of(*owner);
            if (!index) {
                error(vhpiError, "vhpi_create: handle1 shall be an archBody "
                                 "whose IsForeign property is vhpiTrue");
                return nullptr;
            }
            auto& entry = foreign_instances_[*index];
            // The names of a created process are not specified (23.6).
            std::string name { "foreign_process" };
            runtime::simir::ProcessId runtime_owner = entry.process;
            if (!entry.created.empty()) {
                name += "_" + std::to_string(entry.created.size() + 1U);
                try {
                    runtime_owner
                        = simulation_.add_foreign_driver_owner(entry.process);
                } catch (const std::exception& failure) {
                    error(vhpiError, std::string { "vhpi_create: " }
                            + failure.what());
                    return nullptr;
                }
            }
            auto* const process
                = make_object(vhpiProcessStmtK, name, nullptr);
            process->foreign = index;
            process->foreign_owner = runtime_owner;
            process->foreign_process = true;
            if (auto* const region = region_at(entry.path)) {
                process->full_name = region->full_name + ":" + process->name;
                process->full_case_name
                    = region->full_case_name + ":" + process->case_name;
            }
            entry.created.push_back(process);
            return to_handle(process);
        }
        // A driver for a basic signal (23.6).
        if (!is_signal_object(*owner) || owner->type->type_data->storage
                == Storage::array
            || owner->type->type_data->storage == Storage::record) {
            error(vhpiError, "vhpi_create: handle1 shall be a basic signal");
            return nullptr;
        }
        Object* process = nullptr;
        if (second != nullptr) {
            process = object_of(second);
            if (process == nullptr) {
                return nullptr;
            }
            if (!process->foreign_process) {
                error(vhpiError, "vhpi_create: handle2 shall be a processStmt "
                                 "whose IsForeign property is vhpiTrue");
                return nullptr;
            }
        }
        // The instance that declares the signal drives it; a port of mode
        // out, inout or buffer or a signal of the architecture.
        const auto index = foreign_index_of_region(declaring_region(*owner));
        const auto* const root = declared_signal_root(*owner);
        const auto* const declaration = root->declaration;
        const bool drivable = declaration != nullptr
            && (declaration->form == vhdl::DeclarationForm::signal
                || (declaration->form == vhdl::DeclarationForm::port
                    && (declaration->direction == vhdl::Direction::output
                        || declaration->direction == vhdl::Direction::inout
                        || declaration->direction
                            == vhdl::Direction::buffer)));
        if (!index || !drivable) {
            error(vhpiError, "vhpi_create: " + owner->full_name
                    + " is not a signal or an out, inout or buffer port of a "
                      "foreign architecture instance");
            return nullptr;
        }
        auto& entry = foreign_instances_[*index];
        if (process != nullptr) {
            if (process->foreign != index) {
                error(vhpiError, "vhpi_create: the process belongs to another "
                                 "foreign architecture instance");
                return nullptr;
            }
            // A process has one driver for a basic signal (23.6).
            if (!entry.driven[process]
                     .emplace(*owner->signal, owner->offset)
                     .second) {
                error(vhpiError, "vhpi_create: the process already has a "
                                 "driver for " + owner->full_name);
                return nullptr;
            }
        }
        // A driver of no process is a source of its own.
        std::optional<runtime::simir::ProcessId> driver_owner;
        if (process != nullptr) {
            driver_owner = process->foreign_owner;
        } else {
            try {
                driver_owner = simulation_.add_foreign_driver_owner(
                    entry.process);
            } catch (const std::exception& failure) {
                error(vhpiError, std::string { "vhpi_create: " }
                        + failure.what());
                return nullptr;
            }
        }
        try {
            simulation_.add_foreign_driver(
                driver_owner.value_or(entry.process), *owner->signal);
        } catch (const std::exception& failure) {
            error(vhpiError, std::string { "vhpi_create: " } + failure.what());
            return nullptr;
        }
        auto* const driver = make_object(vhpiDriverK, "", process);
        driver->foreign_owner = driver_owner;
        driver->basic = canonical_basic(*owner);
        driver->signal = owner->signal;
        driver->offset = owner->offset;
        driver->type = owner->type;
        driver->foreign = index;
        driver->created_driver = true;
        if (process != nullptr) {
            process->lists[ListKind::drivers].push_back(driver);
        }
        created_drivers_.push_back(driver);
        return to_handle(driver);
    }

    [[nodiscard]] std::optional<std::size_t> foreign_index_of_region(
        const Object* const region)
    {
        if (region == nullptr) {
            return std::nullopt;
        }
        for (std::size_t index { }; index < foreign_instances_.size();
             ++index) {
            if (foreign_instances_[index].path == region->path) {
                return index;
            }
        }
        return std::nullopt;
    }

    // The scalar value `index` of an array value structure, as a value of
    // the matching scalar format (IEEE 1076-2019 23.34).
    [[nodiscard]] bool element_of(const vhpiValueT& vector,
        const std::size_t index, const Storage storage, vhpiValueT& element)
    {
        element = vector;
        std::size_t count { };
        const auto buffer = static_cast<std::size_t>(vector.bufSize);
        switch (vector.format) {
        case vhpiLogicVecVal:
            element.format = vhpiLogicVal;
            count = buffer / sizeof(vhpiEnumT);
            if (index < count) {
                element.value.enumv = vector.value.enumvs[index];
            }
            break;
        case vhpiEnumVecVal:
            element.format = vhpiEnumVal;
            count = buffer / sizeof(vhpiEnumT);
            if (index < count) {
                element.value.enumv = vector.value.enumvs[index];
            }
            break;
        case vhpiSmallEnumVecVal:
            element.format = vhpiSmallEnumVal;
            count = buffer / sizeof(vhpiSmallEnumT);
            if (index < count) {
                element.value.smallenumv = vector.value.smallenumvs[index];
            }
            break;
        case vhpiIntVecVal:
            element.format = vhpiIntVal;
            count = buffer / sizeof(vhpiIntT);
            if (index < count) {
                element.value.intg = vector.value.intgs[index];
            }
            break;
        case vhpiLongIntVecVal:
            element.format = vhpiLongIntVal;
            count = buffer / sizeof(vhpiLongIntT);
            if (index < count) {
                element.value.longintg = vector.value.longintgs[index];
            }
            break;
        case vhpiRealVecVal:
            element.format = vhpiRealVal;
            count = buffer / sizeof(vhpiRealT);
            if (index < count) {
                element.value.real = vector.value.reals[index];
            }
            break;
        case vhpiStrVal:
        case vhpiBinStrVal:
            // A character is a logic value of a logic type, a bit otherwise.
            count = buffer == 0U ? 0U : buffer - 1U;
            if (index < count) {
                const auto character
                    = static_cast<char>(vector.value.str[index]);
                element.format = vhpiEnumVal;
                if (storage == Storage::logic9) {
                    const auto parsed = runtime::parse_logic9(character);
                    if (!parsed) {
                        return false;
                    }
                    element.value.enumv = static_cast<vhpiEnumT>(*parsed);
                } else if (character == '0' || character == '1') {
                    element.value.enumv = static_cast<vhpiEnumT>(
                        character == '1' ? 1 : 0);
                } else {
                    return false;
                }
            }
            break;
        default:
            break;
        }
        return index < count;
    }

    // The bits a value gives a driver of a basic signal: the driver's
    // current value with the bits of its signal part replaced.
    [[nodiscard]] std::optional<PackedLogic4> driver_update(
        Object& driver, vhpiValueT& value)
    {
        const auto process = driver_process(driver);
        if (!process || !driver.signal || driver.type == nullptr
            || driver.type->type_data == nullptr) {
            error(vhpiError, "the driver has no process");
            return std::nullopt;
        }
        PackedLogic4 whole;
        try {
            whole = simulation_.read_driver(*process, *driver.signal);
        } catch (const std::exception& failure) {
            error(vhpiError, std::string { "cannot read the driver: " }
                    + failure.what());
            return std::nullopt;
        }
        if (!store_value(&driver, &value, whole)) {
            return std::nullopt;
        }
        return whole.extract_bits(driver.offset, width_of(*driver.type));
    }

    // vhpi_put_value on a driver (IEEE 1076-2019 22.5.4).
    [[nodiscard]] int put_driver_value(Object& driver, vhpiValueT* const value,
        const vhpiPutValueModeT mode)
    {
        if (!driver.created_driver) {
            error(vhpiError, "an ordinary driver has no vhpiWrite access");
            return 1;
        }
        if (phase_ != vhpiInitializationPhase
            && phase_ != vhpiSimulationPhase) {
            error(vhpiError, "a driver is updated during the initialization "
                             "and simulation phases only");
            return 1;
        }
        const auto process = driver_process(driver);
        if (!process || !driver.signal || driver.type == nullptr) {
            error(vhpiError, "the driver has no process");
            return 1;
        }
        const auto width = width_of(*driver.type);
        try {
            if (mode == vhpiRelease) {
                simulation_.release_foreign_driver(
                    *process, *driver.signal, driver.offset, width);
                return 0;
            }
            if (mode != vhpiDeposit && mode != vhpiDepositPropagate
                && mode != vhpiForce && mode != vhpiForcePropagate) {
                error(vhpiError, "a driver takes the update modes vhpiDeposit, "
                                 "vhpiDepositPropagate, vhpiForce, "
                                 "vhpiForcePropagate and vhpiRelease");
                return 1;
            }
            auto update = driver_update(driver, *value);
            if (!update) {
                return 1;
            }
            if (mode == vhpiForce || mode == vhpiForcePropagate) {
                simulation_.force_foreign_driver(*process, *driver.signal,
                    std::move(*update), driver.offset,
                    mode == vhpiForcePropagate);
            } else if (mode == vhpiDeposit) {
                simulation_.deposit_foreign_driver(*process, *driver.signal,
                    std::move(*update), driver.offset);
            } else {
                // The deposit reaches the driver in the update phase of the
                // cycle: a transaction with no delay.
                simulation_.schedule_foreign_transaction(*process,
                    *driver.signal, std::move(*update), driver.offset, 0U,
                    0U, false);
            }
        } catch (const std::exception& failure) {
            error(vhpiError, std::string { "the driver cannot be updated: " }
                    + failure.what());
            return 1;
        }
        return 0;
    }

    // vhpi_schedule_transaction (IEEE 1076-2019 22.6, 23.34).
    [[nodiscard]] int schedule_transaction(const vhpiHandleT target,
        vhpiValueT* const values, const uint32_t count, vhpiTimeT* const delay,
        const vhpiDelayModeT mode, vhpiTimeT* const rejection)
    {
        auto* const object = object_of(target);
        if (object == nullptr) {
            return 1;
        }
        if (object->kind != vhpiDriverK
            && object->kind != vhpiDriverCollectionK) {
            error(vhpiError, "vhpi_schedule_transaction needs a driver or a "
                             "driverCollection");
            return 1;
        }
        std::vector<Object*> drivers;
        if (object->kind == vhpiDriverK) {
            drivers.push_back(object);
        } else {
            drivers = object->lists[ListKind::members];
        }
        // Each driver needs vhpiWrite access (23.34).
        if (std::ranges::any_of(drivers, [](const Object* const driver) {
                return !driver->created_driver;
            })) {
            error(vhpiError, "a driver without vhpiWrite access cannot take a "
                             "transaction");
            return 1;
        }
        if ((phase_ != vhpiInitializationPhase && phase_ != vhpiSimulationPhase)
            || time_step_ended_ || postponed_ || simulation_ending_) {
            error(vhpiError, "cannot schedule a transaction during the "
                             "current simulation phase");
            return 1;
        }
        if (values == nullptr) {
            // A null transaction disconnects the driver of a guarded signal
            // (IEEE 1076-2019 10.5.2.2, 23.34); it takes the delay and no
            // value. The driver of an unguarded signal cannot be
            // disconnected, which is the 23.34 error.
            const std::uint64_t ticks
                = delay != nullptr ? from_vhpi_time(*delay) : 0U;
            if (drivers.empty()) {
                error(vhpiError, "no driver to disconnect");
                return 1;
            }
            try {
                for (const auto* const driver : drivers) {
                    if (!simulation_.disconnect_foreign_driver(
                            *driver_process(*driver), *driver->signal,
                            ticks)) {
                        error(vhpiError, "a null transaction needs a driver "
                                         "for a guarded signal");
                        return 1;
                    }
                }
            } catch (const std::exception& failure) {
                error(vhpiError,
                    std::string { "cannot schedule the null transaction: " }
                        + failure.what());
                return 1;
            }
            return 0;
        }
        if (count == 0U || drivers.empty()) {
            error(vhpiError, "no value to schedule");
            return 1;
        }
        if (mode != vhpiInertial && mode != vhpiTransport) {
            error(vhpiError, "unknown delay mode");
            return 1;
        }
        // The delay and the rejection limit count resolution limits, which
        // are simulation ticks (22.2.7).
        const std::uint64_t ticks = delay != nullptr ? from_vhpi_time(*delay) : 0U;
        std::uint64_t limit = ticks;
        if (mode == vhpiInertial && rejection != nullptr) {
            limit = from_vhpi_time(*rejection);
            if (limit > ticks) {
                error(vhpiError, "the pulse rejection limit exceeds the delay");
                return 1;
            }
        }
        // The value of each driver, before any transaction is scheduled.
        std::vector<PackedLogic4> updates;
        updates.reserve(drivers.size());
        for (std::size_t index { }; index < drivers.size(); ++index) {
            vhpiValueT element { };
            vhpiValueT* source = nullptr;
            if (count == drivers.size()) {
                source = &values[index];
            } else if (count == 1U && drivers.size() > 1U) {
                if (!element_of(values[0], index,
                        drivers[index]->type->type_data->storage, element)) {
                    error(vhpiError, "the value has fewer elements than the "
                                     "collection has drivers");
                    return 1;
                }
                source = &element;
            } else if (drivers.size() == 1U) {
                source = &values[0];
            } else {
                error(vhpiError, "the number of values does not fit the "
                                 "drivers");
                return 1;
            }
            auto update = driver_update(*drivers[index], *source);
            if (!update) {
                return 1;
            }
            updates.push_back(std::move(*update));
        }
        try {
            for (std::size_t index { }; index < drivers.size(); ++index) {
                const auto& driver = *drivers[index];
                simulation_.schedule_foreign_transaction(
                    *driver_process(driver), *driver.signal,
                    std::move(updates[index]), driver.offset, ticks, limit,
                    mode == vhpiTransport);
            }
        } catch (const std::exception& failure) {
            error(vhpiError, std::string { "cannot schedule the transaction: " }
                    + failure.what());
            return 1;
        }
        return 0;
    }

    // --- foreign subprograms -------------------------------------------------------

    [[nodiscard]] vhpiHandleT register_foreign(vhpiForeignDataT* const data)
    {
        // IEEE 1076-2019 23.30: errors.
        if (phase_ != vhpiRegistrationPhase) {
            error(vhpiError,
                "vhpi_register_foreignf is available only during the "
                "registration phase");
            return nullptr;
        }
        if (data != nullptr && data->kind == vhpiLibF) {
            error(vhpiError, "a library of foreign models cannot be registered "
                    "with vhpi_register_foreignf");
            return nullptr;
        }
        if (data == nullptr || data->libraryName == nullptr
            || data->modelName == nullptr) {
            error(vhpiError, "foreign model data is incomplete");
            return nullptr;
        }
        if ((data->kind == vhpiProcF || data->kind == vhpiFuncF)
            && data->execf == nullptr) {
            error(vhpiError, "a foreign subprogram needs an execution function");
            return nullptr;
        }
        const std::string_view library { data->libraryName };
        const std::string_view model { data->modelName };
        // A foreign model is identified by its library and model name; a
        // foreign application may be registered again (IEEE 1076-2019
        // 20.2.1).
        const auto is_model = [](const vhpiForeignKindT kind) {
            return kind == vhpiArchF || kind == vhpiFuncF || kind == vhpiProcF;
        };
        if (is_model(data->kind)
            && std::ranges::any_of(foreign_models_, [&](const auto& stored) {
                   return is_model(stored->data.kind)
                       && stored->library == library && stored->model == model;
               })) {
            error(vhpiError, "foreign model '" + std::string { library } + " "
                    + std::string { model } + "' is already registered");
            return nullptr;
        }
        auto stored = std::make_unique<ForeignModel>();
        stored->library = std::string { library };
        stored->model = std::string { model };
        stored->data = *data;
        stored->data.libraryName = stored->library.data();
        stored->data.modelName = stored->model.data();
        foreign_models_.push_back(std::move(stored));
        return to_handle(foreign_models_.back().get());
    }

    [[nodiscard]] int foreign_info(const vhpiHandleT handle,
        vhpiForeignDataT* const data)
    {
        auto* const base = handle_of(handle);
        if (base == nullptr || base->tag != HandleTag::foreign
            || data == nullptr) {
            error(vhpiError, "handle is not a foreign model");
            return 1;
        }
        *data = static_cast<ForeignModel&>(*base).data;
        return 0;
    }

    // The value of a formal or the result of the running foreign call.
    [[nodiscard]] std::optional<PackedLogic4> call_value(const Object& object)
    {
        if (active_call_ == nullptr) {
            return std::nullopt;
        }
        if (object.call_slot) {
            return *object.call_slot < active_call_->actuals->size()
                ? std::optional { (*active_call_->actuals)[*object.call_slot] }
                : std::nullopt;
        }
        return active_call_->result;
    }

    // The subtype of a formal: an unconstrained array formal takes its
    // actual's length, indexed from its index subtype's left bound
    // (IEEE 1076-2019 5.3.2.2).
    [[nodiscard]] Object* formal_type(
        const vhdl::Declaration& formal, const std::size_t width)
    {
        auto* const type = formal.subtype
            ? subtype_object(*formal.subtype, nullptr)
            : nullptr;
        if (type == nullptr || type->type_data == nullptr) {
            return type;
        }
        const auto& data = *type->type_data;
        if (data.storage != Storage::array || data.element == nullptr
            || (!data.unconstrained && !data.dimensions.empty())
            || data.dimension_count > 1U) {
            return type;
        }
        const auto element = width_of(*data.element);
        if (element == 0U || width % element != 0U) {
            return type;
        }
        return array_of_length(*type, width / element);
    }

    // A one-dimensional array subtype of `count` elements indexed from its
    // index subtype's left bound.
    [[nodiscard]] Object* array_of_length(
        Object& type, const std::size_t count)
    {
        const auto& data = *type.type_data;
        const auto* const index = data.index_types.empty()
            ? nullptr
            : data.index_types.front();
        const auto left = index != nullptr && index->type_data != nullptr
                && index->type_data->range
            ? index->type_data->range->left
            : 0;
        auto* const result = constrained(type);
        result->type_data->dimensions = { Range { left,
            left + static_cast<std::int64_t>(count) - 1, false } };
        result->type_data->unconstrained = false;
        return result;
    }

    // An access type or a subtype of one (IEEE 1076-2019 22.4).
    [[nodiscard]] static bool is_access_type(const Object& type)
    {
        return type.type_data != nullptr && type.type_data->base != nullptr
            && type.type_data->base->kind == vhpiAccessTypeDeclK;
    }

    // Run the execution function of a foreign subprogram for one call
    // (IEEE 1076-2019 20.4.2). `identity` is
    // `<library>\t<model>\t<name>\t<declaration>\t<scope>\t<result width>`,
    // followed by `\t=<execution function>` for a direct binding; each name
    // is `<formal>\t<declaration>`. A STRING result comes back in the
    // trailing string actual whose role is `string_result`.
    [[nodiscard]] PackedLogic4 foreign_call(const std::string_view identity,
        std::vector<PackedLogic4>& actuals, std::vector<std::string>& strings,
        const std::span<const std::string> names,
        const std::span<const runtime::simir::CallActualRole> roles,
        const std::span<const std::uint8_t> directions)
    {
        const auto fields = split_identity(identity);
        if (fields.size() < 4U) {
            throw std::runtime_error { "malformed foreign subprogram call" };
        }
        // A standard direct binding names its execution function in the
        // seventh field (20.2.4.3).
        const bool direct = fields.size() > 6U && fields[6].starts_with('=');
        const auto found = std::ranges::find_if(foreign_models_,
            [&](const auto& stored) {
                return (stored->data.kind == vhpiProcF
                           || stored->data.kind == vhpiFuncF)
                    && stored->library == fields[0]
                    && stored->model == fields[1]
                    && stored->direct == direct
                    && (!direct || stored->execution == fields[6].substr(1U));
            });
        if (found == foreign_models_.end()) {
            throw std::runtime_error { "foreign subprogram '"
                + std::string { fields[2] } + "' (VHPI "
                + std::string { fields[0] } + " " + std::string { fields[1] }
                + ") has no registered execution function" };
        }
        const auto declaration = [&](const std::string_view text)
            -> const vhdl::Declaration* {
            std::uint32_t value { };
            const auto [last, failure] = std::from_chars(
                text.data(), text.data() + text.size(), value);
            if (failure != std::errc { } || last != text.data() + text.size()) {
                return nullptr;
            }
            return hir_.find_declaration(
                semantic::DeclarationId::from_index(value));
        };
        const auto* const callable = declaration(fields[3]);
        const bool function = callable != nullptr
            ? callable->form == vhdl::DeclarationForm::function
            : found->get()->data.kind == vhpiFuncF;
        auto* const call = make_object(
            function ? vhpiFuncCallK : vhpiSeqProcCallStmtK,
            upper(fields[2]), nullptr);
        auto* const region = root();
        call->full_name = (region != nullptr ? region->full_name : std::string {})
            + ":" + call->name;
        call->full_case_name = call->full_name;
        call->call_result = function;
        if (function && callable != nullptr && callable->callable
            && callable->callable->return_type) {
            call->type = subtype_object(*callable->callable->return_type, nullptr);
        }
        const bool text_result = runtime::simir::last_call_actual_is(
            roles, names.size(), runtime::simir::CallActualRole::string_result);
        const auto formals = names.size() - (text_result ? 1U : 0U);
        std::size_t expected_width { };
        if (fields.size() > 5U) {
            const auto field = fields[5];
            (void)std::from_chars(
                field.data(), field.data() + field.size(), expected_width);
        }
        auto& parameters = call->lists[ListKind::param_decls];
        for (std::size_t index = 0U;
             index < formals && index < actuals.size(); ++index) {
            const auto name = std::string_view { names[index] };
            const auto tab = name.find('\t');
            const auto* const formal = tab == std::string_view::npos
                ? nullptr
                : declaration(name.substr(tab + 1U));
            const bool writable = index < directions.size()
                && (directions[index]
                        == static_cast<std::uint8_t>(
                            frontend::PortDirection::Output)
                    || directions[index]
                        == static_cast<std::uint8_t>(
                            frontend::PortDirection::Inout));
            auto* const parameter = make_object(
                writable ? vhpiVarParamDeclK : vhpiConstParamDeclK,
                upper(name.substr(0U, tab)), call);
            parameter->full_name = call->full_name + ":" + parameter->name;
            parameter->full_case_name = parameter->full_name;
            parameter->declaration = formal;
            parameter->call_slot = index;
            parameter->position = static_cast<std::int64_t>(index);
            if (formal != nullptr) {
                parameter->type = formal_type(*formal, actuals[index].width());
            }
            parameters.push_back(parameter);
        }
        // An unconstrained array result takes its bounds from the execution
        // function (IEEE 1076-2019 22.5.5).
        const bool open_result = function && call->type != nullptr
            && call->type->type_data != nullptr
            && call->type->type_data->storage == Storage::array
            && width_of(*call->type) == 0U
            && call->type->type_data->dimension_count <= 1U
            && call->type->type_data->element != nullptr;
        if (function && (call->type == nullptr
                || (width_of(*call->type) == 0U && !open_result))) {
            throw std::runtime_error { "foreign function '"
                + std::string { fields[2] } + "' has no result subtype" };
        }
        ActiveCall running { &actuals, directions,
            PackedLogic4 { function && !open_result
                    ? width_of(*call->type) : 1U,
                Logic4::zero },
            false };
        auto* const previous = active_call_;
        active_call_ = &running;
        vhpiCbDataT data { };
        data.reason = vhpiCbStartOfSubpCall;
        data.cb_rtn = found->get()->data.execf;
        data.obj = to_handle(call);
        auto* const dispatching = dispatching_;
        dispatching_ = data.obj;
        try {
            Scope scope { *this };
            data.cb_rtn(&data);
        } catch (...) {
            dispatching_ = dispatching;
            active_call_ = previous;
            throw;
        }
        dispatching_ = dispatching;
        active_call_ = previous;
        if (function) {
            // A foreign function provides a result (20.4.2).
            if (!running.has_result) {
                throw std::runtime_error { "foreign function '"
                    + std::string { fields[2] } + "' provided no result" };
            }
            if (text_result) {
                // The characters, the leftmost in the high bits.
                const auto count = running.result.width() / 8U;
                std::string text;
                for (std::size_t position = 0U; position < count; ++position) {
                    text.push_back(static_cast<char>(unsigned_bits(
                        running.result, (count - 1U - position) * 8U, 8U)));
                }
                strings.back() = std::move(text);
                return PackedLogic4 { 1U, Logic4::zero };
            }
            if (open_result && expected_width != 0U
                && running.result.width() != expected_width) {
                throw std::runtime_error { "foreign function '"
                    + std::string { fields[2] } + "' returned "
                    + std::to_string(running.result.width())
                    + " bits where the call context has "
                    + std::to_string(expected_width) };
            }
            return std::move(running.result);
        }
        return PackedLogic4 { 1U, Logic4::zero };
    }

    struct ActiveCall {
        std::vector<PackedLogic4>* actuals { };
        std::span<const std::uint8_t> directions;
        PackedLogic4 result;
        bool has_result { };
    };

    Simulation& simulation_;
    const semantic::vhdl::Hir& hir_;
    const semantic::Model& semantics_;
    const semantic::design::DesignIr& design_;
    PrintSink print_;
    std::uint64_t femtoseconds_per_tick_ { 1U };
    fsim_vhpi_std_host_v1 host_ { };
    std::vector<std::string> arguments_;
    std::vector<std::unique_ptr<platform::DynamicLibrary>> libraries_;
    // The loaded libraries by object library name (the file stem of a
    // VHPI module) and the registration functions a tabular registry
    // called, by kind, library, name and function (IEEE 1076-2019 20.2).
    std::vector<std::pair<std::string, platform::DynamicLibrary*>>
        module_libraries_;
    std::set<std::tuple<vhpiForeignKindT, std::string, std::string,
        std::string>>
        registry_functions_;
    std::vector<std::unique_ptr<Object>> objects_;
    // signal_object: by signal, the first object of objects_ that declares
    // the whole signal unaliased; covers objects_[0, ..._indexed_).
    std::unordered_map<SignalId, Object*> declared_signal_objects_;
    std::size_t declared_signal_objects_indexed_ { };
    // The sequence numbers of the loop statements of the processes, and
    // the objects of integer literals, by expression.
    std::map<const vhdl::Statement*, std::size_t> loop_numbers_;
    std::map<std::uint32_t, Object*> literal_objects_;
    std::map<std::int64_t, Object*> integer_objects_;
    // The bounds of enumeration, physical and floating point ranges, shared
    // by value (vhpiLeftExpr, vhpiRightExpr).
    std::map<std::pair<const Object*, std::int64_t>, Object*> enum_bound_objects_;
    std::map<std::pair<const Object*, std::int64_t>, Object*> phys_bound_objects_;
    std::map<std::string, Object*, std::less<>> real_bound_objects_;
    // The shared variables held by a running vhpi_protected_call.
    std::set<const Object*> protected_held_;
    std::map<std::string, Object*, std::less<>> physical_literals_;
    // Callback slots: addresses stay stable and are reused after removal.
    std::deque<Callback> callback_pool_;
    std::vector<Callback*> free_callbacks_;
    // Registered callbacks in registration order.
    std::vector<Callback*> callbacks_;
    struct PendingUpdate {
        PackedLogic4 value;
        bool force { };
    };
    std::unordered_map<SignalId, PendingUpdate> pending_updates_;
    std::vector<std::unique_ptr<Iterator>> iterators_;
    std::deque<std::string> strings_;
    std::map<std::string, Object*, std::less<>> instances_;
    // The predefined type objects by standard_type_key / universal_type_key
    // (a range record type by its own catalog row's key).
    std::unordered_map<std::uint32_t, Object*> standard_types_;
    std::map<std::string, Object*, std::less<>> library_decls_;
    std::map<const vhdl::Unit*, Object*> library_units_;
    std::unordered_map<std::uint32_t, Object*> declared_types_;
    std::unordered_map<std::uint32_t, Object*> defined_types_;
    std::vector<Object*> argvs_;
    std::set<const vhdl::Declaration*> resolving_aliases_;
    std::map<std::string, Object*, std::less<>> packages_;
    std::unordered_map<std::uint32_t, const vhdl::Unit*> declaration_units_;
    std::unordered_map<std::uint32_t, const elaboration::SignalInfo*>
        signal_infos_;
    // The first specialization of each instance path.
    std::map<std::string, const elaboration::SpecializationInfo*, std::less<>>
        specializations_by_instance_;
    std::vector<runtime::SystemVerilogVpiCallbackHandle> lifecycle_;
    std::optional<runtime::SystemVerilogVpiCallbackHandle> next_time_;
    std::set<SignalId> changed_;
    // The changed signals of the update being dispatched whose events are
    // still to come (flush_changes).
    std::set<SignalId> flushing_;
    std::vector<SignalId> flushing_registered_;
    std::vector<ForceEvent> forces_;
    std::set<SignalId> transaction_watch_;
    std::set<SignalId> active_;
    // The drivers (process, signal) updated since the last update phase.
    // The bits (offset, width) of each process's drivers of each signal a
    // transaction was on since the last flush.
    std::map<std::pair<runtime::simir::ProcessId, SignalId>,
        std::vector<std::pair<std::uint32_t, std::uint32_t>>>
        driver_active_;
    std::uint64_t driver_token_ { };
    std::uint64_t force_token_ { };
    // The variable change hook is set (ensure_local_hook).
    bool local_hook_ { };
    std::uint64_t execution_token_ { };
    // The design processes that reached a statement since they last
    // suspended.
    std::set<runtime::simir::ProcessId> running_;
    // Whether a process object is a running design process, and the
    // statement of a process object at a source position.
    std::map<std::pair<const Object*, runtime::simir::ProcessId>, bool>
        process_runs_;
    // The signals each process or concurrent statement reads.
    std::map<const Object*, std::vector<Object*>> reads_cache_;
    // The connections of the port association elements, and the instances and
    // blocks whose port maps can name the signals of a region.
    std::map<const Object*, PortConnection> connections_;
    // Per region: its declarations, and the declaration of each simple
    // name among them (region_formal).
    struct RegionFormals {
        std::unordered_set<const vhdl::Declaration*> members;
        std::unordered_map<std::uint32_t, const vhdl::Declaration*> by_symbol;
        // The instance of a component a configuration specification binds:
        // the entity formal of each local the binding's maps associate, by
        // the local's declaration, and whether each map is written.
        std::unordered_map<std::uint32_t, const vhdl::Declaration*> by_local;
        bool generic_map_written { };
        bool port_map_written { };
    };
    std::unordered_map<const Object*, RegionFormals> region_formals_;
    // Protected type -> the body that completes it (protected_body_of).
    std::optional<std::unordered_map<std::uint32_t, const vhdl::TypeDefinition*>>
        protected_bodies_;
    std::map<const Object*, std::vector<Object*>> owners_;
    std::map<std::tuple<const Object*, std::uint32_t, std::uint32_t>, Object*>
        statement_at_;
    // Every process statement object, and the one of a design process.
    std::optional<std::vector<Object*>> all_processes_;
    std::optional<std::vector<Object*>> all_bodies_;
    // The subprogram call at a call point.
    std::map<std::tuple<runtime::simir::ProcessId, std::uint32_t, std::uint32_t>,
        Object*>
        call_at_;
    // The call objects of a statement by the source of the call, so that one call has
    // one object (a folded call keeps the node it was folded from).
    std::map<std::pair<const Object*, std::uint32_t>, Object*>
        calls_by_statement_;
    std::unordered_map<const vhdl::Declaration*, Object*> params_;
    std::map<runtime::simir::ProcessId, Object*> process_objects_;
    std::uint64_t transaction_token_ { };
    Object* root_ { };
    Object* tool_ { };
    vhpiHandleT dispatching_ { };
    // The callback whose routine is running.
    vhpiHandleT current_callback_ { };
    // The source of the library directories vhpiLibPhysicalNameP reports,
    // and the directories once read.
    VhpiLibraryDirectories library_source_;
    // The units the workspace catalog lists per library, read on the first
    // listing of that library; the units the design artifact lacks are
    // synthetic `vhdl::Unit`s that carry the name, kind and library only.
    VhpiLibraryUnits catalog_source_;
    std::set<std::string, std::less<>> catalog_read_;
    std::deque<vhdl::Unit> catalog_units_;
    // Gate BD2 E1: lookup maps over the finished HIR and design tables (made
    // on first use, first match in table order wins). A VHDL name compares
    // by lower(): same_name(a, b) is lower(a) == lower(b) (a basic
    // identifier folds, an extended one stays exact).
    // The maps over the HIR tables and the catalog units: one builder
    // (`fill`), so the verify-mode fresh build is the same code.
    struct HirIndexes {
        std::unordered_map<std::uint32_t, const vhdl::Unit*> units_by_id;
        std::unordered_map<std::string, std::vector<const vhdl::Unit*>>
            units_by_name;
        std::unordered_map<std::string, std::vector<const vhdl::Unit*>>
            units_by_library;
        std::unordered_map<std::string, std::vector<const vhdl::Unit*>>
            units_by_primary_name;
        bool operator==(const HirIndexes&) const = default;
    };
    struct CatalogIndex {
        std::unordered_map<std::string, std::vector<const vhdl::Unit*>> by_name;
        std::unordered_set<const vhdl::Unit*> addresses;
        bool operator==(const CatalogIndex&) const = default;
    };
    mutable bool hir_indexes_built_ { };
    mutable HirIndexes hix_;
    mutable CatalogIndex cix_;
    mutable std::size_t catalog_indexed_ { };
    void fill_hir_indexes(HirIndexes& indexes) const
    {
        for (const auto& unit : hir_.units()) {
            indexes.units_by_id.try_emplace(unit.id.value(), &unit);
            indexes.units_by_name[lower(unit.name)].push_back(&unit);
            indexes.units_by_library[lower(unit.library)].push_back(&unit);
            if (!unit.primary_name.empty()) {
                indexes.units_by_primary_name[lower(unit.primary_name)]
                    .push_back(&unit);
            }
        }
    }
    void build_hir_indexes() const
    {
        if (hir_indexes_built_) {
            return;
        }
        hir_indexes_built_ = true;
        fill_hir_indexes(hix_);
        // Verify mode: the maps equal a fresh build from the HIR tables.
        semantic::verify_index(
            "application_vhpi_foreign.cpp: HIR table indexes", "vhpi-hir-indexes",
            hix_,
            [&] {
                HirIndexes fresh;
                fill_hir_indexes(fresh);
                return fresh;
            },
            [](HirIndexes& indexes) { indexes.units_by_id.clear(); });
    }
    void sync_catalog_index() const
    {
        const auto first = catalog_indexed_;
        const auto add = [](CatalogIndex& index, const vhdl::Unit& unit) {
            index.by_name[lower(unit.name)].push_back(&unit);
            index.addresses.insert(&unit);
        };
        while (catalog_indexed_ < catalog_units_.size()) {
            add(cix_, catalog_units_[catalog_indexed_++]);
        }
        if (catalog_indexed_ != first) {
            semantic::verify_index(
                "application_vhpi_foreign.cpp: catalog unit indexes",
                "vhpi-hir-indexes", cix_,
                [&] {
                    CatalogIndex fresh;
                    for (const auto& unit : catalog_units_) {
                        add(fresh, unit);
                    }
                    return fresh;
                },
                [](CatalogIndex& index) { index.by_name.clear(); });
        }
    }
    // The HIR / catalog units whose name equals `name` per same_name, table
    // order; the caller applies the rest of its old predicate.
    [[nodiscard]] const std::vector<const vhdl::Unit*>& units_named(
        const std::string_view name) const
    {
        static const std::vector<const vhdl::Unit*> none;
        build_hir_indexes();
        const auto found = hix_.units_by_name.find(lower(name));
        const auto& result
            = found == hix_.units_by_name.end() ? none : found->second;
        return result;
    }
    [[nodiscard]] const std::vector<const vhdl::Unit*>& units_in_library(
        const std::string_view name) const
    {
        static const std::vector<const vhdl::Unit*> none;
        build_hir_indexes();
        const auto found = hix_.units_by_library.find(lower(name));
        const auto& result
            = found == hix_.units_by_library.end() ? none : found->second;
        return result;
    }
    [[nodiscard]] const std::vector<const vhdl::Unit*>& units_with_primary_name(
        const std::string_view name) const
    {
        static const std::vector<const vhdl::Unit*> none;
        build_hir_indexes();
        const auto found = hix_.units_by_primary_name.find(lower(name));
        const auto& result
            = found == hix_.units_by_primary_name.end() ? none : found->second;
        return result;
    }
    [[nodiscard]] const std::vector<const vhdl::Unit*>& catalog_units_named(
        const std::string_view name) const
    {
        static const std::vector<const vhdl::Unit*> none;
        sync_catalog_index();
        const auto found = cix_.by_name.find(lower(name));
        const auto& result
            = found == cix_.by_name.end() ? none : found->second;
        return result;
    }
    // The design's process occurrences by runtime_index, by the HIR process
    // and by the source extent they were lowered from; instances by parent
    // path and the roots by name.
    struct DesignIndexes {
        std::unordered_map<std::uint32_t,
            const semantic::design::ProcessOccurrence*> process_by_runtime_index;
        std::unordered_map<std::uint32_t,
            std::vector<const semantic::design::ProcessOccurrence*>>
            processes_by_source_process;
        std::unordered_map<std::uint32_t,
            std::vector<const semantic::design::ProcessOccurrence*>>
            processes_by_source_span;
        // Keyed by the composed scope path (DesignIr::scope_path).
        std::unordered_map<std::string,
            std::vector<const semantic::design::InstanceOccurrence*>>
            instances_by_parent_path;
        std::unordered_map<std::string,
            const semantic::design::InstanceOccurrence*> design_roots_by_name;
        bool operator==(const DesignIndexes&) const = default;
    };
    mutable bool design_indexes_built_ { };
    mutable DesignIndexes dix_;
    void fill_design_indexes(DesignIndexes& indexes) const
    {
        for (const auto& occurrence : design_.processes()) {
            indexes.process_by_runtime_index.try_emplace(
                occurrence.runtime_index, &occurrence);
            if (occurrence.source_process) {
                indexes.processes_by_source_process
                    [occurrence.source_process->value()]
                        .push_back(&occurrence);
            }
            if (occurrence.source) {
                indexes.processes_by_source_span[occurrence.source->value()]
                    .push_back(&occurrence);
            }
        }
        for (const auto& instance : design_.instances()) {
            const auto path = design_.path(instance.path);
            // The scope enclosing the instance, from the scope table (gate
            // BE H5).
            if (instance.scope) {
                if (const auto parent
                    = design_.scopes().at(instance.scope->value()).parent) {
                    indexes.instances_by_parent_path[
                        design_.scope_path(*parent)]
                        .push_back(&instance);
                }
            }
            if (root_instance(instance) && design_unit_instance(instance)) {
                indexes.design_roots_by_name.try_emplace(lower(path), &instance);
            }
        }
    }
    void build_design_indexes() const
    {
        if (design_indexes_built_) {
            return;
        }
        design_indexes_built_ = true;
        fill_design_indexes(dix_);
        // Verify mode: the maps equal a fresh build from the design tables.
        semantic::verify_index(
            "application_vhpi_foreign.cpp: design table indexes",
            "vhpi-design-indexes", dix_,
            [&] {
                DesignIndexes fresh;
                fill_design_indexes(fresh);
                return fresh;
            },
            [](DesignIndexes& indexes) {
                indexes.process_by_runtime_index.clear();
            });
    }
    mutable std::optional<int> standard_revision_;
    mutable std::optional<bool> long_integers_;
    // STD.STANDARD when the design analyzed no unit of it.
    std::optional<vhdl::Unit> standard_unit_;
    // The designs of analyzed units the elaborated design lacks, loaded when
    // a program first asks for their contents, and the side host over each
    // (declared after the designs they refer to, so destroyed first).
    VhpiLibraryDesign library_design_;
    std::vector<std::shared_ptr<const semantic::CompiledDesign>> side_designs_;
    std::map<std::string, Object*, std::less<>> side_units_;
    std::vector<std::unique_ptr<LiveService>> side_hosts_;
    // Whether this is a side host.
    bool side_ { };
    // The names a procedure body hides while its assignments are searched
    // for the driving process, and the bodies of the chain of calls.
    const std::set<std::string>* callee_hidden_ { };
    std::vector<const Object*> callee_active_;
    std::optional<std::map<std::string, std::filesystem::path>>
        library_directories_;
    std::vector<std::unique_ptr<ForeignModel>> foreign_models_;
    // Foreign architectures (IEEE 1076-2019 20.4): the bindings of the
    // units that have one, their instances, and the drivers vhpi_create
    // made.
    std::map<const vhdl::Unit*, std::optional<vhdl::ForeignArchitectureBinding>>
        foreign_bindings_;
    std::vector<ForeignInstance> foreign_instances_;
    std::vector<Object*> created_drivers_;
    bool foreign_collected_ { };
    ActiveCall* active_call_ { };
    // The user-defined subprogram calls running in each design process,
    // outermost first, kept from the kernel's call and return points while
    // a statement or subprogram call callback is registered; the frame
    // objects (IEEE 1076-2019 19.10) are made when a handle asks for one.
    std::map<runtime::simir::ProcessId, std::vector<CallRecord>> frames_;
    // The forces of variables of running calls (ScopedForce).
    std::vector<ScopedForce> scoped_forces_;
    // The design process of the call point being delivered, where a call
    // object looks for its frame first.
    std::optional<runtime::simir::ProcessId> call_process_;
    std::uint64_t safe_point_token_ { };
    std::uint64_t initialization_token_ { };
    // start_of_simulation ran; step e) of the initialization phase has not
    // (start_of_processes).
    bool processes_pending_ { };
    std::uint64_t change_token_ { };
    std::uint64_t next_order_ { };
    vhpiPhaseT phase_ { vhpiRegistrationPhase };
    // The phase a save returns to, the identifiers vhpiIdP issued, and the
    // data sets of the save in progress or the restart (20.7, 20.8).
    struct SaveData {
        std::string bytes;
        std::size_t cursor { };
    };
    vhpiPhaseT resumed_phase_ { vhpiSimulationPhase };
    std::int32_t last_id_ { };
    std::set<std::int32_t> issued_ids_;
    std::map<std::int32_t, SaveData> save_data_;
    std::string save_location_;
    bool has_error_ { };
    vhpiSeverityT error_severity_ { vhpiNote };
    std::string error_message_;
    // The handle the failing routine was given, and the file name that
    // vhpi_check_error hands out for it.
    vhpiHandleT error_subject_ { };
    std::string error_file_;
    bool stopping_ { };
    // vhpi_control(vhpiFinish) was called.
    bool finishing_ { };
    bool failed_ { };
    bool finished_ { };
    bool simulation_ended_ { };
    // Inside the end-of-simulation callbacks.
    bool simulation_ending_ { };
    bool time_step_ended_ { };
    // Between steps h 3) and h 6) of a cycle (IEEE 1076-2019 14.7.5.3).
    bool postponed_ { };
    bool end_of_time_step_pending_ { };
    bool in_pli_error_ { };
    // Traps SIGINT while vhpiCbSigInterrupt callbacks exist.
    std::unique_ptr<ForeignSignalTrap> interrupt_trap_;
    // A cycle has started that has not reached its step f 4).
    bool cycle_started_ { };
    // The first cycle of a time step has not updated its signals yet.
    bool awaiting_update_ { };
    // Timeouts that expired in the current cycle (14.7.5.3 f 3).
    std::vector<std::pair<Callback*, std::uint64_t>> due_timeouts_;
    // The time, in femtoseconds, whose first cycle has run steps b 1-2).
    std::optional<std::uint64_t> stepped_at_;
    // The initialization phase has completed.
    bool initialized_ { };
    bool cycled_ { };
    // The (delta, total) numbers of the cycle whose end of processes is
    // being reported after the scheduler moved to the next delta.
    std::optional<std::pair<std::uint64_t, std::uint64_t>> closed_cycle_;
    ForeignCompanion companion_;
};

} // namespace

bool design_has_vhdl_foreign_architecture(const Simulation& simulation)
{
    constexpr std::string_view suffix
        = elaboration::vhdl_foreign_architecture_process_suffix;
    return std::ranges::any_of(simulation.design_ir().processes(),
        [&](const auto& occurrence) {
            return occurrence.name.size() > suffix.size()
                && occurrence.name.ends_with(suffix);
        });
}

bool design_has_vhdl_foreign_subprogram(const Simulation& simulation)
{
    // Recorded at elaboration, so an ordinary run leaves the VHDL HIR
    // undecoded (REPLAN C2).
    const auto& facts = simulation.design_ir().vhdl_run_facts();
    if (facts.recorded != 0U) {
        return facts.foreign_subprograms != 0U;
    }
    return std::ranges::any_of(simulation.vhdl_hir().declarations(),
        [](const auto& declaration) {
            return declaration.callable && declaration.callable->foreign;
        });
}

std::unique_ptr<VhpiForeignService> attach_vhpi_modules(
    Simulation& simulation,
    const std::span<const std::string> modules,
    const std::span<const std::string> registries,
    VhpiForeignService::PrintSink print,
    const std::span<const std::string> arguments,
    diagnostic::Engine& diagnostics,
    ForeignCompanion companion,
    VhpiLibraryDirectories libraries,
    VhpiLibraryUnits library_units,
    VhpiLibraryDesign library_design)
{
    auto service = std::make_unique<LiveService>(
        simulation, std::move(print), arguments);
    service->set_companion(std::move(companion));
    service->set_libraries(std::move(libraries), std::move(library_units),
        std::move(library_design));
    service->attach();
    if (!service->load(modules, registries, diagnostics)) {
        return nullptr;
    }
    return service;
}

} // namespace fsim::app::application_detail
