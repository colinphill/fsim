// SPDX-License-Identifier: Apache-2.0
// Class selections and container methods as the design model records them
// (IEEE 1800-2017 8.25, 8.25.1, 7.10): used by class resolution and by the
// layers that read the resolved model.
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/class_specialization_selection.hpp"

#include <memory>
#include <utility>
#include <vector>

namespace fsim::frontend {

void keep_systemverilog_static_receiver(Expression& selection)
{
    const auto& receiver = selection.operands.front();
    if (receiver.kind != ExpressionKind::Identifier
        || !support::systemverilog_running_object(receiver.text)) {
        selection.systemverilog_static_receiver = true;
        return;
    }
    selection.operands.erase(selection.operands.begin());
    if (!selection.call_argument_names.empty()) {
        selection.call_argument_names.erase(
            selection.call_argument_names.begin());
    }
}

std::shared_ptr<const Type> systemverilog_class_scope_owner(
    const Type& selection, const support::ScopedName& declaration_identity) {
  auto owner = selection;
  set_class_declaration(owner, declaration_identity);
  return std::make_shared<const Type>(std::move(owner));
}

static Type class_specialization_type(
    const SystemVerilogClassSelection& specialization,
    const SourceSpan& span) {
  Type result;
  set_systemverilog_type_name(result, specialization.name);
  set_named_type(result, support::scoped_name(specialization.name));
  result.named_type_span = span;
  result.systemverilog_class_name = specialization.name;
  set_class_declaration(result, specialization.declaration_identity);
  result.systemverilog_class_parameter_actuals
      = systemverilog_class_specialization_actuals(specialization, span);
  return result;
}

std::vector<SystemVerilogClassTypeActual>
systemverilog_class_specialization_actuals(
    const SystemVerilogClassSelection& specialization,
    const SourceSpan& span) {
  std::vector<SystemVerilogClassTypeActual> actuals;
  for (const auto& actual : specialization.actuals) {
    SystemVerilogClassTypeActual converted;
    converted.name = actual.formal;
    converted.span = span;
    if (actual.type) {
      converted.type_actual = std::make_shared<Type>(
          class_specialization_type(*actual.type, span));
    } else {
      converted.value = { actual.literal_kind, actual.literal_text, {}, span };
      converted.value.decoded_string = actual.decoded_string;
    }
    actuals.push_back(std::move(converted));
  }
  return actuals;
}

std::shared_ptr<const Type> systemverilog_class_specialization_owner(
    const SystemVerilogClassSelection& specialization,
    const SourceSpan& span) {
  return std::make_shared<const Type>(
      class_specialization_type(specialization, span));
}

support::ExpressionMarker systemverilog_container_method_marker(
    const support::BuiltinMethod method) {
  using Marker = support::ExpressionMarker;
  using Method = support::BuiltinMethod;
  switch (method) {
  case Method::pop_front:
    return Marker::sv_container_pop_front;
  case Method::pop_back:
    return Marker::sv_container_pop_back;
  case Method::size:
    return Marker::sv_container_size;
  case Method::sum:
    return Marker::sv_container_sum;
  case Method::product:
    return Marker::sv_container_product;
  case Method::reduce_and:
    return Marker::sv_container_and;
  case Method::reduce_or:
    return Marker::sv_container_or;
  case Method::reduce_xor:
    return Marker::sv_container_xor;
  case Method::push_back:
    return Marker::sv_container_push_back;
  default:
    return Marker::sv_container_method;
  }
}

}  // namespace fsim::frontend
