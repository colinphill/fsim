// SPDX-License-Identifier: Apache-2.0
#include "persisted_callable_key.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <unordered_map>

namespace fsim::elaboration {

namespace {

    using Part = CallableKey::Part;

    // The callable part's tags (lowerer_hir_callable.cpp
    // systemverilog_task_callable_key, vhdl_procedure_callable_key, the
    // string function frame key).
    constexpr std::uint64_t kStringFunctionTag = std::uint64_t { 1 } << 63U;
    constexpr std::uint64_t kSystemVerilogTaskTag = std::uint64_t { 1 } << 62U;
    constexpr std::uint64_t kVhdlProcedureTag = std::uint64_t { 1 } << 61U;

    class Speller {
    public:
        Speller(const HirIdSpelling& spelling,
            const std::span<const SignalShapeIds> shapes,
            const KeyOverlays* const overlays, const KeyContainers* const containers)
            : spelling_ { spelling }
            , shapes_ { shapes }
            , overlays_ { overlays }
            , containers_ { containers }
        {
        }

        bool ok { true };
        std::string refused;

        void word(const std::uint64_t value)
        {
            for (unsigned byte { }; byte < 8U; ++byte) {
                bytes_.push_back(static_cast<char>((value >> (byte * 8U)) & 0xffU));
            }
        }
        void text(const std::string_view value)
        {
            word(value.size());
            bytes_.append(value);
        }
        // A spelled id: the key-local unit and the ordinal.
        void spelled(const std::optional<SpelledHirId> id)
        {
            if (!id) {
                ok = false;
                return;
            }
            const auto& key = spelling_.unit_keys()[id->unit];
            const auto [found, inserted] = local_units_.try_emplace(
                key, static_cast<std::uint32_t>(units_.size()));
            if (inserted) {
                units_.push_back(key);
            }
            word((std::uint64_t { found->second } << 32U) | id->ordinal);
        }
        // A design object by what spells it (KeyContainers); none without
        // a speller.
        void container(const std::uint64_t value)
        {
            if (containers_ == nullptr || !*containers_ || value > UINT32_MAX) {
                ok = false;
                return;
            }
            struct Sink final : KeyContainerSink {
                Speller& out;
                explicit Sink(Speller& speller)
                    : out { speller }
                {
                }
                void word(const std::uint64_t word) override { out.word(word); }
                void spelled(const SpelledHirId id) override { out.spelled(id); }
            } sink { *this };
            if (!(*containers_)(static_cast<std::uint32_t>(value), sink)) {
                ok = false;
            }
        }
        // An invalid id (none) is the same in every link.
        static constexpr std::uint64_t kInvalid = 0xffff'ffffU;
        void declaration(const std::uint64_t value)
        {
            if (value == kInvalid) {
                word(~std::uint64_t { });
                return;
            }
            spelled(value > UINT32_MAX ? std::nullopt
                                       : spelling_.spell(semantic::DeclarationId::from_index(
                                           static_cast<std::uint32_t>(value))));
        }
        void type(const std::uint64_t value)
        {
            if (value == kInvalid) {
                word(~std::uint64_t { });
                return;
            }
            spelled(value > UINT32_MAX ? std::nullopt
                                       : spelling_.spell(semantic::TypeId::from_index(
                                           static_cast<std::uint32_t>(value))));
        }
        void shape(const std::uint64_t index)
        {
            if (index >= shapes_.size() || shapes_[index].names_signal) {
                ok = false;
                return;
            }
            const auto& shape = shapes_[index];
            word(shape.numbers.size());
            std::size_t type_at { };
            std::size_t declaration_at { };
            for (std::size_t position { }; position < shape.numbers.size(); ++position) {
                const auto value = static_cast<std::uint64_t>(shape.numbers[position]);
                if (type_at < shape.type_positions.size()
                    && shape.type_positions[type_at] == position) {
                    ++type_at;
                    type(value);
                } else if (declaration_at < shape.declaration_positions.size()
                    && shape.declaration_positions[declaration_at] == position) {
                    ++declaration_at;
                    declaration(value);
                } else {
                    word(value);
                }
            }
        }

        void unit(const semantic::UnitId value)
        {
            const auto index = spelling_.spell(value);
            spelled(index ? std::optional { SpelledHirId { *index, 0U } } : std::nullopt);
        }
        void refuse(std::string why)
        {
            ok = false;
            refused = std::move(why);
        }
        // An overlay class: every field same_systemverilog_template_overlay
        // compares, by spelled ids and canonical identities (an actual's
        // provenance, its expression and span, is not compared).
        void overlay(const std::uint64_t overlay_class)
        {
            const auto found = overlays_ == nullptr ? nullptr : [&] {
                const auto at = overlays_->find(overlay_class);
                return at == overlays_->end() ? nullptr : &at->second;
            }();
            if (found == nullptr) {
                refuse("overlay class not met");
                return;
            }
            const auto& value = *found;
            word(static_cast<std::uint64_t>(value.language));
            unit(value.unit);
            spelled(spelling_.spell(value.scope));
            // Hierarchy-local constants (generate variables): name, canonical
            // value and, for a VHDL generate parameter, its declaration
            // (owner Q-R8-2, 12-12).
            word(value.hierarchy_identities.size());
            for (const auto& local : value.hierarchy_identities) {
                text(local.name);
                text(local.identity);
                declaration(local.declaration ? local.declaration->value() : kInvalid);
            }
            word(value.actual_identities.size());
            for (const auto& actual : value.actual_identities) {
                if (actual.systemverilog_type || actual.vhdl_type
                    || actual.vhdl_packed_value) {
                    refuse("overlay with a type actual");
                    return;
                }
                declaration(actual.declaration.value());
                text(actual.identity);
                word(actual.actual_declaration ? 1U : 0U);
                if (actual.actual_declaration) {
                    declaration(actual.actual_declaration->value());
                }
            }
            word(value.residual_expressions.size());
            for (const auto expression : value.residual_expressions) {
                spelled(spelling_.spell(HirTable::expression, expression.value()));
            }
            word(value.dependent_generates.size());
            for (const auto generate : value.dependent_generates) {
                declaration(generate.value());
            }
        }

        PersistedCallableKey finish() &&
        {
            for (const auto& unit : units_) {
                text(unit);
            }
            word(units_.size());
            return { std::move(bytes_), std::move(units_) };
        }

    private:
        const HirIdSpelling& spelling_;
        std::span<const SignalShapeIds> shapes_;
        const KeyOverlays* overlays_;
        const KeyContainers* containers_;
        std::string bytes_;
        std::vector<std::string> units_;
        std::unordered_map<std::string, std::uint32_t> local_units_;
    };

} // namespace

std::optional<PersistedCallableKey> persisted_shared_key(const CallableKey& key,
    const HirIdSpelling& spelling,
    const std::span<const SignalShapeIds> shapes, std::string* const refusal,
    const KeyOverlays* const overlays, const KeyContainers* const containers)
{
    // A protected object's members and formals are spelled by declaration
    // and type only in a key made with container slots, which ends with a
    // protected_member part without values (hir_shared_subprogram_key).
    bool protected_slots = false;
    key.for_each_part([&](const Part part, const std::span<const std::uint64_t> values,
                          const std::optional<std::string_view>&) {
        protected_slots = protected_slots
            || (part == Part::protected_member && values.empty());
    });
    Speller out { spelling, shapes, overlays, containers };
    // Parts after an enclosing_body are an ancestor frame's memo key, mapped
    // only for its lexical parent: its protected parts name objects.
    bool ancestor = false;
    key.for_each_part([&](const Part part, const std::span<const std::uint64_t> values,
                          const std::optional<std::string_view>& identifier) {
        if (!out.ok) {
            return;
        }
        out.refused = "part " + std::to_string(static_cast<int>(part));
        out.word(static_cast<std::uint64_t>(part) | (std::uint64_t { values.size() } << 8U));
        if (identifier) {
            out.text(*identifier);
        }
        const auto data = [&] {
            for (const auto value : values) {
                out.word(value);
            }
        };
        switch (part) {
        case Part::language:
        case Part::shaped_formal:
        case Part::signal_selection:
        case Part::static_integer:
        case Part::constant_formal:
        case Part::handle_formal:
        case Part::string_range:
        case Part::string_range_unknown:
        case Part::formal_ranges:
        case Part::range:
        case Part::range_unknown:
        case Part::element_constraints:
        case Part::element_constraints_width:
        case Part::element_step:
        case Part::element_range:
        case Part::element_constraint_end:
        case Part::result_constraints:
        case Part::shaped_result:
        case Part::protected_alias:
        case Part::package_body:
        case Part::unit_independent_body:
        case Part::lexical_parent:
            data();
            return;
        case Part::callable: {
            if (values.size() != 1U) {
                out.ok = false;
                return;
            }
            const auto value = values[0];
            if ((value & kStringFunctionTag) != 0U) {
                out.word(kStringFunctionTag);
                out.declaration((value & ~kStringFunctionTag) >> 32U);
                out.word(value & 0xffff'ffffU);
            } else if ((value & kSystemVerilogTaskTag) != 0U) {
                out.word(kSystemVerilogTaskTag);
                out.declaration(value & ~kSystemVerilogTaskTag);
            } else if ((value & kVhdlProcedureTag) != 0U) {
                out.word(kVhdlProcedureTag);
                out.declaration(value & ~kVhdlProcedureTag);
            } else {
                out.word(0U);
                out.declaration(value >> 32U);
                out.word(value & 0xffff'ffffU);
            }
            return;
        }
        case Part::systemverilog_resolver:
        case Part::package_instance:
            for (const auto value : values) {
                out.declaration(value);
            }
            return;
        case Part::signal_formal:
        case Part::ref_signal:
            if (values.size() != 2U || ancestor) {
                out.ok = false;
                return;
            }
            out.word(values[0]);
            out.shape(values[1]);
            return;
        case Part::protected_member:
            if (values.empty()) {
                return;
            }
            if (values.size() != 1U) {
                out.ok = false;
                return;
            }
            if (protected_slots && !ancestor) {
                out.declaration(values[0]);
                return;
            }
            // Member storage of one object: the object, spelled.
            out.container(values[0]);
            return;
        case Part::protected_formal:
            if (!protected_slots || ancestor || values.size() != 2U) {
                out.ok = false;
                return;
            }
            out.word(values[0]);
            out.type(values[1]);
            return;
        case Part::enclosing_body:
            ancestor = true;
            data();
            return;
        case Part::module_specialization_body:
            // One overlay class, then the memo's parts.
            if (values.size() != 1U) {
                out.ok = false;
                return;
            }
            out.overlay(values[0]);
            return;
        case Part::window:
            if (values.size() == 7U) {
                // A packed register: its [2] is a declaration for roles 0, 1,
                // 2 and 6, a LINE string's window index for 3, 4 and 5.
                const auto role = values[3];
                for (std::size_t index { }; index < values.size(); ++index) {
                    if (index == 2U && (role <= 2U || role == 6U)) {
                        out.declaration(values[index]);
                    } else {
                        out.word(values[index]);
                    }
                }
            } else if (values.size() == 4U) {
                out.word(values[0]);
                out.word(values[1]);
                out.declaration(values[2]);
                out.word(values[3]);
            } else {
                out.ok = false;
            }
            return;
        default:
            // An occurrence, overlay class, class specialization, receiver,
            // coverage or a part this spelling does not know.
            out.ok = false;
            return;
        }
    });
    if (!out.ok) {
        if (refusal != nullptr) {
            *refusal = out.refused;
        }
        return std::nullopt;
    }
    return std::move(out).finish();
}

} // namespace fsim::elaboration
