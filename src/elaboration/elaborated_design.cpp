// SPDX-License-Identifier: Apache-2.0
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/elaboration/lowered_body_cache.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/simir_shared_body_scan.hpp"
#include "fsim/support/parallel_for.hpp"
#include "fsim/support/scoped_name.hpp"
#include "elaborated_design_process_access.hpp"
#include "../runtime/simir_signal_driver_inventory.hpp"
#include "../runtime/simir_region_graph_bindings.hpp"
#include "../runtime/simir_region_graph_program_access.hpp"
#include "../runtime/simir_static_kernel.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::elaboration {

SignalInfoTable::SignalInfoTable(std::vector<SignalInfo> sealed) noexcept
    : sealed_ { std::move(sealed) }
    , size_ { sealed_.size() }
    , sealed_flag_ { true }
{
}

SignalInfoTable::SignalInfoTable(const SignalInfoTable& other)
{
    if (other.sealed_flag_) {
        sealed_ = other.sealed_;
        size_ = sealed_.size();
        sealed_flag_ = true;
        return;
    }
    for (std::size_t index { }; index < other.size_; ++index) {
        push_back(other[index]);
    }
}

SignalInfoTable::SignalInfoTable(SignalInfoTable&& other) noexcept
    : blocks_ { std::move(other.blocks_) }
    , sealed_ { std::move(other.sealed_) }
    , size_ { std::exchange(other.size_, 0U) }
    , sealed_flag_ { std::exchange(other.sealed_flag_, false) }
{
    other.blocks_.clear();
    other.sealed_.clear();
    other.folded_names_.reset();
}

SignalInfoTable& SignalInfoTable::operator=(const SignalInfoTable& other)
{
    if (this != &other) {
        *this = SignalInfoTable { other };
    }
    return *this;
}

SignalInfoTable& SignalInfoTable::operator=(SignalInfoTable&& other) noexcept
{
    if (this != &other) {
        clear_blocks();
        blocks_ = std::move(other.blocks_);
        sealed_ = std::move(other.sealed_);
        size_ = std::exchange(other.size_, 0U);
        sealed_flag_ = std::exchange(other.sealed_flag_, false);
        other.blocks_.clear();
        other.sealed_.clear();
        folded_names_.reset();
        other.folded_names_.reset();
    }
    return *this;
}

SignalInfoTable::~SignalInfoTable()
{
    clear_blocks();
}

void SignalInfoTable::clear_blocks() noexcept
{
    if (!sealed_flag_) {
        for (std::size_t index { }; index < size_; ++index) {
            std::destroy_at(&(*this)[index]);
        }
    }
    std::allocator<SignalInfo> allocator;
    for (auto* const block : blocks_) {
        allocator.deallocate(block, block_size);
    }
    blocks_.clear();
}

SignalInfo& SignalInfoTable::append_slot()
{
    if ((size_ >> block_bits) == blocks_.size()) {
        std::allocator<SignalInfo> allocator;
        auto* const block = allocator.allocate(block_size);
        try {
            blocks_.push_back(block);
        } catch (...) {
            allocator.deallocate(block, block_size);
            throw;
        }
    }
    return blocks_[size_ >> block_bits][size_ & block_mask];
}

void SignalInfoTable::push_back(const SignalInfo& signal)
{
    push_back(SignalInfo { signal });
}

void SignalInfoTable::push_back(SignalInfo&& signal)
{
    if (sealed_flag_) {
        sealed_.push_back(std::move(signal));
        size_ = sealed_.size();
        return;
    }
    std::construct_at(&append_slot(), std::move(signal));
    ++size_;
}

void SignalInfoTable::pop_back()
{
    if (size_ == 0U) {
        throw std::logic_error { "pop_back on an empty signal table" };
    }
    if (sealed_flag_) {
        sealed_.pop_back();
    } else {
        std::destroy_at(&(*this)[size_ - 1U]);
    }
    --size_;
    std::lock_guard lock { folded_names_.mutex };
    folded_names_.floor = std::min(folded_names_.floor, size_);
}

SignalInfo& SignalInfoTable::at(const std::size_t index)
{
    if (index >= size_) {
        throw std::out_of_range { "signal index out of range" };
    }
    return (*this)[index];
}

const SignalInfo& SignalInfoTable::at(const std::size_t index) const
{
    if (index >= size_) {
        throw std::out_of_range { "signal index out of range" };
    }
    return (*this)[index];
}

void SignalInfoTable::seal()
{
    if (sealed_flag_) {
        return;
    }
    std::vector<SignalInfo> sealed;
    sealed.reserve(size_);
    for (std::size_t index { }; index < size_; ++index) {
        sealed.push_back(std::move((*this)[index]));
    }
    clear_blocks();
    sealed_ = std::move(sealed);
    sealed_flag_ = true;
}

const std::vector<SignalInfo>& SignalInfoTable::contiguous() const
{
    if (!sealed_flag_) {
        throw std::logic_error {
            "the signal table is read as a vector before elaboration sealed it"
        };
    }
    return sealed_;
}

std::vector<SignalInfo> SignalInfoTable::to_vector() const
{
    if (sealed_flag_) {
        return sealed_;
    }
    std::vector<SignalInfo> result;
    result.reserve(size_);
    for (std::size_t index { }; index < size_; ++index) {
        result.push_back((*this)[index]);
    }
    return result;
}

std::vector<SignalInfo> SignalInfoTable::take_vector() &&
{
    seal();
    auto result = std::move(sealed_);
    sealed_.clear();
    size_ = 0U;
    folded_names_.reset();
    return result;
}

const std::vector<std::uint32_t>* SignalInfoTable::positions_named_ignoring_case(
    const std::string_view name) const
{
    const auto fold = [](const std::string_view text) {
        std::string key { text };
        for (auto& character : key) {
            if (character >= 'A' && character <= 'Z') {
                character = static_cast<char>(character - 'A' + 'a');
            }
        }
        return key;
    };
    auto& index = folded_names_;
    std::lock_guard lock { index.mutex };
    // Positions removed by pop_back (and possibly appended again since):
    // drop them, newest first, from the list of their name.
    const auto keep = std::min(index.floor, size_);
    while (index.indexed > keep) {
        --index.indexed;
        const auto found = index.positions.find(index.keys[index.indexed]);
        found->second.pop_back();
        if (found->second.empty()) {
            index.positions.erase(found);
        }
        index.keys.pop_back();
    }
    index.floor = std::numeric_limits<std::size_t>::max();
    for (; index.indexed < size_; ++index.indexed) {
        auto key = fold((*this)[index.indexed].name);
        index.positions[key].push_back(
            static_cast<std::uint32_t>(index.indexed));
        index.keys.push_back(std::move(key));
    }
    // A signal renamed in place leaves a stale key; verify mode finds the
    // writer (any stale key, or a different first position).
    return semantic::checked_find("SignalInfoTable::positions_named_ignoring_case",
        [&]() -> const std::vector<std::uint32_t>* {
            const auto found = index.positions.find(fold(name));
            return found == index.positions.end() ? nullptr : &found->second;
        },
        [&] {
            const auto wanted = fold(name);
            bool stale = false;
            std::optional<std::size_t> first;
            for (std::size_t position { }; position < size_; ++position) {
                const auto folded = fold((*this)[position].name);
                stale = stale || index.keys[position] != folded;
                if (!first && folded == wanted) {
                    first = position;
                }
            }
            return std::pair { stale, first };
        },
        [](const std::vector<std::uint32_t>* result, const auto& scanned) {
            const auto& [stale, first] = scanned;
            return !stale && first.has_value() == (result != nullptr)
                && (!first || result->front() == *first);
        });
}

namespace {

template<typename T, typename Allocator>
void reserve_for_append(std::vector<T, Allocator>& values)
{
    if (values.size() < values.capacity()) {
        return;
    }

    const auto maximum = values.max_size();
    if (values.size() == maximum) {
        throw std::length_error("elaboration process table is too large");
    }
    const auto required = values.size() + 1U;
    const auto capacity = values.capacity();
    auto target = std::size_t { 1U };
    if (capacity != 0U) {
        target = capacity > maximum / 2U
            ? maximum
            : capacity * 2U;
    }
    values.reserve(std::max(required, target));
}

static_assert(std::is_nothrow_move_constructible_v<
    runtime::simir::ProcessInstanceProgram>);
static_assert(std::is_nothrow_move_assignable_v<
    runtime::simir::ProcessInstanceProgram>);
static_assert(std::is_nothrow_move_constructible_v<
    detail::RuntimeProcessProgramRow>);

} // namespace

const std::string& ElaboratedDesign::top() const noexcept
{
    return top_;
}

const std::vector<std::string>& ElaboratedDesign::roots() const noexcept
{
    return roots_;
}

namespace detail {
namespace {
thread_local bool program_validation_deferred = false;
} // namespace

DeferredProgramValidation::DeferredProgramValidation() noexcept
    : previous_ { program_validation_deferred }
{
    program_validation_deferred = true;
}

DeferredProgramValidation::~DeferredProgramValidation()
{
    program_validation_deferred = previous_;
}

bool DeferredProgramValidation::active() noexcept
{
    return program_validation_deferred;
}

namespace {
thread_local bool artifact_trusted = false;
} // namespace

TrustedArtifactLoad::TrustedArtifactLoad() noexcept
    : previous_ { artifact_trusted }
{
    artifact_trusted = true;
}

TrustedArtifactLoad::~TrustedArtifactLoad()
{
    artifact_trusted = previous_;
}

bool TrustedArtifactLoad::verify_requested() noexcept
{
    static const bool verify = [] {
        const char* text = std::getenv("FSIM_VERIFY_ARTIFACT");
        return text != nullptr && std::string_view { text } == "1";
    }();
    return verify;
}

bool TrustedArtifactLoad::active() noexcept
{
    return artifact_trusted && !verify_requested();
}

namespace {
thread_local LoweredBodyStore* lowered_body_store = nullptr;
} // namespace

LoweredBodyStoreScope::LoweredBodyStoreScope(LoweredBodyStore* const store) noexcept
    : previous_ { lowered_body_store }
{
    lowered_body_store = store;
}

LoweredBodyStoreScope::~LoweredBodyStoreScope()
{
    lowered_body_store = previous_;
}

LoweredBodyStore* LoweredBodyStoreScope::current() noexcept
{
    return lowered_body_store;
}

namespace {
thread_local CanonicalHierarchyPaths* canonical_hierarchy_paths = nullptr;
} // namespace

CanonicalHierarchyPaths::CanonicalHierarchyPaths(
    const semantic::HierarchyPathTable& table) noexcept
    : table_ { table }
    , previous_ { canonical_hierarchy_paths }
{
    canonical_hierarchy_paths = this;
}

CanonicalHierarchyPaths::~CanonicalHierarchyPaths()
{
    canonical_hierarchy_paths = previous_;
}

CanonicalHierarchyPaths* CanonicalHierarchyPaths::active() noexcept
{
    return canonical_hierarchy_paths;
}
} // namespace detail

const semantic::HierarchyPathTable&
ElaboratedDesign::hierarchy_paths() const noexcept
{
    return hierarchy_paths_;
}

bool ElaboratedDesign::rebind_path_table(
    semantic::HierarchyPathTable paths)
{
    if (paths.size() < hierarchy_paths_.size()) {
        return false;
    }
    for (std::size_t index = 0; index < hierarchy_paths_.size(); ++index) {
        const auto id = semantic::HierarchyPathId::from_index(
            static_cast<std::uint32_t>(index));
        if (paths.view(id) != hierarchy_paths_.view(id)) {
            return false;
        }
    }
    hierarchy_paths_ = std::move(paths);
    return true;
}

bool ElaboratedDesign::remap_path_table(
    semantic::HierarchyPathTable paths)
{
    for (std::size_t index = 0; index < hierarchy_paths_.size(); ++index) {
        const auto id = semantic::HierarchyPathId::from_index(
            static_cast<std::uint32_t>(index));
        if (!paths.contains(hierarchy_paths_.view(id))) {
            return false;
        }
    }

    decltype(signal_by_path_) remapped_signals;
    decltype(string_by_path_) remapped_strings;
    decltype(container_by_path_) remapped_containers;
    remapped_signals.reserve(signal_by_path_.size());
    remapped_strings.reserve(string_by_path_.size());
    remapped_containers.reserve(container_by_path_.size());
    for (const auto& [id, signal] : signal_by_path_) {
        remapped_signals.emplace(*paths.find(hierarchy_paths_.view(id)), signal);
    }
    for (const auto& [id, object] : string_by_path_) {
        remapped_strings.emplace(*paths.find(hierarchy_paths_.view(id)), object);
    }
    for (const auto& [id, object] : container_by_path_) {
        remapped_containers.emplace(*paths.find(hierarchy_paths_.view(id)), object);
    }
    signal_by_path_.swap(remapped_signals);
    string_by_path_.swap(remapped_strings);
    container_by_path_.swap(remapped_containers);
    hierarchy_paths_ = std::move(paths);
    return true;
}

namespace {

// Resolve the name maps in `canonical`'s table and adopt it. Returns false,
// changing nothing, when a name is absent from the table.
template <typename SignalMap, typename StringMap, typename ContainerMap,
    typename SignalPathMap, typename StringPathMap, typename ContainerPathMap>
bool adopt_paths(const semantic::HierarchyPathTable& table,
    SignalMap& signal_by_name, StringMap& string_by_name,
    ContainerMap& container_by_name, SignalPathMap& signal_by_path,
    StringPathMap& string_by_path, ContainerPathMap& container_by_path)
{
    SignalPathMap signals;
    StringPathMap strings;
    ContainerPathMap containers;
    signals.reserve(signal_by_name.size());
    strings.reserve(string_by_name.size());
    containers.reserve(container_by_name.size());
    const auto resolve = [&](const auto& names, auto& by_path) {
        for (const auto& [path, value] : names) {
            const auto id = table.find(path);
            if (!id) {
                return false;
            }
            by_path.emplace(*id, value);
        }
        return true;
    };
    if (!resolve(signal_by_name, signals) || !resolve(string_by_name, strings)
        || !resolve(container_by_name, containers)) {
        return false;
    }
    signal_by_path = std::move(signals);
    string_by_path = std::move(strings);
    container_by_path = std::move(containers);
    signal_by_name.clear();
    string_by_name.clear();
    container_by_name.clear();
    return true;
}

} // namespace

void ElaboratedDesign::index_systemc_objects()
{
    // Positions of the SystemC objects by name (find_signal's fallback,
    // systemc_object_positions). systemc_objects_ is final here: its
    // writers (hierarchy_systemc.cpp push_back x3, the stable_sort in
    // hierarchy_resolution.cpp, the restore assignment) all run before
    // freeze_hierarchy_paths, and a restore that adopts the canonical path
    // table (no freeze) calls this itself.
    systemc_objects_by_name_.clear();
    for (std::size_t index = 0; index < systemc_objects_.size(); ++index) {
        systemc_objects_by_name_[systemc_objects_[index].name].push_back(
            static_cast<std::uint32_t>(index));
    }
    systemc_objects_indexed_ = systemc_objects_.size();
    // Verify mode, once per build (gate BD2 K6, the one check of this
    // index): the index equals one built again from the objects.
    semantic::verify_index("ElaboratedDesign::systemc_objects_by_name_",
        systemc_objects_by_name_, [&] {
            std::map<std::string, std::vector<std::uint32_t>, std::less<>>
                fresh;
            for (std::size_t index = 0; index < systemc_objects_.size();
                 ++index) {
                fresh[systemc_objects_[index].name].push_back(
                    static_cast<std::uint32_t>(index));
            }
            return fresh;
        });
}

std::span<const std::uint32_t> ElaboratedDesign::systemc_object_positions(
    const std::string_view name) const
{
    // Verify mode checks the index is current (gate BD2 K6): it was built
    // over the objects there are now, so a query made before the index was
    // built, or after an object was added, aborts.
    if (semantic::lookup_verify_enabled()
        && systemc_objects_indexed_ != systemc_objects_.size()) {
        semantic::lookup_mismatch(
            "ElaboratedDesign::systemc_object_positions");
    }
    const auto found = systemc_objects_by_name_.find(name);
    if (found == systemc_objects_by_name_.end()) {
        return { };
    }
    return found->second;
}

void ElaboratedDesign::freeze_hierarchy_paths()
{
    index_systemc_objects();
    const auto adopt_canonical_paths
        = [&](detail::CanonicalHierarchyPaths& canonical) {
              if (!adopt_paths(canonical.table(), signal_by_name_,
                      string_by_name_, container_by_name_, signal_by_path_,
                      string_by_path_, container_by_path_)) {
                  return false;
              }
              hierarchy_paths_ = canonical.table();
              canonical.mark_adopted();
              return true;
          };
    // A design restored for simulation from its own artifact names exactly
    // the paths elaboration froze into that artifact's table (both payloads
    // are checksummed), so only the name maps are resolved.
    if (auto* const canonical = detail::CanonicalHierarchyPaths::active();
        canonical != nullptr && detail::DeferredProgramValidation::active()
        && adopt_canonical_paths(*canonical)) {
        return;
    }
    std::vector<std::string_view> paths;
    const auto add = [&](const std::string_view path) {
        // Consecutive operations usually name the same interned scope.
        if (!path.empty()
            && (paths.empty() || paths.back().data() != path.data()
                || paths.back().size() != path.size())) {
            paths.push_back(path);
        }
    };
    add(top_);
    for (const auto& root : roots_) {
        add(root);
    }
    for (const auto& signal : signal_info_) {
        add(signal.name);
        for (const auto& binding : signal.vhdl_mode_view_bindings) {
            for (const auto& element : binding.elements) {
                add(element.formal_path);
                add(element.actual_path);
            }
        }
    }
    for (const auto& conversion : boundary_conversions_) {
        add(conversion.path);
    }
    for (const auto& signal : signals_) {
        add(signal.name);
    }
    for (const auto& object : string_object_info_) {
        add(object.name);
    }
    for (const auto& object : string_objects_) {
        add(object.name);
    }
    for (const auto& object : container_object_info_) {
        add(object.name);
    }
    for (const auto& object : container_objects_) {
        add(object.name);
    }
    for (const auto& object : vhdl_protected_object_info_) {
        add(object.name);
    }
    runtime::simir::SharedBodyOperationScan path_operations {
        [](const runtime::simir::Operation& operation) {
            return runtime::simir::operation_holds<runtime::simir::DebugPoint>(
                       operation)
                || runtime::simir::operation_holds<
                    runtime::simir::CoverageControl>(operation)
                || runtime::simir::operation_holds<
                    runtime::simir::CoverageAccess>(operation);
        }
    };
    // The processes' paths are collected on the --jobs threads, into one
    // list per worker (the table below is sorted and unique, so their order
    // does not matter).
    struct WorkerPaths {
        std::vector<std::string_view> paths;
        std::vector<std::string> operation_contexts;
    };
    const auto workers = support::parallel_workers(process_count());
    std::vector<WorkerPaths> worker_paths(workers);
    std::vector worker_scans(workers, path_operations);
    support::parallel_for(process_count(),
        [&](const std::size_t worker, const std::size_t process_index) {
        auto& collected = worker_paths[worker];
        const auto add_path = [&](const std::string_view path) {
            if (!path.empty()
                && (collected.paths.empty()
                    || collected.paths.back().data() != path.data()
                    || collected.paths.back().size() != path.size())) {
                collected.paths.push_back(path);
            }
        };
        auto& contexts = collected.operation_contexts;
        const auto process
            = detail::ElaboratedDesignProcessAccess::process_view(
                *this, process_index);
        add_path(process.name());
        worker_scans[worker].visit_stored(process.operations(),
            [&](const std::size_t index,
                const runtime::simir::Operation& stored) {
            if (const auto* const point
                = runtime::simir::operation_get_if<
                    runtime::simir::DebugPoint>(&stored)) {
                // The scope expanded() would give, without copying the
                // operation.
                const auto& operations = process.operations();
                add_path(operations.debug_scope(
                    operations.debug_point(index, *point).scope).str());
                return;
            }
            const auto operation = process.operations().expanded(index);
            if (const auto* const control
                = runtime::simir::operation_get_if<
                    runtime::simir::CoverageControl>(&operation)) {
                if (!control->instance_context.empty()) {
                    contexts.push_back(
                        control->instance_context);
                }
            } else if (const auto* const access
                = runtime::simir::operation_get_if<
                    runtime::simir::CoverageAccess>(&operation)) {
                if (!access->instance_context.empty()) {
                    contexts.push_back(
                        access->instance_context);
                }
            } else if (const auto* const point
                = runtime::simir::operation_get_if<
                    runtime::simir::DebugPoint>(&operation)) {
                add_path(point->scope.str());
            }
        });
    });
    for (const auto& collected : worker_paths) {
        paths.insert(paths.end(), collected.paths.begin(),
            collected.paths.end());
        for (const auto& path : collected.operation_contexts) {
            add(path);
        }
    }
    for (const auto& specialization : specializations_) {
        add(specialization.instance);
    }
    for (const auto& specify : verilog_specify_paths_) {
        add(specify.instance);
    }
    for (const auto& instance : systemc_instances_) {
        add(instance.instance);
    }
    for (const auto& object : systemc_objects_) {
        add(object.name);
        add(object.parent);
    }
    for (const auto& [path, signal] : signal_by_name_) {
        (void)signal;
        paths.push_back(path);
    }
    for (const auto& [path, object] : string_by_name_) {
        (void)object;
        paths.push_back(path);
    }
    for (const auto& [path, object] : container_by_name_) {
        (void)object;
        paths.push_back(path);
    }
    if (auto* const canonical = detail::CanonicalHierarchyPaths::active();
        canonical != nullptr
        && std::ranges::all_of(paths, [&](const std::string_view path) {
               return canonical->table().contains(path);
           })) {
        // The artifact's table holds every path: use its identities directly
        // (the result a remap onto it would give).
        (void)adopt_canonical_paths(*canonical);
        return;
    }
    support::parallel_sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());

    semantic::HierarchyPathTable::Builder builder;
    for (const auto path : paths) {
        (void)builder.intern(path);
    }
    signal_by_path_.clear();
    string_by_path_.clear();
    container_by_path_.clear();
    signal_by_path_.reserve(signal_by_name_.size());
    string_by_path_.reserve(string_by_name_.size());
    container_by_path_.reserve(container_by_name_.size());
    for (const auto& [path, signal] : signal_by_name_) {
        signal_by_path_.emplace(*builder.find(path), signal);
    }
    for (const auto& [path, object] : string_by_name_) {
        string_by_path_.emplace(*builder.find(path), object);
    }
    for (const auto& [path, object] : container_by_name_) {
        container_by_path_.emplace(*builder.find(path), object);
    }
    hierarchy_paths_ = std::move(builder).freeze();
    // The occurrence table and the declaration-keyed storage stay until the
    // design IR has published the scopes from them (gate BE H5,
    // ElaboratedDesignProcessAccess::release_occurrence_tables).
    signal_companions_.clear();
    container_companions_.clear();
    vhdl_protected_pools_.clear();
    interface_port_handles_.clear();
    interface_handle_occurrences_.clear();
    interface_port_aliases_.clear();
    interface_port_alias_paths_.clear();
    interface_handles_by_unit_.clear();
    clockvar_signals_.clear();
    class_heap_notifier_.reset();
    vhdl_support_storage_.clear();
    class_static_storage_.clear();
    procedural_assign_owners_.clear();
    signal_by_name_.clear();
    string_by_name_.clear();
    container_by_name_.clear();
    static_signal_by_key_.clear();
    static_string_by_key_.clear();
    static_container_by_key_.clear();
    container_element_packed_shape_.clear();
    signal_packed_shape_.clear();
    event_array_by_name_.clear();
    event_arrays_.clear();
    interface_array_elements_.clear();
    signal_unpacked_shape_.clear();
    signal_unpacked_element_members_.clear();
    virtual_interface_write_counts_.clear();
    // The index refers to the compiled design, which may not outlive
    // elaboration.
    class_specializations_.reset();
}

const std::vector<SignalInfo>& ElaboratedDesign::signals() const
{
    return signal_info_.contiguous();
}

const SignalInfo* ElaboratedDesign::find_signal_info(
    const runtime::simir::SignalId signal) const
{
    // Signal ids are dense: each signal is appended with its position as its
    // id (validated on restore), so the entry at `signal` is the one.
    return semantic::checked_find("ElaboratedDesign::find_signal_info",
        [&]() -> const SignalInfo* {
            return signal < signal_info_.size()
                    && signal_info_[signal].id == signal
                ? &signal_info_[signal] : nullptr;
        },
        [&]() -> const SignalInfo* {
            for (std::size_t index = 0; index < signal_info_.size(); ++index) {
                if (signal_info_[index].id == signal) {
                    return &signal_info_[index];
                }
            }
            return nullptr;
        });
}

const std::optional<runtime::simir::SignalDriverInventory>&
ElaboratedDesign::signal_driver_inventory() const noexcept
{
    return signal_driver_inventory_;
}

const std::vector<BoundaryConversionInfo>&
ElaboratedDesign::boundary_conversions() const noexcept
{
    return boundary_conversions_;
}

const std::vector<StringObjectInfo>&
ElaboratedDesign::string_objects() const noexcept
{
    return string_object_info_;
}

const std::deque<ContainerObjectInfo>&
ElaboratedDesign::container_objects() const noexcept
{
    return container_object_info_;
}

namespace {

template <typename Aliases, typename Index>
std::span<const std::uint32_t> alias_positions(const Aliases& aliases,
    Index& index, const runtime::simir::ContainerObjectId object)
{
    if (index.indexed > aliases.size()) {
        index.positions.clear();
        index.indexed = 0U;
    }
    for (; index.indexed < aliases.size(); ++index.indexed) {
        index.positions[aliases[index.indexed].object].push_back(
            static_cast<std::uint32_t>(index.indexed));
    }
    const auto found = index.positions.find(object);
    if (found == index.positions.end()) {
        return { };
    }
    return found->second;
}

} // namespace

std::span<const std::uint32_t> ElaboratedDesign::container_alias_positions(
    const runtime::simir::ContainerObjectId object) const
{
    return alias_positions(
        container_signal_aliases_, container_alias_index_, object);
}

std::span<const std::uint32_t>
ElaboratedDesign::container_element_alias_positions(
    const runtime::simir::ContainerObjectId object) const
{
    return alias_positions(container_element_signal_aliases_,
        container_element_alias_index_, object);
}

void ElaboratedDesign::invalidate_container_alias_indexes() noexcept
{
    container_alias_index_ = { };
    container_element_alias_index_ = { };
}

std::span<const std::uint32_t> ElaboratedDesign::specialization_positions(
    const std::string_view instance) const
{
    // The index catches up on appended entries, so verify mode compares each
    // answer with a fresh scan (an entry changed in place would go stale).
    return semantic::checked_find(
        "ElaboratedDesign::specialization_positions",
        [&]() -> std::span<const std::uint32_t> {
            auto& index = specialization_path_index_;
            if (index.exact_indexed > specializations_.size()) {
                index.exact.clear();
                index.exact_indexed = 0U;
            }
            for (; index.exact_indexed < specializations_.size();
                 ++index.exact_indexed) {
                index.exact[specializations_[index.exact_indexed].instance]
                    .push_back(static_cast<std::uint32_t>(index.exact_indexed));
            }
            const auto found = index.exact.find(instance);
            if (found == index.exact.end()) {
                return { };
            }
            return found->second;
        },
        [&] {
            std::vector<std::uint32_t> positions;
            for (std::size_t position = 0; position < specializations_.size();
                 ++position) {
                if (specializations_[position].instance == instance) {
                    positions.push_back(static_cast<std::uint32_t>(position));
                }
            }
            return positions;
        },
        [](const std::span<const std::uint32_t> indexed,
            const std::vector<std::uint32_t>& fresh) {
            return std::ranges::equal(indexed, fresh);
        });
}

std::span<const std::uint32_t>
ElaboratedDesign::specialization_positions_lowercase(
    const std::string_view lowered) const
{
    auto& index = specialization_path_index_;
    if (index.lowercase_indexed > specializations_.size()) {
        index.lowercase.clear();
        index.lowercase_indexed = 0U;
    }
    for (; index.lowercase_indexed < specializations_.size();
         ++index.lowercase_indexed) {
        std::string key = specializations_[index.lowercase_indexed].instance;
        for (auto& character : key) {
            if (character >= 'A' && character <= 'Z') {
                character = static_cast<char>(character - 'A' + 'a');
            }
        }
        index.lowercase[std::move(key)].push_back(
            static_cast<std::uint32_t>(index.lowercase_indexed));
    }
    const auto found = index.lowercase.find(lowered);
    if (found == index.lowercase.end()) {
        return { };
    }
    return found->second;
}

const SpecializationInfo* ElaboratedDesign::find_specialization(
    const std::string_view instance) const
{
    const auto positions = specialization_positions(instance);
    return positions.empty() ? nullptr : &specializations_[positions.front()];
}

void SystemVerilogInterfaceHandleMap::catch_up_locked() const
{
    const auto rebuild = [&] {
        log_.clear();
        indexed_ = 0U;
        by_handle_.clear();
        indexed_value_.clear();
        ordered_keys_.clear();
        for (const auto& entry : static_cast<const Base&>(*this)) {
            indexed_value_.emplace(&entry.first, entry.second);
            by_handle_[entry.second].push_back(&entry.first);
            ordered_keys_.insert(&entry.first);
        }
    };
    for (; indexed_ < log_.size(); ++indexed_) {
        const auto* key = log_[indexed_];
        const auto found = Base::find(*key);
        if (found == Base::end()) {
            continue;
        }
        ordered_keys_.insert(key);
        const auto value = found->second;
        const auto [slot, inserted] = indexed_value_.try_emplace(key, value);
        if (!inserted) {
            if (slot->second == value) {
                continue;
            }
            auto& old_paths = by_handle_[slot->second];
            old_paths.erase(
                std::remove(old_paths.begin(), old_paths.end(), key),
                old_paths.end());
            slot->second = value;
        }
        by_handle_[value].push_back(key);
    }
    if (indexed_value_.size() != Base::size()
        || ordered_keys_.size() != Base::size()) {
        // A writer that bypassed the logged inserts: index everything.
        rebuild();
    }
}

std::vector<const std::string*>
SystemVerilogInterfaceHandleMap::paths_with_prefix(
    const std::string_view prefix) const
{
    std::lock_guard lock { mutex_ };
    catch_up_locked();
    return semantic::checked_find(
        "SystemVerilogInterfaceHandleMap::paths_with_prefix",
        [&] {
            std::vector<const std::string*> result;
            for (auto at = ordered_keys_.lower_bound(prefix);
                at != ordered_keys_.end()
                && std::string_view { **at }.starts_with(prefix);
                ++at) {
                result.push_back(*at);
            }
            return result;
        },
        [&] {
            std::size_t scanned { };
            for (const auto& entry : static_cast<const Base&>(*this)) {
                scanned += std::string_view { entry.first }.starts_with(prefix)
                    ? 1U : 0U;
            }
            return scanned;
        },
        [](const std::vector<const std::string*>& result,
            const std::size_t scanned) { return result.size() == scanned; });
}

std::vector<const std::string*>
SystemVerilogInterfaceHandleMap::paths_with_handle(
    const std::uint64_t handle) const
{
    std::lock_guard lock { mutex_ };
    catch_up_locked();
    // by_handle_ follows the logged inserts; verify mode compares the key
    // set with the table (whose order is unspecified).
    return semantic::checked_find(
        "SystemVerilogInterfaceHandleMap::paths_with_handle",
        [&] {
            const auto found = by_handle_.find(handle);
            return found == by_handle_.end()
                ? std::vector<const std::string*> { }
                : found->second;
        },
        [&] {
            std::vector<const std::string*> old_paths;
            for (const auto& entry : static_cast<const Base&>(*this)) {
                if (entry.second == handle) {
                    old_paths.push_back(&entry.first);
                }
            }
            std::sort(old_paths.begin(), old_paths.end());
            return old_paths;
        },
        [](std::vector<const std::string*> result,
            const std::vector<const std::string*>& old_paths) {
            std::sort(result.begin(), result.end());
            return result == old_paths;
        });
}

namespace {

[[nodiscard]] std::uint64_t protected_span_key(
    const frontend::SourceSpan& span) noexcept
{
    return (static_cast<std::uint64_t>(span.begin.offset) << 32U)
        ^ static_cast<std::uint64_t>(span.end.offset);
}

// The first protected object (with members) for which `matches` holds: the
// old scan the protected object index answers for.
template <typename Matches>
[[nodiscard]] std::optional<std::uint32_t> first_protected_object(
    const std::vector<VhdlProtectedObjectInfo>& objects, Matches&& matches)
{
    for (std::size_t position { }; position < objects.size(); ++position) {
        if (!objects[position].members.empty() && matches(objects[position])) {
            return static_cast<std::uint32_t>(position);
        }
    }
    return std::nullopt;
}

} // namespace

bool ElaboratedDesign::container_change_signals_below(
    const std::size_t limit) const
{
    auto& index = container_change_signal_index_;
    std::lock_guard lock { index.mutex };
    if (container_objects_.size() < index.indexed
        || (index.indexed != 0U && container_objects_.data() != index.data)) {
        // Shrunk or replaced: index again. Growth that moved the storage
        // also lands here, once per reallocation.
        index.indexed = 0U;
        index.largest.reset();
    }
    index.data = container_objects_.data();
    for (; index.indexed < container_objects_.size(); ++index.indexed) {
        const auto& signal = container_objects_[index.indexed].change_signal;
        if (signal && (!index.largest || *index.largest < *signal)) {
            index.largest = signal;
        }
    }
    const auto largest = semantic::checked_find(
        "container change-signal maximum", [&] { return index.largest; },
        [&] {
            std::optional<runtime::simir::SignalId> scanned;
            for (const auto& object : container_objects_) {
                if (object.change_signal
                    && (!scanned || *scanned < *object.change_signal)) {
                    scanned = object.change_signal;
                }
            }
            return scanned;
        });
    return !largest || *largest < limit;
}

void ElaboratedDesign::set_container_change_signal(
    const std::size_t object, const runtime::simir::SignalId signal)
{
    container_objects_[object].change_signal = signal;
    auto& index = container_change_signal_index_;
    std::lock_guard lock { index.mutex };
    if (!index.largest || *index.largest < signal) {
        index.largest = signal;
    }
}

void ElaboratedDesign::protected_object_index_catch_up(
    VhdlProtectedObjectIndex& index) const
{
    // The caller holds index.mutex.
    if (index.indexed > vhdl_protected_object_info_.size()) {
        index.indexed = 0U;
        index.first_named.clear();
        index.first_anchored.clear();
        index.by_span.clear();
    }
    for (; index.indexed < vhdl_protected_object_info_.size();
         ++index.indexed) {
        const auto position = static_cast<std::uint32_t>(index.indexed);
        const auto& object = vhdl_protected_object_info_[index.indexed];
        index.by_span[protected_span_key(object.declaration_span)]
            .push_back(position);
        if (object.members.empty()) {
            continue;
        }
        index.first_named.try_emplace(object.name, position);
        index.first_anchored.try_emplace(
            static_cast<std::uint64_t>(object.members.front().storage),
            position);
    }
}

std::optional<std::uint32_t> ElaboratedDesign::protected_object_first_with_prefix(
    const std::string_view prefix) const
{
    auto& index = vhdl_protected_object_index_;
    return semantic::checked_find("protected object index (prefix)",
        [&] {
            std::optional<std::uint32_t> found;
            std::lock_guard lock { index.mutex };
            protected_object_index_catch_up(index);
            // The first position among the distinct names with the prefix:
            // each name maps to its own first position, so the minimum is
            // the first object of the table with such a name.
            for (auto name = index.first_named.lower_bound(prefix);
                 name != index.first_named.end()
                 && std::string_view { name->first }.starts_with(prefix);
                 ++name) {
                if (!found || name->second < *found) {
                    found = name->second;
                }
            }
            return found;
        },
        [&] {
            return first_protected_object(vhdl_protected_object_info_,
                [&](const VhdlProtectedObjectInfo& candidate) {
                    return candidate.name.starts_with(prefix);
                });
        });
}

std::optional<std::uint32_t> ElaboratedDesign::protected_object_first_named(
    const std::string_view name) const
{
    auto& index = vhdl_protected_object_index_;
    return semantic::checked_find("protected object index (name)",
        [&] {
            std::lock_guard lock { index.mutex };
            protected_object_index_catch_up(index);
            const auto entry = index.first_named.find(name);
            return entry != index.first_named.end()
                ? std::optional<std::uint32_t> { entry->second }
                : std::nullopt;
        },
        [&] {
            return first_protected_object(vhdl_protected_object_info_,
                [&](const VhdlProtectedObjectInfo& candidate) {
                    return candidate.name == name;
                });
        });
}

std::optional<std::uint32_t> ElaboratedDesign::protected_object_first_anchored(
    const runtime::simir::ContainerObjectId storage) const
{
    auto& index = vhdl_protected_object_index_;
    return semantic::checked_find("protected object index (anchor)",
        [&] {
            std::lock_guard lock { index.mutex };
            protected_object_index_catch_up(index);
            const auto entry
                = index.first_anchored.find(static_cast<std::uint64_t>(storage));
            return entry != index.first_anchored.end()
                ? std::optional<std::uint32_t> { entry->second }
                : std::nullopt;
        },
        [&] {
            return first_protected_object(vhdl_protected_object_info_,
                [&](const VhdlProtectedObjectInfo& candidate) {
                    return candidate.members.front().storage == storage;
                });
        });
}

std::vector<std::uint32_t> ElaboratedDesign::protected_objects_at_span(
    const frontend::SourceSpan& span) const
{
    auto& index = vhdl_protected_object_index_;
    return semantic::checked_find("protected object index (span)",
        [&] {
            std::lock_guard lock { index.mutex };
            protected_object_index_catch_up(index);
            const auto entry = index.by_span.find(protected_span_key(span));
            return entry != index.by_span.end() ? entry->second
                                                : std::vector<std::uint32_t> { };
        },
        [&] {
            std::vector<std::uint32_t> scanned;
            for (std::size_t position { };
                 position < vhdl_protected_object_info_.size(); ++position) {
                if (vhdl_protected_object_info_[position].declaration_span
                    == span) {
                    scanned.push_back(static_cast<std::uint32_t>(position));
                }
            }
            return scanned;
        },
        // The key is a superset: every scanned object must be listed, in
        // order.
        [](const std::vector<std::uint32_t>& found,
            const std::vector<std::uint32_t>& scanned) {
            std::size_t next { };
            for (const auto position : found) {
                if (next < scanned.size() && scanned[next] == position) {
                    ++next;
                }
            }
            return next == scanned.size();
        });
}

const std::vector<runtime::simir::ContainerElementSignalAlias>&
ElaboratedDesign::container_element_signal_aliases() const noexcept
{
    return container_element_signal_aliases_;
}

const std::vector<runtime::simir::ContainerAggregateSignalAlias>&
ElaboratedDesign::container_aggregate_signal_aliases() const noexcept
{
    return container_aggregate_signal_aliases_;
}

const std::vector<VhdlProtectedObjectInfo>&
ElaboratedDesign::vhdl_protected_objects() const noexcept
{
    return vhdl_protected_object_info_;
}

const std::vector<runtime::simir::Process>&
ElaboratedDesign::processes() const
{
    if (process_builder_) {
        throw std::logic_error(
            "fresh elaboration process rows are not yet published");
    }
    if (process_rows_) {
        std::vector<runtime::simir::Process> materialized;
        materialized.reserve(process_count());
        for (std::size_t index = 0; index < process_count(); ++index) {
            materialized.push_back(process_view(index).materialize());
        }
        processes_.swap(materialized);
        process_rows_.reset();
    }
    return processes_;
}

bool ElaboratedDesign::has_nine_value_signals() const noexcept
{
    return std::ranges::any_of(signals_, [](const auto& signal) {
        return signal.value_kind == runtime::simir::ValueKind::logic9;
    });
}

std::size_t ElaboratedDesign::bind_primitive_delay_slots()
{
    using namespace runtime::simir;
    std::vector<ProcessId> drivers;
    for (const auto& primitive : verilog_primitives_) {
        drivers.insert(drivers.end(), primitive.drivers.begin(),
            primitive.drivers.end());
    }
    // The delayed copy of a net that an SDF interconnect or port delay
    // delays is retimed like a primitive's output.
    for (const auto& delay : sdf_net_delays_) {
        if (delay.delayed) {
            for (const auto driver : delay.drivers()) {
                drivers.push_back(driver);
            }
        }
    }
    if (drivers.empty()) {
        return 0U;
    }
    std::ranges::sort(drivers);
    drivers.erase(std::ranges::unique(drivers).begin(), drivers.end());
    (void)processes();
    const auto delayed = [](const runtime::SimulationTick delay) {
        return WaitFor { delay };
    };
    std::size_t changed { };
    for (const auto id : drivers) {
        if (id >= processes_.size()) {
            continue;
        }
        for (auto& operation : processes_[id].operations) {
            std::optional<std::uint32_t> offset;
            SignalId signal { };
            RegisterId source { };
            TransitionDelays delays;
            SignalUpdateDomain domain { };
            if (const auto* write = operation_get_if<WriteInertial>(&operation)) {
                signal = write->signal.id();
                source = write->source;
                delays = write->delays;
                domain = write->domain;
            } else if (const auto* slice
                = operation_get_if<WriteInertialSlice>(&operation)) {
                signal = slice->signal.id();
                source = slice->source;
                offset = slice->offset;
                delays = slice->delays;
                domain = slice->domain;
            } else {
                continue;
            }
            WriteDelayed slotted;
            slotted.signal = SignalRef::direct(signal);
            slotted.source = source;
            slotted.delay = delayed(delays.rise);
            slotted.offset = offset;
            slotted.inertial = true;
            slotted.domain = domain;
            slotted.fall = delayed(delays.fall);
            slotted.turnoff = delayed(delays.turnoff);
            slotted.slotted = true;
            operation = std::move(slotted);
            ++changed;
        }
    }
    return changed;
}

bool ElaboratedDesign::scan_simulation_control()
{
    using namespace runtime::simir;
    const auto holds = [](const OperationList& operations) {
        return std::ranges::any_of(operations, [](const Operation& operation) {
            const auto* request = operation_get_if<HostRequest>(&operation);
            return request != nullptr
                && std::holds_alternative<SimulationControlRequest>(
                    request->request);
        });
    };
    if (process_rows_) {
        return std::ranges::any_of(process_rows_->rows, [&](const auto& row) {
            return holds(row.instance.operations);
        });
    }
    (void)processes();
    return std::ranges::any_of(processes_, [&](const auto& process) {
        return holds(process.operations);
    });
}

std::size_t ElaboratedDesign::process_count() const noexcept
{
    if (process_builder_) {
        return process_builder_->size();
    }
    return process_rows_ ? process_rows_->rows.size() : processes_.size();
}

void ElaboratedDesign::append_process_record(runtime::simir::Process process,
    const std::optional<OccurrenceId> owner)
{
    record_owner(process_owners_, process_count(), owner);
    if (!process_builder_) {
        if (process_rows_ || !processes_.empty()) {
            throw std::logic_error(
                "cannot append a fresh process after process publication");
        }
        process_builder_
            = std::make_shared<detail::RuntimeProcessProgramTableBuilder>();
    }
    process_builder_->append(std::move(process));
}

void ElaboratedDesign::append_process_instance_record(
    std::shared_ptr<const runtime::simir::ProcessProgramTemplate> common,
    runtime::simir::ProcessInstanceProgram instance,
    const std::optional<OccurrenceId> owner)
{
    record_owner(process_owners_, process_count(), owner);
    if (!process_builder_) {
        if (process_rows_ || !processes_.empty()) {
            throw std::logic_error(
                "cannot append a fresh process after process publication");
        }
        process_builder_
            = std::make_shared<detail::RuntimeProcessProgramTableBuilder>();
    }
    process_builder_->append(std::move(common), std::move(instance));
}

void ElaboratedDesign::replace_process_record(
    const std::size_t process,
    runtime::simir::Process instance)
{
    if (!process_builder_) {
        throw std::logic_error(
            "fresh process rows are no longer mutable");
    }
    process_builder_->replace(process, std::move(instance));
}

void ElaboratedDesign::rebuild_process_record(
    const std::size_t process,
    runtime::simir::Process program)
{
    if (!process_builder_) {
        throw std::logic_error(
            "fresh process rows are no longer mutable");
    }
    process_builder_->rebuild(process, std::move(program));
}

std::shared_ptr<const runtime::simir::ProcessProgramTemplate>
ElaboratedDesign::intern_process_template(
    const runtime::simir::ProcessProgramView& process)
{
    if (!process_builder_) {
        if (process_rows_ || !processes_.empty()) {
            throw std::logic_error(
                "cannot intern a template after process publication");
        }
        process_builder_
            = std::make_shared<detail::RuntimeProcessProgramTableBuilder>();
    }
    return process_builder_->intern_template(process);
}

runtime::simir::ProcessProgramView ElaboratedDesign::process_view(
    const std::size_t process) const noexcept
{
    if (process_builder_) {
        return process_builder_->view(process);
    }
    if (process_rows_) {
        if (process >= process_rows_->rows.size()) {
            return { };
        }
        const auto& row = process_rows_->rows[process];
        if (row.template_id >= process_rows_->templates.size()) {
            return { };
        }
        return runtime::simir::ProcessProgramView(
            *process_rows_->templates[row.template_id], row.instance);
    }
    if (process >= processes_.size()) {
        return { };
    }
    return runtime::simir::ProcessProgramView(processes_[process]);
}

void ElaboratedDesign::record_vpi_callee(
    std::string caller, VpiCalleeInfo callee)
{
    pending_vpi_callees_.emplace_back(std::move(caller), std::move(callee));
}

void ElaboratedDesign::finalize_process_rows()
{
    if (process_builder_) {
        process_rows_ = std::move(*process_builder_).freeze();
        process_builder_.reset();
    }
    // The hierarchy is complete: growth capacity is released before the
    // design is finalized (its peak).
    occurrences_.shrink_to_fit();
    for (auto& specialization : specializations_) {
        specialization.vpi_generate_scopes.shrink_to_fit();
    }
    uses_simulation_control_ = scan_simulation_control();
    if (pending_vpi_callees_.empty()) {
        return;
    }
    std::unordered_map<std::string_view, std::size_t> by_instance;
    std::map<std::pair<std::string_view, std::string_view>,
        std::vector<std::size_t>>
        by_unit;
    for (std::size_t index = 0U; index < specializations_.size(); ++index) {
        const auto& specialization = specializations_[index];
        by_instance.emplace(specialization.instance, index);
        by_unit[{ specialization.library, specialization.unit }].push_back(
            index);
    }
    // A call bound to two callables (through a virtual interface, say) has
    // no one callee.
    std::set<std::tuple<std::size_t, bool, std::uint32_t>> ambiguous;
    for (auto& [caller, callee] : pending_vpi_callees_) {
        const auto owner = by_instance.find(caller);
        if (owner == by_instance.end()) {
            continue;
        }
        const auto& source = specializations_[owner->second];
        const std::vector<std::size_t> own { owner->second };
        const auto& targets = callee.instance.empty()
            ? by_unit.at({ source.library, source.unit })
            : own;
        for (const auto target : targets) {
            auto& callees = specializations_[target].vpi_callees;
            const auto existing = std::ranges::find_if(callees,
                [&](const VpiCalleeInfo& recorded) {
                    return recorded.statement == callee.statement
                        && recorded.id == callee.id;
                });
            if (existing == callees.end()) {
                callees.push_back(callee);
            } else if (existing->declaration != callee.declaration
                || existing->dpi != callee.dpi
                || existing->instance != callee.instance) {
                ambiguous.emplace(target, callee.statement, callee.id);
            }
        }
    }
    pending_vpi_callees_.clear();
    for (const auto& [target, statement, id] : ambiguous) {
        std::erase_if(specializations_[target].vpi_callees,
            [&](const VpiCalleeInfo& recorded) {
                return recorded.statement == statement && recorded.id == id;
            });
    }
}

detail::RuntimeProcessProgramTableBuilder::
RuntimeProcessProgramTableBuilder()
    : table_ { std::make_shared<RuntimeProcessProgramTable>() }
{
}

std::size_t detail::RuntimeProcessProgramTableBuilder::size() const noexcept
{
    return table_->rows.size();
}

runtime::simir::ProcessProgramView
detail::RuntimeProcessProgramTableBuilder::view(
    const std::size_t process) const noexcept
{
    if (process >= table_->rows.size()) {
        return { };
    }
    const auto& row = table_->rows[process];
    if (row.template_id >= table_->templates.size()) {
        return { };
    }
    return runtime::simir::ProcessProgramView(
        *table_->templates[row.template_id], row.instance);
}

std::shared_ptr<const runtime::simir::ProcessProgramTemplate>
detail::RuntimeProcessProgramTableBuilder::intern_template(
    const runtime::simir::ProcessProgramView& process)
{
    return template_pool_.intern(process);
}

std::uint32_t
detail::RuntimeProcessProgramTableBuilder::intern_table_template(
    std::shared_ptr<const runtime::simir::ProcessProgramTemplate> common)
{
    if (!common) {
        throw std::invalid_argument(
            "runtime process template cannot be null");
    }
    if (const auto found = template_ids_.find(common.get());
        found != template_ids_.end()) {
        return found->second;
    }
    if (table_->templates.size()
        > std::numeric_limits<std::uint32_t>::max()) {
        throw std::length_error(
            "runtime process template table exceeds its ID range");
    }
    reserve_for_append(table_->templates);
    const auto id = static_cast<std::uint32_t>(table_->templates.size());
    template_ids_.emplace(common.get(), id);
    table_->templates.push_back(std::move(common));
    return id;
}

void detail::RuntimeProcessProgramTableBuilder::append(
    runtime::simir::Process process)
{
    if (table_->rows.size() > std::numeric_limits<runtime::simir::ProcessId>::max()
        || process.id != table_->rows.size()) {
        throw std::invalid_argument(
            "fresh runtime process IDs must be dense and ordered");
    }
    reserve_for_append(table_->rows);
    const runtime::simir::ProcessProgramView view { process };
    auto common = template_pool_.intern(view);
    runtime::simir::ProcessInstanceProgram instance { std::move(process) };
    append(std::move(common), std::move(instance));
}

void detail::RuntimeProcessProgramTableBuilder::append(
    std::shared_ptr<const runtime::simir::ProcessProgramTemplate> common,
    runtime::simir::ProcessInstanceProgram instance)
{
    if (table_->rows.size() > std::numeric_limits<runtime::simir::ProcessId>::max()
        || instance.id != table_->rows.size()) {
        throw std::invalid_argument(
            "fresh runtime process IDs must be dense and ordered");
    }
    if (!common) {
        throw std::invalid_argument(
            "runtime process template cannot be null");
    }
    reserve_for_append(table_->rows);
    const auto template_id = intern_table_template(std::move(common));
    table_->rows.push_back(RuntimeProcessProgramRow {
        template_id, std::move(instance)
    });
}

void detail::RuntimeProcessProgramTableBuilder::replace(
    const std::size_t process,
    runtime::simir::Process instance)
{
    if (process >= table_->rows.size()) {
        throw std::out_of_range("runtime process row is out of range");
    }
    auto& row = table_->rows[process];
    if (instance.id != row.instance.id
        || row.template_id >= table_->templates.size()
        || !table_->templates[row.template_id]->matches(instance)) {
        throw std::invalid_argument(
            "replacement process instance changes its shared template");
    }
    row.instance = runtime::simir::ProcessInstanceProgram {
        std::move(instance)
    };
}

void detail::RuntimeProcessProgramTableBuilder::rebuild(
    const std::size_t process,
    runtime::simir::Process program)
{
    if (process >= table_->rows.size()
        || program.id != table_->rows[process].instance.id) {
        throw std::out_of_range("runtime process row is out of range");
    }
    const runtime::simir::ProcessProgramView view { program };
    auto common = template_pool_.intern(view);
    const auto template_id = intern_table_template(std::move(common));
    table_->rows[process] = RuntimeProcessProgramRow {
        template_id,
        runtime::simir::ProcessInstanceProgram { std::move(program) },
    };
}

std::shared_ptr<const detail::RuntimeProcessProgramTable>
detail::RuntimeProcessProgramTableBuilder::freeze() && noexcept
{
    template_pool_.clear();
    // A rebuilt row may name a template interned after later rows' ones;
    // number templates by first use, as the published table requires.
    std::vector<std::uint32_t> renumbered(
        table_->templates.size(), std::numeric_limits<std::uint32_t>::max());
    std::vector<std::shared_ptr<const runtime::simir::ProcessProgramTemplate>>
        templates;
    templates.reserve(table_->templates.size());
    for (auto& row : table_->rows) {
        auto& id = renumbered[row.template_id];
        if (id == std::numeric_limits<std::uint32_t>::max()) {
            id = static_cast<std::uint32_t>(templates.size());
            templates.push_back(table_->templates[row.template_id]);
        }
        row.template_id = id;
    }
    table_->templates = std::move(templates);
    table_->rows.shrink_to_fit();
    return std::move(table_);
}

const std::vector<SpecializationInfo>&
ElaboratedDesign::specializations() const noexcept
{
    return specializations_;
}

const std::vector<SpecializationInfo>& ElaboratedDesign::vpi_specializations() const
{
    if (deferred_vpi_tables_) {
        const auto mutex = deferred_vpi_tables_->mutex;
        const std::lock_guard lock { *mutex };
        if (deferred_vpi_tables_) {
            (*deferred_vpi_tables_->loader)(specializations_);
            deferred_vpi_tables_.reset();
        }
    }
    return specializations_;
}

std::vector<SpecializationInfo>& ElaboratedDesign::mutable_specializations() noexcept
{
    return specializations_;
}

void ElaboratedDesign::defer_vpi_tables(VpiTablesLoader loader)
{
    deferred_vpi_tables_ = DeferredVpiTables {
        std::make_shared<const VpiTablesLoader>(std::move(loader)),
        std::make_shared<std::mutex>() };
}

SpecializationVpiTables take_vpi_tables(SpecializationInfo& specialization)
{
    return SpecializationVpiTables {
        std::move(specialization.vpi_typedefs),
        std::move(specialization.vpi_cast_typespecs),
        std::move(specialization.vpi_let_uses),
        std::move(specialization.vpi_callees),
        std::move(specialization.vpi_formal_typespecs),
        std::move(specialization.vpi_parameter_typespecs),
        std::move(specialization.vpi_port_typespecs),
        std::move(specialization.vpi_nettype_typespecs),
        std::move(specialization.vpi_generate_scopes),
        std::move(specialization.vpi_package_parameters),
        std::move(specialization.vpi_package_typedefs),
        std::move(specialization.vpi_package_formal_typespecs),
        std::move(specialization.vpi_class_property_typespecs),
        std::move(specialization.vpi_class_typedefs),
        std::move(specialization.vpi_class_parameters),
        std::move(specialization.vpi_param_assigns),
        std::move(specialization.vpi_type_parameters) };
}

SpecializationVpiTables copy_vpi_tables(const SpecializationInfo& specialization)
{
    return SpecializationVpiTables {
        specialization.vpi_typedefs,
        specialization.vpi_cast_typespecs,
        specialization.vpi_let_uses,
        specialization.vpi_callees,
        specialization.vpi_formal_typespecs,
        specialization.vpi_parameter_typespecs,
        specialization.vpi_port_typespecs,
        specialization.vpi_nettype_typespecs,
        specialization.vpi_generate_scopes,
        specialization.vpi_package_parameters,
        specialization.vpi_package_typedefs,
        specialization.vpi_package_formal_typespecs,
        specialization.vpi_class_property_typespecs,
        specialization.vpi_class_typedefs,
        specialization.vpi_class_parameters,
        specialization.vpi_param_assigns,
        specialization.vpi_type_parameters };
}

void put_vpi_tables(SpecializationInfo& specialization, SpecializationVpiTables tables)
{
    specialization.vpi_typedefs = std::move(tables.vpi_typedefs);
    specialization.vpi_cast_typespecs = std::move(tables.vpi_cast_typespecs);
    specialization.vpi_let_uses = std::move(tables.vpi_let_uses);
    specialization.vpi_callees = std::move(tables.vpi_callees);
    specialization.vpi_formal_typespecs = std::move(tables.vpi_formal_typespecs);
    specialization.vpi_parameter_typespecs = std::move(tables.vpi_parameter_typespecs);
    specialization.vpi_port_typespecs = std::move(tables.vpi_port_typespecs);
    specialization.vpi_nettype_typespecs = std::move(tables.vpi_nettype_typespecs);
    specialization.vpi_generate_scopes = std::move(tables.vpi_generate_scopes);
    specialization.vpi_package_parameters = std::move(tables.vpi_package_parameters);
    specialization.vpi_package_typedefs = std::move(tables.vpi_package_typedefs);
    specialization.vpi_package_formal_typespecs = std::move(tables.vpi_package_formal_typespecs);
    specialization.vpi_class_property_typespecs = std::move(tables.vpi_class_property_typespecs);
    specialization.vpi_class_typedefs = std::move(tables.vpi_class_typedefs);
    specialization.vpi_class_parameters = std::move(tables.vpi_class_parameters);
    specialization.vpi_param_assigns = std::move(tables.vpi_param_assigns);
    specialization.vpi_type_parameters = std::move(tables.vpi_type_parameters);
}

const std::vector<UdpTableInfo>&
ElaboratedDesign::udp_tables() const noexcept
{
    return udp_tables_;
}

const std::vector<VerilogSpecifyPathInfo>&
ElaboratedDesign::verilog_specify_paths() const noexcept
{
    return verilog_specify_paths_;
}

const std::vector<VerilogPrimitiveInfo>&
ElaboratedDesign::verilog_primitives() const noexcept
{
    return verilog_primitives_;
}

const std::vector<SdfNetDelayInfo>&
ElaboratedDesign::sdf_net_delays() const noexcept
{
    return sdf_net_delays_;
}

const std::vector<HierarchicalSignalRead>&
ElaboratedDesign::hierarchical_reads() const noexcept
{
    return hierarchical_reads_;
}

const std::unordered_map<std::string, runtime::simir::ContainerType>&
ElaboratedDesign::class_container_types() const noexcept
{
    return class_container_types_;
}

const std::vector<std::uint64_t>&
ElaboratedDesign::process_random_ordinals() const noexcept
{
    return process_random_ordinals_;
}

const std::vector<runtime::simir::Process>&
ElaboratedDesign::subprograms() const noexcept
{
    return subprograms_;
}

void ElaboratedDesign::record_class_container_type(
    std::string identity, runtime::simir::ContainerType type)
{
    class_container_types_.try_emplace(std::move(identity), std::move(type));
}

const std::vector<ClassStaticStorageName>&
ElaboratedDesign::class_static_storage_names() const noexcept
{
    return class_static_storage_names_;
}

std::string ElaboratedDesign::record_class_static_storage(
    const std::uint32_t specialization, const std::uint32_t property,
    const std::string_view specialization_identity,
    const std::string_view name)
{
    const auto [row, inserted] = class_static_storage_rows_.try_emplace(
        std::pair { specialization, property },
        class_static_storage_names_.size());
    if (inserted) {
        class_static_storage_names_.push_back(ClassStaticStorageName {
            support::member_identity(specialization_identity, name),
            std::string { specialization_identity }, std::string { name } });
    }
    return class_static_storage_names_[row->second].identity;
}

const std::vector<runtime::simir::ModuleTimingCheck>&
ElaboratedDesign::verilog_timing_checks() const noexcept
{
    return verilog_timing_checks_;
}

const std::vector<SystemCInstanceInfo>&
ElaboratedDesign::systemc_instances() const noexcept
{
    return systemc_instances_;
}

const std::vector<SystemCProcessInfo>&
ElaboratedDesign::systemc_processes() const noexcept
{
    return systemc_processes_;
}

const std::vector<SystemCNamedObjectInfo>&
ElaboratedDesign::systemc_objects() const noexcept
{
    return systemc_objects_;
}

std::optional<runtime::simir::SignalId>
ElaboratedDesign::find_signal(
    const std::string_view name) const noexcept
{
    if (const auto path = hierarchy_paths_.find(name)) {
        if (const auto found = signal_by_path_.find(*path);
            found != signal_by_path_.end()) {
            return found->second;
        }
    }
    // The first SystemC object with the name and a signal (indexed by
    // index_systemc_objects, which checks the index in verify mode).
    if (const auto found = systemc_objects_by_name_.find(name);
        found != systemc_objects_by_name_.end()) {
        for (const auto position : found->second) {
            if (systemc_objects_[position].signal) {
                return systemc_objects_[position].signal;
            }
        }
    }
    return std::nullopt;
}

bool ElaboratedDesign::storage_alias_path(const std::string_view path) const
{
    return storage_alias_paths_.contains(path);
}

bool ElaboratedDesign::root_relative_alias_path(
    const std::string_view path) const
{
    return root_relative_alias_paths_.contains(path);
}

std::vector<std::pair<std::string, runtime::simir::SignalId>>
ElaboratedDesign::signal_paths() const
{
    std::vector<std::pair<std::string, runtime::simir::SignalId>> result;
    result.reserve(signal_by_path_.size() + systemc_objects_.size());
    for (const auto& [path, signal] : signal_by_path_) {
        result.emplace_back(hierarchy_paths_.view(path), signal);
    }
    for (const auto& object : systemc_objects_) {
        if (object.signal) {
            result.emplace_back(object.name, *object.signal);
        }
    }
    std::sort(
        result.begin(),
        result.end(),
        [](const auto& left, const auto& right) {
            if (left.first != right.first) {
                return left.first < right.first;
            }
            return left.second < right.second;
        });
    result.erase(
        std::unique(result.begin(), result.end()), result.end());
    return result;
}

std::optional<runtime::simir::ContainerObjectId>
ElaboratedDesign::find_container(
    const std::string_view name) const noexcept
{
    if (const auto path = hierarchy_paths_.find(name)) {
        if (const auto found = container_by_path_.find(*path);
            found != container_by_path_.end()) {
            return found->second;
        }
    }
    return std::nullopt;
}

namespace {

// The virtual interface handle table as artifact rows, in path order so the
// artifact bytes do not depend on hashing.
std::vector<std::pair<std::string, std::uint64_t>> interface_handle_rows(
    const std::unordered_map<std::string, std::uint64_t>& handles)
{
    std::vector<std::pair<std::string, std::uint64_t>> result(
        handles.begin(), handles.end());
    std::ranges::sort(result);
    return result;
}

// The class container types as artifact rows, in identity order.
std::vector<std::pair<std::string, runtime::simir::ContainerType>>
class_container_rows(
    const std::unordered_map<std::string, runtime::simir::ContainerType>&
        types)
{
    std::vector<std::pair<std::string, runtime::simir::ContainerType>> result(
        types.begin(), types.end());
    std::ranges::sort(result, { },
        &std::pair<std::string, runtime::simir::ContainerType>::first);
    return result;
}

// The class static storage as artifact rows, in identity order.
std::vector<ClassStaticStorageName> class_static_storage_name_rows(
    const std::vector<ClassStaticStorageName>& storage)
{
    auto result = storage;
    std::ranges::sort(result, { }, &ClassStaticStorageName::identity);
    return result;
}

// The paths of a by-path object index with their objects, in lexical order.
template <typename Object, typename ByPath>
std::vector<std::pair<std::string, Object>> sorted_object_paths(
    const ByPath& by_path, const semantic::HierarchyPathTable& paths)
{
    std::vector<std::pair<std::string, Object>> result;
    result.reserve(by_path.size());
    for (const auto& [path, object] : by_path) {
        result.emplace_back(paths.view(path), object);
    }
    std::ranges::sort(result);
    return result;
}

} // namespace

std::vector<std::pair<std::string, runtime::simir::StringObjectId>>
ElaboratedDesign::string_paths() const
{
    return sorted_object_paths<runtime::simir::StringObjectId>(
        string_by_path_, hierarchy_paths_);
}

std::vector<std::pair<
    std::string, runtime::simir::ContainerObjectId>>
ElaboratedDesign::container_paths() const
{
    return sorted_object_paths<runtime::simir::ContainerObjectId>(
        container_by_path_, hierarchy_paths_);
}

std::unique_ptr<runtime::simir::Interpreter>
ElaboratedDesign::create_interpreter(
    const runtime::SchedulerOptions options,
    const std::uint64_t seed) const&
{
    auto interpreter = std::make_unique<runtime::simir::Interpreter>(options, seed);
    interpreter->reserve_process_capacity(process_count());
    populate_interpreter(interpreter.get(), false);
    return interpreter;
}

std::unique_ptr<runtime::simir::Interpreter>
ElaboratedDesign::create_interpreter(
    const runtime::SchedulerOptions options,
    const std::uint64_t seed) &&
{
    auto interpreter = std::make_unique<runtime::simir::Interpreter>(options, seed);
    interpreter->reserve_process_capacity(process_count());
    populate_interpreter(interpreter.get(), false,
        process_rows_ ? nullptr : &processes_);
    process_rows_.reset();
    return interpreter;
}

std::unique_ptr<runtime::simir::Interpreter>
ElaboratedDesign::create_interpreter(
    const runtime::SchedulerOptions options,
    const std::uint64_t seed,
    const ConeFusionPlan& plan) &&
{
    auto interpreter = std::make_unique<runtime::simir::Interpreter>(options, seed);
    interpreter->reserve_process_capacity(process_count());
    populate_interpreter(interpreter.get(), false,
        process_rows_ ? nullptr : &processes_, &plan);
    process_rows_.reset();
    std::vector<runtime::simir::FusedConeRuntimeSpec> specs;
    specs.reserve(plan.cones.size());
    for (const auto& cone : plan.cones) {
        runtime::simir::FusedConeRuntimeSpec spec;
        spec.members = cone.members;
        spec.sink = cone.sink;
        spec.internal_signals = cone.internal_signals;
        spec.boundary_inputs = cone.boundary_inputs;
        specs.push_back(std::move(spec));
    }
    // populate_interpreter recorded each sink's original program.
    for (std::size_t index = 0U; index < specs.size(); ++index) {
        specs[index].sink_original
            = std::move(fused_sink_originals_[index]);
    }
    fused_sink_originals_.clear();
    runtime::simir::InterpreterProgramAccess::install_fused_cones(
        *interpreter, std::move(specs), plan.dormant);
    return interpreter;
}

namespace {

    // A run-time error of the static kernel's initialization, naming its
    // process as a run's error does (the kernel computes the design's
    // initial effective values as it is installed, IEEE 1076-2008 14.7.5.2).
    class KernelInitializationError final
        : public runtime::simir::InterpreterError {
    public:
        KernelInitializationError(const runtime::simir::InterpreterError& cause,
            const std::string_view process_name)
            : InterpreterError(cause)
            , text_(std::string { cause.what() } + "; process '"
                  + std::string { process_name } + "'")
        {
        }
        [[nodiscard]] const char* what() const noexcept override
        {
            return text_.c_str();
        }

    private:
        std::string text_;
    };

} // namespace

std::unique_ptr<runtime::simir::Interpreter>
ElaboratedDesign::create_interpreter(
    const runtime::SchedulerOptions options,
    const std::uint64_t seed,
    const StaticKernelPlan& plan) &&
{
    if (plan.disabled || !plan.spec) {
        throw std::invalid_argument("static kernel plan is empty");
    }
    // The design's own processes (an error of the kernel's host has none).
    const auto design_processes = process_count();
    // A design without members (hosted processes or commit programs only):
    // the kernel's host is a process of its own, added after the design's
    // processes (plan_static_kernel).
    const bool synthetic_host = plan.spec->members.empty();
    if (synthetic_host && plan.host != process_count()) {
        throw std::invalid_argument("static kernel host is not a new process");
    }
    // Reuse the fused-cone substitution: the host runs its stub program and
    // every other member is dormant.
    ConeFusionPlan substitution;
    if (!synthetic_host) {
        ConeFusionPlanCone host;
        host.sink = plan.host;
        host.fused = plan.host_program;
        substitution.cones.push_back(std::move(host));
    }
    for (const auto& member : plan.spec->members) {
        if (member.process != plan.host) {
            substitution.dormant.push_back(member.process);
        }
    }
    std::ranges::sort(substitution.dormant);
    auto interpreter = std::make_unique<runtime::simir::Interpreter>(options, seed);
    interpreter->reserve_process_capacity(process_count() + (synthetic_host ? 1U : 0U));
    populate_interpreter(interpreter.get(), false,
        process_rows_ ? nullptr : &processes_, &substitution);
    process_rows_.reset();
    // The design is consumed here; the plan's specification moves into the
    // kernel rather than being copied (85k members for the throughput cases).
    auto spec = std::move(*plan.spec);
    spec.host = plan.host;
    if (synthetic_host) {
        auto host_process = plan.host_program;
        host_process.id = plan.host;
        if (interpreter->add_process(std::move(host_process)) != plan.host) {
            throw std::logic_error("static kernel host process id mismatch");
        }
        spec.host_original = plan.host_program;
    } else {
        spec.host_original = std::move(fused_sink_originals_.at(0));
    }
    fused_sink_originals_.clear();
    try {
        runtime::simir::InterpreterProgramAccess::install_static_kernel(
            *interpreter, std::move(spec));
    } catch (const KernelInitializationError&) {
        throw;
    } catch (const runtime::simir::InterpreterError& error) {
        if (error.process() >= design_processes) {
            throw;
        }
        throw KernelInitializationError { error,
            interpreter->process_program(error.process()).name };
    }
    return interpreter;
}

void ElaboratedDesign::populate_interpreter(
    runtime::simir::Interpreter* const interpreter,
    const bool validation_only,
    std::vector<runtime::simir::Process>* const consumed_processes,
    const ConeFusionPlan* const plan) const
{
    if (interpreter != nullptr) {
        interpreter->set_process_random_ordinals(process_random_ordinals_);
        // The programs the processes invoke, before the processes that
        // invoke them (gate BF P1).
        for (const auto& subprogram : subprograms_) {
            (void)interpreter->add_subprogram(subprogram);
        }
    }
    // Fused-cone substitutions: the sink runs the fused body, dormant members
    // keep their original programs without sensitivity or initialization.
    std::unordered_map<runtime::simir::ProcessId, std::size_t> fused_by_sink;
    std::vector<std::uint8_t> dormant;
    if (plan != nullptr) {
        fused_sink_originals_.assign(plan->cones.size(), { });
        for (std::size_t index = 0U; index < plan->cones.size(); ++index) {
            fused_by_sink.emplace(plan->cones[index].sink, index);
        }
        dormant.assign(process_count(), 0U);
        for (const auto process : plan->dormant) {
            dormant.at(process) = 1U;
        }
    }
    const auto substitute = [&](const runtime::simir::ProcessId id,
                                const auto& materialize)
        -> std::optional<runtime::simir::Process> {
        if (plan == nullptr) {
            return std::nullopt;
        }
        if (const auto found = fused_by_sink.find(id);
            found != fused_by_sink.end()) {
            fused_sink_originals_[found->second] = materialize();
            return plan->cones[found->second].fused;
        }
        if (id < dormant.size() && dormant[id] != 0U) {
            auto process = materialize();
            process.static_sensitivity.clear();
            process.static_trigger_regions = { };
            // A package static initializer keeps its startup metadata: the
            // static kernel runs it at its startup action.
            process.initialize = runtime::simir::startup_initializer_phase(
                process.startup_phase);
            return process;
        }
        return std::nullopt;
    };
    // A fused sink (a cone's or the static kernel's host) runs its
    // substitute but stands for its original program, whose drivers and
    // queries the interpreter registers.
    const auto add_replacement = [&](const runtime::simir::ProcessId id,
                                     runtime::simir::Process replacement) {
        if (const auto found = fused_by_sink.find(id);
            found != fused_by_sink.end()) {
            (void)runtime::simir::InterpreterProgramAccess::
                add_substituted_process(*interpreter, std::move(replacement),
                    fused_sink_originals_[found->second]);
        } else {
            (void)interpreter->add_process(std::move(replacement));
        }
    };
    if (interpreter == nullptr) {
        throw std::invalid_argument("cannot populate a null SimIR interpreter");
    }
    if (process_builder_) {
        throw std::logic_error(
            "fresh elaboration process rows are not yet published");
    }
    for (const auto& signal : signals_) {
        (void)interpreter->add_signal(signal);
    }
    for (const auto& object : string_objects_) {
        (void)interpreter->add_string_object(object);
    }
    for (const auto& object : container_objects_) {
        (void)interpreter->add_container_object(object);
    }
    for (const auto& alias : container_signal_aliases_) {
        interpreter->add_container_signal_alias(alias);
    }
    for (const auto& alias : container_element_signal_aliases_) {
        interpreter->add_container_element_signal_alias(alias);
    }
    for (const auto& alias : container_aggregate_signal_aliases_) {
        interpreter->add_container_aggregate_signal_alias(alias);
    }
    if (process_rows_) {
        for (const auto& row : process_rows_->rows) {
            if (row.template_id >= process_rows_->templates.size()) {
                throw std::invalid_argument(
                    "runtime process row references an unknown template");
            }
            const auto& common
                = process_rows_->templates[row.template_id];
            if (!validation_only && row.instance.id < dormant.size()
                && dormant[row.instance.id] != 0U
                && !fused_by_sink.contains(row.instance.id)) {
                // A dormant member keeps the shared template; only its
                // instance loses sensitivity and initialization.
                auto instance = row.instance;
                instance.static_sensitivity.clear();
                instance.initialize
                    = runtime::simir::startup_initializer_phase(
                        instance.startup_phase);
                (void)runtime::simir::InterpreterProgramAccess::add_kernel_member_program(
                    *interpreter, common, std::move(instance));
                continue;
            }
            if (!validation_only) {
                if (auto replacement = substitute(row.instance.id, [&] {
                        return runtime::simir::ProcessProgramView {
                            *common, row.instance }.materialize();
                    })) {
                    add_replacement(row.instance.id, std::move(*replacement));
                    continue;
                }
            }
            if (validation_only) {
                (void)runtime::simir::InterpreterProgramAccess::validate_program(
                    *interpreter, common, row.instance);
            } else {
                (void)runtime::simir::InterpreterProgramAccess::add_program(
                    *interpreter, common, row.instance);
            }
        }
    } else if (consumed_processes != nullptr) {
        for (auto& process : *consumed_processes) {
            // The consumed process is discarded after substitution, so a
            // dormant member or fused sink takes it without a copy.
            if (auto replacement = substitute(process.id,
                    [&] { return std::move(process); })) {
                add_replacement(process.id, std::move(*replacement));
                continue;
            }
            (void)interpreter->add_process(std::move(process));
        }
        std::vector<runtime::simir::Process> { }.swap(
            *consumed_processes);
    } else {
        for (const auto& process : processes_) {
            if (validation_only) {
                (void)interpreter->validate_process(process);
            } else if (auto replacement = substitute(process.id,
                           [&] { return process; })) {
                add_replacement(process.id, std::move(*replacement));
            } else {
                (void)interpreter->add_process(process);
            }
        }
    }
    for (const auto& path : verilog_specify_paths_) {
        runtime::simir::ModulePath runtime_path;
        runtime_path.id = path.id;
        runtime_path.identity = path.identity;
        const auto append_terminals = [](const auto& source, auto& destination) {
            destination.reserve(source.size());
            for (const auto& terminal : source) {
                destination.push_back(runtime::simir::ModulePathTerminal {
                    terminal.signal, terminal.offset, terminal.width });
            }
        };
        append_terminals(path.sources, runtime_path.sources);
        append_terminals(path.destinations, runtime_path.destinations);
        runtime_path.drivers = path.drivers;
        runtime_path.delays = path.delays;
        runtime_path.condition = path.condition_program;
        runtime_path.data_source = path.data_source_program;
        runtime_path.selection_group = path.selection_group;
        runtime_path.full = path.kind == frontend::VerilogModulePathKind::Full;
        runtime_path.conditional = path.conditional;
        runtime_path.ifnone = path.ifnone;
        switch (path.source_edge) {
        case frontend::VerilogSpecifyEdge::None:
            runtime_path.source_edge = runtime::simir::ModulePathEdge::none;
            break;
        case frontend::VerilogSpecifyEdge::Posedge:
            runtime_path.source_edge = runtime::simir::ModulePathEdge::posedge;
            break;
        case frontend::VerilogSpecifyEdge::Negedge:
            runtime_path.source_edge = runtime::simir::ModulePathEdge::negedge;
            break;
        case frontend::VerilogSpecifyEdge::Edge:
            runtime_path.source_edge = runtime::simir::ModulePathEdge::edge;
            break;
        }
        switch (path.polarity) {
        case frontend::VerilogPathPolarity::None:
            runtime_path.polarity = runtime::simir::ModulePathPolarity::none;
            break;
        case frontend::VerilogPathPolarity::Positive:
            runtime_path.polarity = runtime::simir::ModulePathPolarity::positive;
            break;
        case frontend::VerilogPathPolarity::Negative:
            runtime_path.polarity = runtime::simir::ModulePathPolarity::negative;
            break;
        }
        runtime_path.pulse_style = path.pulse_style == frontend::VerilogPulseStyle::Ondetect
            ? runtime::simir::ModulePathPulseStyle::ondetect
            : runtime::simir::ModulePathPulseStyle::onevent;
        runtime_path.show_cancelled = path.show_cancelled;
        runtime_path.pulse_reject_limit = path.pulse_reject_limit;
        runtime_path.pulse_error_limit = path.pulse_error_limit;
        runtime_path.pulse_reject_delays = path.pulse_reject_delays;
        runtime_path.pulse_error_delays = path.pulse_error_delays;
        runtime_path.retain_delays = path.retain_delays;
        runtime_path.source = runtime::simir::SourceLocation {
            path.source.source_name.str(),
            static_cast<std::uint32_t>(path.source.begin.line),
            static_cast<std::uint32_t>(path.source.begin.column)
        };
        (void)interpreter->add_module_path(std::move(runtime_path));
    }
    for (const auto& check : verilog_timing_checks_) {
        (void)interpreter->add_module_timing_check(check);
    }
}

runtime::simir::SignalDriverInventory
ElaboratedDesign::compute_signal_driver_inventory() const
{
    return runtime::simir::build_signal_driver_inventory(
        *detail::ElaboratedDesignProcessAccess::region_graph(*this));
}

void ElaboratedDesign::finalize_signal_driver_inventory()
{
    if (!signal_driver_inventory_) {
        signal_driver_inventory_ = compute_signal_driver_inventory();
    }
}

void ElaboratedDesign::replace_module_timing(
    std::vector<VerilogSpecifyPathInfo> paths,
    std::vector<runtime::simir::ModuleTimingCheck> checks)
{
    verilog_specify_paths_ = std::move(paths);
    verilog_timing_checks_ = std::move(checks);
}

void ElaboratedDesign::replace_sdf_net_delays(
    std::vector<SdfNetDelayInfo> records)
{
    sdf_net_delays_ = std::move(records);
}

ElaboratedDesignState ElaboratedDesign::state() const&
{
    // A state carries the VPI tables a trusted load deferred (Q-C4-7 s2a).
    static_cast<void>(vpi_specializations());
    if (process_builder_) {
        throw std::logic_error(
            "fresh elaboration process rows are not yet published");
    }
    auto computed_inventory
        = std::optional<runtime::simir::SignalDriverInventory> { };
    const auto* driver_inventory = signal_driver_inventory_
        ? &*signal_driver_inventory_ : nullptr;
    if (driver_inventory == nullptr) {
        computed_inventory = compute_signal_driver_inventory();
        driver_inventory = &*computed_inventory;
    }
    ElaboratedDesignState result {
        top_, roots_, signal_info_.to_vector(), boundary_conversions_,
        signals_, string_object_info_, string_objects_,
        { container_object_info_.begin(), container_object_info_.end() },
        container_objects_, container_signal_aliases_,
        container_element_signal_aliases_, container_aggregate_signal_aliases_,
        vhdl_protected_object_info_,
        processes_,
        specializations_, udp_tables_, verilog_specify_paths_,
        verilog_timing_checks_,
        systemc_instances_, systemc_processes_, systemc_objects_, { }, { },
        { }, code_coverage_inventory_, *driver_inventory,
        verilog_primitives_, sdf_net_delays_,
        interface_handle_rows(systemverilog_interface_handles_),
        hierarchical_reads_, uses_simulation_control_,
        class_container_rows(class_container_types_),
        process_random_ordinals_,
        class_static_storage_name_rows(class_static_storage_names_),
        subprograms_,
    };
    if (process_rows_) {
        result.processes.reserve(process_rows_->rows.size());
        for (std::size_t index = 0;
            index < process_rows_->rows.size(); ++index) {
            result.processes.push_back(
                detail::ElaboratedDesignProcessAccess::process_view(
                    *this, index)
                    .materialize());
        }
    }
    result.signal_names.reserve(signal_by_path_.size());
    for (const auto& [path, signal] : signal_by_path_) {
        result.signal_names.emplace_back(hierarchy_paths_.view(path), signal);
    }
    result.string_names.reserve(string_by_path_.size());
    for (const auto& [path, object] : string_by_path_) {
        result.string_names.emplace_back(hierarchy_paths_.view(path), object);
    }
    result.container_names.reserve(container_by_path_.size());
    for (const auto& [path, object] : container_by_path_) {
        result.container_names.emplace_back(hierarchy_paths_.view(path), object);
    }
    const auto by_name = [](const auto& left, const auto& right) {
        return left.first < right.first;
    };
    std::ranges::sort(result.signal_names, by_name);
    std::ranges::sort(result.string_names, by_name);
    std::ranges::sort(result.container_names, by_name);
    return result;
}

ElaboratedDesignState
detail::ElaboratedDesignProcessAccess::artifact_state(
    const ElaboratedDesign& design)
{
    auto computed_inventory
        = std::optional<runtime::simir::SignalDriverInventory> { };
    const auto* driver_inventory = design.signal_driver_inventory_
        ? &*design.signal_driver_inventory_ : nullptr;
    if (driver_inventory == nullptr) {
        computed_inventory = design.compute_signal_driver_inventory();
        driver_inventory = &*computed_inventory;
    }
    ElaboratedDesignState result {
        design.top_, design.roots_, design.signal_info_.to_vector(),
        design.boundary_conversions_, design.signals_,
        design.string_object_info_, design.string_objects_,
        { design.container_object_info_.begin(),
            design.container_object_info_.end() },
        design.container_objects_,
        design.container_signal_aliases_,
        design.container_element_signal_aliases_,
        design.container_aggregate_signal_aliases_,
        design.vhdl_protected_object_info_, { },
        design.specializations_, design.udp_tables_,
        design.verilog_specify_paths_, design.verilog_timing_checks_,
        design.systemc_instances_, design.systemc_processes_,
        design.systemc_objects_, { }, { }, { },
        design.code_coverage_inventory_, *driver_inventory,
        design.verilog_primitives_, design.sdf_net_delays_,
        interface_handle_rows(design.systemverilog_interface_handles_),
        design.hierarchical_reads_, design.uses_simulation_control_,
        class_container_rows(design.class_container_types_),
        design.process_random_ordinals_,
        class_static_storage_name_rows(design.class_static_storage_names_),
        design.subprograms_,
    };
    result.signal_names.reserve(design.signal_by_path_.size());
    for (const auto& [path, signal] : design.signal_by_path_) {
        result.signal_names.emplace_back(
            design.hierarchy_paths_.view(path), signal);
    }
    result.string_names.reserve(design.string_by_path_.size());
    for (const auto& [path, object] : design.string_by_path_) {
        result.string_names.emplace_back(
            design.hierarchy_paths_.view(path), object);
    }
    result.container_names.reserve(design.container_by_path_.size());
    for (const auto& [path, object] : design.container_by_path_) {
        result.container_names.emplace_back(
            design.hierarchy_paths_.view(path), object);
    }
    const auto by_name = [](const auto& left, const auto& right) {
        return left.first < right.first;
    };
    std::ranges::sort(result.signal_names, by_name);
    std::ranges::sort(result.string_names, by_name);
    std::ranges::sort(result.container_names, by_name);
    return result;
}

ElaboratedDesignState
detail::ElaboratedDesignProcessAccess::take_artifact_state(
    ElaboratedDesign&& design)
{
    // Derive the inventory first: it reads the rows and signals that are
    // about to be moved out.
    auto computed_inventory
        = std::optional<runtime::simir::SignalDriverInventory> { };
    if (!design.signal_driver_inventory_) {
        computed_inventory = design.compute_signal_driver_inventory();
    }
    ElaboratedDesignState result {
        design.top_, std::move(design.roots_),
        std::move(design.signal_info_).take_vector(),
        std::move(design.boundary_conversions_),
        std::move(design.signals_),
        std::move(design.string_object_info_),
        std::move(design.string_objects_),
        { std::make_move_iterator(design.container_object_info_.begin()),
            std::make_move_iterator(design.container_object_info_.end()) },
        std::move(design.container_objects_),
        std::move(design.container_signal_aliases_),
        std::move(design.container_element_signal_aliases_),
        std::move(design.container_aggregate_signal_aliases_),
        std::move(design.vhdl_protected_object_info_), { },
        std::move(design.specializations_), std::move(design.udp_tables_),
        std::move(design.verilog_specify_paths_),
        std::move(design.verilog_timing_checks_),
        std::move(design.systemc_instances_),
        std::move(design.systemc_processes_),
        std::move(design.systemc_objects_), { }, { }, { },
        std::move(design.code_coverage_inventory_),
        computed_inventory ? std::move(*computed_inventory)
                           : std::move(*design.signal_driver_inventory_),
        std::move(design.verilog_primitives_),
        std::move(design.sdf_net_delays_),
        interface_handle_rows(design.systemverilog_interface_handles_),
        std::move(design.hierarchical_reads_),
        design.uses_simulation_control_,
        class_container_rows(design.class_container_types_),
        design.process_random_ordinals_,
        class_static_storage_name_rows(design.class_static_storage_names_),
        design.subprograms_,
    };
    result.signal_names.reserve(design.signal_by_path_.size());
    for (const auto& [path, signal] : design.signal_by_path_) {
        result.signal_names.emplace_back(
            design.hierarchy_paths_.view(path), signal);
    }
    result.string_names.reserve(design.string_by_path_.size());
    for (const auto& [path, object] : design.string_by_path_) {
        result.string_names.emplace_back(
            design.hierarchy_paths_.view(path), object);
    }
    result.container_names.reserve(design.container_by_path_.size());
    for (const auto& [path, object] : design.container_by_path_) {
        result.container_names.emplace_back(
            design.hierarchy_paths_.view(path), object);
    }
    const auto by_name = [](const auto& left, const auto& right) {
        return left.first < right.first;
    };
    std::ranges::sort(result.signal_names, by_name);
    std::ranges::sort(result.string_names, by_name);
    std::ranges::sort(result.container_names, by_name);
    // The caller took the row table through process_table(); release the
    // design's reference so a sole owner can edit it in place.
    design.process_rows_.reset();
    return result;
}

ElaboratedDesignState ElaboratedDesign::state() &&
{
    // A state carries the VPI tables a trusted load deferred (Q-C4-7 s2a).
    static_cast<void>(vpi_specializations());
    if (process_builder_) {
        throw std::logic_error(
            "fresh elaboration process rows are not yet published");
    }
    finalize_signal_driver_inventory();
    auto driver_inventory_value = std::move(signal_driver_inventory_);
    auto process_records = std::move(processes_);
    if (process_rows_) {
        process_records.clear();
        process_records.reserve(process_rows_->rows.size());
        for (std::size_t index = 0;
            index < process_rows_->rows.size(); ++index) {
            process_records.push_back(
                detail::ElaboratedDesignProcessAccess::process_view(
                    *this, index)
                    .materialize());
        }
        process_rows_.reset();
    }
    ElaboratedDesignState result {
        std::move(top_), std::move(roots_),
        std::move(signal_info_).take_vector(),
        std::move(boundary_conversions_), std::move(signals_),
        std::move(string_object_info_), std::move(string_objects_),
        { std::make_move_iterator(container_object_info_.begin()),
            std::make_move_iterator(container_object_info_.end()) },
        std::move(container_objects_),
        std::move(container_signal_aliases_),
        std::move(container_element_signal_aliases_),
        std::move(container_aggregate_signal_aliases_),
        std::move(vhdl_protected_object_info_), std::move(process_records),
        std::move(specializations_), std::move(udp_tables_),
        std::move(verilog_specify_paths_), std::move(verilog_timing_checks_),
        std::move(systemc_instances_), std::move(systemc_processes_),
        std::move(systemc_objects_), { }, { }, { },
        std::move(code_coverage_inventory_),
        std::move(driver_inventory_value),
        std::move(verilog_primitives_), std::move(sdf_net_delays_),
        interface_handle_rows(systemverilog_interface_handles_),
        std::move(hierarchical_reads_), uses_simulation_control_,
        class_container_rows(class_container_types_),
        process_random_ordinals_,
        class_static_storage_name_rows(class_static_storage_names_),
        subprograms_,
    };
    result.signal_names.reserve(signal_by_path_.size());
    for (const auto& [path, signal] : signal_by_path_) {
        result.signal_names.emplace_back(hierarchy_paths_.view(path), signal);
    }
    result.string_names.reserve(string_by_path_.size());
    for (const auto& [path, object] : string_by_path_) {
        result.string_names.emplace_back(hierarchy_paths_.view(path), object);
    }
    result.container_names.reserve(container_by_path_.size());
    for (const auto& [path, object] : container_by_path_) {
        result.container_names.emplace_back(hierarchy_paths_.view(path), object);
    }
    const auto by_name = [](const auto& left, const auto& right) {
        return left.first < right.first;
    };
    std::ranges::sort(result.signal_names, by_name);
    std::ranges::sort(result.string_names, by_name);
    std::ranges::sort(result.container_names, by_name);
    return result;
}

std::optional<ElaboratedDesign> ElaboratedDesign::from_state(
    ElaboratedDesignState state)
{
    return from_state_with_process_rows(std::move(state), { }, false);
}

std::optional<ElaboratedDesign>
ElaboratedDesign::from_state_with_process_rows(
    ElaboratedDesignState state,
    std::shared_ptr<const detail::RuntimeProcessProgramTable> rows,
    const bool require_driver_inventory)
{
    auto serialized_driver_inventory
        = std::move(state.signal_driver_inventory);
    // A trusted artifact's checksummed contents are not re-derived or
    // cross-checked below; index bounds that guard later accesses stay.
    const bool trusted = detail::TrustedArtifactLoad::active();
    if (rows && !state.processes.empty()) {
        return std::nullopt;
    }
    const auto process_count
        = rows ? rows->rows.size() : state.processes.size();
    if (rows) {
        for (std::size_t index = 0; index < rows->rows.size(); ++index) {
            const auto& row = rows->rows[index];
            if (row.template_id >= rows->templates.size()
                || !rows->templates[row.template_id]
                || row.instance.id != index) {
                return std::nullopt;
            }
        }
    }
    const auto process_view = [&](const std::size_t index) {
        if (rows) {
            const auto& row = rows->rows[index];
            return runtime::simir::ProcessProgramView(
                *rows->templates[row.template_id], row.instance);
        }
        return runtime::simir::ProcessProgramView(state.processes[index]);
    };
    if (state.top.empty() || state.roots.empty()
        || state.signal_info.size() != state.signals.size()
        || state.string_object_info.size() != state.string_objects.size()
        || state.container_object_info.size() != state.container_objects.size()) {
        return std::nullopt;
    }
    for (const auto& object : state.container_objects) {
        if (object.change_signal
            && (*object.change_signal >= state.signals.size()
                || state.signals[*object.change_signal].initial_value.width()
                    != 1U)) {
            return std::nullopt;
        }
    }
    for (const auto& object : state.string_objects) {
        if (object.change_signal
            && (*object.change_signal >= state.signals.size()
                || state.signals[*object.change_signal].initial_value.width()
                    != 1U)) {
            return std::nullopt;
        }
        const auto& alias = object.element_alias;
        if (!alias) {
            continue;
        }
        if (alias->object >= state.container_objects.size()) {
            return std::nullopt;
        }
        const auto& value = state.container_objects[alias->object].initial_value;
        if (value.type.element_kind
                != runtime::simir::ContainerElementKind::String
            || !value.type.fixed
            || alias->ordinal >= value.string_elements.size()) {
            return std::nullopt;
        }
    }
    std::unordered_set<std::uint64_t> package_startup_orders;
    for (std::size_t index { }; index < process_count; ++index) {
        const auto process = process_view(index);
        if (!runtime::simir::startup_initializer_phase(process.startup_phase())) {
            continue;
        }
        if (!process.initialize() || process.final()
            || !process.static_sensitivity().empty()
            || !package_startup_orders.insert(process.startup_order()).second) {
            return std::nullopt;
        }
    }
    if (state.code_coverage_inventory) {
        std::vector<CoverageInventoryOwner> owners;
        owners.reserve(state.specializations.size());
        std::vector<std::vector<std::pair<std::string, std::string>>>
            parameter_storage;
        parameter_storage.reserve(state.specializations.size());
        for (const auto& specialization : state.specializations) {
            const auto& parameters = parameter_storage.emplace_back(
                coverage_parameter_identities(specialization));
            owners.push_back(CoverageInventoryOwner {
                specialization.id, specialization.instance,
                specialization.language, specialization.source,
                specialization.source_dependencies, specialization.library,
                specialization.unit, parameters });
        }
        if (!validate_code_coverage_inventory(
                *state.code_coverage_inventory, owners)
                .ok()) {
            return std::nullopt;
        }
    }
    for (std::size_t index = 0; index < state.signal_info.size(); ++index) {
        const auto valid_strength = [](const runtime::simir::StrengthRank rank) {
            return static_cast<std::underlying_type_t<
                       runtime::simir::StrengthRank>>(rank)
                <= static_cast<std::underlying_type_t<
                    runtime::simir::StrengthRank>>(
                    runtime::simir::StrengthRank::supply);
        };
        const auto& signal_info = state.signal_info[index];
        if (signal_info.id != index
            || state.signal_info[index].width
                != state.signals[index].initial_value.width()
            || !valid_strength(
                state.signals[index].implicit_drive_strength.zero)
            || !valid_strength(
                state.signals[index].implicit_drive_strength.one)
            || (state.signals[index].charge_strength
                && !valid_strength(
                    *state.signals[index].charge_strength))) {
            return std::nullopt;
        }
        for (const auto& binding : signal_info.vhdl_mode_view_bindings) {
            if (binding.formal.empty() || binding.view.empty()
                || binding.elements.size() > 65'536U) {
                return std::nullopt;
            }
            std::unordered_set<std::uint64_t> endpoint_offsets;
            if (!trusted) {
                endpoint_offsets.reserve(binding.elements.size());
            }
            for (const auto& endpoint : binding.elements) {
                if (endpoint.formal_path.empty()
                    || endpoint.actual_path.empty()
                    || endpoint.signal != index
                    || endpoint.width == 0U
                    || endpoint.lsb_offset > signal_info.width
                    || endpoint.width
                        > signal_info.width - endpoint.lsb_offset
                    || (!trusted
                        && !endpoint_offsets.insert(endpoint.lsb_offset)
                                .second)) {
                    return std::nullopt;
                }
            }
        }
    }
    for (std::size_t index = 0; index < state.string_object_info.size(); ++index) {
        if (state.string_object_info[index].id != index) {
            return std::nullopt;
        }
    }
    for (std::size_t index = 0; index < state.container_object_info.size(); ++index) {
        if (state.container_object_info[index].id != index) {
            return std::nullopt;
        }
    }
    if (trusted) {
        for (const auto& alias : state.container_signal_aliases) {
            if (alias.object >= state.container_objects.size()
                || alias.signal >= state.signals.size()
                || alias.signal >= state.signal_info.size()) {
                return std::nullopt;
            }
        }
        for (const auto& alias : state.container_aggregate_signal_aliases) {
            if (alias.object >= state.container_objects.size()
                || alias.signal >= state.signals.size()
                || alias.signal >= state.signal_info.size()) {
                return std::nullopt;
            }
        }
        for (const auto& alias : state.container_element_signal_aliases) {
            if (alias.object >= state.container_objects.size()
                || alias.signal >= state.signals.size()
                || alias.signal >= state.signal_info.size()
                || alias.ordinal
                    >= state.container_objects[alias.object]
                           .initial_value.elements.size()) {
                return std::nullopt;
            }
        }
    } else {
        std::vector<std::vector<bool>> element_alias_ordinals;
        element_alias_ordinals.reserve(state.container_objects.size());
        for (const auto& object : state.container_objects) {
            element_alias_ordinals.emplace_back(object.initial_value.elements.size(), false);
        }
        std::vector<bool> aggregate_alias_present(state.container_objects.size(), false);
        std::vector<bool> aggregate_alias_signals(state.signals.size(), false);
        for (const auto& alias : state.container_signal_aliases) {
            if (alias.object >= state.container_objects.size()
                || alias.signal >= state.signals.size()
                || alias.signal >= state.signal_info.size()) {
                return std::nullopt;
            }
            aggregate_alias_present[alias.object] = true;
            aggregate_alias_signals[alias.signal] = true;
        }
        std::vector<bool> composite_alias_present(
            state.container_objects.size(), false);
        std::vector<bool> composite_alias_signal_seen(state.signals.size(), false);
        for (const auto& alias : state.container_aggregate_signal_aliases) {
            if (alias.object >= state.container_objects.size()
                || alias.signal >= state.signals.size()
                || alias.signal >= state.signal_info.size()
                || !alias.readable
                || aggregate_alias_present[alias.object]
                || composite_alias_present[alias.object]
                || aggregate_alias_signals[alias.signal]
                || composite_alias_signal_seen[alias.signal]) {
                return std::nullopt;
            }
            composite_alias_present[alias.object] = true;
            composite_alias_signal_seen[alias.signal] = true;
            aggregate_alias_signals[alias.signal] = true;
        }
        std::vector<bool> element_alias_signal_seen(state.signals.size(), false);
        std::vector<std::vector<runtime::simir::SignalId>> element_alias_signals(
            state.container_objects.size());
        for (const auto& alias : state.container_element_signal_aliases) {
            if (alias.object >= state.container_objects.size()
                || alias.signal >= state.signals.size()
                || alias.signal >= state.signal_info.size()
                || !alias.readable || !alias.writable
                || aggregate_alias_signals[alias.signal]
                || element_alias_signal_seen[alias.signal]
                || aggregate_alias_present[alias.object]) {
                return std::nullopt;
            }
            element_alias_signal_seen[alias.signal] = true;
            const auto& object = state.container_objects[alias.object];
            const auto& object_info = state.container_object_info[alias.object];
            const auto& type = object.initial_value.type;
            if (object.slice_alias || object_info.is_port || object_info.type != type
                || !type.fixed || type.dimensions.empty()
                || (type.element_kind
                        != runtime::simir::ContainerElementKind::Packed
                    && type.element_kind
                        != runtime::simir::ContainerElementKind::Scalar)
                || alias.ordinal >= element_alias_ordinals[alias.object].size()
                || element_alias_ordinals[alias.object][alias.ordinal]
                || state.signal_info[alias.signal].width != type.element_width
                || state.signals[alias.signal].initial_value.width()
                    != type.element_width
                || state.signals[alias.signal].initial_value.is_logic9()
                || state.signals[alias.signal].value_kind
                    != runtime::simir::ValueKind::logic4
                || state.signal_info[alias.signal].source_domain
                    != (type.two_state ? frontend::ValueDomain::Bit2
                                       : frontend::ValueDomain::Logic4)
                || state.signal_info[alias.signal].is_signed
                    != type.signed_elements) {
                return std::nullopt;
            }
            const auto bridge_width = runtime::simir::container_signal_bridge_width(type);
            if (!bridge_width || type.element_width == 0U
                || *bridge_width % type.element_width != 0U
                || *bridge_width / type.element_width
                    != object.initial_value.elements.size()) {
                return std::nullopt;
            }
            auto remaining = static_cast<std::uint64_t>(alias.ordinal);
            std::string suffix;
            for (auto dimension = type.dimensions.rbegin();
                dimension != type.dimensions.rend(); ++dimension) {
                const auto [left, right] = *dimension;
                const auto extent = static_cast<std::uint64_t>(
                    left >= right
                        ? static_cast<std::int64_t>(left) - right
                        : static_cast<std::int64_t>(right) - left) + 1U;
                const auto position = remaining % extent;
                remaining /= extent;
                const auto index = static_cast<std::int64_t>(left)
                    + (left >= right ? -static_cast<std::int64_t>(position)
                                     : static_cast<std::int64_t>(position));
                suffix = "[" + std::to_string(index) + "]" + suffix;
            }
            if (remaining != 0U) {
                return std::nullopt;
            }
            const auto expected_name = object_info.name + suffix;
            if (state.signal_info[alias.signal].name != expected_name
                || state.signals[alias.signal].name != expected_name) {
                return std::nullopt;
            }
            element_alias_ordinals[alias.object][alias.ordinal] = true;
            element_alias_signals[alias.object].push_back(alias.signal);
        }
        for (std::size_t object = 0; object < element_alias_ordinals.size(); ++object) {
            const auto& ordinals = element_alias_ordinals[object];
            const bool has_element_alias
                = std::ranges::any_of(ordinals, [](const bool present) {
                    return present;
                });
            if (has_element_alias != composite_alias_present[object]) {
                return std::nullopt;
            }
            if (!ordinals.empty()
                && has_element_alias
                && !std::ranges::all_of(ordinals, [](const bool present) {
                    return present;
                })) {
                return std::nullopt;
            }
            auto& signals = element_alias_signals[object];
            std::ranges::sort(signals);
            if (std::ranges::adjacent_find(signals) != signals.end()) {
                return std::nullopt;
            }
        }
        for (const auto& alias : state.container_aggregate_signal_aliases) {
            const auto& object = state.container_objects[alias.object];
            const auto& object_info = state.container_object_info[alias.object];
            const auto& signal_info = state.signal_info[alias.signal];
            const auto& signal = state.signals[alias.signal];
            const auto& type = object.initial_value.type;
            const auto width = runtime::simir::container_signal_bridge_width(type);
            const auto& ordinals = element_alias_ordinals[alias.object];
            // Artifact admission must satisfy the same family contract as
            // Interpreter::add_container_aggregate_signal_alias. Otherwise a
            // decoded design can pass validation and fail during runtime setup.
            const bool matching_resolution = std::ranges::all_of(
                element_alias_signals[alias.object],
                [&](const runtime::simir::SignalId element) {
                    return state.signals[element].resolution == signal.resolution;
                });
            if (object.slice_alias || object_info.is_port
                || !type.fixed || type.two_state
                || type.dimensions.empty()
                || type.element_kind
                    != runtime::simir::ContainerElementKind::Packed
                || type.element_width == 0U || !width
                || !std::ranges::all_of(ordinals, [](const bool present) {
                    return present;
                })
                || signal_info.name != object_info.name
                || signal_info.width != *width
                || signal.initial_value.width() != *width
                || signal.initial_value.is_logic9()
                || signal.value_kind != runtime::simir::ValueKind::logic4
                || signal.resolution == runtime::simir::ResolutionKind::none
                || !matching_resolution
                || signal_info.source_domain != frontend::ValueDomain::Logic4
                || signal_info.is_signed != type.signed_elements
                || signal.name != object_info.name || ordinals.empty()) {
                return std::nullopt;
            }
        }
    }
    for (std::size_t index = 0; index < process_count; ++index) {
        const auto process = process_view(index);
        const auto valid_strength = [](const runtime::simir::StrengthRank rank) {
            return static_cast<std::underlying_type_t<
                       runtime::simir::StrengthRank>>(rank)
                <= static_cast<std::underlying_type_t<
                    runtime::simir::StrengthRank>>(
                    runtime::simir::StrengthRank::supply);
        };
        if (process.id() != index
            || !valid_strength(process.drive_strength().zero)
            || !valid_strength(process.drive_strength().one)
            || (process.switch_source()
                && *process.switch_source()
                    >= state.signals.size())
            || (process.switch_target()
                && *process.switch_target()
                    >= state.signals.size())
            || (process.switch_control()
                && *process.switch_control()
                    >= state.signals.size())
            || ((process.switch_source_offset() != 0
                    || process.switch_target_offset() != 0
                    || process.switch_width() != 0)
                && (!process.switch_source() || !process.switch_target()))
            || (process.switch_bidirectional()
                && (!process.switch_source() || !process.switch_target()))) {
            return std::nullopt;
        }
        if (process.switch_source() && process.switch_target()) {
            const auto source_width = state.signals[*process.switch_source()]
                                          .initial_value.width();
            const auto target_width = state.signals[*process.switch_target()]
                                          .initial_value.width();
            const auto selected_width = process.switch_width();
            const bool invalid_selected_region = selected_width != 0
                && (process.switch_source_offset() > source_width
                    || selected_width
                        > source_width - process.switch_source_offset()
                    || process.switch_target_offset() > target_width
                    || selected_width
                        > target_width - process.switch_target_offset());
            if (invalid_selected_region
                || (selected_width == 0
                    && (process.switch_source_offset() != 0
                        || process.switch_target_offset() != 0
                        || (source_width != target_width
                            && source_width != 1 && target_width != 1)))
                || (process.switch_control()
                    && state.signals[*process.switch_control()]
                            .initial_value.width()
                        != 1
                    && state.signals[*process.switch_control()]
                            .initial_value.width()
                        != (selected_width == 0
                                ? std::max(source_width, target_width)
                                : selected_width))) {
                return std::nullopt;
            }
        }
    }
    for (std::size_t index = 0; index < state.specializations.size(); ++index) {
        if (state.specializations[index].id != index) {
            return std::nullopt;
        }
    }
    for (const auto& primitive : state.verilog_primitives) {
        if ((primitive.udp_table
                && *primitive.udp_table >= state.udp_tables.size())
            || !std::ranges::all_of(primitive.terminals,
                [&](const VerilogPrimitiveTerminalInfo& terminal) {
                    return terminal.width == 0U
                        || terminal.signal < state.signals.size();
                })) {
            return std::nullopt;
        }
    }
    for (const auto& read : state.hierarchical_reads) {
        if (read.process >= process_count
            || read.signal >= state.signals.size()) {
            return std::nullopt;
        }
    }
    for (const auto& delay : state.sdf_net_delays) {
        if (delay.source.signal >= state.signals.size()
            || delay.destination.signal >= state.signals.size()
            || delay.delays.size() != 12U
            || (!delay.reject.empty() && delay.reject.size() != 12U)
            || (!delay.error.empty() && delay.error.size() != 12U)
            || (delay.delayed
                && (delay.load_signal >= state.signals.size()
                    || delay.driver >= process_count
                    || std::ranges::any_of(delay.run_drivers,
                        [&](const auto driver) {
                            return driver >= process_count;
                        })
                    || std::ranges::any_of(delay.strength_drivers,
                        [&](const auto& pair) {
                            return pair.first >= process_count
                                || pair.second >= process_count;
                        })))) {
            return std::nullopt;
        }
    }
    if (trusted) {
        for (const auto& primitive : state.verilog_primitives) {
            if (!std::ranges::all_of(
                    primitive.drivers,
                    [&](const runtime::simir::ProcessId driver) {
                        return driver < process_count;
                    })) {
                return std::nullopt;
            }
        }
        for (const auto& path : state.verilog_specify_paths) {
            const auto valid_signal = [&](const VerilogSpecifyTerminalInfo& terminal) {
                return terminal.signal < state.signals.size();
            };
            if (!std::ranges::all_of(path.sources, valid_signal)
                || !std::ranges::all_of(path.destinations, valid_signal)
                || !std::ranges::all_of(
                    path.drivers,
                    [&](const runtime::simir::ProcessId driver) {
                        return driver < process_count;
                    })) {
                return std::nullopt;
            }
        }
    } else {
        for (std::size_t index = 0; index < state.udp_tables.size(); ++index) {
            const auto& table = state.udp_tables[index];
            const auto digest_is_hex = table.digest.size() == 64
                && std::ranges::all_of(table.digest, [](const char character) {
                       return (character >= '0' && character <= '9')
                           || (character >= 'a' && character <= 'f');
                   });
            std::unordered_set<std::string_view> terminal_names;
            bool terminals_valid = !table.terminals.empty();
            for (const auto& terminal : table.terminals) {
                terminals_valid = terminals_valid && !terminal.empty()
                    && terminal_names.insert(terminal).second;
            }
            if (table.id != index || !table.identity.starts_with("udp:")
                || !digest_is_hex || !terminals_valid
                || !frontend::verilog_udp_table_well_formed(
                    table.sequential,
                    table.terminals.size() - 1U,
                    table.initial_output,
                    table.rows)) {
                return std::nullopt;
            }
        }
        std::unordered_map<std::string, std::string> udp_digests;
        for (const auto& table : state.udp_tables) {
            if (!udp_digests.emplace(table.identity, table.digest).second) {
                return std::nullopt;
            }
        }
        std::unordered_set<std::string> referenced_udp_tables;
        for (const auto& specialization : state.specializations) {
            std::optional<std::string_view> identity;
            std::optional<std::string_view> digest;
            for (const auto& [name, value] :
                specialization.parameter_identity_values) {
                if (name == "__udp") {
                    if (identity)
                        return std::nullopt;
                    identity = value;
                } else if (name == "__udp_table") {
                    if (digest)
                        return std::nullopt;
                    digest = value;
                }
            }
            if (identity.has_value() != digest.has_value())
                return std::nullopt;
            if (identity) {
                const auto table = udp_digests.find(std::string { *identity });
                if (table == udp_digests.end() || table->second != *digest) {
                    return std::nullopt;
                }
                referenced_udp_tables.emplace(*identity);
            }
        }
        if (referenced_udp_tables.size() != state.udp_tables.size()) {
            return std::nullopt;
        }
        std::unordered_set<std::string> specify_identities;
        for (std::size_t index = 0;
            index < state.verilog_specify_paths.size(); ++index) {
            const auto& path = state.verilog_specify_paths[index];
            const auto valid_terminal = [&](const VerilogSpecifyTerminalInfo& terminal) {
                return terminal.signal < state.signals.size()
                    && terminal.width != 0
                    && terminal.offset
                    <= state.signals[terminal.signal].initial_value.width()
                    && terminal.width
                    <= state.signals[terminal.signal].initial_value.width()
                        - terminal.offset;
            };
            const bool valid_delay_count = path.delays.size() == 1
                || path.delays.size() == 2 || path.delays.size() == 3
                || path.delays.size() == 6 || path.delays.size() == 12;
            if (path.id != index || path.instance.empty()
                || !path.identity.starts_with("sdf:iopath:" + path.instance + ":")
                || !specify_identities.emplace(path.identity).second
                || path.sources.empty() || path.destinations.empty()
                || !valid_delay_count
                || !std::ranges::all_of(path.sources, valid_terminal)
                || !std::ranges::all_of(path.destinations, valid_terminal)
                || (path.kind == frontend::VerilogModulePathKind::Parallel
                    && (path.sources.size() != path.destinations.size()
                        || !std::ranges::equal(
                            path.sources, path.destinations,
                            [](const auto& left, const auto& right) {
                                return left.width == right.width;
                            })))) {
                return std::nullopt;
            }
            if (!std::ranges::is_sorted(path.drivers)
                || std::ranges::adjacent_find(path.drivers)
                    != path.drivers.end()
                || !std::ranges::all_of(
                    path.drivers,
                    [&](const runtime::simir::ProcessId driver) {
                        return driver < process_count;
                    })) {
                return std::nullopt;
            }
        }
        for (const auto& check : state.verilog_timing_checks) {
            if (!check.identity.starts_with("sdf:timingcheck:")
                || !specify_identities.emplace(check.identity).second) {
                return std::nullopt;
            }
        }
    }
    ElaboratedDesign result;
    result.top_ = std::move(state.top);
    result.roots_ = std::move(state.roots);
    result.signal_info_ = SignalInfoTable { std::move(state.signal_info) };
    result.boundary_conversions_ = std::move(state.boundary_conversions);
    result.signals_ = std::move(state.signals);
    result.string_object_info_ = std::move(state.string_object_info);
    result.string_objects_ = std::move(state.string_objects);
    result.container_object_info_.assign(
        std::make_move_iterator(state.container_object_info.begin()),
        std::make_move_iterator(state.container_object_info.end()));
    result.container_objects_ = std::move(state.container_objects);
    result.container_signal_aliases_ = std::move(state.container_signal_aliases);
    result.container_element_signal_aliases_
        = std::move(state.container_element_signal_aliases);
    result.container_aggregate_signal_aliases_
        = std::move(state.container_aggregate_signal_aliases);
    result.vhdl_protected_object_info_ = std::move(state.vhdl_protected_object_info);
    if (rows) {
        result.process_rows_ = std::move(rows);
    } else {
        result.processes_ = std::move(state.processes);
    }
    result.specializations_ = std::move(state.specializations);
    result.udp_tables_ = std::move(state.udp_tables);
    result.verilog_specify_paths_ = std::move(state.verilog_specify_paths);
    result.verilog_timing_checks_ = std::move(state.verilog_timing_checks);
    result.verilog_primitives_ = std::move(state.verilog_primitives);
    result.sdf_net_delays_ = std::move(state.sdf_net_delays);
    result.hierarchical_reads_ = std::move(state.hierarchical_reads);
    result.uses_simulation_control_ = state.uses_simulation_control;
    result.process_random_ordinals_ = std::move(state.process_random_ordinals);
    result.subprograms_ = std::move(state.subprograms);
    for (auto& [identity, type] : state.class_container_types) {
        result.class_container_types_.emplace(
            std::move(identity), std::move(type));
    }
    result.class_static_storage_names_
        = std::move(state.class_static_storage_names);
    for (auto& [path, handle] : state.systemverilog_interface_handles) {
        result.systemverilog_interface_handles_.emplace(
            std::move(path), handle);
    }
    result.systemc_instances_ = std::move(state.systemc_instances);
    result.systemc_processes_ = std::move(state.systemc_processes);
    result.systemc_objects_ = std::move(state.systemc_objects);
    result.code_coverage_inventory_
        = std::move(state.code_coverage_inventory);
    // A trusted restore against the artifact's canonical path table resolves
    // the names straight into the path maps (what freeze_hierarchy_paths
    // would build from the name maps and adopt); if a name is absent from the
    // table it falls back to the name maps below.
    bool paths_adopted = false;
    if (auto* const canonical = detail::CanonicalHierarchyPaths::active();
        trusted && canonical != nullptr
        && detail::DeferredProgramValidation::active()) {
        const auto& table = canonical->table();
        const auto resolve = [&](const auto& names, const std::size_t limit,
                                 auto& by_path) {
            by_path.reserve(names.size());
            for (const auto& [name, value] : names) {
                if (name.empty() || value >= limit) {
                    return false;
                }
                const auto id = table.find(name);
                if (!id || !by_path.emplace(*id, value).second) {
                    return false;
                }
            }
            return true;
        };
        if (resolve(state.signal_names, result.signals_.size(),
                result.signal_by_path_)
            && resolve(state.string_names, result.string_objects_.size(),
                result.string_by_path_)
            && resolve(state.container_names,
                result.container_objects_.size(), result.container_by_path_)) {
            result.hierarchy_paths_ = table;
            // freeze_hierarchy_paths is skipped on this path.
            result.index_systemc_objects();
            canonical->mark_adopted();
            paths_adopted = true;
        } else {
            result.signal_by_path_.clear();
            result.string_by_path_.clear();
            result.container_by_path_.clear();
        }
    }
    if (!paths_adopted) {
        for (auto& entry : state.signal_names) {
            if (entry.first.empty() || entry.second >= result.signals_.size()
                || !result.signal_by_name_.emplace(std::move(entry)).second) {
                return std::nullopt;
            }
        }
        for (auto& entry : state.string_names) {
            if (entry.first.empty() || entry.second >= result.string_objects_.size()
                || !result.string_by_name_.emplace(std::move(entry)).second) {
                return std::nullopt;
            }
        }
        for (auto& entry : state.container_names) {
            if (entry.first.empty() || entry.second >= result.container_objects_.size()
                || !result.container_by_name_.emplace(std::move(entry)).second) {
                return std::nullopt;
            }
        }
        for (const auto& alias : result.container_aggregate_signal_aliases_) {
            if (trusted) {
                break;
            }
            const auto& name = result.signal_info_[alias.signal].name;
            const auto found = result.signal_by_name_.find(name);
            if (found == result.signal_by_name_.end()
                || found->second != alias.signal) {
                return std::nullopt;
            }
        }
        result.freeze_hierarchy_paths();
    }
    if (!detail::DeferredProgramValidation::active()) {
        try {
            runtime::simir::Interpreter validator;
            result.populate_interpreter(&validator, true);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }
    if (serialized_driver_inventory && detail::TrustedArtifactLoad::active()) {
        // A trusted artifact's inventory stands; re-deriving it would build
        // the region graph only to compare.
        result.signal_driver_inventory_ = std::move(serialized_driver_inventory);
        return result;
    }
    try {
        auto expected_inventory = result.compute_signal_driver_inventory();
        if (require_driver_inventory
            && (!serialized_driver_inventory
                || *serialized_driver_inventory != expected_inventory)) {
            return std::nullopt;
        }
        result.signal_driver_inventory_ = std::move(expected_inventory);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    return result;
}

std::optional<ElaboratedDesign>
detail::ElaboratedDesignProcessAccess::from_state(
    ElaboratedDesignState state,
    std::shared_ptr<const detail::RuntimeProcessProgramTable> rows,
    const bool require_driver_inventory)
{
    return ElaboratedDesign::from_state_with_process_rows(
        std::move(state), std::move(rows), require_driver_inventory);
}

std::shared_ptr<const detail::RuntimeProcessProgramTable>
detail::ElaboratedDesignProcessAccess::process_table(
    const ElaboratedDesign& design) noexcept
{
    return design.process_rows_;
}

std::size_t detail::ElaboratedDesignProcessAccess::process_count(
    const ElaboratedDesign& design) noexcept
{
    return design.process_count();
}

runtime::simir::ProcessProgramView
detail::ElaboratedDesignProcessAccess::process_view(
    const ElaboratedDesign& design,
    const std::size_t process) noexcept
{
    return design.process_view(process);
}

bool detail::ElaboratedDesignProcessAccess::row_backed(
    const ElaboratedDesign& design) noexcept
{
    return static_cast<bool>(design.process_builder_)
        || static_cast<bool>(design.process_rows_);
}

std::uint64_t detail::ElaboratedDesignProcessAccess::region_graph_key(
    const ElaboratedDesign& design)
{
    // Everything besides the rows that the graph depends on.
    std::uint64_t key = 0xcbf29ce484222325ULL;
    const auto mix = [&](const std::uint64_t value) {
        for (unsigned shift = 0U; shift < 64U; shift += 8U) {
            key ^= (value >> shift) & 0xffU;
            key *= 0x100000001b3ULL;
        }
    };
    for (const auto& signal : design.signals_) {
        mix(signal.initial_value.width());
        mix(static_cast<std::uint64_t>(signal.resolution));
        mix(static_cast<std::uint64_t>(signal.value_kind));
        mix(signal.implicit_driver.has_value() ? 1U : 0U);
        mix(signal.event_variable ? 1U : 0U);
    }
    mix(design.container_objects_.size());
    for (const auto& object : design.container_objects_) {
        mix(object.initial_value.elements.size());
        mix(object.initial_value.type.element_width);
    }
    mix(design.container_signal_aliases_.size());
    for (const auto& alias : design.container_signal_aliases_) {
        mix(alias.object);
        mix(alias.signal);
    }
    mix(design.container_element_signal_aliases_.size());
    for (const auto& alias : design.container_element_signal_aliases_) {
        mix(alias.object);
        mix(alias.signal);
        mix(alias.ordinal);
    }
    mix(design.container_aggregate_signal_aliases_.size());
    for (const auto& alias : design.container_aggregate_signal_aliases_) {
        mix(alias.object);
        mix(alias.signal);
    }
    return key;
}

void detail::ElaboratedDesignProcessAccess::adopt_region_graph(
    const ElaboratedDesign& design,
    std::shared_ptr<const runtime::simir::RegionGraph> graph,
    const std::uint64_t key)
{
    const auto& rows = design.process_rows_;
    if (graph && rows && !design.process_builder_
        && region_graph_key(design) == key) {
        rows->region_graph = std::move(graph);
        rows->region_graph_key = key;
    }
}

std::shared_ptr<const runtime::simir::RegionGraph>
detail::ElaboratedDesignProcessAccess::region_graph(
    const ElaboratedDesign& design)
{
    using namespace runtime::simir;
    const auto key = region_graph_key(design);
    const auto& rows = design.process_rows_;
    if (rows && rows->region_graph && rows->region_graph_key == key) {
        return rows->region_graph;
    }
    std::vector<RegionSignalDescriptor> descriptors;
    descriptors.reserve(design.signals_.size());
    for (const auto& signal : design.signals_) {
        if (signal.initial_value.width()
            > std::numeric_limits<std::uint32_t>::max()) {
            throw std::length_error {
                "elaborated signal width exceeds the RegionGraph limit"
            };
        }
        descriptors.push_back({
            static_cast<std::uint32_t>(signal.initial_value.width()),
            signal.resolution, signal.value_kind,
            signal.implicit_driver.has_value(), false,
            signal.event_variable, RegionObservation::none });
    }

    std::vector<ProcessProgramView> programs;
    programs.reserve(process_count(design));
    for (std::size_t index = 0U; index < process_count(design); ++index) {
        programs.push_back(process_view(design, index));
    }
    std::vector<std::uint8_t> access_complete(programs.size(), 1U);
    auto graph_bindings
        = ::fsim::runtime::simir::detail::build_region_graph_container_bindings(
        design.signals_, design.container_objects_,
        design.container_signal_aliases_,
        design.container_element_signal_aliases_,
        design.container_aggregate_signal_aliases_);
    auto graph = std::make_shared<const RegionGraph>(
        region_graph_detail::RegionGraphProgramBuilder::build(
            programs, descriptors, graph_bindings.containers,
            access_complete, graph_bindings.alias_families,
            design.subprograms_));
    if (rows && !design.process_builder_) {
        rows->region_graph = graph;
        rows->region_graph_key = key;
    }
    return graph;
}

void detail::ElaboratedDesignProcessAccess::drop_region_graph(
    const ElaboratedDesign& design) noexcept
{
    if (const auto& rows = design.process_rows_) {
        rows->region_graph.reset();
        rows->region_graph_key = 0U;
    }
}

} // namespace fsim::elaboration
