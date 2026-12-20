// SPDX-License-Identifier: Apache-2.0
//
// Kernel images: the state the StaticKernel constructor builds before its
// native code (build_fresh), persisted beside the compiled bodies and the
// native image, so a later run of the same build restores it instead of
// planning members, levels and partitions again. The image holds every
// field build_fresh writes except the member operations, which are expanded
// again from the programs (they are the design's own), and the native view
// of the containers, which is derived from the containers and slots. The
// VHDL delta-collapse plan, which the constructor makes after the native
// and schedule stages, follows that state (record_collapse_plan).
//
// The bytes are BodyWriter varints, field by field in declaration order
// (boost::pfr), with arrays of integers and words four values to a group
// (BodyWriter::group); they are read back only by the same build: the cache key
// includes static_kernel_image_identity, and the image starts with a digest
// of the specification it was made for. Under FSIM_VERIFY_ARTIFACT=1 the
// caller builds afresh and compares the images instead.
#include "simir_static_kernel_compiled_internal.hpp"

#include "fsim/runtime/run_state_image.hpp"
#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/simir_container_value.hpp"
#include "fsim/runtime/simir_ids.hpp"
#include "fsim/runtime/simir_shared_vector.hpp"
#include "simir_kernel_word_ops.hpp"
#include "simir_process_program.hpp"
#include "simir_static_kernel.hpp"
#include "simir_static_kernel_state.hpp"


#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <ratio>
#include <boost/pfr.hpp>
#if defined(_WIN32)
#include <stdlib.h>
#define FSIM_KERNEL_IMAGE_ENVIRON _environ
#else
extern char** environ;
#define FSIM_KERNEL_IMAGE_ENVIRON environ
#endif

namespace fsim::runtime::simir {

using namespace static_kernel_detail;
using namespace static_kernel_compiled_detail;

namespace {

// v19 (12-13): Member field order (Q-C4-7b) and container ids kept by failed members (Q-C4-4).
// v21 (12-16): bodies carry contextual bound fields and frame saves' wide ranges.
constexpr std::string_view image_magic { "fsim-static-kernel-image-v24" };

template <typename T>
struct is_vector : std::false_type { };
template <typename T, typename A>
struct is_vector<std::vector<T, A>> : std::true_type { };

/// Vectors stored four values to a group (BodyWriter::grouped).
template <typename T>
struct is_grouped_vector : std::false_type { };
template <typename T, typename A>
struct is_grouped_vector<std::vector<T, A>>
    : std::bool_constant<(std::is_integral_v<T> && !std::is_same_v<T, bool>)
          || std::is_same_v<T, kernel_word::Word>> { };

template <typename T>
struct is_optional : std::false_type { };
template <typename T>
struct is_optional<std::optional<T>> : std::true_type { };
// (Member::compiled is held out of line, C4; the same bytes as an optional.)
template <typename T>
struct is_optional<support::RareOptional<T>> : std::true_type { };

// Member's rarely used vectors are held out of line (C4); the same bytes
// as the vector.
template <typename T>
struct is_rare_vector : std::false_type { };
template <typename T, bool R>
struct is_rare_vector<support::RareVector<T, R>> : std::true_type { };

template <typename T>
struct is_pair : std::false_type { };
template <typename A, typename B>
struct is_pair<std::pair<A, B>> : std::true_type { };

template <typename T>
struct is_map : std::false_type { };
template <typename K, typename V, typename C, typename A>
struct is_map<std::map<K, V, C, A>> : std::true_type { };
template <typename K, typename V, typename H, typename E, typename A>
struct is_map<std::unordered_map<K, V, H, E, A>> : std::true_type { };
template <typename K, typename V>
struct is_map<static_kernel_detail::RareMap<K, V>> : std::true_type { };

/// Stands for a reference-format register's initial value in a decoded
/// image until restore_image creates it.
[[nodiscard]] const std::shared_ptr<ContainerValue>& dynamic_marker()
{
    static const auto marker = std::make_shared<ContainerValue>();
    return marker;
}

/// A member's operations as the image holds them whole (record_image): the
/// member, whether its body identity is its program's, and the operations
/// in the design artifact's encoding.
struct WholeOperations {
    std::uint32_t member { };
    bool program_identity { };
    std::string operations;
};

/// The program a member's operations come from: its process's, or for a
/// shared program's member that program over the invoking process's.
template <typename Impl, typename Member>
[[nodiscard]] std::optional<ProcessProgramView> image_program_view(
    const Impl& impl, const Member& member)
{
    if (member.process >= impl.processes.size()) {
        return std::nullopt;
    }
    const ProcessProgramView base = impl.processes.program_view(member.process);
    if (member.subprogram == static_kernel_detail::no_slot) {
        return base;
    }
    if (member.subprogram >= impl.subprograms.size() || !impl.subprograms[member.subprogram]) {
        return std::nullopt;
    }
    return ProcessProgramView { base, *impl.subprograms[member.subprogram] };
}

/// Settings that change only how the kernel runs, not what it builds.
[[nodiscard]] bool run_only_setting(const std::string_view name)
{
    return name == "FSIM_KERNEL_THREADS" || name.starts_with("FSIM_KERNEL_MT_")
        || name == "FSIM_STATIC_KERNEL_PLAN_CACHE"
        || name == "FSIM_KERNEL_IMAGE_REQUIRED"
        || name == "FSIM_KERNEL_WRITE_SKIP" || name == "FSIM_KERNEL_UNKNOWN_CENSUS";
}

} // namespace

std::string static_kernel_image_identity()
{
    std::string identity { image_magic };
    identity += ";" __DATE__ " " __TIME__ ";";
    identity += static_kernel_constructor_identity();
    identity += ";";
    identity += static_kernel_canonical_identity();
    // Every kernel setting, in name order: a new one is covered unless it
    // is listed as run-only.
    std::vector<std::string> settings;
    for (char** entry = FSIM_KERNEL_IMAGE_ENVIRON; entry != nullptr && *entry != nullptr;
         ++entry) {
        const std::string_view text { *entry };
        const auto name = text.substr(0U, text.find('='));
        if ((name.starts_with("FSIM_KERNEL_")
                || name.starts_with("FSIM_STATIC_KERNEL_"))
            && !run_only_setting(name)) {
            settings.emplace_back(text);
        }
    }
    std::ranges::sort(settings);
    for (const auto& setting : settings) {
        identity += ";";
        identity += setting;
    }
    return identity;
}

class Interpreter::Impl::StaticKernel::ImageWriter {
public:
    explicit ImageWriter(std::string& out) : out_ { out } { }

    [[nodiscard]] bool ok() const noexcept { return ok_; }

    template <typename T>
    void write(const T& value)
    {
        if constexpr (is_rare_vector<T>::value) {
            write(value.storage());
        } else if constexpr (std::is_same_v<T, bool>) {
            out_.put(value ? 1U : 0U);
        } else if constexpr (std::is_enum_v<T>) {
            out_.put(static_cast<std::uint64_t>(
                static_cast<std::underlying_type_t<T>>(value)));
        } else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
            out_.put_signed(static_cast<std::int64_t>(value));
        } else if constexpr (std::is_integral_v<T>) {
            out_.put(static_cast<std::uint64_t>(value));
        } else if constexpr (std::is_same_v<T, std::string>) {
            out_.text(value);
        } else if constexpr (std::is_same_v<T, KernelString>) {
            // A string register: its bytes, as a std::string's.
            out_.text(value.view());
        } else if constexpr (std::is_same_v<T, PackedLogic4>) {
            out_.packed(value);
        } else if constexpr (std::is_same_v<T, CompiledBody>) {
            out_.body(value);
        } else if constexpr (std::is_pointer_v<T> || std::is_same_v<T, NativeUnit>
            || std::is_same_v<T, std::vector<Operation>>
            || std::is_same_v<T, std::shared_ptr<const std::vector<Operation>>>) {
            // Rebuilt on restore: body identities, native code, operations.
        } else if constexpr (std::is_same_v<T, std::vector<SharedContainerValue>>) {
            // Reference-format registers hold their initial values, which
            // restore_image creates again: only which registers have one.
            out_.put(value.size());
            for (const auto& element : value) {
                out_.put(element ? 1U : 0U);
            }
        } else if constexpr (std::is_same_v<T, Member::Frame>) {
            // No thread has run, so no automatic frame is saved.
            ok_ = false;
        } else if constexpr (std::is_same_v<T, MemberRegisterFile>) {
            // An unheld register file is all default values.
            if (value.defaults()) {
                out_.put(value.size());
                out_.put(1U);
            } else {
                write(value.values());
            }
        } else if constexpr (std::is_same_v<T, std::vector<PackedLogic4>>) {
            // Register files before the first run: mostly empty values.
            const bool empty = std::ranges::all_of(value,
                [](const PackedLogic4& element) {
                    return element.width() == 0U && !element.is_logic9();
                });
            out_.put(value.size());
            out_.put(empty ? 1U : 0U);
            if (!empty) {
                for (const auto& element : value) {
                    out_.packed(element);
                }
            }
        } else if constexpr (is_grouped_vector<T>::value) {
            out_.grouped(value);
        } else if constexpr (is_vector<T>::value) {
            out_.put(value.size());
            for (const auto& element : value) {
                write(element);
            }
        } else if constexpr (is_optional<T>::value) {
            out_.put(value ? 1U : 0U);
            if (value) {
                write(*value);
            }
        } else if constexpr (is_pair<T>::value) {
            write(value.first);
            write(value.second);
        } else if constexpr (is_map<T>::value) {
            // In key order, so the bytes do not depend on hashing.
            std::vector<const typename T::value_type*> entries;
            entries.reserve(value.size());
            for (const auto& entry : value) {
                entries.push_back(&entry);
            }
            std::ranges::sort(entries, { },
                [](const auto* entry) { return entry->first; });
            out_.put(entries.size());
            for (const auto* entry : entries) {
                write(entry->first);
                write(entry->second);
            }
        } else {
            static_assert(std::is_aggregate_v<T>, "kernel image field type");
            boost::pfr::for_each_field(value,
                [&](const auto& field) { write(field); });
        }
    }

private:
    BodyWriter out_;
    bool ok_ { true };
};

class Interpreter::Impl::StaticKernel::ImageReader {
public:
    explicit ImageReader(const std::string_view bytes) : in_ { bytes } { }

    [[nodiscard]] bool done() const noexcept { return in_.done(); }

    template <typename T>
    bool read(T& value)
    {
        if constexpr (is_rare_vector<T>::value) {
            typename T::Storage storage;
            if (!read(storage)) {
                return false;
            }
            value = std::move(storage);
            return true;
        } else if constexpr (std::is_same_v<T, bool> || std::is_enum_v<T>) {
            return in_.get(value);
        } else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
            std::int64_t raw { };
            if (!in_.get_signed(raw) || raw < std::numeric_limits<T>::min()
                || raw > std::numeric_limits<T>::max()) {
                return false;
            }
            value = static_cast<T>(raw);
            return true;
        } else if constexpr (std::is_integral_v<T>) {
            return in_.get(value);
        } else if constexpr (std::is_same_v<T, std::string>) {
            return in_.text(value);
        } else if constexpr (std::is_same_v<T, KernelString>) {
            std::string text;
            if (!in_.text(text)) {
                return false;
            }
            value = text;
            return true;
        } else if constexpr (std::is_same_v<T, PackedLogic4>) {
            return in_.packed(value);
        } else if constexpr (std::is_same_v<T, CompiledBody>) {
            return in_.body(value);
        } else if constexpr (std::is_pointer_v<T> || std::is_same_v<T, NativeUnit>
            || std::is_same_v<T, std::vector<Operation>>
            || std::is_same_v<T, std::shared_ptr<const std::vector<Operation>>>) {
            value = T { };
            return true;
        } else if constexpr (std::is_same_v<T, std::vector<SharedContainerValue>>) {
            std::uint64_t count { };
            if (!in_.get(count) || count > in_.remaining()) {
                return false;
            }
            value.assign(static_cast<std::size_t>(count), nullptr);
            for (auto& element : value) {
                bool present { };
                if (!in_.get(present)) {
                    return false;
                }
                if (present) {
                    element = dynamic_marker();
                }
            }
            return true;
        } else if constexpr (std::is_same_v<T, Member::Frame>) {
            return false;
        } else if constexpr (std::is_same_v<T, MemberRegisterFile>) {
            // Default registers stay counted, not held, until one is used.
            std::uint64_t count { };
            bool empty { };
            if (!in_.get(count) || !in_.get(empty)
                || (!empty && count > in_.remaining())
                || count > (std::uint64_t { 1 } << 32U)) {
                return false;
            }
            if (empty) {
                value.assign_defaults(static_cast<std::size_t>(count));
                return true;
            }
            auto& values = value.values();
            values.resize(static_cast<std::size_t>(count));
            for (auto& element : values) {
                if (!in_.packed(element)) {
                    return false;
                }
            }
            return true;
        } else if constexpr (std::is_same_v<T, std::vector<PackedLogic4>>) {
            std::uint64_t count { };
            bool empty { };
            if (!in_.get(count) || !in_.get(empty)
                || (!empty && count > in_.remaining())
                || count > (std::uint64_t { 1 } << 32U)) {
                return false;
            }
            if (empty) {
                value.assign(static_cast<std::size_t>(count), PackedLogic4 { });
                return true;
            }
            value.resize(static_cast<std::size_t>(count));
            for (auto& element : value) {
                if (!in_.packed(element)) {
                    return false;
                }
            }
            return true;
        } else if constexpr (is_grouped_vector<T>::value) {
            return in_.grouped(value);
        } else if constexpr (is_vector<T>::value) {
            std::uint64_t count { };
            // Each element takes at least one byte.
            if (!in_.get(count) || count > in_.remaining()) {
                return false;
            }
            value.resize(static_cast<std::size_t>(count));
            for (auto& element : value) {
                if (!read(element)) {
                    return false;
                }
            }
            return true;
        } else if constexpr (is_optional<T>::value) {
            bool present { };
            if (!in_.get(present)) {
                return false;
            }
            if (!present) {
                value.reset();
                return true;
            }
            return read(value.emplace());
        } else if constexpr (is_pair<T>::value) {
            return read(value.first) && read(value.second);
        } else if constexpr (is_map<T>::value) {
            std::uint64_t count { };
            if (!in_.get(count) || count > in_.remaining()) {
                return false;
            }
            value.clear();
            for (std::uint64_t entry = 0U; entry < count; ++entry) {
                typename T::key_type key { };
                typename T::mapped_type mapped { };
                if (!read(key) || !read(mapped)
                    || !value.emplace(std::move(key), std::move(mapped)).second) {
                    return false;
                }
            }
            return true;
        } else {
            static_assert(std::is_aggregate_v<T>, "kernel image field type");
            bool ok = true;
            boost::pfr::for_each_field(value,
                [&](auto& field) { ok = ok && read(field); });
            return ok;
        }
    }

private:
    BodyReader in_;
};

template <typename Self, typename Visit>
void Interpreter::Impl::StaticKernel::visit_image_fields(Self& self, Visit&& visit)
{
    visit(self.slots_);
    visit(self.arena_);
    visit(self.published_);
    visit(self.slot_of_signal_);
    visit(self.family_of_signal_);
    visit(self.families_);
    visit(self.container_of_object_);
    visit(self.containers_);
    visit(self.input_of_signal_);
    visit(self.inputs_);
    visit(self.members_);
    visit(self.member_process_);
    visit(self.program_members_);
    visit(self.startup_members_);
    visit(self.resolver_members_);
    visit(self.resolver_outputs_);
    visit(self.switch_members_);
    visit(self.transaction_inputs_);
    visit(self.slot_waitable_);
    visit(self.histories_);
    visit(self.slot_history_);
    visit(self.slot_history_end_);
    visit(self.history_slots_);
    visit(self.history_current_);
    visit(self.history_words_);
    visit(self.sampled_);
    visit(self.behavioral_);
    visit(self.vhdl_threads_);
    visit(self.named_disable_);
    visit(self.mirror_of_signal_);
    // slot_conversions_, conversion_queued_, wires_ and slot_wires_ are
    // planned again (plan_conversions_and_wires), with the host resolvers
    // they replace.
    visit(self.conversion_members_);
    visit(self.partitions_);
    visit(self.compiled_members_);
    visit(self.specialized_members_);
    visit(self.forwarded_loads_);
    visit(self.dpi_sites_);
    // Shared subprogram programs (gate BF P1): their members, appended after
    // the specification's, hold their operations whole (record_image).
    visit(self.subprogram_members_);
    visit(self.subprogram_drives_);
    visit(self.driving_members_);
    visit(self.subprogram_projected_slots_);
    visit(self.subprogram_interface_widths_);
    visit(self.subprogram_shared_containers_);
    visit(self.subprogram_copied_in_);
    visit(self.subprogram_native_containers_);
    visit(self.subprogram_container_defaults_);
    visit(self.subprogram_suspends_);
    // (A restored kernel does not run add_subprogram_members: whether each
    // program may reach a STOP, and its out-copy registers, come along.)
    visit(self.subprogram_stops_);
    visit(self.program_out_registers_);
    visit(self.program_specializations_);
    visit(self.specialized_callees_);
}

std::uint64_t Interpreter::Impl::StaticKernel::image_spec_digest(
    const StaticKernelRuntimeSpec& spec)
{
    // What build_fresh reads of the specification besides the programs.
    std::string bytes;
    ImageWriter writer { bytes };
    writer.write(spec.host);
    writer.write(spec.members);
    writer.write(spec.owned_signals);
    writer.write(spec.boundary_outputs);
    writer.write(spec.families);
    writer.write(spec.containers);
    writer.write(spec.reference_objects);
    writer.write(spec.import_host_writes);
    writer.write(spec.writer_regions);
    writer.write(spec.unwritten_inputs);
    writer.write(spec.sole_writer_inputs);
    writer.write(spec.codegen != nullptr);
    return std::hash<std::string_view> { }(bytes);
}

void Interpreter::Impl::StaticKernel::record_value_section(std::string& out) const
{
    // The published values of the design's outputs. An output a watch added
    // during the run (a foreign value-change callback, a value reference an
    // embedding client took) publishes what the host holds; the watches are
    // the observers' and not run state, and the restored run's observers ask
    // for their own (resync_watched_outputs).
    RunStateWriter writer { out };
    writer.u64(slots_.size());
    writer.words(arena_);
    const std::vector<std::uint64_t> published(published_.begin(),
        published_.begin() + static_cast<std::ptrdiff_t>(published_design_));
    writer.words(published);
}

bool Interpreter::Impl::StaticKernel::restore_value_section(
    const std::string_view bytes)
{
    RunStateReader reader { bytes };
    std::uint64_t slot_count { };
    std::vector<std::uint64_t> arena;
    std::vector<std::uint64_t> published;
    if (!reader.u64(slot_count) || !reader.words(arena) || !reader.words(published)
        || !reader.done() || slot_count != slots_.size()
        || arena.size() != arena_.size() || published.size() != published_design_) {
        return false;
    }
    // In place: the native code holds the arrays' addresses.
    std::ranges::copy(arena, arena_.begin());
    std::ranges::copy(published, published_.begin());
    // The restored sampled rings are the reference's too.
    reset_sampled_check();
    // A save waits for the host's pending updates: no mirror is ahead of the
    // host (FSIM_KERNEL_VERIFY).
    verify_mirror_ahead_.clear();
    return true;
}

bool Interpreter::Impl::StaticKernel::image_scope(
    const StaticKernelRuntimeSpec& spec) const
{
    // Hosted processes and debug points are planned with the host; the
    // keep-names diagnostics name every member. Shared subprogram programs
    // (gate BF P1) need the operation encoding (record_image).
    return spec.hosted.empty() && !spec.debug_points && !debug_points_
        && !profile_ && !trace_
        && (impl_.subprograms.empty()
            || (spec.encode_operations && spec.decode_operations))
        && std::getenv("FSIM_KERNEL_DUMP") == nullptr
        && std::getenv("FSIM_KERNEL_VERIFY_BODIES") == nullptr
        && std::getenv("FSIM_STATIC_KERNEL_GENERIC") == nullptr;
}

void Interpreter::Impl::StaticKernel::note_image(
    const char* action, const char* outcome, const std::size_t bytes)
{
    if (std::getenv("FSIM_PROFILE_PHASES") != nullptr) {
        std::cerr << "fsim-profile: static-kernel-image " << action << '='
                  << outcome << " bytes=" << bytes << '\n';
    }
}

bool Interpreter::Impl::StaticKernel::record_image(
    const StaticKernelRuntimeSpec& spec, std::string& out) const
{
    out.clear();
    if (!image_scope(spec)) {
        note_image("record", "out_of_scope", 0U);
        return false;
    }
    // The refusals that depend on the members come first, before any field
    // is written (C2: a refused cr_fc image serialized 16 MB of member bodies
    // on every run before refusing).
    if (!impl_.subprograms.empty()) {
        for (const auto& member : members_) {
            const bool invokes = member.subprogram != no_slot
                || std::ranges::any_of(member.operations(), [](const Operation& operation) {
                       return operation_holds<InvokeSubprogram>(operation);
                   });
            if (!invokes) {
                continue;
            }
            const auto view = image_program_view(impl_, member);
            const auto* identity = view ? view->operations().body_identity() : nullptr;
            if (!view || member.process == spec.host
                || (member.body_identity != nullptr && member.body_identity != identity)) {
                // Which member and condition (FSIM_PROFILE_PHASES).
                note_image("record",
                    !view ? "whole_operations_view"
                    : member.process == spec.host ? "whole_operations_host"
                    : member.program_specialization != no_slot
                        ? "whole_operations_identity_copy"
                    : member.subprogram != no_slot
                        ? "whole_operations_identity_program"
                        : "whole_operations_identity_process",
                    static_cast<std::size_t>(&member - members_.data()));
                return false;
            }
        }
    }
    const auto digest = image_spec_digest(spec);
    ImageWriter writer { out };
    writer.write(std::string { image_magic });
    writer.write(digest);
    // FSIM_PROFILE_PHASES: the bytes of each field, in visit order.
    const bool sizes = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    std::string field_sizes;
    visit_image_fields(*this, [&](const auto& field) {
        const auto before = out.size();
        writer.write(field);
        if (sizes) {
            field_sizes += ' ' + std::to_string(out.size() - before);
        }
    });
    if (sizes) {
        std::cerr << "fsim-profile: static-kernel-image fields" << field_sizes << '\n';
    }
    writer.write(not_compiled_reason_.size());
    for (const char* reason : not_compiled_reason_) {
        writer.write(reason != nullptr);
        if (reason != nullptr) {
            writer.write(std::string { reason });
        }
    }
    // The operations restore_image cannot rebuild from the process table:
    // a shared program member's (and its specialized copies'), and those of
    // the members that invoke programs, which the plan edits (window and
    // packed-actual copies, add_subprogram_members, apply_packed_actuals).
    // Each with whether its body identity is its program's.
    std::vector<WholeOperations> whole;
    if (!impl_.subprograms.empty()) {
        for (std::uint32_t index = 0U; index < members_.size(); ++index) {
            const auto& member = members_[index];
            const bool invokes = member.subprogram != no_slot
                || std::ranges::any_of(member.operations(), [](const Operation& operation) {
                       return operation_holds<InvokeSubprogram>(operation);
                   });
            if (!invokes) {
                continue;
            }
            const auto view = image_program_view(impl_, member);
            const auto* identity = view ? view->operations().body_identity() : nullptr;
            if (!view || member.process == spec.host
                || (member.body_identity != nullptr && member.body_identity != identity)) {
                out.clear();
                note_image("record", "whole_operations", 0U);
                return false;
            }
            auto& entry = whole.emplace_back();
            entry.member = index;
            entry.program_identity = member.body_identity != nullptr;
            if (!spec.encode_operations(member.operations(), entry.operations)) {
                out.clear();
                note_image("record", "operation_encoding", 0U);
                return false;
            }
        }
    }
    writer.write(whole);
    if (!writer.ok()) {
        out.clear();
        note_image("record", "frames", 0U);
        return false;
    }
    note_image("record", "recorded", out.size());
    return true;
}

std::size_t Interpreter::Impl::StaticKernel::Member::operation_count() const
{
    if (operations_source != nullptr) {
        return operations_source->processes.program_view(process).operations().size();
    }
    return stored_operation_count();
}

void Interpreter::Impl::StaticKernel::Member::materialize_operations() const
{
    // As restore_image copies the operations of a member it does not change.
    const auto& operations
        = operations_source->processes.program_view(process).operations();
    operations_source = nullptr;
    operations_.reserve(operations.size());
    Operation expand_scratch;
    for (std::size_t op = 0U; op < operations.size(); ++op) {
        const auto& expanded = operations.expanded_ref(op, expand_scratch);
        if (&expanded == &expand_scratch) {
            operations_.push_back(std::move(expand_scratch));
        } else {
            operations_.push_back(expanded);
        }
    }
}

void Interpreter::Impl::StaticKernel::record_host_scan(const HostScan& scan,
    const std::vector<std::uint32_t>& update_writers)
{
    // Between the image's reasons and the collapse plan.
    if (!recording_image_ || recording_image_->empty()) {
        return;
    }
    ImageWriter writer { *recording_image_ };
    writer.write(scan);
    writer.write(update_writers);
    if (!writer.ok()) {
        recording_image_->clear();
    }
}

void Interpreter::Impl::StaticKernel::record_collapse_plan(const CollapsePlan& plan)
{
    // record_image wrote build_fresh's state; the constructor plans
    // collapsing after the native and schedule stages, so the plan follows.
    if (recording_image_->empty()) {
        return;
    }
    ImageWriter writer { *recording_image_ };
    writer.write(plan);
    if (!writer.ok()) {
        recording_image_->clear();
    }
}

bool Interpreter::Impl::StaticKernel::restore_image(
    StaticKernelRuntimeSpec& spec)
{
    if (!image_scope(spec)) {
        return false;
    }
    // FSIM_KERNEL_IMAGE_REQUIRED (tests): a kernel that may have an image
    // must restore one.
    const bool required = std::getenv("FSIM_KERNEL_IMAGE_REQUIRED") != nullptr;
    const auto refuse = [&](const char* reason) {
        note_image("restore", reason, 0U);
        if (required) {
            throw std::logic_error {
                std::string { "static kernel image was not restored: " } + reason };
        }
        return false;
    };
    if (!spec.kernel_image || spec.kernel_image->empty()) {
        return refuse("none");
    }
    // FSIM_PROFILE_PHASES: `static-kernel-image-stage NAME_ms=` per part.
    const bool stages = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    auto stage_started = std::chrono::steady_clock::now();
    const auto stage = [&](const char* name) {
        if (stages) {
            const auto now = std::chrono::steady_clock::now();
            std::cerr << "fsim-profile: static-kernel-image-stage " << name << "_ms="
                      << std::chrono::duration<double, std::milli>(now - stage_started).count()
                      << '\n';
            stage_started = now;
        }
    };
    ImageReader reader { *spec.kernel_image };
    std::string magic;
    std::uint64_t digest { };
    const char* failure = nullptr;
    if (!reader.read(magic) || magic != image_magic || !reader.read(digest)) {
        failure = "header";
    } else if (digest != image_spec_digest(spec)) {
        failure = "specification";
    }
    bool ok = failure == nullptr;
    if (ok) {
        visit_image_fields(*this, [&](auto& field) { ok = ok && reader.read(field); });
    }
    std::vector<std::optional<std::string>> reasons;
    std::vector<WholeOperations> whole;
    HostScan host_scan;
    std::vector<std::uint32_t> update_writers;
    CollapsePlan collapse;
    ok = ok && reader.read(reasons) && reader.read(whole) && reader.read(host_scan)
        && reader.read(update_writers) && reader.read(collapse) && reader.done();
    if (!ok && failure == nullptr) {
        failure = "fields";
    }
    // The histories' hidden signals (build_histories) follow the design's.
    const auto signal_count = impl_.signals.size() + histories_.size();
    // (A shared program's members follow the specification's.)
    ok = ok && members_.size() >= spec.members.size()
        && member_process_.size() == members_.size()
        && slot_of_signal_.size() == signal_count
        && family_of_signal_.size() == signal_count
        && input_of_signal_.size() == signal_count
        && mirror_of_signal_.size() == signal_count
        && container_of_object_.size() == impl_.container_objects.size()
        && (reasons.empty() || reasons.size() == members_.size())
        && (collapse.member_levels.empty()
            || (collapse.member_levels.size() == members_.size()
                && std::ranges::all_of(collapse.member_levels,
                    [&](const std::uint32_t level) {
                        return level <= collapse.levels;
                    })));
    if (!ok && failure == nullptr) {
        failure = "shape";
    }
    for (std::size_t at = 0U; ok && at < histories_.size(); ++at) {
        // The hidden signals the saved build made, in its order.
        const auto& history = histories_[at];
        ok = history.slot < slots_.size()
            && history.last_value_slot < slots_.size()
            && push_history_signal(history) == slots_[history.last_value_slot].signal;
        if (!ok) {
            failure = "histories";
        }
    }
    // The operations, as build_fresh expands them: the program's, with a
    // conversion's resolver program rewritten, a SystemVerilog member's calls
    // inlined in its body, and a VHDL member's specialization (from the
    // persisted specializations) appended.
    stage("decode");
    std::unordered_map<ProcessId, StaticKernelSpecialization*> specialized;
    if (spec.specializations) {
        for (auto& entry : spec.specializations->members) {
            if (entry.specialized) {
                specialized.emplace(entry.process, &entry);
            }
        }
    }
    std::vector<StaticKernelSpecialization*> moved;
    Operation expand_scratch;
    // The operations held whole (record_image), by member; every shared
    // program's member is one.
    std::unordered_map<std::uint32_t, const WholeOperations*> whole_at;
    for (const auto& entry : whole) {
        if (entry.member >= members_.size() || !whole_at.emplace(entry.member, &entry).second) {
            failure = "operations:whole";
            ok = false;
        }
    }
    // A program's container register defaults, as add_subprogram_members
    // creates them (its members start with the same values).
    for (std::size_t id = 0U; ok && id < subprogram_container_defaults_.size(); ++id) {
        auto& defaults = subprogram_container_defaults_[id];
        if (std::ranges::find(defaults, dynamic_marker()) == defaults.end()) {
            continue;
        }
        const auto base = id < subprogram_members_.size() ? subprogram_members_[id] : no_slot;
        const auto view = base < members_.size()
            ? image_program_view(impl_, members_[base]) : std::nullopt;
        if (!view) {
            failure = "operations:defaults";
            ok = false;
            break;
        }
        const auto types = process_layout_detail::ProcessLayoutAccess::view(
            view->container_register_types());
        for (std::size_t reg = 0U; reg < defaults.size(); ++reg) {
            if (defaults[reg] != dynamic_marker()) {
                continue;
            }
            if (reg >= types.size()) {
                failure = "operations:defaults";
                ok = false;
                break;
            }
            defaults[reg] = impl_.default_container_register(types[reg]);
        }
    }
    for (std::size_t index = 0U; ok && index < members_.size(); ++index) {
        auto& member = members_[index];
        if (const auto found = whole_at.find(static_cast<std::uint32_t>(index));
            found != whole_at.end()) {
            const auto view = image_program_view(impl_, member);
            std::vector<Operation> decoded;
            if (!view
                || (index < spec.members.size()
                    ? member.process != spec.members[index].process
                        || member.process == spec.host
                    : member.subprogram == no_slot)
                || !spec.decode_operations(found->second->operations, decoded)
                || (!member.dpi_site_at.empty()
                    && (member.dpi_site_at.size() != decoded.size()
                        || std::ranges::any_of(member.dpi_site_at,
                            [&](const std::uint32_t site) {
                                return site != no_slot && site >= dpi_sites_.size();
                            })))) {
                failure = "operations:whole";
                ok = false;
                break;
            }
            member.operations_source = nullptr;
            member.operations_shared.reset();
            member.replace_operations(std::move(decoded));
            member.body_identity = found->second->program_identity
                ? view->operations().body_identity() : nullptr;
            // Its reference-format registers' initial values: a program
            // member's are its program's defaults.
            const auto* defaults = member.subprogram < subprogram_container_defaults_.size()
                ? &subprogram_container_defaults_[member.subprogram] : nullptr;
            const auto types = process_layout_detail::ProcessLayoutAccess::view(
                view->container_register_types());
            for (std::size_t id = 0U; id < member.dynamic_containers.size(); ++id) {
                if (member.dynamic_containers[id] != dynamic_marker()) {
                    continue;
                }
                if (defaults != nullptr && id < defaults->size() && (*defaults)[id]) {
                    member.dynamic_containers[id] = (*defaults)[id];
                } else if (id < types.size()) {
                    member.dynamic_containers[id] = impl_.default_container_register(types[id]);
                } else {
                    failure = "operations:dynamic";
                    ok = false;
                    break;
                }
            }
            continue;
        }
        if (index >= spec.members.size()) {
            failure = "operations:program";
            ok = false;
            break;
        }
        const auto& member_spec = spec.members[index];
        if (member.process != member_spec.process) {
            failure = "operations:process";
            ok = false;
            break;
        }
        const ProcessProgramView program = member_spec.process == spec.host
            ? ProcessProgramView { spec.host_original }
            : impl_.processes.program_view(member_spec.process);
        const auto& operations = program.operations();
        // A member whose operations are its program's copies them on first
        // use (Member::materialize_operations); a parallel kernel's lanes
        // could do that at once, so it copies them now.
        // The points only the execution probes use stay out of a kernel
        // without the debug plan (build_fresh), so the member's positions
        // are those of the program without them.
        const bool probe_points = !debug_points_ && has_probe_points(operations);
        const bool lazy = member_spec.process != spec.host && !member.conversion
            && !member.inlined_calls && member.origin.empty() && mt_threads_ == 1U
            && !probe_points;
        std::vector<std::uint32_t> stripped;
        if (lazy) {
            member.operations_source = &impl_;
        } else {
            stripped = copy_member_operations(operations, debug_points_,
                member.edit_operations(), expand_scratch, member.stripped_origin);
        }
        const auto spec_body_begin = stripped_pc(stripped, member_spec.body_begin);
        const auto spec_body_end = stripped_pc(stripped, member_spec.body_end);
        const auto spec_exit_alt = stripped_pc(stripped, member_spec.exit_alt);
        const auto operation_count = lazy ? operations.size() : member.stored_operation_count();
        member.body_identity = operations.body_identity();
        if (member.conversion) {
            const auto resolver
                = impl_.vhdl_resolvers.find(member_spec.conversion_target);
            if (resolver == impl_.vhdl_resolvers.end()
                || resolver->second.process != member.process) {
                failure = "operations:conversion";
                ok = false;
                break;
            }
            rewrite_conversion(member, member_spec.conversion_target,
                resolver->second.output);
        }
        // As build_fresh checks the body.
        if (spec_body_end > operation_count
            || spec_body_begin > (member.vhdl ? operation_count
                                                     : spec_body_end)) {
            failure = "operations:bounds";
            ok = false;
            break;
        }
        if (member.inlined_calls) {
            // build_fresh found calls in the body.
            const bool wait_first = spec_exit_alt == 0U;
            auto inlined = static_kernel_inline_calls(member.operations(),
                wait_first ? 0U : spec_body_end,
                wait_first ? spec_body_end : spec_exit_alt);
            if (!inlined || inlined->body_begin != member.body_begin
                || inlined->body_end != member.body_end
                || inlined->exit_alt != member.exit_alt) {
                failure = "operations:inline";
                ok = false;
                break;
            }
            member.replace_operations(std::move(inlined->operations));
        } else if (member.prologue_end != spec_body_begin
            || member.body_end != spec_body_end
            || member.exit_alt != spec_exit_alt) {
            failure = "operations:body";
            ok = false;
            break;
        }
        const auto original_size = static_cast<std::uint32_t>(
            lazy ? operation_count : member.stored_operation_count());
        if (!member.origin.empty()) {
            // As compile_members applies a restored specialization.
            const auto found = specialized.find(member.process);
            if (found == specialized.end()
                || found->second->original_size != original_size
                || member.origin.size()
                    != original_size + found->second->operations.size()
                || member.body_begin != original_size) {
                failure = "operations:specialization";
                ok = false;
                break;
            }
            // Each persisted entry serves one member: move it, as
            // compile_members does (a later refusal specializes afresh).
            member.edit_operations().insert(member.edit_operations().end(),
                std::make_move_iterator(found->second->operations.begin()),
                std::make_move_iterator(found->second->operations.end()));
            found->second->operations.clear();
            moved.push_back(found->second);
            member.body_identity = nullptr;
        } else if (member.body_begin != member.prologue_end) {
            failure = "operations:body_begin";
            ok = false;
            break;
        }
        // The DPI call sites of the member's operations, one entry per
        // operation (plan_dpi_sites).
        if (!member.dpi_site_at.empty()
            && (member.dpi_site_at.size()
                    != (lazy ? operation_count : member.stored_operation_count())
                || std::ranges::any_of(member.dpi_site_at,
                    [&](const std::uint32_t site) {
                        return site != no_slot && site >= dpi_sites_.size();
                    }))) {
            failure = "operations:dpi";
            ok = false;
            break;
        }
        if (std::ranges::find(member.dynamic_containers, dynamic_marker())
            != member.dynamic_containers.end()) {
            // As build_fresh gives them their initial values.
            const auto types = process_layout_detail::ProcessLayoutAccess::view(
                program.container_register_types());
            for (std::size_t id = 0U; id < member.dynamic_containers.size(); ++id) {
                if (member.dynamic_containers[id] != dynamic_marker()) {
                    continue;
                }
                if (id >= types.size()) {
                    failure = "operations:dynamic";
                    ok = false;
                    break;
                }
                member.dynamic_containers[id]
                    = impl_.default_container_register(types[id]);
            }
        }
    }
    if (!ok) {
        // Entries whose operations moved no longer match their members:
        // compile_members specializes those members afresh.
        for (auto* entry : moved) {
            entry->original_size = std::numeric_limits<std::uint32_t>::max();
        }
        visit_image_fields(*this, [](auto& field) {
            field = std::remove_cvref_t<decltype(field)> { };
        });
        return refuse(failure != nullptr ? failure : "operations");
    }
    for (const auto& member : members_) {
        // As build_fresh records it on the host.
        if (member.process == spec.host
            && !(vhdl_ && (!mixed_ || member.vhdl))
            && member.phase != SchedulerPhase::active) {
            impl_.static_kernel_region_host = member.process;
            impl_.static_kernel_region_host_phase = member.phase;
        }
    }
    // build_fresh rewrote 'LAST_VALUE as a read of the hidden signal.
    if (!histories_.empty()) {
        rewrite_last_value_reads();
    }
    stage("operations");
    plan_conversions_and_wires(spec);
    image_reasons_.clear();
    image_reasons_.reserve(reasons.size());
    not_compiled_reason_.assign(reasons.size(), nullptr);
    for (std::size_t index = 0U; index < reasons.size(); ++index) {
        if (reasons[index]) {
            not_compiled_reason_[index]
                = image_reasons_.emplace_back(std::move(*reasons[index])).c_str();
        }
    }
    build_container_info();
    // A design object's queue or dynamic array (storage dynamic) starts
    // with its initial value, as build_fresh gives it.
    for (const auto& container : containers_) {
        if (container.object != no_container_object
            && container.storage == StaticKernelContainerStorage::dynamic) {
            static_kernel_detail::assign_dynamic_value(
                dynamic_headers_[container.dynamic_header],
                impl_.get_container_object(container.object).initial_value);
        }
    }
    build_references(spec);
    fast_runs_.assign(members_.size(), FastRun { });
    restored_host_scan_ = host_scan;
    restored_update_writers_ = std::move(update_writers);
    restored_collapse_ = std::move(collapse);
    stage("finish");
    note_image("restore", "restored", spec.kernel_image->size());
    return true;
}

} // namespace fsim::runtime::simir
