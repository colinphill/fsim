# SPDX-License-Identifier: Apache-2.0

add_library(
  fsim_common_test_support STATIC
  app/governed_process_limits.cpp
  app/path_test_support.cpp
)
fsim_configure_library(fsim_common_test_support)

add_subdirectory(runtime)

function(fsim_register_simple_test FSIM_NAME FSIM_TARGET FSIM_LABELS)
  if(NOT TARGET "${FSIM_TARGET}")
    message(FATAL_ERROR "test target is missing: ${FSIM_TARGET}")
  endif()
  add_test(NAME "${FSIM_NAME}" COMMAND "${FSIM_TARGET}")
  set_tests_properties("${FSIM_NAME}" PROPERTIES LABELS "${FSIM_LABELS}")
endfunction()

# Paths into this source tree differ between checkouts. Only the sources that
# read them get them, so every other test translation unit compiles the same
# in each checkout and is shared through the compiler cache.
set_property(
  SOURCE
    api/api_sdf_vital_test.cpp
    api/api_test.cpp
    app/application_test_cli.cpp
    app/sdf_corpus_test.cpp
    app/systemc_datatype_application_test.cpp
    app/systemc_tlm_application_test.cpp
    app/typed_boundary_application_test.cpp
    app/uvm_conformance_inventory.cpp
    app/uvm_phase_tlm_application_test.cpp
    app/vhdl_psl_application_test.cpp
    project/project_config_test.cpp
    systemc/plugin_matrix_test.cpp
  APPEND PROPERTY COMPILE_DEFINITIONS
    FSIM_TEST_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

function(fsim_add_single_source_test_target FSIM_TARGET FSIM_SOURCE)
  add_executable("${FSIM_TARGET}" "${FSIM_SOURCE}")
  fsim_configure_test("${FSIM_TARGET}")
  target_link_libraries("${FSIM_TARGET}" PRIVATE ${ARGN})
endfunction()

add_executable(
  fsim_simplification_benchmark_driver
  app/simplification_benchmark_driver.cpp
)
fsim_configure_test(fsim_simplification_benchmark_driver)
target_link_libraries(
  fsim_simplification_benchmark_driver
  PRIVATE fsim_application
)

add_executable(
  fsim_semantic_tests
  semantic/compiled_design_test.cpp
  semantic/semantic_model_test.cpp
)
fsim_configure_test(fsim_semantic_tests)
target_link_libraries(fsim_semantic_tests PRIVATE fsim_semantic fsim_base)
fsim_register_simple_test(
  fsim.semantic
  fsim_semantic_tests
  "fast;semantic;hir;designir;source"
)
add_test(
  NAME fsim.semantic.verify-lookup-guard
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_SEMANTIC_TESTS=$<TARGET_FILE:fsim_semantic_tests>"
    -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckVerifyLookupGuard.cmake"
)
set_tests_properties(fsim.semantic.verify-lookup-guard
  PROPERTIES LABELS "fast;semantic;designir")
# The build self-check of the linker's VHDL unit index (gate BD2 K6): a
# corrupted index must abort in verify mode and only there (the three runs of
# tests/cmake/CheckVerifyIndexGuard.cmake).
add_test(
  NAME fsim.verify-index-guard-linker-vhdl-units
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_TEST_BINARY=$<TARGET_FILE:fsim_semantic_tests>"
    -DFSIM_TEST_ARGUMENTS=--verify-lookup-linker-index-guard
    -DFSIM_OWNER=linker-vhdl-units
    "-DFSIM_SITE=compiled_design_linker.cpp:VhdlUnitIndex"
    -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckVerifyIndexGuard.cmake"
)
set_tests_properties(fsim.verify-index-guard-linker-vhdl-units
  PROPERTIES LABELS "fast;semantic;designir")
# One guard per lookup section the verify-mode self-check covers (gate BD2
# K6): FSIM_VERIFY_LOOKUP_CORRUPT=<section> drops every bucket of the section
# and its verify-mode check must abort (three modes). Not
# listed, empty in both guard designs: systemverilog_generates,
# vhdl_type_members, vhdl_package_members, systemverilog_statement_maps,
# vhdl_copy_regions, vhdl_edition_types (no deleted shadow relied on them).
foreach(fsim_guard_section IN ITEMS
    vhdl_units unit_checks vhdl_scope_units systemverilog_scopes
    systemverilog_compilation_unit_packages systemverilog_import_statements
    vhdl_scopes vhdl_unit_items vhdl_imports scope_children
    systemverilog_unit_items systemverilog_scope_items vhdl_scope_items
    systemverilog_classes systemverilog_units references_by_owner
    declaration_owners vhdl_declaration_maps systemverilog_declaration_maps
    systemverilog_type_maps vhdl_type_maps vhdl_loops
    systemverilog_instance_sources vhdl_generic_actuals vhdl_external_paths
    model_declaration_names model_scope_names vhdl_types_by_unit)
  add_test(
    NAME fsim.semantic.verify-lookup-section-guard-${fsim_guard_section}
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_SEMANTIC_TESTS=$<TARGET_FILE:fsim_semantic_tests>"
      -DFSIM_GUARD_SECTION=${fsim_guard_section}
      -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckVerifyIndexGuardSection.cmake"
  )
  set_tests_properties(
    fsim.semantic.verify-lookup-section-guard-${fsim_guard_section}
    PROPERTIES LABELS "fast;semantic;designir")
endforeach()

# One guard per owner that holds an index of its own (gate BD2 K6): the owner
# verifies the index against a fresh build when it builds or extends it;
# FSIM_VERIFY_LOOKUP_CORRUPT=<owner> empties the built index and the run must
# abort in verify mode, and only there (tests/cmake/CheckVerifyIndexGuard.cmake).
function(fsim_add_verify_index_guard FSIM_NAME FSIM_OWNER FSIM_SITE FSIM_SOURCE
    FSIM_TOP)
  add_test(
    NAME fsim.verify-index-guard-${FSIM_NAME}
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_OWNER=${FSIM_OWNER}"
      "-DFSIM_SITE=${FSIM_SITE}"
      "-DFSIM_SOURCE=${FSIM_SOURCE}"
      "-DFSIM_TOP=${FSIM_TOP}"
      ${ARGN}
      "-DFSIM_WORK_DIR=${PROJECT_BINARY_DIR}/tests/verify-index-guard/${FSIM_NAME}"
      -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckVerifyIndexGuard.cmake")
  set_tests_properties(fsim.verify-index-guard-${FSIM_NAME}
    PROPERTIES LABELS "fast;semantic;designir")
endfunction()
set(FSIM_VERIFY_GUARD_SV
  "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/verify_index_guard/guard.sv")
fsim_add_verify_index_guard(sv-model-symbols sv-model-symbols
  "SystemVerilogModelSymbols: HIR" "${FSIM_VERIFY_GUARD_SV}" top)
fsim_add_verify_index_guard(sv-specializations sv-specializations
  "class specialization index" "${FSIM_VERIFY_GUARD_SV}" top)
fsim_add_verify_index_guard(sv-class-identity-by-scope
  sv-class-identity-by-scope "class identity by scope"
  "${FSIM_VERIFY_GUARD_SV}" top)
fsim_add_verify_index_guard(imported-union-write imported-union-write
  "selected union write: import"
  "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/sv_imported_union_write_forms.sv"
  sv_imported_union_write_forms)
fsim_add_verify_index_guard(vhpi-hir-indexes vhpi-hir-indexes
  "application_vhpi_foreign.cpp:"
  "${PROJECT_SOURCE_DIR}/tests/fixtures/foreign/foreign_vhpi_model.vhd" top
  "-DFSIM_INTERFACE=vhpi"
  "-DFSIM_PLUGIN=$<TARGET_FILE:fsim_foreign_vhpi_model_plugin>")
fsim_add_verify_index_guard(vhpi-design-indexes vhpi-design-indexes
  "application_vhpi_foreign.cpp:"
  "${PROJECT_SOURCE_DIR}/tests/fixtures/foreign/foreign_vhpi_statements.vhd" top
  "-DFSIM_INTERFACE=vhpi"
  "-DFSIM_PLUGIN=$<TARGET_FILE:fsim_foreign_vhpi_statements_plugin>")
set(FSIM_VERIFY_GUARD_SV_COVERAGE
  "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/verify_index_guard/coverage.sv")
set(FSIM_VERIFY_GUARD_VHDL
  "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/verify_index_guard/guard.vhd")
fsim_add_verify_index_guard(sim-run-lookup sim-run-lookup
  "application_simulation_impl_core.cpp: run_lookup tables"
  "${FSIM_VERIFY_GUARD_SV}" top)
fsim_add_verify_index_guard(sim-coverage-maps sim-coverage-maps
  "application_simulation_impl_core.cpp: coverage maps"
  "${FSIM_VERIFY_GUARD_SV_COVERAGE}" top)
fsim_add_verify_index_guard(class-hir-spec-maps class-hir-spec-maps
  "application_class_hir_execution.cpp: specialization maps"
  "${FSIM_VERIFY_GUARD_SV}" top)
fsim_add_verify_index_guard(vhdl-exec-builder vhdl-exec-builder
  "application_vhdl_executable_hir.cpp:" "${FSIM_VERIFY_GUARD_VHDL}" top)
fsim_add_verify_index_guard(vhdl-hir-lookups vhdl-hir-lookups
  "application_vhdl_hir_projection.cpp:" "${FSIM_VERIFY_GUARD_VHDL}" top)

add_executable(
  fsim_intrinsic_signature_tests
  semantic/intrinsic_signatures_test.cpp
)
fsim_configure_test(fsim_intrinsic_signature_tests)
target_link_libraries(fsim_intrinsic_signature_tests PRIVATE fsim_semantic)
fsim_register_simple_test(
  fsim.semantic.intrinsic_signatures
  fsim_intrinsic_signature_tests
  "fast;semantic;vhdl;signatures"
)

# Compile-time VHDL analysis kept through link: stamps, cross-library
# anchors, and the verifier.
add_executable(
  fsim_vhdl_analysis_anchor_tests
  semantic/vhdl_analysis_anchor_test.cpp
)
fsim_configure_test(fsim_vhdl_analysis_anchor_tests)
target_link_libraries(fsim_vhdl_analysis_anchor_tests PRIVATE fsim_application)
fsim_register_simple_test(
  fsim.semantic.vhdl_analysis_anchors
  fsim_vhdl_analysis_anchor_tests
  "fast;semantic;vhdl;library;positive;negative"
)

# STD.STANDARD declarations as a typed identity with their revisions.
add_executable(
  fsim_vhdl_standard_declaration_tests
  semantic/vhdl_standard_declaration_test.cpp
)
fsim_configure_test(fsim_vhdl_standard_declaration_tests)
target_link_libraries(fsim_vhdl_standard_declaration_tests PRIVATE fsim_semantic)
fsim_register_simple_test(
  fsim.semantic.vhdl_standard_declarations
  fsim_vhdl_standard_declaration_tests
  "fast;semantic;vhdl;positive"
)

add_executable(
  fsim_hierarchy_path_tests
  semantic/hierarchy_path_test.cpp
)
fsim_configure_test(fsim_hierarchy_path_tests)
target_link_libraries(fsim_hierarchy_path_tests PRIVATE fsim_semantic)
fsim_register_simple_test(
  fsim.semantic.hierarchy_paths
  fsim_hierarchy_path_tests
  "fast;semantic;hierarchy;paths;ownership;lifetime"
)

add_executable(
  fsim_semantic_class_specialization_tests
  semantic/systemverilog_class_specialization_test.cpp
)
fsim_configure_test(fsim_semantic_class_specialization_tests)
target_link_libraries(
  fsim_semantic_class_specialization_tests
  PRIVATE fsim_semantic
)
fsim_register_simple_test(
  fsim.semantic.systemverilog_class_specialization
  fsim_semantic_class_specialization_tests
  "fast;semantic;hir;systemverilog"
)

add_executable(
  fsim_systemverilog_hir_application_tests
  app/systemverilog_hir_application_test.cpp
)
fsim_configure_test(fsim_systemverilog_hir_application_tests)
target_link_libraries(
  fsim_systemverilog_hir_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.systemverilog_hir
  fsim_systemverilog_hir_application_tests
  "fast;semantic;hir;systemverilog"
)

add_executable(
  fsim_hir_lowering_application_tests
  app/hir_lowering_application_test.cpp
)
fsim_configure_test(fsim_hir_lowering_application_tests)
target_link_libraries(
  fsim_hir_lowering_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.hir_lowering
  fsim_hir_lowering_application_tests
  "fast;application;hir;elaboration;artifact"
)

add_executable(
  fsim_design_ir_index_guard_tests
  app/design_ir_index_guard_test.cpp
)
fsim_configure_test(fsim_design_ir_index_guard_tests)
target_link_libraries(
  fsim_design_ir_index_guard_tests
  PRIVATE fsim_application
)
# The build self-check of each design-IR builder index (gate BD2 K6): the
# corrupted index must abort in verify mode and only there (the three runs of
# tests/cmake/CheckVerifyIndexGuard.cmake).
foreach(fsim_design_ir_index IN ITEMS
    declaration_names value_indexes unit_names hir_units
    specialization_processes process_owners)
  add_test(
    NAME fsim.application.verify-index-guard-design-ir-${fsim_design_ir_index}
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_TEST_BINARY=$<TARGET_FILE:fsim_design_ir_index_guard_tests>"
      "-DFSIM_OWNER=design-ir:${fsim_design_ir_index}"
      "-DFSIM_SITE=application_design_ir.cpp: design-IR"
      -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckVerifyIndexGuard.cmake"
  )
  set_tests_properties(
    fsim.application.verify-index-guard-design-ir-${fsim_design_ir_index}
    PROPERTIES LABELS "fast;application;designir")
endforeach()

add_executable(
  fsim_compiled_hir_cache_application_tests
  app/compiled_hir_cache_application_test.cpp
)
fsim_configure_test(fsim_compiled_hir_cache_application_tests)
target_link_libraries(
  fsim_compiled_hir_cache_application_tests
  PRIVATE fsim_boost_pfr_headers fsim_application
)
fsim_register_simple_test(
  fsim.application.compiled_hir_cache
  fsim_compiled_hir_cache_application_tests
  "fast;application;cache;hir;portability"
)

fsim_add_single_source_test_target(
  fsim_compiled_cache_source_mapping_tests
  app/compiled_cache_source_mappings_test.cpp
  fsim_application
)
fsim_register_simple_test(
  fsim.application.compiled_cache_source_mappings
  fsim_compiled_cache_source_mapping_tests
  "fast;application;cache;paths;portability"
)

add_executable(
  fsim_frontend_tests
  frontend/frontend_tests.cpp
  frontend/frontend_preprocessing_tests.cpp
  frontend/frontend_sv_conformance_tests.cpp
  frontend/frontend_vhdl_type_tests.cpp
  frontend/frontend_vhdl_type_tests_part2.cpp
  frontend/frontend_vhdl_statement_tests.cpp
  frontend/frontend_vhdl_statement_core_tests.cpp
  frontend/frontend_vhdl_revision_profile_tests.cpp
  frontend/frontend_vhdl_attribute_tests.cpp
  frontend/frontend_vhdl_time_file_tests.cpp
  frontend/frontend_vhdl_psl_tests.cpp
  frontend/frontend_declaration_tests.cpp
  frontend/frontend_parameter_tests.cpp
  frontend/frontend_chandle_tests.cpp
  frontend/frontend_coverage_tests.cpp
  frontend/frontend_coverage_resource_tests.cpp
  frontend/frontend_dpi_tests.cpp
  frontend/frontend_interface_tests.cpp
  frontend/frontend_hierarchy_tests.cpp
  frontend/frontend_package_tests.cpp
  frontend/frontend_callable_tests.cpp
  frontend/frontend_class_tests.cpp
  frontend/frontend_vhdl_subprogram_tests.cpp
  frontend/frontend_vhdl_generic_subprogram_tests.cpp
  frontend/frontend_vhdl_component_tests.cpp
  frontend/frontend_vhdl_configuration_tests.cpp
  frontend/frontend_vhdl_package_generic_tests.cpp
  frontend/frontend_statement_tests.cpp
  frontend/frontend_statement_tests_part2.cpp
  frontend/frontend_strength_tests.cpp
  frontend/frontend_specify_tests.cpp
  frontend/frontend_udp_tests.cpp
  frontend/frontend_generate_output_tests.cpp
  frontend/frontend_generate_output_tests_part2.cpp
  frontend/frontend_file_tests.cpp
  frontend/frontend_container_tests.cpp
)
fsim_configure_test(fsim_frontend_tests)
target_link_libraries(fsim_frontend_tests PRIVATE fsim_frontend)
if(FSIM_UVM_1_2_SOURCE_DIR AND FSIM_UVM_2020_3_1_SOURCE_DIR)
  set_property(
    SOURCE frontend/frontend_preprocessing_tests.cpp
    APPEND PROPERTY COMPILE_DEFINITIONS
      "FSIM_TEST_UVM_1_2_SOURCE_DIR=\"${FSIM_UVM_1_2_SOURCE_DIR}\""
      "FSIM_TEST_UVM_2020_3_1_SOURCE_DIR=\"${FSIM_UVM_2020_3_1_SOURCE_DIR}\""
  )
endif()

add_test(NAME fsim.frontend COMMAND fsim_frontend_tests)

add_executable(fsim_frontend_string_case_tests frontend/string_case_test.cpp)
fsim_configure_test(fsim_frontend_string_case_tests)
target_include_directories(
  fsim_frontend_string_case_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/frontend)
fsim_register_simple_test(
  fsim.frontend.string-case
  fsim_frontend_string_case_tests
  "fast;frontend;string;case;vhdl;sdf;positive;negative"
)

fsim_add_single_source_test_target(
  fsim_coverage_point_identity_tests
  frontend/coverage_point_identity_test.cpp
  fsim_frontend
)
fsim_register_simple_test(
  fsim.frontend.coverage_point_identity
  fsim_coverage_point_identity_tests
  "fast;frontend;coverage;identity;determinism;relocation;positive;negative"
)

fsim_add_single_source_test_target(
  fsim_coverage_source_identity_tests
  frontend/coverage_source_identity_test.cpp
  fsim_frontend
)
fsim_register_simple_test(
  fsim.frontend.coverage_source_identity
  fsim_coverage_source_identity_tests
  "fast;frontend;coverage;identity;relocation;positive;negative;resource"
)

fsim_add_single_source_test_target(
  fsim_body_design_ids_tests
  elaboration/body_design_ids_test.cpp
  fsim_elaborator
)
fsim_register_simple_test(
  fsim.elaboration.body_design_ids
  fsim_body_design_ids_tests
  "fast;elaboration;r8;relocation;positive;negative"
)

fsim_add_single_source_test_target(
  fsim_coverage_source_control_tests
  elaboration/coverage_source_control_test.cpp
  fsim_elaboration
)
fsim_register_simple_test(
  fsim.elaboration.coverage_source_control
  fsim_coverage_source_control_tests
  "fast;frontend;elaboration;coverage;exclusion;verilog;systemverilog;vhdl;positive;negative;resource;determinism"
)

fsim_add_single_source_test_target(
  fsim_coverage_external_exclusions_tests
  elaboration/coverage_external_exclusions_test.cpp
  fsim_elaboration fsim_project
)
fsim_register_simple_test(
  fsim.elaboration.coverage_external_exclusions
  fsim_coverage_external_exclusions_tests
  "fast;project;elaboration;coverage;exclusion;source;hierarchy;object;metrics;positive;negative;resource;determinism"
)

fsim_add_single_source_test_target(
  fsim_coverage_exclusion_persistence_tests
  elaboration/coverage_exclusion_persistence_test.cpp
  fsim_elaboration fsim_project
)
fsim_register_simple_test(
  fsim.elaboration.coverage_exclusion_persistence
  fsim_coverage_exclusion_persistence_tests
  "fast;elaboration;artifact;coverage;exclusion;source;hierarchy;instance;metrics;positive;negative;resource;determinism"
)

fsim_add_single_source_test_target(
  fsim_verilog_coverage_points_tests
  elaboration/verilog_coverage_points_test.cpp
  fsim_elaboration
)
fsim_register_simple_test(
  fsim.elaboration.verilog_coverage_points
  fsim_verilog_coverage_points_tests
  "fast;elaboration;coverage;verilog;systemverilog;identity;relocation;positive;negative;resource"
)

fsim_add_single_source_test_target(
  fsim_vhdl_coverage_points_tests
  elaboration/vhdl_coverage_points_test.cpp
  fsim_elaboration
)
fsim_register_simple_test(
  fsim.elaboration.vhdl_coverage_points
  fsim_vhdl_coverage_points_tests
  "fast;elaboration;coverage;vhdl;identity;profiles;relocation;positive;negative;resource"
)

fsim_add_single_source_test_target(
  fsim_coverage_points_tests
  elaboration/coverage_points_test.cpp
  fsim_elaboration
)
fsim_register_simple_test(
  fsim.elaboration.coverage_points
  fsim_coverage_points_tests
  "fast;elaboration;coverage;exclusion;verilog;systemverilog;vhdl;identity;profiles;positive;negative;resource"
)

add_executable(
  fsim_coverage_instance_identity_tests
  elaboration/elaborator_test_support.cpp
  elaboration/coverage_instance_identity_test.cpp
)
fsim_configure_test(fsim_coverage_instance_identity_tests)
target_link_libraries(
  fsim_coverage_instance_identity_tests PRIVATE fsim_application)
fsim_register_simple_test(
  fsim.elaboration.coverage_instance_identity
  fsim_coverage_instance_identity_tests
  "fast;elaboration;coverage;instance;identity;hierarchy;generate;parameters;determinism;positive;negative;resource"
)

add_executable(
  fsim_coverage_inventory_tests
  elaboration/elaborator_test_support.cpp
  elaboration/coverage_inventory_test.cpp
)
fsim_configure_test(fsim_coverage_inventory_tests)
target_link_libraries(fsim_coverage_inventory_tests PRIVATE fsim_application)
fsim_register_simple_test(
  fsim.elaboration.coverage_inventory
  fsim_coverage_inventory_tests
  "fast;elaboration;coverage;inventory;instance;verilog;systemverilog;vhdl;identity;positive;negative;resource;state"
)

add_executable(
  fsim_sdf_frontend_tests
  frontend/sdf_lexer_test.cpp
)
fsim_configure_test(fsim_sdf_frontend_tests)
target_link_libraries(fsim_sdf_frontend_tests PRIVATE fsim_frontend)
fsim_register_simple_test(
  fsim.frontend.sdf
  fsim_sdf_frontend_tests
  "fast;frontend;sdf;lexical;positive;negative;coordinates;resources"
)
add_executable(
  fsim_sdf_parser_tests
  frontend/sdf_parser_test.cpp
)
fsim_configure_test(fsim_sdf_parser_tests)
target_link_libraries(fsim_sdf_parser_tests PRIVATE fsim_frontend)
fsim_register_simple_test(
  fsim.frontend.sdf_parser
  fsim_sdf_parser_tests
  "fast;frontend;sdf;parser;headers;positive;negative;coordinates;revision"
)
add_executable(
  fsim_sdf_construct_parser_tests
  frontend/sdf_construct_parser_test.cpp
)
fsim_configure_test(fsim_sdf_construct_parser_tests)
target_link_libraries(fsim_sdf_construct_parser_tests PRIVATE fsim_frontend)
fsim_register_simple_test(
  fsim.frontend.sdf_constructs
  fsim_sdf_construct_parser_tests
  "fast;frontend;sdf;parser;constructs;positive;negative;coordinates;revision"
)
add_executable(
  fsim_sdf21_adapter_tests
  frontend/sdf21_adapter_test.cpp
)
fsim_configure_test(fsim_sdf21_adapter_tests)
target_link_libraries(fsim_sdf21_adapter_tests PRIVATE fsim_frontend)
fsim_register_simple_test(
  fsim.frontend.sdf21
  fsim_sdf21_adapter_tests
  "fast;frontend;sdf;parser;adapter;sdf21;positive;negative;coordinates;revision"
)
add_executable(
  fsim_sdf30_adapter_tests
  frontend/sdf30_adapter_test.cpp
)
fsim_configure_test(fsim_sdf30_adapter_tests)
target_link_libraries(fsim_sdf30_adapter_tests PRIVATE fsim_frontend)
add_test(NAME fsim.frontend.sdf30 COMMAND fsim_sdf30_adapter_tests)

add_executable(
  fsim_sdf_normalization_tests
  frontend/sdf_normalization_test.cpp
)
fsim_configure_test(fsim_sdf_normalization_tests)
target_link_libraries(fsim_sdf_normalization_tests PRIVATE fsim_frontend)
add_test(
  NAME fsim.frontend.sdf_normalization
  COMMAND fsim_sdf_normalization_tests
)
add_executable(
  fsim_sdf_ir_tests
  frontend/sdf_ir_test.cpp
)
fsim_configure_test(fsim_sdf_ir_tests)
target_link_libraries(fsim_sdf_ir_tests PRIVATE fsim_frontend)
add_test(NAME fsim.frontend.sdf_ir COMMAND fsim_sdf_ir_tests)
set_tests_properties(
  fsim.frontend.sdf30
  PROPERTIES LABELS "fast;frontend;sdf;parser;adapter;sdf30;positive;negative;coordinates;revision"
)
set_tests_properties(
  fsim.frontend.sdf_normalization
  PROPERTIES LABELS "fast;frontend;sdf;normalization;positive;negative;coordinates;revision;resources"
)
set_tests_properties(
  fsim.frontend.sdf_ir
  PROPERTIES LABELS "fast;frontend;sdf;ir;positive;negative;coordinates;revision;resources"
)

add_executable(
  fsim_sdf_annotation_scope_tests
  app/sdf_annotation_scope_test.cpp
)
fsim_configure_test(fsim_sdf_annotation_scope_tests)
target_link_libraries(
  fsim_sdf_annotation_scope_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_scope
  fsim_sdf_annotation_scope_tests
  "fast;application;sdf;scope;positive;negative;multi-root;revision"
)

add_executable(
  fsim_sdf_cell_resolution_tests
  app/sdf_cell_resolution_test.cpp
)
fsim_configure_test(fsim_sdf_cell_resolution_tests)
target_link_libraries(
  fsim_sdf_cell_resolution_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_cell_resolution
  fsim_sdf_cell_resolution_tests
  "fast;application;sdf;resolution;positive;negative;multi-root;revision;resources"
)

add_executable(
  fsim_sdf_endpoint_resolution_tests
  app/sdf_endpoint_resolution_test.cpp
)
fsim_configure_test(fsim_sdf_endpoint_resolution_tests)
target_link_libraries(
  fsim_sdf_endpoint_resolution_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_endpoint_resolution
  fsim_sdf_endpoint_resolution_tests
  "fast;application;sdf;resolution;endpoints;positive;negative;mixed-language;revision;resources"
)

add_executable(
  fsim_sdf_mapping_validation_tests
  app/sdf_mapping_validation_test.cpp
)
fsim_configure_test(fsim_sdf_mapping_validation_tests)
target_link_libraries(
  fsim_sdf_mapping_validation_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_mapping_validation
  fsim_sdf_mapping_validation_tests
  "fast;application;sdf;validation;mapping;positive;negative;mixed-language;revision;resources"
)

add_executable(
  fsim_sdf_value_policy_tests
  app/sdf_value_policy_test.cpp
)
fsim_configure_test(fsim_sdf_value_policy_tests)
target_link_libraries(
  fsim_sdf_value_policy_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_value_policy
  fsim_sdf_value_policy_tests
  "fast;application;sdf;timing;value-policy;positive;negative;coordinates;resources"
)

add_executable(
  fsim_sdf_target_plan_tests
  app/sdf_target_plan_test.cpp
)
fsim_configure_test(fsim_sdf_target_plan_tests)
target_link_libraries(
  fsim_sdf_target_plan_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_target_plan
  fsim_sdf_target_plan_tests
  "fast;application;sdf;timing;target-plan;positive;negative;coordinates;atomic;resources"
)

add_executable(
  fsim_sdf_vital_target_plan_tests
  app/sdf_vital_target_plan_test.cpp
)
fsim_configure_test(fsim_sdf_vital_target_plan_tests)
target_link_libraries(
  fsim_sdf_vital_target_plan_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_target_plan
  fsim_sdf_vital_target_plan_tests
  "fast;application;sdf;vhdl;vital;timing;target-plan;positive;negative;coordinates;atomic;resources"
)

add_executable(
  fsim_sdf_vital_models_tests
  app/sdf_vital_models_test.cpp
)
fsim_configure_test(fsim_sdf_vital_models_tests)
target_link_libraries(
  fsim_sdf_vital_models_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_models
  fsim_sdf_vital_models_tests
  "fast;application;sdf;vhdl;vital;timing;models;wrappers;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_vital_precedence_tests
  app/sdf_vital_precedence_test.cpp
)
fsim_configure_test(fsim_sdf_vital_precedence_tests)
target_link_libraries(
  fsim_sdf_vital_precedence_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_precedence
  fsim_sdf_vital_precedence_tests
  "fast;application;sdf;vhdl;vital;timing;precedence;selection;repeated;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_vital_scheduling_tests
  app/sdf_vital_scheduling_test.cpp
)
fsim_configure_test(fsim_sdf_vital_scheduling_tests)
target_link_libraries(
  fsim_sdf_vital_scheduling_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_scheduling
  fsim_sdf_vital_scheduling_tests
  "application;sdf;vhdl;vital;timing;scheduler;transport;inertial;pulse;logic9;interpreter;llvm;delta;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_vital_timing_checks_tests
  app/sdf_vital_timing_checks_test.cpp
)
fsim_configure_test(fsim_sdf_vital_timing_checks_tests)
target_link_libraries(
  fsim_sdf_vital_timing_checks_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_timing_checks
  fsim_sdf_vital_timing_checks_tests
  "fast;application;sdf;vhdl;vital;timing;checks;setup-hold;recovery-removal;period-pulse;skew;violations;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_path_timing_tests
  app/sdf_path_timing_test.cpp
)
fsim_configure_test(fsim_sdf_path_timing_tests)
target_link_libraries(
  fsim_sdf_path_timing_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_path_timing
  fsim_sdf_path_timing_tests
  "fast;application;sdf;timing;iopath;specify;absolute;incremental;conditional;edge;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_interconnect_timing_tests
  app/sdf_interconnect_timing_test.cpp
)
fsim_configure_test(fsim_sdf_interconnect_timing_tests)
target_link_libraries(
  fsim_sdf_interconnect_timing_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_interconnect_timing
  fsim_sdf_interconnect_timing_tests
  "fast;application;sdf;timing;interconnect;port;mipd;device;drivers;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_mixed_verilog_tests
  app/sdf_mixed_verilog_test.cpp
)
fsim_configure_test(fsim_sdf_mixed_verilog_tests)
target_link_libraries(
  fsim_sdf_mixed_verilog_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_mixed_verilog
  fsim_sdf_mixed_verilog_tests
  "fast;application;sdf;vhdl;verilog;mixed;timing;conversion;drivers;loads;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_mixed_systemverilog_tests
  app/sdf_mixed_systemverilog_test.cpp
)
fsim_configure_test(fsim_sdf_mixed_systemverilog_tests)
target_link_libraries(
  fsim_sdf_mixed_systemverilog_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_mixed_systemverilog
  fsim_sdf_mixed_systemverilog_tests
  "fast;application;sdf;vhdl;systemverilog;mixed;interface;program;class;assertion;package;region;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_mixed_systemc_tests
  app/sdf_mixed_systemc_test.cpp
)
fsim_configure_test(fsim_sdf_mixed_systemc_tests)
target_link_libraries(
  fsim_sdf_mixed_systemc_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_mixed_systemc
  fsim_sdf_mixed_systemc_tests
  "fast;application;sdf;vhdl;systemc;mixed;proxy;logic9;arbitrary-width;time;delta;channel;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_mixed_resolution_tests
  app/sdf_mixed_resolution_test.cpp
)
fsim_configure_test(fsim_sdf_mixed_resolution_tests)
target_link_libraries(
  fsim_sdf_mixed_resolution_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_mixed_resolution
  fsim_sdf_mixed_resolution_tests
  "fast;application;sdf;vhdl;verilog;systemverilog;systemc;mixed;multi-root;library;nested;direction;identity;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_foreign_interfaces_tests
  app/sdf_foreign_interfaces_test.cpp
)
fsim_configure_test(fsim_sdf_foreign_interfaces_tests)
target_link_libraries(
  fsim_sdf_foreign_interfaces_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_foreign_interfaces
  fsim_sdf_foreign_interfaces_tests
  "fast;application;sdf;vhdl;verilog;systemverilog;mixed;vhpi;vpi;identity;enumeration;callback;control;disabled;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_vital_observability_tests
  app/sdf_vital_observability_test.cpp
)
fsim_configure_test(fsim_sdf_vital_observability_tests)
target_link_libraries(
  fsim_sdf_vital_observability_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_observability
  fsim_sdf_vital_observability_tests
  "fast;application;sdf;vhdl;vital;mixed;debugger;callback;trace;vcd;pending-event;violation;time;delta;region;disabled;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_vital_archive_tests
  app/sdf_vital_archive_test.cpp
)
fsim_configure_test(fsim_sdf_vital_archive_tests)
target_link_libraries(
  fsim_sdf_vital_archive_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_archive
  fsim_sdf_vital_archive_tests
  "fast;application;sdf;vhdl;vital;mixed;artifact;object;design;library;relocation;cache;checkpoint;replay;roundtrip;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_vital_phases_tests
  app/sdf_vital_phases_test.cpp
)
fsim_configure_test(fsim_sdf_vital_phases_tests)
target_link_libraries(
  fsim_sdf_vital_phases_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_phases
  fsim_sdf_vital_phases_tests
  "fast;application;sdf;vhdl;vital;mixed;project;cli;tcl;c-api;cpp-api;non-project;cold;warm;relocated;interpreter;llvm;summary;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_vital_corpus_tests
  app/sdf_vital_corpus_test.cpp
)
fsim_configure_test(fsim_sdf_vital_corpus_tests)
target_link_libraries(
  fsim_sdf_vital_corpus_tests
  PRIVATE fsim_application
)
add_test(
  NAME fsim.application.sdf_vital_corpus
  COMMAND fsim_sdf_vital_corpus_tests
    "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/sdf/vital"
)
set_tests_properties(
  fsim.application.sdf_vital_corpus
  PROPERTIES LABELS "fast;application;sdf;vhdl;vital;mixed-language;corpus;revision;standard-cell;primitive;state-table;memory;wrapper;verilog;systemverilog;systemc;interpreter;llvm;cold;warm;relocated;positive;artifact"
)

add_executable(
  fsim_sdf_delay_modes_tests
  app/sdf_delay_modes_test.cpp
)
fsim_configure_test(fsim_sdf_delay_modes_tests)
target_link_libraries(
  fsim_sdf_delay_modes_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_delay_modes
  fsim_sdf_delay_modes_tests
  "fast;application;sdf;timing;delay-list;absolute;incremental;transition;ordering;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_primary_timing_checks_tests
  app/sdf_primary_timing_checks_test.cpp
)
fsim_configure_test(fsim_sdf_primary_timing_checks_tests)
target_link_libraries(
  fsim_sdf_primary_timing_checks_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_primary_timing_checks
  fsim_sdf_primary_timing_checks_tests
  "fast;application;sdf;timing;setup;hold;setuphold;recovery;removal;recrem;events;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_secondary_timing_checks_tests
  app/sdf_secondary_timing_checks_test.cpp
)
fsim_configure_test(fsim_sdf_secondary_timing_checks_tests)
target_link_libraries(
  fsim_sdf_secondary_timing_checks_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_secondary_timing_checks
  fsim_sdf_secondary_timing_checks_tests
  "fast;application;sdf;timing;skew;timeskew;fullskew;width;period;nochange;state;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_condition_timing_tests
  app/sdf_condition_timing_test.cpp
)
fsim_configure_test(fsim_sdf_condition_timing_tests)
target_link_libraries(
  fsim_sdf_condition_timing_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_condition_timing
  fsim_sdf_condition_timing_tests
  "fast;application;sdf;timing;conditions;edges;notifier;four-state;same-tick;negative;positive;atomic;resources"
)

add_executable(
  fsim_sdf_pulse_timing_tests
  app/sdf_pulse_timing_test.cpp
)
fsim_configure_test(fsim_sdf_pulse_timing_tests)
target_link_libraries(
  fsim_sdf_pulse_timing_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_pulse_timing
  fsim_sdf_pulse_timing_tests
  "fast;application;sdf;timing;pathpulse;percentage;global;retain;four-state;cancellation;threshold;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_precedence_tests
  app/sdf_precedence_test.cpp
)
fsim_configure_test(fsim_sdf_precedence_tests)
target_link_libraries(
  fsim_sdf_precedence_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_precedence
  fsim_sdf_precedence_tests
  "fast;application;sdf;timing;precedence;delay-mode;disable;pathpulse;retain;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_scheduling_tests
  app/sdf_scheduling_test.cpp
)
fsim_configure_test(fsim_sdf_scheduling_tests)
target_link_libraries(
  fsim_sdf_scheduling_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_scheduling
  fsim_sdf_scheduling_tests
  "fast;application;sdf;timing;scheduler;interpreter;llvm;inertial;cancellation;delta;same-time;ordering;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_drive_timing_tests
  app/sdf_drive_timing_test.cpp
)
fsim_configure_test(fsim_sdf_drive_timing_tests)
target_link_libraries(
  fsim_sdf_drive_timing_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_drive_timing
  fsim_sdf_drive_timing_tests
  "fast;application;sdf;timing;driver;strength;resolved-net;switch;mos;cmos;tran;force;release;scalar;vector;interpreter;llvm;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_reannotation_tests
  app/sdf_reannotation_test.cpp
)
fsim_configure_test(fsim_sdf_reannotation_tests)
target_link_libraries(
  fsim_sdf_reannotation_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_reannotation
  fsim_sdf_reannotation_tests
  "fast;application;sdf;timing;reannotation;multi-file;wildcard;multi-root;precedence;safe-point;pending-event;timing-check;ordering;positive;negative;atomic;rollback;resources"
)

add_executable(
  fsim_sdf_vital_reannotation_tests
  app/sdf_vital_reannotation_test.cpp
)
fsim_configure_test(fsim_sdf_vital_reannotation_tests)
target_link_libraries(
  fsim_sdf_vital_reannotation_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_vital_reannotation
  fsim_sdf_vital_reannotation_tests
  "fast;application;sdf;vital;reannotation;multi-file;wildcard;multi-root;generic;precedence;safe-point;pending-event;timing-check;ordering;positive;negative;atomic;rollback;resources"
)

add_executable(
  fsim_sdf_control_tests
  app/sdf_control_test.cpp
)
fsim_configure_test(fsim_sdf_control_tests)
target_link_libraries(
  fsim_sdf_control_tests
  PRIVATE fsim_application fsim_cli fsim_api ${FSIM_CLI_LIBRARY}
)
fsim_register_simple_test(
  fsim.application.sdf_control
  fsim_sdf_control_tests
  "fast;application;sdf;control;cli;c-api;cpp-api;phase;report;identity;positive;negative;atomic;rollback;resources"
)

add_executable(
  fsim_sdf_effective_archive_tests
  app/sdf_effective_archive_test.cpp
)
fsim_configure_test(fsim_sdf_effective_archive_tests)
target_link_libraries(
  fsim_sdf_effective_archive_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_effective_archive
  fsim_sdf_effective_archive_tests
  "fast;application;sdf;effective;archive;object;design;library;cache;checkpoint;replay;relocation;schema;checksum;policy;provenance;identity;positive;negative;atomic;rollback;resources"
)

add_executable(
  fsim_sdf_observability_tests
  app/sdf_observability_test.cpp
)
fsim_configure_test(fsim_sdf_observability_tests)
target_link_libraries(
  fsim_sdf_observability_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_observability
  fsim_sdf_observability_tests
  "fast;application;sdf;observability;debugger;callback;trace;vpi;vcd;region;ordering;source;identity;disabled;allocation;positive;negative;atomic;resources"
)

add_executable(
  fsim_sdf_application_corpus_tests
  app/sdf_application_corpus_test.cpp
)
fsim_configure_test(fsim_sdf_application_corpus_tests)
target_link_libraries(
  fsim_sdf_application_corpus_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_application_corpus
  fsim_sdf_application_corpus_tests
  "fast;application;sdf;corpus;standard-cell;primitive;interconnect;pulse;timing-check;interpreter;llvm;project;non-project;artifact;cache;checkpoint;relocation;linux;windows;positive;negative;resources"
)

add_executable(
  fsim_sdf_schema_tests
  app/sdf_schema_test.cpp
)
fsim_configure_test(fsim_sdf_schema_tests)
target_link_libraries(
  fsim_sdf_schema_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_schema
  fsim_sdf_schema_tests
  "fast;application;sdf;schema;positive;negative;revision;roundtrip;resources"
)

add_executable(
  fsim_sdf_artifact_identity_tests
  app/sdf_artifact_identity_test.cpp
)
fsim_configure_test(fsim_sdf_artifact_identity_tests)
target_link_libraries(
  fsim_sdf_artifact_identity_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sdf_artifact_identity
  fsim_sdf_artifact_identity_tests
  "fast;application;sdf;artifact;cache;positive;negative;revision;roundtrip;resources"
)

add_executable(
  fsim_sdf_corpus_tests
  app/sdf_corpus_test.cpp
)
fsim_configure_test(fsim_sdf_corpus_tests)
target_link_libraries(fsim_sdf_corpus_tests PRIVATE fsim_application)
fsim_register_simple_test(
  fsim.application.sdf_corpus
  fsim_sdf_corpus_tests
  "fast;application;sdf;corpus;positive;revision;normalization;resolution;mixed-language;roundtrip"
)

add_executable(fsim_project_tests project/project_config_test.cpp)
fsim_configure_test(fsim_project_tests)
target_link_libraries(fsim_project_tests PRIVATE fsim_project)
add_test(NAME fsim.project COMMAND fsim_project_tests)

add_executable(fsim_bounded_bytes_tests support/bounded_bytes_test.cpp)
fsim_configure_test(fsim_bounded_bytes_tests)
fsim_register_simple_test(
  fsim.support.bounded-bytes
  fsim_bounded_bytes_tests
  "fast;support;codec;bytes;bounds;endianness;positive;negative"
)

add_executable(fsim_native_filesystem_tests support/native_filesystem_test.cpp)
fsim_configure_test(fsim_native_filesystem_tests)
fsim_register_simple_test(
  fsim.support.native-filesystem
  fsim_native_filesystem_tests
  "fast;support;paths;windows;positive;negative"
)

foreach(workspace_case IN ITEMS cli store packages sv_packages vhdl_packages objects selection systemc controls application long_paths configuration)
  fsim_add_single_source_test_target(
    fsim_workspace_${workspace_case}_tests
    app/workspace_${workspace_case}_test.cpp
    fsim_application
  )
  fsim_register_simple_test(
    fsim.application.workspace-${workspace_case}
    fsim_workspace_${workspace_case}_tests
    "fast;application;workspace;artifact;library"
  )
endforeach()
# These cases run the CLI, so they need its composition root.
foreach(workspace_case IN ITEMS application configuration controls long_paths systemc vhdl_packages)
  target_link_libraries(
    fsim_workspace_${workspace_case}_tests PRIVATE ${FSIM_CLI_LIBRARY})
endforeach()
# The application cases with every lazy kernel template left on the bytecode
# tier: which tier runs a member otherwise depends on when the background
# compiler finishes (a coverage hit there once cleared a register's 'H').
add_test(NAME fsim.application.workspace-application-bytecode
  COMMAND "${CMAKE_COMMAND}" -E env FSIM_STATIC_KERNEL_LAZY_RUNS=100000000
    "$<TARGET_FILE:fsim_workspace_application_tests>")
set_tests_properties(fsim.application.workspace-application-bytecode
  PROPERTIES LABELS "fast;application;workspace;kernel;bytecode")
target_link_libraries(fsim_workspace_store_tests PRIVATE fsim_sqlite)
target_link_libraries(fsim_workspace_selection_tests PRIVATE fsim_sqlite)

# Path resolution in a command's scope (analysis plan B1): composed
# (parent + leaf) and whole resolutions agree, Windows included.
fsim_add_single_source_test_target(
  fsim_path_resolution_tests
  app/path_resolution_test.cpp
  fsim_application
)
fsim_register_simple_test(
  fsim.application.path-resolution
  fsim_path_resolution_tests
  "fast;application;paths;workspace"
)

fsim_add_single_source_test_target(
  fsim_hierarchy_path_artifact_tests
  app/hierarchy_path_artifact_test.cpp
  fsim_application
)
fsim_register_simple_test(
  fsim.application.hierarchy-path-artifact
  fsim_hierarchy_path_artifact_tests
  "fast;application;artifact;hierarchy;paths;codec"
)

fsim_add_single_source_test_target(
  fsim_runtime_path_codec_tests
  app/application_runtime_path_codec_test.cpp
  fsim_application
)
fsim_register_simple_test(
  fsim.application.runtime-path-codec
  fsim_runtime_path_codec_tests
  "fast;application;artifact;runtime;hierarchy;paths;codec;negative"
)

fsim_add_single_source_test_target(
  fsim_runtime_shared_body_codec_tests
  app/runtime_shared_body_codec_test.cpp
  fsim_application
)
# The test includes the artifact codec, which uses Boost.PFR.
target_link_libraries(fsim_runtime_shared_body_codec_tests PRIVATE fsim_boost_pfr_headers)
fsim_register_simple_test(
  fsim.application.runtime-shared-body-codec
  fsim_runtime_shared_body_codec_tests
  "fast;application;artifact;runtime;codec;sharing;negative"
)

fsim_add_single_source_test_target(
  fsim_runtime_direct_artifact_rows_tests
  app/runtime_direct_artifact_rows_test.cpp
  fsim_application
)
# The test includes the artifact codec, which uses Boost.PFR.
target_link_libraries(fsim_runtime_direct_artifact_rows_tests PRIVATE fsim_boost_pfr_headers)
fsim_register_simple_test(
  fsim.application.runtime-direct-artifact-rows
  fsim_runtime_direct_artifact_rows_tests
  "fast;application;artifact;runtime;rows;sharing;roundtrip;negative"
)

fsim_add_single_source_test_target(
  fsim_systemc_trusted_restore_tests
  app/systemc_trusted_restore_test.cpp
  fsim_application
)
# The test includes the artifact codec, which uses Boost.PFR.
target_link_libraries(fsim_systemc_trusted_restore_tests PRIVATE fsim_boost_pfr_headers)
fsim_register_simple_test(
  fsim.application.systemc-trusted-restore
  fsim_systemc_trusted_restore_tests
  "fast;application;artifact;systemc;restore;paths"
)

fsim_add_single_source_test_target(
  fsim_runtime_lazy_process_materialization_failure_tests
  app/runtime_lazy_process_materialization_failure_test.cpp
  fsim_application
)
# The test includes the artifact codec, which uses Boost.PFR.
target_link_libraries(fsim_runtime_lazy_process_materialization_failure_tests PRIVATE fsim_boost_pfr_headers)
fsim_register_simple_test(
  fsim.application.runtime-lazy-process-materialization-failure
  fsim_runtime_lazy_process_materialization_failure_tests
  "fast;application;artifact;runtime;allocation;failure;retry"
)

fsim_add_single_source_test_target(
  fsim_hierarchy_path_lifetime_tests
  app/hierarchy_path_lifetime_application_test.cpp
  fsim_application
)
target_include_directories(
  fsim_hierarchy_path_lifetime_tests
  PRIVATE "${PROJECT_SOURCE_DIR}/src/app"
)
fsim_register_simple_test(
  fsim.application.hierarchy-path-lifetime
  fsim_hierarchy_path_lifetime_tests
  "fast;application;artifact;hierarchy;paths;ownership;observer"
)

fsim_add_single_source_test_target(
  fsim_hierarchy_path_artifact_reload_tests
  app/hierarchy_path_artifact_reload_test.cpp
  fsim_application
)
fsim_register_simple_test(
  fsim.application.hierarchy-path-artifact-reload
  fsim_hierarchy_path_artifact_reload_tests
  "fast;application;artifact;hierarchy;paths;ownership;reload"
)

add_executable(fsim_ctype_whitespace_tests support/ctype_whitespace_test.cpp)
fsim_configure_test(fsim_ctype_whitespace_tests)
fsim_register_simple_test(
  fsim.support.ctype-whitespace
  fsim_ctype_whitespace_tests
  "fast;support;string;whitespace;positive;negative"
)

add_executable(fsim_identity128_tests support/identity128_test.cpp)
fsim_configure_test(fsim_identity128_tests)
target_link_libraries(fsim_identity128_tests PRIVATE fsim_support)
fsim_register_simple_test(
  fsim.support.identity128
  fsim_identity128_tests
  "fast;support;identity;sha256;positive;negative"
)

add_executable(fsim_parallel_for_tests support/parallel_for_test.cpp)
fsim_configure_test(fsim_parallel_for_tests)
target_link_libraries(fsim_parallel_for_tests PRIVATE fsim_support)
fsim_register_simple_test(
  fsim.support.parallel_for
  fsim_parallel_for_tests
  "fast;support;positive;negative"
)

add_executable(fsim_stack_growth_tests support/stack_growth_test.cpp)
fsim_configure_test(fsim_stack_growth_tests)
target_link_libraries(fsim_stack_growth_tests PRIVATE fsim_support)
fsim_register_simple_test(
  fsim.support.stack_growth
  fsim_stack_growth_tests
  "fast;support;positive"
)

# Interned identifiers (IEEE 1076-2019 15.4, IEEE 1800-2023 5.6) and their
# artifact round trip.
add_executable(fsim_symbol_tests support/symbol_test.cpp)
fsim_configure_test(fsim_symbol_tests)
# The test reads the artifact codec's internal header, which uses Boost.PFR.
target_link_libraries(fsim_symbol_tests PRIVATE fsim_application fsim_boost_pfr_headers)
fsim_register_simple_test(
  fsim.symbol-interning
  fsim_symbol_tests
  "fast;support;vhdl;systemverilog;identity;positive;negative"
)

# Interned source names (analysis plan C3): identity, text ordering and
# hashing, parallel interning.
add_executable(fsim_interned_text_tests support/interned_text_test.cpp)
fsim_configure_test(fsim_interned_text_tests)
target_link_libraries(fsim_interned_text_tests PRIVATE fsim_base)
fsim_register_simple_test(
  fsim.support.interned_text
  fsim_interned_text_tests
  "fast;support;positive"
)

# The linker's hosted table append (analysis plan C2): record order and
# contents in every capacity case.
add_executable(fsim_linker_append_tests semantic/linker_append_test.cpp)
fsim_configure_test(fsim_linker_append_tests)
fsim_register_simple_test(
  fsim.semantic.linker_hosted_append
  fsim_linker_append_tests
  "fast;semantic;positive"
)

# The compiler-phase trace channels (docs/trace-channels.md).
add_executable(fsim_trace_tests support/trace_test.cpp)
fsim_configure_test(fsim_trace_tests)
target_link_libraries(fsim_trace_tests PRIVATE fsim_support)
fsim_register_simple_test(
  fsim.support.trace
  fsim_trace_tests
  "fast;support;positive;negative"
)

add_executable(fsim_payload_checksum_tests support/payload_checksum_test.cpp)
fsim_configure_test(fsim_payload_checksum_tests)
target_link_libraries(fsim_payload_checksum_tests PRIVATE fsim_support)
fsim_register_simple_test(
  fsim.support.payload_checksum
  fsim_payload_checksum_tests
  "fast;support;identity;positive;negative"
)

add_executable(fsim_library_tests library/library_artifact_test.cpp)
fsim_configure_test(fsim_library_tests)
target_link_libraries(fsim_library_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.library.artifact
  fsim_library_tests
  "fast;library;artifact;source"
)

add_executable(
  fsim_code_coverage_identity_tests
  artifact/coverage_identity_test.cpp
)
fsim_configure_test(fsim_code_coverage_identity_tests)
target_link_libraries(fsim_code_coverage_identity_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.code-coverage-identity
  fsim_code_coverage_identity_tests
  "fast;artifact;coverage;identity;schema;positive;negative"
)

add_executable(
  fsim_code_coverage_metrics_identity_tests
  artifact/coverage_metrics_identity_test.cpp
)
fsim_configure_test(fsim_code_coverage_metrics_identity_tests)
target_link_libraries(
  fsim_code_coverage_metrics_identity_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.code-coverage-metrics-identity
  fsim_code_coverage_metrics_identity_tests
  "fast;artifact;coverage;metrics;identity;schema;positive;negative"
)

add_executable(
  fsim_coverage_database_schema_tests
  artifact/coverage_database_schema_test.cpp
)
fsim_configure_test(fsim_coverage_database_schema_tests)
target_link_libraries(fsim_coverage_database_schema_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.coverage-database-schema
  fsim_coverage_database_schema_tests
  "fast;artifact;coverage;database;schema;namespace;resources;positive;negative"
)

add_executable(
  fsim_coverage_database_model_tests
  artifact/coverage_database_model_test.cpp
)
fsim_configure_test(fsim_coverage_database_model_tests)
target_link_libraries(fsim_coverage_database_model_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.coverage-database-model
  fsim_coverage_database_model_tests
  "fast;artifact;coverage;database;model;source;run;metrics;exclusion;resources;positive;negative"
)

add_executable(
  fsim_coverage_exclusion_report_tests
  artifact/coverage_exclusion_report_test.cpp
)
fsim_configure_test(fsim_coverage_exclusion_report_tests)
target_link_libraries(fsim_coverage_exclusion_report_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.coverage-exclusion-report
  fsim_coverage_exclusion_report_tests
  "fast;artifact;coverage;database;report;exclusion;reason;positive;negative;resource;determinism"
)

add_executable(
  fsim_coverage_report_model_tests
  artifact/coverage_report_model_test.cpp
)
fsim_configure_test(fsim_coverage_report_model_tests)
target_link_libraries(fsim_coverage_report_model_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.coverage-report-model
  fsim_coverage_report_model_tests
  "fast;artifact;coverage;database;report;source;instance;combined;metrics;exclusion;reason;positive;negative;resource;determinism"
)

add_executable(
  fsim_coverage_report_render_tests
  artifact/coverage_report_render_test.cpp
)
fsim_configure_test(fsim_coverage_report_render_tests)
target_link_libraries(fsim_coverage_report_render_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.coverage-report-render
  fsim_coverage_report_render_tests
  "fast;artifact;coverage;database;report;text;html;json;escaping;source;instance;combined;metrics;exclusion;reason;positive;negative;resource;determinism"
)

add_executable(
  fsim_coverage_report_projection_tests
  artifact/coverage_report_projection_test.cpp
)
fsim_configure_test(fsim_coverage_report_projection_tests)
target_link_libraries(fsim_coverage_report_projection_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.coverage-report-projection
  fsim_coverage_report_projection_tests
  "fast;artifact;coverage;database;report;lcov;cobertura;xml;line;branch;source;exclusion;positive;negative;resource;determinism"
)

add_executable(
  fsim_coverage_database_codec_tests
  artifact/coverage_database_codec_test.cpp
)
fsim_configure_test(fsim_coverage_database_codec_tests)
target_link_libraries(fsim_coverage_database_codec_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.coverage-database-codec
  fsim_coverage_database_codec_tests
  "fast;artifact;coverage;database;codec;serialization;atomic;source;run;metrics;exclusion;resources;positive;negative"
)

add_executable(
  fsim_coverage_database_merge_tests
  artifact/coverage_database_merge_test.cpp
)
fsim_configure_test(fsim_coverage_database_merge_tests)
target_link_libraries(fsim_coverage_database_merge_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.coverage-database-merge
  fsim_coverage_database_merge_tests
  "fast;artifact;coverage;database;merge;strict;run;metrics;exclusion;resources;positive;negative"
)

add_executable(
  fsim_coverage_database_partial_merge_tests
  artifact/coverage_database_partial_merge_test.cpp
)
fsim_configure_test(fsim_coverage_database_partial_merge_tests)
target_link_libraries(
  fsim_coverage_database_partial_merge_tests PRIVATE fsim_library
)
fsim_register_simple_test(
  fsim.artifact.coverage-database-partial-merge
  fsim_coverage_database_partial_merge_tests
  "fast;artifact;coverage;database;merge;partial;run;metrics;exclusion;resources;positive;negative"
)

add_executable(
  fsim_coverage_database_robustness_tests
  artifact/coverage_database_robustness_test.cpp
)
fsim_configure_test(fsim_coverage_database_robustness_tests)
target_link_libraries(
  fsim_coverage_database_robustness_tests PRIVATE fsim_library
)
fsim_register_simple_test(
  fsim.artifact.coverage-database-robustness
  fsim_coverage_database_robustness_tests
  "fast;artifact;coverage;database;corruption;resource;path;merge;strict;partial;conflict;mixed-language;systemverilog;vhdl;psl;report;json;lcov;cobertura;atomic;positive;negative;determinism"
)

add_executable(
  fsim_coverage_database_systemverilog_tests
  frontend/coverage_database_systemverilog_test.cpp
)
fsim_configure_test(fsim_coverage_database_systemverilog_tests)
target_link_libraries(
  fsim_coverage_database_systemverilog_tests PRIVATE fsim_frontend fsim_library
)
fsim_register_simple_test(
  fsim.frontend.coverage-database-systemverilog
  fsim_coverage_database_systemverilog_tests
  "fast;frontend;systemverilog;coverage;database;namespace;source;run;metrics;exclusion;resources;positive;negative"
)

add_executable(
  fsim_coverage_database_psl_tests
  app/coverage_database_psl_test.cpp
)
fsim_configure_test(fsim_coverage_database_psl_tests)
target_link_libraries(
  fsim_coverage_database_psl_tests PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.coverage-database-psl
  fsim_coverage_database_psl_tests
  "fast;application;vhdl;psl;coverage;database;namespace;source;run;metrics;resources;positive;negative"
)

add_executable(
  fsim_coverage_command_tests
  app/coverage_command_test.cpp
)
fsim_configure_test(fsim_coverage_command_tests)
target_link_libraries(
  fsim_coverage_command_tests PRIVATE ${FSIM_CLI_LIBRARY}
)
fsim_register_simple_test(
  fsim.application.coverage-command
  fsim_coverage_command_tests
  "fast;application;cli;coverage;database;merge;partial;report;text;lcov;threshold;ci;atomic;positive;negative"
)

add_executable(fsim_artifact_container_tests artifact/container_test.cpp)
fsim_configure_test(fsim_artifact_container_tests)
target_link_libraries(fsim_artifact_container_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.container
  fsim_artifact_container_tests
  "fast;artifact"
)

add_executable(fsim_object_artifact_tests artifact/object_artifact_test.cpp)
fsim_configure_test(fsim_object_artifact_tests)
target_link_libraries(fsim_object_artifact_tests PRIVATE fsim_library)
fsim_register_simple_test(
  fsim.artifact.object
  fsim_object_artifact_tests
  "fast;artifact;compile;source"
)

add_executable(fsim_design_artifact_tests artifact/design_artifact_test.cpp)
fsim_configure_test(fsim_design_artifact_tests)
target_link_libraries(
  fsim_design_artifact_tests
  PRIVATE fsim_library fsim_runtime fsim_systemc
)
fsim_register_simple_test(
  fsim.artifact.design
  fsim_design_artifact_tests
  "fast;artifact;elaborate"
)

add_executable(fsim_cache_tests compiler/cache_test.cpp)
fsim_configure_test(fsim_cache_tests)
target_include_directories(
  fsim_cache_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/compiler"
)
target_link_libraries(fsim_cache_tests PRIVATE fsim_object_cache)
add_test(NAME fsim.cache COMMAND fsim_cache_tests)

# The static kernel's zeroed register-file allocator (Q-C2-5).
add_executable(
  fsim_zeroed_register_allocator_tests
  runtime/zeroed_register_allocator_test.cpp
)
fsim_configure_test(fsim_zeroed_register_allocator_tests)
target_link_libraries(fsim_zeroed_register_allocator_tests PRIVATE fsim::base)
fsim_register_simple_test(
  fsim.zeroed-register-allocator
  fsim_zeroed_register_allocator_tests
  "fast;static-kernel;positive"
)

# The static-kernel cached-object linker (Q-C2-7), on x86-64 hosts: ELF and
# COFF objects both link and run on either.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND FSIM_WITH_LLVM)
  add_executable(
    fsim_cached_object_linker_tests
    compiler/cached_object_linker_test.cpp
    "${PROJECT_SOURCE_DIR}/src/compiler/cached_object_linker.cpp"
  )
  fsim_configure_test(fsim_cached_object_linker_tests)
  target_include_directories(
    fsim_cached_object_linker_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/compiler"
  )
  fsim_register_simple_test(
    fsim.cached-object-linker
    fsim_cached_object_linker_tests
    "fast;cache;static-kernel;positive;negative"
  )
endif()

add_executable(
  fsim_cache_wire_fixture_tests
  compiler/cache_wire_fixture_test.cpp
)
fsim_configure_test(fsim_cache_wire_fixture_tests)
target_link_libraries(fsim_cache_wire_fixture_tests PRIVATE fsim_object_cache)
fsim_register_simple_test(
  fsim.cache-wire-fixture
  fsim_cache_wire_fixture_tests
  "fast;cache;artifact;codec;positive;negative"
)

add_test(
  NAME fsim.diagnostics-catalog
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckDiagnosticCatalog.cmake"
)
add_custom_target(
  fsim_ast_lifetime_governance_check
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckAstLifetimeGovernance.cmake"
  COMMENT "Checking the compiled-HIR AST lifetime boundary"
  VERBATIM
)
add_test(
  NAME fsim.ast-lifetime-governance
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckAstLifetimeGovernance.cmake"
)
set_tests_properties(
  fsim.ast-lifetime-governance
  PROPERTIES
    LABELS "fast;cmake;source;governance;ast;hir;elaboration;cache;positive;negative"
)
add_test(
  NAME fsim.native-path-io
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckNativePathIo.cmake"
)
set_tests_properties(
  fsim.native-path-io
  PROPERTIES
    LABELS "fast;cmake;source;governance;paths;windows;positive"
)
add_test(
  NAME fsim.native-path-io-selftest
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_FIXTURE_DIR=${PROJECT_BINARY_DIR}/tests/native-path-io-selftest"
    -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckNativePathIoSelfTest.cmake"
)
set_tests_properties(
  fsim.native-path-io-selftest
  PROPERTIES
    LABELS "fast;cmake;source;governance;paths;windows;negative"
)
add_test(
  NAME fsim.tcl.patch-governance
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_FIXTURE_DIR=${PROJECT_BINARY_DIR}/tests/tcl-patch-governance"
    "-DFSIM_TCL_VERSION=${FSIM_TCL_VERSION}"
    "-DFSIM_TCL_SOURCE_SHA256=${FSIM_TCL_SOURCE_SHA256}"
    -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckTclPatchGovernance.cmake"
)
set_tests_properties(
  fsim.tcl.patch-governance
  PROPERTIES
    LABELS "fast;cmake;source;governance;tcl;patch;paths;windows;positive;negative"
)
add_test(
  NAME fsim.uvm-phase-tlm-matrix
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckUvmPhaseTlmMatrix.cmake"
)
set_tests_properties(
  fsim.uvm-phase-tlm-matrix
  PROPERTIES LABELS "fast;uvm;phase;tlm;matrix;cmake"
)

add_test(
  NAME fsim.translation-unit-structure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckTranslationUnitStructure.cmake"
)
add_test(
  NAME fsim.translation-unit-structure-selftest
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckTranslationUnitStructureSelfTest.cmake"
)
set_tests_properties(
  fsim.translation-unit-structure
  fsim.translation-unit-structure-selftest
  PROPERTIES LABELS "fast;structure;cmake;positive;negative"
)

add_test(
  NAME fsim.source-package-manifest
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSourcePackageManifest.cmake"
)
set_tests_properties(
  fsim.source-package-manifest
  PROPERTIES
    LABELS "fast;package;source;manifest;license;notice;sbom;patch;positive;negative;resources;cmake"
)

find_program(FSIM_PERFORMANCE_PYTHON_EXECUTABLE NAMES python3 python)
if(FSIM_PERFORMANCE_PYTHON_EXECUTABLE)
  set(sensitivity_modes interpreter)
  if(FSIM_WITH_LLVM)
    list(APPEND sensitivity_modes v4)
  endif()
  foreach(sensitivity_mode IN LISTS sensitivity_modes)
    set(sensitivity_engine "${sensitivity_mode}")
    set(sensitivity_optimization O2)
    add_test(
      NAME fsim.sensitivity-ranges.${sensitivity_mode}
      COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/scheduling/run_sensitivity.py"
        --fsim "$<TARGET_FILE:fsim>"
        --engine "${sensitivity_engine}"
        --optimization "${sensitivity_optimization}"
        --workspace-parent "${CMAKE_CURRENT_BINARY_DIR}"
    )
    set_tests_properties(fsim.sensitivity-ranges.${sensitivity_mode}
      PROPERTIES LABELS "fast;runtime;scheduling;systemverilog;python"
      TIMEOUT 600)
  endforeach()
  # Generated designs against a model written from the standard (IEEE
  # 1800-2023 6.16, 6.20, 6.24.1, 11.4 to 11.8, 13.4.3, 18.5, 18.7, 27.4, 27.5). The
  # seed fixes the designs; other seeds still find faults that are tracked (a
  # case item narrower than its selector, selects in inline constraints).
  if(FSIM_WITH_LLVM)
    set(oracle_engine v4)
  else()
    set(oracle_engine interpreter)
  endif()
  foreach(oracle_set "systemverilog-class_parameters;12;29"
      "systemverilog-constants;24;5" "systemverilog-constraints;12;1"
      "systemverilog-delays;24;1" "systemverilog-nets;12;1"
      "systemverilog-operands;24;5" "systemverilog-strings;24;1"
      "vhdl-waveforms;24;1")
    list(GET oracle_set 0 oracle_name)
    string(REPLACE "-" "_" oracle_script "check_${oracle_name}.py")
    string(REGEX REPLACE "-.*" "" oracle_language "${oracle_name}")
    list(GET oracle_set 1 oracle_count)
    list(GET oracle_set 2 oracle_seed)
    add_test(
      NAME fsim.oracle.${oracle_name}
      COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/oracle/${oracle_script}"
        --fsim "$<TARGET_FILE:fsim>"
        --engine "${oracle_engine}"
        --work "${CMAKE_CURRENT_BINARY_DIR}/oracle-${oracle_name}"
        --count ${oracle_count} --seed ${oracle_seed} --jobs 4
    )
    set_tests_properties(fsim.oracle.${oracle_name}
      PROPERTIES LABELS "fast;elaboration;${oracle_language};python"
      PROCESSORS 4
      TIMEOUT 600)
  endforeach()
  # The persisted lowered-body cache (REPLAN R8): a second elaboration
  # replays every group the first lowered, to the same design.
  add_test(
    NAME fsim.lowered-body-cache
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/tests/fixtures/lowered_body_cache/run_cache.py"
      --fsim "$<TARGET_FILE:fsim>"
      --workspace-parent "${CMAKE_CURRENT_BINARY_DIR}/lowered-body-cache"
  )
  set_tests_properties(fsim.lowered-body-cache
    PROPERTIES LABELS "fast;elaboration;vhdl;systemverilog;python"
    TIMEOUT 600)
  add_test(
    NAME fsim.performance-campaign-parser
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/scripts/test_perf_campaign.py"
  )
  add_test(
    NAME fsim.performance-pair-campaign
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/scripts/test_perf_pair_campaign.py"
  )
  add_test(
    NAME fsim.performance-campaign-profiler
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/scripts/test_perf_campaign_profile.py"
  )
  set_tests_properties(
    fsim.performance-campaign-parser
    fsim.performance-pair-campaign
    fsim.performance-campaign-profiler
    PROPERTIES LABELS "fast;performance;python"
  )
  # The table of STD.STANDARD declarations (VHPI and the overload resolution)
  # is generated; the checked-in copy must be what the script writes.
  add_test(
    NAME fsim.vhdl-standard-catalog
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/gen_vhdl_standard_catalog.py" --check
      "${PROJECT_SOURCE_DIR}/include/fsim/semantic/vhdl_standard_catalog.inc"
  )
  set_tests_properties(
    fsim.vhdl-standard-catalog
    PROPERTIES LABELS "fast;structure;vhpi;python;positive;negative"
  )
  # The IEEE package sources of the older standards, derived from the 1076-2019
  # sources by deleting later declarations (scripts/derive_ieee_packages.py):
  # byte reproduction and the subsequence rule, analysis by fsim under each
  # standard, and the names against fsim's projected packages.
  add_test(
    NAME fsim.ieee-derived-sources
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_ieee_derived_sources.py" sources
      "${PROJECT_SOURCE_DIR}/third_party/ieee-1076-2019"
      "${PROJECT_SOURCE_DIR}/scripts/vhdl_ieee_removals.tsv"
      "${PROJECT_SOURCE_DIR}/scripts/vhdl_ieee_rewrites.tsv"
      "${PROJECT_SOURCE_DIR}/third_party/ieee-derived"
  )
  add_test(
    NAME fsim.ieee-derived-analysis
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_ieee_derived_sources.py" analysis
      "$<TARGET_FILE:fsim>"
      "${PROJECT_SOURCE_DIR}/scripts/vhdl_ieee_analysis_findings.tsv"
      "${PROJECT_SOURCE_DIR}/third_party/ieee-derived"
      "${PROJECT_BINARY_DIR}/tests/ieee-derived-analysis"
  )
  add_test(
    NAME fsim.ieee-name-agreement
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_NAMES_TOOL=$<TARGET_FILE:fsim_vhdl_ieee_projection_names_tool>"
      "-DFSIM_PYTHON=${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}"
      "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
      "-DFSIM_WORK_DIR=${PROJECT_BINARY_DIR}/tests/ieee-name-agreement"
      -P "${PROJECT_SOURCE_DIR}/cmake/RunIeeeNameAgreement.cmake"
  )
  set_tests_properties(
    fsim.ieee-derived-sources
    fsim.ieee-derived-analysis
    fsim.ieee-name-agreement
    PROPERTIES LABELS "fast;vhdl;ieee;python;positive;negative"
  )
  # #128: every run-state member of the scheduler, interpreter, reference
  # process, static kernel, simulation and foreign hosts has a save/restart
  # class in docs/run-state-classification.tsv.
  add_test(
    NAME fsim.run-state-classification
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_run_state_classification.py"
      "${PROJECT_SOURCE_DIR}"
  )
  set_tests_properties(
    fsim.run-state-classification
    PROPERTIES LABELS "fast;structure;save-restart;python;positive;negative"
  )
  # Gate BD: the native VHDL packages (STD.TEXTIO, STD.ENV, IEEE.STD_LOGIC_1164,
  # NUMERIC_*, MATH_REAL) are identified by native identity; the per-file
  # counts of the remaining spelling sites only go down.
  add_test(
    NAME fsim.vhdl-native-spelling-ratchet
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_vhdl_native_spellings.py"
      --root "${PROJECT_SOURCE_DIR}"
  )
  set_tests_properties(
    fsim.vhdl-native-spelling-ratchet
    PROPERTIES LABELS "fast;structure;vhdl;python;positive"
  )
  add_test(
    NAME fsim.vhdl-native-spelling-ratchet-self-test
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_vhdl_native_spellings.py"
      --self-test
  )
  set_tests_properties(
    fsim.vhdl-native-spelling-ratchet-self-test
    PROPERTIES LABELS "fast;structure;vhdl;python;positive"
  )
  # Gate BE H6: elaboration decides names from stored records, not by
  # splitting or comparing name text; the per-file counts of the text
  # matching sites left (verify oracles, output, backlog) only go down.
  add_test(
    NAME fsim.elaboration-text-matching-ratchet
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_elaboration_text_matching.py"
      --root "${PROJECT_SOURCE_DIR}"
  )
  set_tests_properties(
    fsim.elaboration-text-matching-ratchet
    PROPERTIES LABELS "fast;structure;python;positive"
  )
  add_test(
    NAME fsim.elaboration-text-matching-ratchet-self-test
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_elaboration_text_matching.py"
      --self-test
  )
  set_tests_properties(
    fsim.elaboration-text-matching-ratchet-self-test
    PROPERTIES LABELS "fast;structure;python;positive"
  )
  # Owner rule 2026-12-20 (CLAUDE.md): source files stay reviewable; a file
  # over 5,000 lines never grows and the Lowerer gains no members.
  add_test(
    NAME fsim.source-file-size-ratchet
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_source_file_sizes.py"
      --root "${PROJECT_SOURCE_DIR}"
  )
  set_tests_properties(
    fsim.source-file-size-ratchet
    PROPERTIES LABELS "fast;structure;python;positive"
  )
  add_test(
    NAME fsim.source-file-size-ratchet-self-test
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_source_file_sizes.py"
      --self-test
  )
  set_tests_properties(
    fsim.source-file-size-ratchet-self-test
    PROPERTIES LABELS "fast;structure;python;positive"
  )
  # Owner rule 2026-12-20 (CLAUDE.md): at most 1,000 VHDL/SystemVerilog
  # test files; the count only goes down while the tests are consolidated.
  add_test(
    NAME fsim.test-corpus-size-ratchet
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_test_corpus_size.py"
      --root "${PROJECT_SOURCE_DIR}"
  )
  set_tests_properties(
    fsim.test-corpus-size-ratchet
    PROPERTIES LABELS "fast;structure;python;positive"
  )
  add_test(
    NAME fsim.test-corpus-size-ratchet-self-test
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_test_corpus_size.py"
      --self-test
  )
  set_tests_properties(
    fsim.test-corpus-size-ratchet-self-test
    PROPERTIES LABELS "fast;structure;python;positive"
  )
  # Owner rule 2026-12-20 (CLAUDE.md, one source of truth): the per-file
  # counts of a fact's deciders (function definitions, raw rule reads, cited
  # clauses) only go down until each fact has its single owner.
  add_test(
    NAME fsim.single-decider-ratchet
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_single_deciders.py"
      --root "${PROJECT_SOURCE_DIR}"
  )
  set_tests_properties(
    fsim.single-decider-ratchet
    PROPERTIES LABELS "fast;structure;python;positive"
  )
  add_test(
    NAME fsim.single-decider-ratchet-self-test
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_single_deciders.py"
      --self-test
  )
  set_tests_properties(
    fsim.single-decider-ratchet-self-test
    PROPERTIES LABELS "fast;structure;python;positive"
  )
  # Gate BD2 E7: what a VHDL operator does is decided from its stored
  # identity (Expression::operator_symbol) and typing's result
  # (applied_operator); the per-file counts of operator spelling compares
  # only go down.
  add_test(
    NAME fsim.vhdl-operator-spelling-ratchet
    COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" -I
      "${PROJECT_SOURCE_DIR}/scripts/check_vhdl_operator_spellings.py"
      --root "${PROJECT_SOURCE_DIR}"
  )
  set_tests_properties(
    fsim.vhdl-operator-spelling-ratchet
    PROPERTIES LABELS "fast;structure;vhdl;python;positive"
  )
endif()

# cocotb smoke tests (docs/cocotb.md), registered when FSIM_COCOTB_PYTHON is
# a Python environment with cocotb installed; each runs a case through
# Makefile.fsim and through get_runner("fsim").
set(FSIM_COCOTB_PYTHON "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}" CACHE FILEPATH
  "Python interpreter whose environment has cocotb, for the cocotb smoke tests")
find_program(FSIM_COCOTB_MAKE NAMES make gmake)
if(FSIM_PERFORMANCE_PYTHON_EXECUTABLE AND FSIM_COCOTB_PYTHON AND FSIM_COCOTB_MAKE)
  execute_process(
    COMMAND "${FSIM_COCOTB_PYTHON}" -c "import cocotb, cocotb_tools.runner"
    RESULT_VARIABLE fsim_cocotb_probe
    OUTPUT_QUIET ERROR_QUIET
  )
  if(fsim_cocotb_probe EQUAL 0)
    foreach(cocotb_case IN ITEMS dff counter mixed)
      foreach(cocotb_flow IN ITEMS makefile runner)
        add_test(
          NAME fsim.cocotb.${cocotb_case}.${cocotb_flow}
          COMMAND "${FSIM_PERFORMANCE_PYTHON_EXECUTABLE}"
            "${PROJECT_SOURCE_DIR}/tests/fixtures/cocotb/run_cocotb_smoke.py"
            --fsim "$<TARGET_FILE:fsim>"
            --python "${FSIM_COCOTB_PYTHON}"
            --case ${cocotb_case}
            --flow ${cocotb_flow}
            --work "${CMAKE_CURRENT_BINARY_DIR}/cocotb/${cocotb_case}-${cocotb_flow}"
        )
        set_tests_properties(fsim.cocotb.${cocotb_case}.${cocotb_flow}
          PROPERTIES LABELS "cocotb;foreign;vpi;vhpi;python"
          TIMEOUT 600)
      endforeach()
    endforeach()
  endif()
endif()

if(WIN32)
  set(FSIM_BINARY_INSTALL_API_DIR "${CMAKE_INSTALL_BINDIR}")
else()
  set(FSIM_BINARY_INSTALL_API_DIR "${CMAKE_INSTALL_LIBDIR}")
endif()
add_test(
  NAME fsim.binary-install-ownership
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/binary-install-ownership"
    "-DFSIM_CONFIG=$<CONFIG>"
    "-DFSIM_BINDIR=${CMAKE_INSTALL_BINDIR}"
    "-DFSIM_LIBDIR=${CMAKE_INSTALL_LIBDIR}"
    "-DFSIM_INCLUDEDIR=${CMAKE_INSTALL_INCLUDEDIR}"
    "-DFSIM_DOCDIR=${CMAKE_INSTALL_DOCDIR}"
    "-DFSIM_DATADIR=${CMAKE_INSTALL_DATADIR}"
    "-DFSIM_WITH_TCL=${FSIM_WITH_TCL}"
    "-DFSIM_EXECUTABLE_NAME=$<TARGET_FILE_NAME:fsim>"
    "-DFSIM_API_LIBRARY_NAME=$<TARGET_FILE_NAME:fsim_api>"
    "-DFSIM_TF_LIBRARY_NAME=$<TARGET_FILE_NAME:fsim_tf>"
    "-DFSIM_API_LIBRARY_DIR=${FSIM_BINARY_INSTALL_API_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckBinaryInstallOwnership.cmake"
)
set_tests_properties(
  fsim.binary-install-ownership
  PROPERTIES
    LABELS "install;uninstall;package;manifest;cmake;pkgconfig;examples;license;notice;sbom;positive;negative;resources"
    TIMEOUT 1200
)

add_test(
  NAME fsim.installed-pkg-config-consumer
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/installed-pkg-config-consumer"
    "-DFSIM_CONFIG=$<CONFIG>"
    "-DFSIM_BINDIR=${CMAKE_INSTALL_BINDIR}"
    "-DFSIM_LIBDIR=${CMAKE_INSTALL_LIBDIR}"
    "-DFSIM_C_COMPILER=${CMAKE_C_COMPILER}"
    "-DFSIM_C_FLAGS=${CMAKE_C_FLAGS}"
    "-DFSIM_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}"
    "-DFSIM_EXECUTABLE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
    "-DFSIM_HOST_WINDOWS=${WIN32}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckInstalledPkgConfigConsumer.cmake"
)
set_tests_properties(
  fsim.installed-pkg-config-consumer
  PROPERTIES
    LABELS "install;package;pkgconfig;api;c;consumer;offline;relocation;positive;resources"
    TIMEOUT 1200
)

add_test(
  NAME fsim.deterministic-packaging
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/deterministic-packaging"
    "-DFSIM_CONFIG=$<CONFIG>"
    "-DFSIM_PLATFORM=${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}"
    "-DFSIM_COMPILER=${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
    "-DFSIM_BOOST_FETCHED_SOURCE_DIR=${FSIM_BOOST_FETCHED_SOURCE_DIR}"
    -DFSIM_PACKAGE_FIXTURE_MODE=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckDeterministicPackaging.cmake"
)
set_tests_properties(
  fsim.deterministic-packaging
  PROPERTIES
    LABELS "package;source;binary;debug;archive;reproducibility;manifest;install;license;notice;sbom;positive;negative;resources"
    TIMEOUT 7200
)

add_test(
  NAME fsim.linux-package-definitions
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckLinuxPackageDefinitions.cmake"
)
set_tests_properties(
  fsim.linux-package-definitions
  PROPERTIES
    LABELS "fast;package;linux;gcc;clang;llvm;debug;manifest;positive;negative;resources;cmake"
)

add_test(
  NAME fsim.windows-package-definitions
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckWindowsPackageDefinitions.cmake"
)
set_tests_properties(
  fsim.windows-package-definitions
  PROPERTIES
    LABELS "fast;package;windows;llvm;mingw;debug;manifest;warnings;portability;positive;negative;resources;cmake"
)

add_test(
  NAME fsim.offline-producer-consumer-closure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/offline-producer-consumer-closure"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunOfflineProducerConsumerClosure.cmake"
)
set_tests_properties(
  fsim.offline-producer-consumer-closure
  PROPERTIES
    LABELS "closure;install;package;offline;producer;consumer;artifact;library;systemc;scv;pkgconfig;deduplication"
    TIMEOUT 7200
)

add_test(
  NAME fsim.clean-machine-install-closure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/clean-machine-install-closure"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunCleanMachineInstallClosure.cmake"
)
set_tests_properties(
  fsim.clean-machine-install-closure
  PROPERTIES
    LABELS "closure;install;package;examples;clean-machine;debug;artifact;library;relocation;debugger;vcd;fst;uninstall;deduplication"
    TIMEOUT 7200
)

add_test(
  NAME fsim.compatibility-smoke-closure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/compatibility-smoke-closure"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunCompatibilitySmokeClosure.cmake"
)
set_tests_properties(
  fsim.compatibility-smoke-closure
  PROPERTIES
    LABELS "closure;debug;systemc;tlm;scv;dpi;vpi;vhpi;offline;compiler;cache;abi;producer;transactions;containment;deduplication"
    TIMEOUT 7200
)

add_test(
  NAME fsim.ieee-package-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckIeeePackageInventory.cmake"
)
add_test(
  NAME fsim.vhdl-psl-gap-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVhdlPslGapInventory.cmake"
)
add_test(
  NAME fsim.vhdl-standard-mode-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVhdlStandardModeInventory.cmake"
)
add_test(
  NAME fsim.vhdl-2019-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVhdl2019Inventory.cmake"
)
set_tests_properties(
  fsim.vhdl-2019-inventory
  PROPERTIES
    LABELS "vhdl;vhdl2019;inventory;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.systemverilog-2023-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSystemVerilog2023Inventory.cmake"
)
set_tests_properties(
  fsim.systemverilog-2023-inventory
  PROPERTIES
    LABELS "systemverilog;systemverilog2023;inventory;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.verilog-systemverilog-standard-mode-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVerilogSystemVerilogStandardModeInventory.cmake"
)
add_test(
  NAME fsim.code-coverage-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCodeCoverageInventory.cmake"
)
set_tests_properties(
  fsim.code-coverage-inventory
  PROPERTIES
    LABELS "coverage;inventory;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.code-coverage-metrics-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCodeCoverageMetricsInventory.cmake"
)
set_tests_properties(
  fsim.code-coverage-metrics-inventory
  PROPERTIES
    LABELS "coverage;condition;expression;toggle;fsm;inventory;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.legacy-tf-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckLegacyTfInventory.cmake"
)
set_tests_properties(
  fsim.legacy-tf-inventory
  PROPERTIES
    LABELS "tf;pli;ieee1364;inventory;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.legacy-acc-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckLegacyAccInventory.cmake"
)
set_tests_properties(
  fsim.legacy-acc-inventory
  PROPERTIES
    LABELS "acc;pli;ieee1364;inventory;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.v3-release-integration-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentReleaseIntegrationInventory.cmake"
)
set_tests_properties(
  fsim.v3-release-integration-inventory
  PROPERTIES
    LABELS
      "v3;release;integration;coverage;pli;tf;acc;vhdl2019;systemverilog2023;inventory;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.v3-schema-freeze
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentSchemaFreeze.cmake"
)
set_tests_properties(
  fsim.v3-schema-freeze
  PROPERTIES
    LABELS
      "v3;release;manifest;abi;object;design;checkpoint;cache;schema;inventory;positive;negative;fast"
)
add_test(
  NAME fsim.v3-v2-input-rejection
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentV2InputRejection.cmake"
)
set_tests_properties(
  fsim.v3-v2-input-rejection
  PROPERTIES
    LABELS
      "v3;release;manifest;abi;object;design;checkpoint;cache;plugin;schema;inventory;positive;negative;fast"
)
add_test(
  NAME fsim.v3-retained-profile-qualification
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentRetainedProfiles.cmake"
)
set_tests_properties(
  fsim.v3-retained-profile-qualification
  PROPERTIES
    LABELS
      "v3;release;vhdl;verilog;systemverilog;profile;inventory;artifact;interpreter;llvm;positive;negative;fast"
)
add_test(
  NAME fsim.v3-hosted-toolchains
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentHostedLanes.cmake"
)
set_tests_properties(
  fsim.v3-hosted-toolchains
  PROPERTIES
    LABELS "v3;hosted;ci;warning;warnings-as-errors;platform;toolchain;clang;llvm;llvm-mingw;linux;windows;debug;release;inventory;positive;negative;fast"
)
if(UNIX)
  add_test(
    NAME fsim.v3-installed-archive-required-set
    COMMAND
      "${CMAKE_COMMAND}"
      "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
      "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
      "-DFSIM_FIXTURE_DIR=${PROJECT_BINARY_DIR}/tests/v3-install-audit-fixture"
      -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckV3InstalledArchiveRequiredSet.cmake"
  )
  set_tests_properties(
    fsim.v3-installed-archive-required-set
    PROPERTIES
      LABELS "v3;install;archive;required-set;positive;negative;fast"
  )
endif()
add_test(
  NAME fsim.gate-migration-negative-probes
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_TEST_WORK_DIR=${PROJECT_BINARY_DIR}/tests/gate-migration-negative-probes"
    -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckGateMigrationNegativeProbes.cmake"
)
set_tests_properties(
  fsim.gate-migration-negative-probes
  PROPERTIES
    LABELS "gate-migration;abi;schema;ast-lifetime;fixture;negative;fast"
)
add_test(
  NAME fsim.contract.build-resources
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentBuildResources.cmake"
)
set_tests_properties(
  fsim.contract.build-resources
  PROPERTIES LABELS "contract;resources;build;hosted;ci;fast"
)
set(FSIM_RESOURCE_DOMAINS
  coverage foreign-abi trace language systemc artifact
)
set(FSIM_RESOURCE_TESTS
  fsim.contract.coverage-resources
  fsim.contract.foreign-abi-lifetime
  fsim.contract.trace-resources
  fsim.contract.language-resources
  fsim.contract.systemc-resources
  fsim.contract.artifact-resources
)
list(LENGTH FSIM_RESOURCE_DOMAINS FSIM_RESOURCE_DOMAIN_COUNT)
math(EXPR FSIM_RESOURCE_LAST "${FSIM_RESOURCE_DOMAIN_COUNT} - 1")
foreach(FSIM_RESOURCE_INDEX RANGE 0 ${FSIM_RESOURCE_LAST})
  list(GET FSIM_RESOURCE_DOMAINS ${FSIM_RESOURCE_INDEX} FSIM_RESOURCE_DOMAIN)
  list(GET FSIM_RESOURCE_TESTS ${FSIM_RESOURCE_INDEX} FSIM_RESOURCE_TEST)
  add_test(
    NAME ${FSIM_RESOURCE_TEST}
    COMMAND
      "${CMAKE_COMMAND}"
      "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
      "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
      "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
      "-DFSIM_RESOURCE_DOMAIN=${FSIM_RESOURCE_DOMAIN}"
      -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentResourceDomain.cmake"
  )
  set_tests_properties(
    ${FSIM_RESOURCE_TEST}
    PROPERTIES LABELS "contract;resources;${FSIM_RESOURCE_DOMAIN};positive;negative;fast"
  )
endforeach()
add_test(
  NAME fsim.contract.resource-domain-validator-selftest
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P
    "${PROJECT_SOURCE_DIR}/tests/cmake/CheckCurrentResourceDomainSelfTest.cmake"
)
set_tests_properties(
  fsim.contract.resource-domain-validator-selftest
  PROPERTIES LABELS "contract;resources;cmake;positive;negative;fast"
)
add_test(
  NAME fsim.v3-release-documentation
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV3ReleaseDocumentation.cmake"
)
set_tests_properties(
  fsim.v3-release-documentation
  PROPERTIES
    LABELS "v3;documentation;examples;api;coverage;pli;systemverilog-2023;release;positive;negative;fast"
)
add_test(
  NAME fsim.v3-deterministic-artifacts
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV3DeterministicArtifacts.cmake"
)
set_tests_properties(
  fsim.v3-deterministic-artifacts
  PROPERTIES
    LABELS "v3;release;package;source;binary;archive;reproducibility;manifest;linux;windows;clang;llvm;positive;negative;fast"
)
add_test(
  NAME fsim.v3-supply-chain
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV3SupplyChain.cmake"
)
set_tests_properties(
  fsim.v3-supply-chain
  PROPERTIES
    LABELS "v3;release;package;source;license;notice;sbom;provenance;reference-audit;positive;negative;fast"
)
add_test(
  NAME fsim.required-set-helper-self-test
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_TEST_WORK_DIR=${PROJECT_BINARY_DIR}/required-set-helper-self-test"
    -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckRequiredSetHelpersSelfTest.cmake"
)
set_tests_properties(
  fsim.required-set-helper-self-test
  PROPERTIES LABELS "v3;contract;required-set;positive;negative;fast"
)
add_test(
  NAME fsim.v3-current-obligations
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV3CurrentObligations.cmake"
)
set_tests_properties(
  fsim.v3-current-obligations
  PROPERTIES
    LABELS "v3;contract;required-set;license;package;abi;language;positive;negative;fast"
)
add_test(
  NAME fsim.release-case-ids
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentReleaseCaseIds.cmake"
)
set_tests_properties(
  fsim.release-case-ids
  PROPERTIES LABELS "v3;language;required-set;release;positive;negative;fast"
)
add_test(
  NAME fsim.authored-license-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckAuthoredLicenseInventory.cmake"
)
set_tests_properties(
  fsim.authored-license-inventory
  PROPERTIES LABELS "v3;license;source;package;positive;negative;fast"
)
# Guard: the license check covers every authored top-level file of the
# package (cmake/FsimSourcePackage.cmake); with CLAUDE.md's notice read as
# missing it must stop and name the file.
add_test(
  NAME fsim.authored-license-inventory-guard
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_LICENSE_CORRUPT_PATH=CLAUDE.md"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckAuthoredLicenseInventory.cmake"
)
set_tests_properties(
  fsim.authored-license-inventory-guard
  PROPERTIES
    LABELS "v3;license;source;package;negative;fast"
    PASS_REGULAR_EXPRESSION "lacks an approved SPDX notice: CLAUDE\\.md"
)
add_test(
  NAME fsim.v3-release-record
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV3ReleaseRecord.cmake"
)
set_tests_properties(
  fsim.v3-release-record
  PROPERTIES
    LABELS "v3;release;record;version;tag;package;archive;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.v3-version-identity
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV3VersionIdentity.cmake"
)
set_tests_properties(
  fsim.v3-version-identity
  PROPERTIES
    LABELS "v3;release;version;product;package;archive;hosted;clang;llvm;linux;windows;positive;negative;fast"
)
add_test(
  NAME fsim.fst-release-audit
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckFstReleaseAudit.cmake"
)
set_tests_properties(
  fsim.fst-release-audit
  PROPERTIES
    LABELS "fst;trace;release;audit;inventory;documentation;positive;negative;fast"
    TIMEOUT 900
)
add_test(
  NAME fsim.sdf-application-release-audit
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSdfApplicationReleaseAudit.cmake"
)
set_tests_properties(
  fsim.sdf-application-release-audit
  PROPERTIES
    LABELS "sdf;timing;release;audit;inventory;documentation;positive;negative;fast"
    TIMEOUT 900
)
add_test(
  NAME fsim.sdf-vital-release-audit
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSdfVitalReleaseAudit.cmake"
)
set_tests_properties(
  fsim.sdf-vital-release-audit
  PROPERTIES
    LABELS "sdf;vital;timing;release;audit;inventory;documentation;positive;negative;fast"
    TIMEOUT 900
)
add_test(
  NAME fsim.resource-portability-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckResourcePortabilityContract.cmake"
)
set_tests_properties(
  fsim.resource-portability-contract
  PROPERTIES
    LABELS "resource;portability;abi;coverage;fst;systemc;artifact;inventory;positive;negative;fast"
    TIMEOUT 900
)
add_test(
  NAME fsim.schema-freeze-composition
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSchemaFreezeComposition.cmake"
)
set_tests_properties(
  fsim.schema-freeze-composition
  PROPERTIES
    LABELS "v3;release;abi;object;design;checkpoint;cache;schema;inventory;positive;negative;fast"
)
add_test(
  NAME fsim.v2-input-rejection-ledger
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV3V2InputRejection.cmake"
)
set_tests_properties(
  fsim.v2-input-rejection-ledger
  PROPERTIES
    LABELS "v3;release;manifest;abi;object;design;checkpoint;cache;plugin;schema;inventory;positive;negative;fast"
)
add_test(
  NAME fsim.sdf-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSdfInventory.cmake"
)
add_test(
  NAME fsim.sdf-application-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_INVENTORY_KIND=sdf-application"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentTraceTimingInventory.cmake"
)
add_test(
  NAME fsim.sdf-vital-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_INVENTORY_KIND=sdf-vital"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentTraceTimingInventory.cmake"
)
add_test(
  NAME fsim.fst-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_INVENTORY_KIND=fst"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCurrentTraceTimingInventory.cmake"
)
add_test(
  NAME fsim.systemc-accellera-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSystemCAccelleraInventory.cmake"
)
add_test(
  NAME fsim.scv-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckScvInventory.cmake"
)
add_test(
  NAME fsim.abi-schema-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckAbiSchemaInventory.cmake"
)
set_tests_properties(
  fsim.abi-schema-inventory
  PROPERTIES
    LABELS "abi;schema;artifact;cache;inventory;documentation;positive;negative;fast"
)
add_test(
  NAME fsim.execution-mode-qualification
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckExecutionModeQualification.cmake"
)
set_tests_properties(
  fsim.execution-mode-qualification
  PROPERTIES
    LABELS "qualification;execution;interpreter;llvm;o0;o2;debugger;cache;cold;warm;determinism;positive;negative;fast"
)
add_test(
  NAME fsim.composition-qualification
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCompositionQualification.cmake"
)
set_tests_properties(
  fsim.composition-qualification
  PROPERTIES
    LABELS "qualification;composition;mixed-language;multiple-root;project;non-project;artifact;source-hidden;relocation;identity;positive;negative;fast"
)
add_test(
  NAME fsim.observability-qualification
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckObservabilityQualification.cmake"
)
set_tests_properties(
  fsim.observability-qualification
  PROPERTIES
    LABELS "qualification;observability;debugger;callback;vcd;fst;systemc;scv;transaction;correlation;ordering;invalidation;positive;negative;fast"
)
add_test(
  NAME fsim.api.contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCoreApiContract.cmake"
)
set_tests_properties(
  fsim.api.contract
  PROPERTIES
    LABELS "api;abi;c;cxx;inventory;installed;positive;negative;fast"
)
add_test(
  NAME fsim.systemc.abi-freeze
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSystemCAbiFreeze.cmake"
)
set_tests_properties(
  fsim.systemc.abi-freeze
  PROPERTIES
    LABELS "systemc;tlm;scv;abi;protocol;runtime;installed;inventory;positive;negative;fast"
)
add_test(
  NAME fsim.foreign-abi-freeze
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckForeignAbiFreeze.cmake"
)
set_tests_properties(
  fsim.foreign-abi-freeze
  PROPERTIES
    LABELS "dpi;vpi;vhpi;uvm;foreign;abi;c;cxx;runtime;inventory;positive;negative;fast"
)
add_test(
  NAME fsim.portable-object-schema-freeze
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckPortableObjectFreeze.cmake"
)
set_tests_properties(
  fsim.portable-object-schema-freeze
  PROPERTIES
    LABELS "artifact;object;schema;portable;hir;source;corruption;positive;negative;fast"
)
add_test(
  NAME fsim.design-library-schema-freeze
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckDesignLibraryFreeze.cmake"
)
set_tests_properties(
  fsim.design-library-schema-freeze
  PROPERTIES
    LABELS "artifact;design;library;schema;native;source;corruption;positive;negative;fast"
)
add_test(
  NAME fsim.incremental-native-cache-freeze
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckIncrementalNativeFreeze.cmake"
)
set_tests_properties(
  fsim.incremental-native-cache-freeze
  PROPERTIES
    LABELS "systemc;scv;compiler;native;cache;schema;corruption;positive;negative;fast"
)
add_test(
  NAME fsim.native-producer-policy
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckNativeProducerPolicy.cmake"
)
set_tests_properties(
  fsim.native-producer-policy
  PROPERTIES
    LABELS "systemc;scv;dpi;vpi;vhpi;uvm;llvm;native;cache;abi;positive;negative;fast"
)
add_test(
  NAME fsim.schema-producer-diagnostics
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSchemaProducerDiagnostics.cmake"
)
set_tests_properties(
  fsim.schema-producer-diagnostics
  PROPERTIES
    LABELS "project;artifact;object;design;library;systemc;uvm;checkpoint;native;diagnostics;regeneration;negative;fast"
)
add_test(
  NAME fsim.source-hidden-relocation-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSourceHiddenRelocation.cmake"
)
set_tests_properties(
  fsim.source-hidden-relocation-contract
  PROPERTIES
    LABELS "artifact;install;library;object;design;trace;checkpoint;systemc;relocation;source-hidden;read-only;positive;negative;fast"
)
add_test(
  NAME fsim.non-project-restartability-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckNonProjectRestartability.cmake"
)
set_tests_properties(
  fsim.non-project-restartability-contract
  PROPERTIES
    LABELS "application;artifact;object;design;library;systemc;trace;checkpoint;replay;cache;source-hidden;restartability;positive;fast"
)
add_test(
  NAME fsim.mixed-toolchain-install-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckMixedToolchainInstall.cmake"
)
set_tests_properties(
  fsim.mixed-toolchain-install-contract
  PROPERTIES
    LABELS "artifact;install;library;systemc;scv;llvm;compiler;toolchain;windows;cache;native;portable;positive;negative;fast"
)
add_test(
  NAME fsim.cache-corruption-isolation-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCacheCorruptionIsolation.cmake"
)
set_tests_properties(
  fsim.cache-corruption-isolation-contract
  PROPERTIES
    LABELS "cache;corruption;isolation;llvm;systemc;windows;concurrency;native;positive;negative;fast"
)
add_test(
  NAME fsim.abi-schema-reference
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckAbiSchemaReference.cmake"
)
set_tests_properties(
  fsim.abi-schema-reference
  PROPERTIES
    LABELS "abi;schema;documentation;artifact;install;native;portable;regeneration;positive;negative;fast"
)
add_test(
  NAME fsim.abi-schema-evidence-matrix
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckAbiSchemaEvidenceMatrix.cmake"
)
set_tests_properties(
  fsim.abi-schema-evidence-matrix
  PROPERTIES
    LABELS "abi;schema;evidence;artifact;cache;deduplication;platform;positive;negative;fast"
)
add_test(
  NAME fsim.nested-portable-schema-freeze
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckNestedPortableFreeze.cmake"
)
set_tests_properties(
  fsim.nested-portable-schema-freeze
  PROPERTIES
    LABELS "artifact;sdf;trace;transaction;coverage;assertion;uvm;checkpoint;scv;schema;resources;positive;negative;fast"
)
add_test(
  NAME fsim.public-headers-no-boost
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckPublicHeadersNoBoost.cmake"
)
set_tests_properties(
  fsim.public-headers-no-boost
  PROPERTIES LABELS "schema;resources;fast"
)
add_test(
  NAME fsim.portable-stale-schema-policy
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckPortableStaleSchemaPolicy.cmake"
)
set_tests_properties(
  fsim.portable-stale-schema-policy
  PROPERTIES
    LABELS "artifact;object;design;library;portable;schema;downgrade;atomic;positive;negative;fast"
)
add_test(
  NAME fsim.scv-portability-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckScvPortabilityContract.cmake"
)
add_test(
  NAME fsim.scv-closure-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/tests/scv/scv_closure_test.cmake"
)
set_tests_properties(
  fsim.scv-closure-contract
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;closure;documentation;inventory;resources;positive;negative;fast"
)
add_test(
  NAME fsim.systemc-accellera-portability-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSystemCAccelleraPortabilityContract.cmake"
)
add_test(
  NAME fsim.systemc-upstream-provenance
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    -P "${PROJECT_SOURCE_DIR}/tests/systemc/systemc_upstream_provenance_test.cmake"
)
add_test(
  NAME fsim.scv-upstream-provenance
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    -P "${PROJECT_SOURCE_DIR}/tests/scv/scv_upstream_provenance_test.cmake"
)
add_test(
  NAME fsim.scv-patch-governance
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    -P "${PROJECT_SOURCE_DIR}/tests/scv/scv_patch_governance_test.cmake"
)
if(WIN32)
  set(FSIM_INSTALLED_SCV_RUNTIME_DIR "${CMAKE_INSTALL_BINDIR}")
else()
  set(FSIM_INSTALLED_SCV_RUNTIME_DIR "${CMAKE_INSTALL_LIBDIR}")
endif()
add_test(
  NAME fsim.scv.installed_consumer
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CONFIG=$<CONFIG>"
    "-DFSIM_BINDIR=${CMAKE_INSTALL_BINDIR}"
    "-DFSIM_LIBDIR=${CMAKE_INSTALL_LIBDIR}"
    "-DFSIM_INCLUDEDIR=${CMAKE_INSTALL_INCLUDEDIR}"
    "-DFSIM_SCV_LIBRARY_NAME=$<TARGET_FILE_NAME:scv>"
    "-DFSIM_SCV_RUNTIME_DIR=${FSIM_INSTALLED_SCV_RUNTIME_DIR}"
    "-DFSIM_SYSTEMC_LIBRARY_NAME=$<TARGET_FILE_NAME:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>"
    "-DFSIM_SYSTEMC_RUNTIME_DIR=${FSIM_INSTALLED_SCV_RUNTIME_DIR}"
    "-DFSIM_CMAKE_GENERATOR=${CMAKE_GENERATOR}"
    "-DFSIM_CMAKE_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
    "-DFSIM_CMAKE_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
    "-DFSIM_CMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
    "-DFSIM_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
    "-DFSIM_CXX_FLAGS=${CMAKE_CXX_FLAGS}"
    "-DFSIM_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}"
    "-DFSIM_MSVC_RUNTIME_LIBRARY=${CMAKE_MSVC_RUNTIME_LIBRARY}"
    -P "${PROJECT_SOURCE_DIR}/tests/scv/scv_installed_consumer_test.cmake"
)
add_test(
  NAME fsim.systemc.accellera_closure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/systemc-accellera-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunAccelleraSystemCClosure.cmake"
)
set_tests_properties(
  fsim.systemc.accellera_closure
  PROPERTIES
    LABELS "systemc;accellera;tlm;closure;recursive-closure;retained-log;linux;windows"
    TIMEOUT 7200
)
add_test(
  NAME fsim.scv.closure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/scv-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunScvClosure.cmake"
)
set_tests_properties(
  fsim.scv.closure
  PROPERTIES
    LABELS "scv;systemc;tlm;closure;recursive-closure;retained-log;linux;windows"
    TIMEOUT 7200
)
add_test(
  NAME fsim.application-regression-dedup-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckApplicationTestDeduplication.cmake"
)
add_test(
  NAME fsim.sdf-closure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/sdf-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunSdfClosure.cmake"
)
set_tests_properties(
  fsim.sdf-closure
  PROPERTIES
    LABELS "sdf;closure;recursive-closure;negative;resources;artifact;cache;interpreter;llvm"
    TIMEOUT 1200
)
add_test(
  NAME fsim.sdf-application-closure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/sdf-application-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunSdfApplicationClosure.cmake"
)
set_tests_properties(
  fsim.sdf-application-closure
  PROPERTIES
    LABELS "sdf;application;closure;recursive-closure;corpus;negative;resources;artifact;cache;interpreter;llvm;linux;windows"
    TIMEOUT 1200
)
add_test(
  NAME fsim.sdf-vital-closure
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/sdf-vital-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunSdfVitalClosure.cmake"
)
set_tests_properties(
  fsim.sdf-vital-closure
  PROPERTIES
    LABELS "sdf;vhdl;vital;mixed-language;closure;recursive-closure;corpus;revision;positive;negative;ambiguity;mismatch;unsupported;overflow;resources;multiple-root;artifact;interpreter;llvm;linux;windows;retained-log"
    TIMEOUT 1200
)
add_test(
  NAME fsim.vhdl-standard-mode-closure-matrix
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/vhdl-standard-mode-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunVhdlStandardModeClosureMatrix.cmake"
)
add_test(
  NAME fsim.verilog-systemverilog-standard-mode-closure-matrix
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/verilog-systemverilog-standard-mode-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunVerilogSystemVerilogStandardModeClosureMatrix.cmake"
)
add_test(
  NAME fsim.verilog-gap-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVerilogGapInventory.cmake"
)
add_test(
  NAME fsim.systemverilog-gap-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSystemVerilogGapInventory.cmake"
)
add_test(
  NAME fsim.systemverilog-closure-audit
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSystemVerilogClosureAudit.cmake"
)
add_test(
  NAME fsim.systemverilog-closure-matrix
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/systemverilog-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunSystemVerilogClosureMatrix.cmake"
)
add_test(
  NAME fsim.verilog-closure-audit
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVerilogClosureAudit.cmake"
)
add_test(
  NAME fsim.verilog-documentation
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVerilogDocumentation.cmake"
)
add_test(
  NAME fsim.verilog-closure-matrix
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    "-DFSIM_BINARY_DIR=${CMAKE_BINARY_DIR}"
    "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/verilog-closure-evidence"
    -DFSIM_DEDUPLICATED_CTEST=ON
    -P "${PROJECT_SOURCE_DIR}/cmake/RunVerilogClosureMatrix.cmake"
)
add_test(
  NAME fsim.vhdl-psl-closure-audit
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVhdlPslClosureAudit.cmake"
)
add_test(
  NAME fsim.vhdl-psl-documentation
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckVhdlPslDocumentation.cmake"
)
add_test(
  NAME fsim.uvm-source-harness
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckUvmSourceHarness.cmake"
)
add_test(
  NAME fsim.uvm-platform-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckUvmPlatformContract.cmake"
)
add_test(
  NAME fsim.uvm-conformance-inventory
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckUvmConformanceInventory.cmake"
)
add_test(
  NAME fsim.uvm-closure-audit
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckUvmClosureAudit.cmake"
)
add_test(
  NAME fsim.uvm-documentation
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckUvmDocumentation.cmake"
)
add_test(
  NAME fsim.conformance-corpus
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV1ConformanceCorpus.cmake"
)
add_test(
  NAME fsim.portability-corpus
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckV1PortabilityCorpus.cmake"
)
if(WIN32)
  set(FSIM_INSTALLED_API_LIBRARY_DIR "${CMAKE_INSTALL_BINDIR}")
  set(FSIM_INSTALLED_SYSTEMC_RUNTIME_DIR "${CMAKE_INSTALL_BINDIR}")
else()
  set(FSIM_INSTALLED_API_LIBRARY_DIR "${CMAKE_INSTALL_LIBDIR}")
  set(FSIM_INSTALLED_SYSTEMC_RUNTIME_DIR "${CMAKE_INSTALL_LIBDIR}")
endif()
add_test(
  NAME fsim.installed-public-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/installed-public-contract"
    "-DFSIM_PROJECT_VERSION=${PROJECT_VERSION}"
    "-DFSIM_CONFIG=$<CONFIG>"
    "-DFSIM_BINDIR=${CMAKE_INSTALL_BINDIR}"
    "-DFSIM_LIBDIR=${CMAKE_INSTALL_LIBDIR}"
    "-DFSIM_INCLUDEDIR=${CMAKE_INSTALL_INCLUDEDIR}"
    "-DFSIM_DOCDIR=${CMAKE_INSTALL_DOCDIR}"
    "-DFSIM_EXECUTABLE_NAME=$<TARGET_FILE_NAME:fsim>"
    "-DFSIM_API_LIBRARY_NAME=$<TARGET_FILE_NAME:fsim_api>"
    "-DFSIM_TF_LIBRARY_NAME=$<TARGET_FILE_NAME:fsim_tf>"
    "-DFSIM_SYSTEMC_PLUGIN_EXPORT_LIBRARY_NAME=$<TARGET_FILE_NAME:fsim_systemc_plugin_exports>"
    "-DFSIM_SYSTEMC_ACCELERA_LIBRARY_NAME=$<TARGET_FILE_NAME:fsim_systemc_accellera_runtime>"
    "-DFSIM_SYSTEMC_UPSTREAM_LIBRARY_NAME=$<TARGET_FILE_NAME:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>"
    "-DFSIM_SYSTEMC_RUNTIME_DIR=${FSIM_INSTALLED_SYSTEMC_RUNTIME_DIR}"
    "-DFSIM_SYSTEMC_SOURCE_ROOT=${FSIM_SYSTEMC_OFFICIAL_SOURCE_DIR}"
    "-DFSIM_API_LIBRARY_DIR=${FSIM_INSTALLED_API_LIBRARY_DIR}"
    "-DFSIM_CMAKE_GENERATOR=${CMAKE_GENERATOR}"
    "-DFSIM_CMAKE_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
    "-DFSIM_CMAKE_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
    "-DFSIM_CMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
    "-DFSIM_C_COMPILER=${CMAKE_C_COMPILER}"
    "-DFSIM_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
    "-DFSIM_C_FLAGS=${CMAKE_C_FLAGS}"
    "-DFSIM_CXX_FLAGS=${CMAKE_CXX_FLAGS}"
    "-DFSIM_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}"
    "-DFSIM_MSVC_RUNTIME_LIBRARY=${CMAKE_MSVC_RUNTIME_LIBRARY}"
    "-DFSIM_WITH_TCL=${FSIM_WITH_TCL}"
    "-DFSIM_PYTHON_EXECUTABLE=${FSIM_PYTHON_EXECUTABLE}"
    "-DFSIM_NM=${CMAKE_NM}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckInstalledPublicContract.cmake"
)
add_test(
  NAME fsim.msvc-debug-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckMsvcDebugContract.cmake"
)
add_test(
  NAME fsim.msvc-release-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckMsvcReleaseContract.cmake"
)
add_test(
  NAME fsim.windows-llvm-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckWindowsLlvmContract.cmake"
)
add_test(
  NAME fsim.systemc-portability-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSystemCPortabilityContract.cmake"
)
add_test(
  NAME fsim.tool-portability-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckToolPortabilityContract.cmake"
)
add_test(
  NAME fsim.fst-portability-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckFstPortabilityContract.cmake"
)
set_tests_properties(
  fsim.vhdl-psl-gap-inventory
  PROPERTIES LABELS "fast;vhdl;psl;conformance;inventory;positive;negative;resources;cmake"
)
set_tests_properties(
  fsim.vhdl-standard-mode-inventory
  PROPERTIES LABELS "fast;vhdl;conformance;inventory;corpus;positive;negative;semantic;execution;diagnostics;width;packages;provenance;resources;cmake"
)
set_tests_properties(
  fsim.verilog-systemverilog-standard-mode-inventory
  PROPERTIES LABELS "fast;verilog;systemverilog;conformance;inventory;corpus;closure;positive;negative;semantic;execution;diagnostics;width;artifact;cache;mixed;provenance;resources;cmake"
)
set_tests_properties(
  fsim.sdf-inventory
  PROPERTIES LABELS "fast;sdf;conformance;inventory;positive;negative;revision;coordinates;artifact;roundtrip;diagnostics;resources;cmake"
)
set_tests_properties(
  fsim.sdf-application-inventory
  PROPERTIES LABELS "fast;sdf;verilog;systemverilog;timing;inventory;positive;negative;interpreter;llvm;phase;artifact;diagnostics;resources;cmake"
)
set_tests_properties(
  fsim.sdf-vital-inventory
  PROPERTIES LABELS "fast;sdf;vhdl;vital;mixed-language;timing;inventory;positive;negative;interpreter;llvm;phase;artifact;diagnostics;resources;cmake"
)
set_tests_properties(
  fsim.fst-inventory
  PROPERTIES LABELS "fast;fst;vcd;trace;inventory;positive;negative;equivalence;phase;artifact;diagnostics;resources;cmake"
)
set_tests_properties(
  fsim.systemc-accellera-inventory
  PROPERTIES LABELS "fast;systemc;accellera;tlm;backend;inventory;positive;negative;protocol;phase;artifact;diagnostics;resources;cmake"
)
set_tests_properties(
  fsim.scv-inventory
  PROPERTIES LABELS "fast;systemc;scv;tlm;backend;inventory;positive;negative;protocol;phase;artifact;diagnostics;resources;cmake"
)
set_tests_properties(
  fsim.scv-portability-contract
  PROPERTIES LABELS "fast;systemc;scv;compatibility;cache;relocation;positive;negative;phase;artifact;diagnostics;resources;cmake"
)
set_tests_properties(
  fsim.systemc-accellera-portability-contract
  PROPERTIES LABELS "fast;systemc;accellera;compatibility;abi;cache;install;positive;negative;phase;artifact;diagnostics;resources;cmake"
)
set_tests_properties(
  fsim.systemc-upstream-provenance
  PROPERTIES LABELS "fast;systemc;accellera;upstream;provenance;license;sbom;offline;positive;negative;resources;cmake"
)
set_tests_properties(
  fsim.scv-upstream-provenance
  PROPERTIES LABELS "fast;systemc;scv;accellera;upstream;provenance;license;sbom;offline;positive;negative;resources;cmake"
)
set_tests_properties(
  fsim.scv-patch-governance
  PROPERTIES LABELS "fast;systemc;scv;accellera;upstream;compatibility;patch;governance;positive;negative;resources;cmake"
)
set_tests_properties(
  fsim.scv.installed_consumer
  PROPERTIES
    LABELS "systemc;scv;accellera;runtime;shared;install;relocation;positive;negative;artifact;cmake"
    TIMEOUT 1200
)
set_tests_properties(
  fsim.application-regression-dedup-contract
  PROPERTIES LABELS "fast;application;regression;deduplication;cmake"
)
add_test(
  NAME fsim.ctest-command-uniqueness
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCTestCommandUniqueness.cmake"
)
set_tests_properties(
  fsim.ctest-command-uniqueness
  PROPERTIES LABELS "fast;regression;deduplication;ctest;cmake"
)
set_tests_properties(
  fsim.vhdl-standard-mode-closure-matrix
  PROPERTIES
    LABELS "slow;vhdl;closure;recursive-closure;release;positive;negative;llvm;artifact;cache;debug;trace;mixed;packages;provenance;portability;resources"
    RUN_SERIAL TRUE
    TIMEOUT 7200
)
set_tests_properties(
  fsim.verilog-systemverilog-standard-mode-closure-matrix
  PROPERTIES
    LABELS "slow;verilog;systemverilog;closure;recursive-closure;release;positive;negative;llvm;artifact;cache;debug;trace;mixed;provenance;portability;resources"
    RUN_SERIAL TRUE
    TIMEOUT 7200
)
set_tests_properties(
  fsim.verilog-gap-inventory
  PROPERTIES LABELS "fast;verilog;conformance;inventory;positive;negative;width;resources;cmake"
)
set_tests_properties(
  fsim.systemverilog-gap-inventory
  PROPERTIES LABELS "fast;systemverilog;conformance;inventory;positive;negative;width;resources;cmake"
)
set_tests_properties(
  fsim.systemverilog-closure-audit
  PROPERTIES LABELS "fast;systemverilog;closure;release;inventory;width;artifact;cache;debug;trace;mixed;uvm;portability;resources;cmake"
)
set_tests_properties(
  fsim.systemverilog-closure-matrix
  PROPERTIES
    LABELS "slow;systemverilog;closure;recursive-closure;release;positive;negative;llvm;artifact;cache;debug;trace;mixed;uvm;portability;resources"
    RUN_SERIAL TRUE
    TIMEOUT 7200
)
set_tests_properties(
  fsim.verilog-closure-audit
  PROPERTIES LABELS "fast;verilog;closure;release;inventory;width;artifact;cache;debug;trace;mixed;portability;resources;cmake"
)
set_tests_properties(
  fsim.verilog-documentation
  PROPERTIES LABELS "fast;verilog;documentation;installed;release;width;cmake"
)
set_tests_properties(
  fsim.verilog-closure-matrix
  PROPERTIES
    LABELS "slow;verilog;closure;recursive-closure;release;positive;negative;llvm;artifact;cache;debug;trace;mixed;portability;resources"
    RUN_SERIAL TRUE
    TIMEOUT 7200
)
set_tests_properties(
  fsim.vhdl-psl-closure-audit
  PROPERTIES LABELS "fast;vhdl;psl;closure;release;artifact;cache;debug;trace;portability;resources;cmake"
)
set_tests_properties(
  fsim.vhdl-psl-documentation
  PROPERTIES LABELS "fast;vhdl;psl;documentation;installed;release;cmake"
)
set_tests_properties(
  fsim.uvm-source-harness
  PROPERTIES LABELS "fast;systemverilog;uvm;license;provenance;cmake"
)
set_tests_properties(
  fsim.uvm-platform-contract
  PROPERTIES LABELS "fast;systemverilog;uvm;abi;portability;windows;linux;resources;cmake"
)
set_tests_properties(
  fsim.uvm-conformance-inventory
  PROPERTIES LABELS "fast;systemverilog;uvm;conformance;inventory;positive;negative;cmake"
)
set_tests_properties(
  fsim.uvm-closure-audit
  PROPERTIES LABELS "fast;systemverilog;uvm;release;conformance;diagnostics;source;resources;provenance;cmake"
)
set_tests_properties(
  fsim.uvm-documentation
  PROPERTIES LABELS "fast;systemverilog;uvm;documentation;release;installed;portability;cmake"
)
set_tests_properties(
  fsim.conformance-corpus
  PROPERTIES LABELS "fast;conformance;coverage;provenance;cmake"
)
set_tests_properties(
  fsim.portability-corpus
  PROPERTIES LABELS "fast;portability;windows;linux;matrix;differential;cmake"
)
set_tests_properties(
  fsim.installed-public-contract
  PROPERTIES LABELS "fast;release;install;api;abi;cli;packages;portability;cmake"
)
# CMake writes one build-tree install_manifest.txt for every --install call.
# Keep staged prefixes independent while serializing only that shared manifest.
set_tests_properties(
  fsim.binary-install-ownership
  fsim.installed-pkg-config-consumer
  fsim.deterministic-packaging
  fsim.scv.installed_consumer
  fsim.installed-public-contract
  PROPERTIES RESOURCE_LOCK fsim_install_manifest
)
set_tests_properties(
  fsim.msvc-debug-contract
  PROPERTIES LABELS "fast;portability;windows;msvc;debug;cmake"
)
set_tests_properties(
  fsim.msvc-release-contract
  PROPERTIES LABELS "fast;portability;windows;msvc;release;cmake"
)
set_tests_properties(
  fsim.windows-llvm-contract
  PROPERTIES LABELS "fast;portability;windows;llvm;jit;cache;debugger;cmake"
)
set_tests_properties(
  fsim.systemc-portability-contract
  PROPERTIES LABELS "fast;portability;windows;linux;systemc;abi;compiler;cache;cmake"
)
set_tests_properties(
  fsim.tool-portability-contract
  PROPERTIES LABELS "fast;portability;windows;linux;api;cli;tcl;debugger;vcd;files;cmake"
)
set_tests_properties(
  fsim.fst-portability-contract
  PROPERTIES LABELS "fast;fst;reader;negative;determinism;portability;windows;linux;files;cmake"
)
set_tests_properties(
  fsim.ieee-package-inventory
  PROPERTIES LABELS "fast;vhdl;packages;license;cmake"
)

add_test(
  NAME fsim.tcl.version-selection
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tcl-version-selection"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckTclVersionSelection.cmake"
)
set_tests_properties(
  fsim.tcl.version-selection
  PROPERTIES LABELS "fast;tcl;cmake"
)

add_executable(
  fsim_elaboration_tests
  elaboration/elaborator_test_support.cpp
  elaboration/elaborator_test.cpp
  elaboration/elaborator_specialization_test.cpp
  elaboration/elaborator_specialization_type_test.cpp
  elaboration/elaborator_specify_test.cpp
  elaboration/elaborator_sv_constant_test.cpp
  elaboration/elaborator_sv2023_utility_test.cpp
  elaboration/elaborator_sv_alias_test.cpp
  elaboration/elaborator_sv_string_test.cpp
  elaboration/elaborator_sv_type_parameter_test.cpp
  elaboration/elaborator_sv_hierarchy_test.cpp
  elaboration/elaborator_sv_process_template_test.cpp
  elaboration/elaborator_sv_callable_process_template_test.cpp
  elaboration/elaborator_sv_generated_callable_template_test.cpp
  elaboration/elaborator_vhdl_process_template_test.cpp
  elaboration/elaborator_generate_test.cpp
  elaboration/elaborator_generate_slice_test.cpp
  elaboration/elaborator_defparam_test.cpp
  elaboration/elaborator_mixed_test.cpp
  elaboration/elaborator_library_search_test.cpp
  elaboration/elaborator_udp_test.cpp
  elaboration/elaborator_strength_test.cpp
  elaboration/elaborator_multiple_root_test.cpp
  elaboration/elaborator_mixed_conversion_test.cpp
  elaboration/elaborator_mixed_construction_test.cpp
  elaboration/elaborator_mixed_driver_test.cpp
  elaboration/elaborator_process_test.cpp
  elaboration/elaborator_hir_lowering_test.cpp
  elaboration/elaborator_fork_test.cpp
  elaboration/elaborator_function_test.cpp
  elaboration/elaborator_task_test.cpp
  elaboration/elaborator_case_qualifier_test.cpp
  elaboration/elaborator_case_match_test.cpp
  elaboration/elaborator_expression_test.cpp
  elaboration/elaborator_numeric_test.cpp
  elaboration/elaborator_selection_test.cpp
  elaboration/elaborator_selection_runtime_test.cpp
  elaboration/elaborator_vhdl_dynamic_slice_test.cpp
  elaboration/elaborator_vhdl_composite_test.cpp
  elaboration/elaborator_vhdl_conversion_test.cpp
  elaboration/elaborator_vhdl_aggregate_choice_test.cpp
  elaboration/elaborator_vhdl_attribute_test.cpp
  elaboration/elaborator_vhdl_composite_operation_test.cpp
  elaboration/elaborator_types_test.cpp
  elaboration/elaborator_vhdl_textio_test.cpp
  elaboration/elaborator_type_generic_test.cpp
  elaboration/elaborator_vhdl_function_test.cpp
  elaboration/elaborator_vhdl_overload_test.cpp
  elaboration/elaborator_vhdl_procedure_test.cpp
  elaboration/elaborator_vhdl_wait_test.cpp
  elaboration/elaborator_vhdl_package_test.cpp
  elaboration/elaborator_vhdl_generic_subprogram_test.cpp
  elaboration/elaborator_vhdl_generic_association_test.cpp
  elaboration/elaborator_vhdl_component_test.cpp
  elaboration/elaborator_vhdl_component_closure_test.cpp
  elaboration/elaborator_vhdl_configuration_test.cpp
  elaboration/elaborator_vhdl_matching_test.cpp
  elaboration/elaborator_vhdl_case_test.cpp
  elaboration/elaborator_vhdl_concurrent_test.cpp
  elaboration/elaborator_sv_file_test.cpp
  elaboration/elaborator_sv_container_test.cpp
  elaboration/elaborator_sv_container_mixed_test.cpp
  elaboration/elaborator_sv_container_bridge_test.cpp
  elaboration/elaborator_sv_composite_container_test.cpp
  elaboration/elaborator_sv_aggregate_container_test.cpp
  elaboration/elaborator_sv_slice_call_test.cpp
  elaboration/elaborator_sv_slice_order_test.cpp
  elaboration/elaborator_sv_slice_port_test.cpp
  elaboration/elaborator_sv_interface_test.cpp
  elaboration/elaborator_sv_conformance_test.cpp
)
fsim_configure_test(fsim_elaboration_tests)
target_link_libraries(fsim_elaboration_tests PRIVATE fsim_application)
add_test(NAME fsim.elaboration COMMAND fsim_elaboration_tests)

add_executable(
  fsim_sv_container_elaboration_tests
  elaboration/elaborator_test_support.cpp
  elaboration/elaborator_sv_container_main.cpp
  elaboration/elaborator_sv_container_test.cpp
  elaboration/elaborator_sv_container_mixed_test.cpp
  elaboration/elaborator_sv_container_bridge_test.cpp
  elaboration/elaborator_sv_composite_container_test.cpp
  elaboration/elaborator_sv_aggregate_container_test.cpp
  elaboration/elaborator_sv_slice_call_test.cpp
  elaboration/elaborator_sv_slice_order_test.cpp
  elaboration/elaborator_sv_slice_port_test.cpp
)
fsim_configure_test(fsim_sv_container_elaboration_tests)
target_link_libraries(
  fsim_sv_container_elaboration_tests PRIVATE fsim_application)
add_test(
  NAME fsim.elaboration.sv-container
  COMMAND fsim_sv_container_elaboration_tests)

function(fsim_link_systemc_launcher target)
  target_link_libraries("${target}" PRIVATE SystemC::systemc)
endfunction()

add_executable(
  fsim_systemc_shared_runtime_tests
  systemc/systemc_shared_runtime_test.cpp
)
fsim_configure_test(fsim_systemc_shared_runtime_tests)
target_include_directories(
  fsim_systemc_shared_runtime_tests
  SYSTEM PRIVATE "${FSIM_SYSTEMC_OFFICIAL_SOURCE_DIR}/src"
)
target_compile_definitions(
  fsim_systemc_shared_runtime_tests
  PRIVATE
    "FSIM_EXPECTED_SYSTEMC_RUNTIME_IDENTITY=\"${FSIM_SYSTEMC_RUNTIME_IDENTITY}\""
)
target_link_libraries(
  fsim_systemc_shared_runtime_tests
  PRIVATE fsim_systemc_accellera_runtime
)
fsim_link_systemc_launcher(fsim_systemc_shared_runtime_tests)
fsim_register_simple_test(
  fsim.systemc.shared_runtime
  fsim_systemc_shared_runtime_tests
  "fast;systemc;accellera;runtime;shared;identity;positive;negative"
)

add_executable(
  fsim_scv_shared_runtime_tests
  scv/scv_shared_runtime_test.cpp
)
fsim_configure_test(fsim_scv_shared_runtime_tests)
target_link_libraries(
  fsim_scv_shared_runtime_tests
  PRIVATE SCV::scv
)
fsim_link_systemc_launcher(fsim_scv_shared_runtime_tests)
fsim_register_simple_test(
  fsim.scv.shared_runtime
  fsim_scv_shared_runtime_tests
  "fast;systemc;scv;accellera;runtime;shared;patch;positive"
)

add_executable(
  fsim_scv_compatibility_tests
  scv/scv_compatibility_test.cpp
)
fsim_configure_test(fsim_scv_compatibility_tests)
target_link_libraries(
  fsim_scv_compatibility_tests
  PRIVATE SCV::scv
)
fsim_link_systemc_launcher(fsim_scv_compatibility_tests)
fsim_register_simple_test(
  fsim.scv.compatibility
  fsim_scv_compatibility_tests
  "fast;systemc;scv;compatibility;abi;cache;artifact;positive;negative"
)

add_executable(
  fsim_scv_plugin_compiler_tests
  scv/scv_plugin_compiler_test.cpp
)
fsim_configure_test(fsim_scv_plugin_compiler_tests)
target_compile_definitions(
  fsim_scv_plugin_compiler_tests
  PRIVATE
    "FSIM_TEST_CXX_COMPILER=\"${CMAKE_CXX_COMPILER}\""
    "FSIM_TEST_SCV_LIBRARY_PATH=\"$<TARGET_LINKER_FILE:scv>\""
)
target_link_libraries(
  fsim_scv_plugin_compiler_tests
  PRIVATE fsim_systemc
)
add_test(
  NAME fsim.scv.plugin_compiler
  COMMAND fsim_scv_plugin_compiler_tests
)
set_tests_properties(
  fsim.scv.plugin_compiler
  PROPERTIES
    LABELS "systemc;scv;compiler;plugin;incremental;cache;dependency;shared;positive;negative"
    TIMEOUT 1200
)

add_executable(fsim_scv_artifact_tests scv/scv_artifact_test.cpp)
fsim_configure_test(fsim_scv_artifact_tests)
target_link_libraries(
  fsim_scv_artifact_tests
  PRIVATE fsim_library fsim_systemc
)
add_test(NAME fsim.scv.artifact COMMAND fsim_scv_artifact_tests)
set_tests_properties(
  fsim.scv.artifact
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;artifact;relocation;cache;positive;negative;fast"
)

add_executable(
  fsim_scv_backend_protocol_tests
  scv/scv_backend_protocol_test.cpp
)
fsim_configure_test(fsim_scv_backend_protocol_tests)
target_link_libraries(
  fsim_scv_backend_protocol_tests
  PRIVATE fsim_systemc
)
add_test(
  NAME fsim.scv.backend_protocol
  COMMAND fsim_scv_backend_protocol_tests
)
set_tests_properties(
  fsim.scv.backend_protocol
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;backend;protocol;serialization;resources;positive;negative;fast"
)

add_executable(
  fsim_scv_application_tests
  app/scv_application_test.cpp
)
fsim_configure_test(fsim_scv_application_tests)
target_link_libraries(fsim_scv_application_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.application.scv_protocol
  COMMAND fsim_scv_application_tests
)
set_tests_properties(
  fsim.application.scv_protocol
  PROPERTIES
    TIMEOUT 1200
    LABELS "application;scv;systemc;backend;protocol;ordering;positive;fast"
)

add_executable(
  fsim_scv_randomization_tests
  scv/scv_randomization_test.cpp
)
fsim_configure_test(fsim_scv_randomization_tests)
target_link_libraries(fsim_scv_randomization_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.scv.randomization
  COMMAND fsim_scv_randomization_tests
)
set_tests_properties(
  fsim.scv.randomization
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;randomization;distribution;bag;determinism;replay;resources;positive;negative;fast"
)

add_executable(
  fsim_scv_randomization_application_tests
  app/scv_randomization_application_test.cpp
)
fsim_configure_test(fsim_scv_randomization_application_tests)
target_link_libraries(fsim_scv_randomization_application_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.application.scv_randomization
  COMMAND fsim_scv_randomization_application_tests
)
set_tests_properties(
  fsim.application.scv_randomization
  PROPERTIES
    TIMEOUT 1200
    LABELS "application;scv;systemc;randomization;determinism;ordering;positive;fast"
)

add_executable(
  fsim_scv_smart_ptr_tests
  scv/scv_smart_ptr_test.cpp
)
fsim_configure_test(fsim_scv_smart_ptr_tests)
target_link_libraries(fsim_scv_smart_ptr_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.scv.smart_ptr
  COMMAND fsim_scv_smart_ptr_tests
)
set_tests_properties(
  fsim.scv.smart_ptr
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;smart-pointer;ownership;extension;randomization;teardown;resources;positive;negative;fast"
)

add_executable(
  fsim_scv_constraints_tests
  scv/scv_constraints_test.cpp
)
fsim_configure_test(fsim_scv_constraints_tests)
target_link_libraries(fsim_scv_constraints_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.scv.constraints
  COMMAND fsim_scv_constraints_tests
)
set_tests_properties(
  fsim.scv.constraints
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;constraints;distribution;ordering;transactional;replay;resources;positive;negative;fast"
)

add_executable(
  fsim_scv_extensions_tests
  scv/scv_extensions_test.cpp
)
fsim_configure_test(fsim_scv_extensions_tests)
target_link_libraries(fsim_scv_extensions_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.scv.extensions
  COMMAND fsim_scv_extensions_tests
)
set_tests_properties(
  fsim.scv.extensions
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;introspection;extension;wide-value;unknown;resources;positive;negative;fast"
)

add_executable(
  fsim_scv_introspection_application_tests
  app/scv_introspection_application_test.cpp
)
fsim_configure_test(fsim_scv_introspection_application_tests)
target_link_libraries(fsim_scv_introspection_application_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.application.scv_introspection
  COMMAND fsim_scv_introspection_application_tests
)
set_tests_properties(
  fsim.application.scv_introspection
  PROPERTIES
    TIMEOUT 1200
    LABELS "application;scv;systemc;introspection;extension;wide-value;unknown;positive;fast"
)

add_executable(
  fsim_transaction_record_tests
  runtime/transaction_record_test.cpp
)
fsim_configure_test(fsim_transaction_record_tests)
target_link_libraries(fsim_transaction_record_tests PRIVATE fsim_runtime)
add_test(
  NAME fsim.runtime.transaction_record
  COMMAND fsim_transaction_record_tests
)
set_tests_properties(
  fsim.runtime.transaction_record
  PROPERTIES
    TIMEOUT 1200
    LABELS "runtime;scv;transaction;record;serialization;ordering;resources;positive;negative;fast"
)

add_executable(
  fsim_scv_recording_application_tests
  app/scv_recording_application_test.cpp
)
fsim_configure_test(fsim_scv_recording_application_tests)
target_link_libraries(fsim_scv_recording_application_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.application.scv_recording
  COMMAND fsim_scv_recording_application_tests
)
set_tests_properties(
  fsim.application.scv_recording
  PROPERTIES
    TIMEOUT 1200
    LABELS "application;scv;transaction;record;serialization;ordering;positive;fast"
)

add_executable(
  fsim_scv_recording_tests
  scv/scv_recording_test.cpp
)
fsim_configure_test(fsim_scv_recording_tests)
target_link_libraries(fsim_scv_recording_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.scv.recording
  COMMAND fsim_scv_recording_tests
)
set_tests_properties(
  fsim.scv.recording
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;transaction;recording;callback;relation;resources;positive;negative;fast"
)

add_executable(
  fsim_scv_resource_tests
  scv/scv_resource_test.cpp
)
fsim_configure_test(fsim_scv_resource_tests)
target_link_libraries(fsim_scv_resource_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.scv.resources
  COMMAND fsim_scv_resource_tests
)
set_tests_properties(
  fsim.scv.resources
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;performance;recording;solver;transport;backpressure;failure;recovery;determinism;resources;positive;negative;fast"
)

add_executable(
  fsim_scv_corpus_tests
  scv/scv_corpus_test.cpp
)
fsim_configure_test(fsim_scv_corpus_tests)
target_link_libraries(fsim_scv_corpus_tests PRIVATE fsim_systemc)
add_test(NAME fsim.scv.corpus COMMAND fsim_scv_corpus_tests)
set_tests_properties(
  fsim.scv.corpus
  PROPERTIES
    TIMEOUT 1200
    LABELS "scv;systemc;corpus;randomization;constraints;introspection;recording;tlm;replay;teardown;platform;positive;negative;fast"
)

set(FSIM_SCV_OFFICIAL_EXAMPLE_ROOT
    "${FSIM_SCV_OFFICIAL_SOURCE_DIR}/examples")
set(FSIM_SCV_OFFICIAL_EXAMPLES
  "hello|general/hello/main.cpp"
  "introspection|extensions/introspection1/test.cpp"
  "randomization|randomization/ex_04_simplerand/test.cc"
  "transactions|transactions/overview/main.cpp"
)
foreach(FSIM_SCV_OFFICIAL_EXAMPLE IN LISTS FSIM_SCV_OFFICIAL_EXAMPLES)
  string(REPLACE "|" ";" FSIM_SCV_OFFICIAL_FIELDS
         "${FSIM_SCV_OFFICIAL_EXAMPLE}")
  list(GET FSIM_SCV_OFFICIAL_FIELDS 0 FSIM_SCV_OFFICIAL_NAME)
  list(GET FSIM_SCV_OFFICIAL_FIELDS 1 FSIM_SCV_OFFICIAL_PATH)
  set(FSIM_SCV_OFFICIAL_TARGET
      "fsim_scv_official_${FSIM_SCV_OFFICIAL_NAME}")
  add_executable(
    "${FSIM_SCV_OFFICIAL_TARGET}"
    "${FSIM_SCV_OFFICIAL_EXAMPLE_ROOT}/${FSIM_SCV_OFFICIAL_PATH}"
  )
  fsim_configure_test("${FSIM_SCV_OFFICIAL_TARGET}")
  target_compile_definitions(
    "${FSIM_SCV_OFFICIAL_TARGET}" PRIVATE SC_ALLOW_DEPRECATED_IEEE_API
  )
  if(MSVC)
    target_compile_options(
      "${FSIM_SCV_OFFICIAL_TARGET}" PRIVATE /wd4100 /wd4365
    )
  else()
    target_compile_options(
      "${FSIM_SCV_OFFICIAL_TARGET}"
      PRIVATE
        -Wno-unused-parameter
        -Wno-sign-conversion
        -Wno-old-style-cast
    )
  endif()
  target_link_libraries("${FSIM_SCV_OFFICIAL_TARGET}" PRIVATE SCV::scv)
  fsim_link_systemc_launcher("${FSIM_SCV_OFFICIAL_TARGET}")
  set(FSIM_SCV_OFFICIAL_WORK_DIR
      "${CMAKE_CURRENT_BINARY_DIR}/scv-official-${FSIM_SCV_OFFICIAL_NAME}")
  file(MAKE_DIRECTORY "${FSIM_SCV_OFFICIAL_WORK_DIR}")
  add_test(
    NAME "fsim.scv.official_${FSIM_SCV_OFFICIAL_NAME}"
    COMMAND "${FSIM_SCV_OFFICIAL_TARGET}"
  )
  set_tests_properties(
    "fsim.scv.official_${FSIM_SCV_OFFICIAL_NAME}"
    PROPERTIES
      TIMEOUT 1200
      WORKING_DIRECTORY "${FSIM_SCV_OFFICIAL_WORK_DIR}"
      LABELS "scv;systemc;accellera;official;example;corpus;platform;positive;fast"
  )
endforeach()

add_executable(
  fsim_systemc_compatibility_tests
  systemc/systemc_compatibility_test.cpp
)
fsim_configure_test(fsim_systemc_compatibility_tests)
target_link_libraries(
  fsim_systemc_compatibility_tests PRIVATE fsim_systemc_headers
)
fsim_register_simple_test(
  fsim.systemc.compatibility
  fsim_systemc_compatibility_tests
  "fast;systemc;accellera;compatibility;abi;cache;positive;negative"
)
add_executable(
  fsim_systemc_kernel_backend_protocol_tests
  systemc/kernel_backend_protocol_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_protocol_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_protocol_tests PRIVATE fsim_systemc
)
fsim_register_simple_test(
  fsim.systemc.kernel_backend_protocol
  fsim_systemc_kernel_backend_protocol_tests
  "fast;systemc;accellera;backend;protocol;identity;positive;negative;resources"
)
add_executable(
  fsim_systemc_kernel_backend_direct_types_tests
  systemc/kernel_backend_direct_types_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_direct_types_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_direct_types_tests PRIVATE fsim_systemc_headers
)
fsim_register_simple_test(
  fsim.systemc.kernel_backend_direct_types
  fsim_systemc_kernel_backend_direct_types_tests
  "fast;systemc;accellera;backend;direct;types;compile;positive"
)
add_library(
  fsim_test_accellera_session_plugin
  MODULE
  systemc/kernel_backend_session_plugin.cpp
)
target_compile_features(
  fsim_test_accellera_session_plugin PRIVATE cxx_std_20
)
target_link_libraries(
  fsim_test_accellera_session_plugin
  PRIVATE fsim_systemc_plugin_exports
)
fsim_enable_warnings(fsim_test_accellera_session_plugin)
set_target_properties(
  fsim_test_accellera_session_plugin
  PROPERTIES
    PREFIX ""
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)
add_executable(
  fsim_systemc_kernel_backend_session_tests
  systemc/kernel_backend_session_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_session_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_session_tests PRIVATE fsim_systemc
)
add_dependencies(
  fsim_systemc_kernel_backend_session_tests
  fsim_test_accellera_session_plugin
)
add_test(
  NAME fsim.systemc.kernel_backend_session
  COMMAND
    fsim_systemc_kernel_backend_session_tests
    "$<TARGET_FILE:fsim_test_accellera_session_plugin>"
)
set_tests_properties(
  fsim.systemc.kernel_backend_session
  PROPERTIES
    LABELS "fast;systemc;accellera;backend;session;lifecycle;rollback;positive;negative;resources"
)
add_library(
  fsim_test_accellera_execution_plugin
  MODULE
  systemc/kernel_backend_execution_plugin.cpp
)
target_compile_features(
  fsim_test_accellera_execution_plugin PRIVATE cxx_std_20
)
target_link_libraries(
  fsim_test_accellera_execution_plugin
  PRIVATE fsim_systemc_plugin_exports
)
fsim_enable_warnings(fsim_test_accellera_execution_plugin)
set_target_properties(
  fsim_test_accellera_execution_plugin
  PROPERTIES
    PREFIX ""
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)
add_library(
  fsim_test_accellera_value_codec_plugin
  MODULE
  systemc/kernel_backend_value_codec_plugin.cpp
)
target_compile_features(
  fsim_test_accellera_value_codec_plugin PRIVATE cxx_std_20
)
target_link_libraries(
  fsim_test_accellera_value_codec_plugin
  PRIVATE fsim_systemc_plugin_exports
)
fsim_enable_warnings(fsim_test_accellera_value_codec_plugin)
set_target_properties(
  fsim_test_accellera_value_codec_plugin
  PROPERTIES
    PREFIX ""
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)
add_executable(
  fsim_systemc_kernel_backend_execution_tests
  systemc/kernel_backend_execution_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_execution_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_execution_tests PRIVATE fsim_systemc
)
add_dependencies(
  fsim_systemc_kernel_backend_execution_tests
  fsim_test_accellera_execution_plugin
  fsim_test_accellera_value_codec_plugin
)
add_test(
  NAME fsim.systemc.kernel_backend_execution
  COMMAND
    fsim_systemc_kernel_backend_execution_tests
    "$<TARGET_FILE:fsim_test_accellera_execution_plugin>"
    "$<TARGET_FILE:fsim_test_accellera_value_codec_plugin>"
)
set_tests_properties(
  fsim.systemc.kernel_backend_execution
  PROPERTIES
    LABELS "fast;systemc;accellera;backend;execution;ordering;rollback;positive;negative;resources"
)
add_executable(
  fsim_systemc_kernel_backend_synchronization_tests
  systemc/kernel_backend_synchronization_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_synchronization_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_synchronization_tests PRIVATE fsim_systemc
)
add_dependencies(
  fsim_systemc_kernel_backend_synchronization_tests
  fsim_test_accellera_execution_plugin
)
add_test(
  NAME fsim.systemc.kernel_backend_synchronization
  COMMAND
    fsim_systemc_kernel_backend_synchronization_tests
    "$<TARGET_FILE:fsim_test_accellera_execution_plugin>"
)
set_tests_properties(
  fsim.systemc.kernel_backend_synchronization
  PROPERTIES
    LABELS "fast;systemc;accellera;backend;synchronization;safe-point;mixed-language;ordering;containment;positive;negative;resources"
)
add_executable(
  fsim_systemc_kernel_backend_value_codec_tests
  systemc/kernel_backend_value_codec_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_value_codec_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_value_codec_tests PRIVATE fsim_systemc
)
fsim_register_simple_test(
  fsim.systemc.kernel_backend_value_codec
  fsim_systemc_kernel_backend_value_codec_tests
  "fast;systemc;accellera;backend;value;codec;wide;four-state;nine-state;enum;time;positive;negative;resources"
)
add_executable(
  fsim_systemc_tlm1_backend_tests
  systemc/tlm1_backend_test.cpp
)
fsim_configure_test(fsim_systemc_tlm1_backend_tests)
target_link_libraries(
  fsim_systemc_tlm1_backend_tests PRIVATE fsim_systemc
)
fsim_link_systemc_launcher(fsim_systemc_tlm1_backend_tests)
fsim_register_simple_test(
  fsim.systemc.tlm1_backend
  fsim_systemc_tlm1_backend_tests
  "fast;systemc;accellera;backend;tlm;tlm1;fifo;blocking;nonblocking;transport;analysis;identity;protocol;positive;negative;resources"
)
add_executable(
  fsim_systemc_tlm2_backend_tests
  systemc/tlm2_backend_test.cpp
)
fsim_configure_test(fsim_systemc_tlm2_backend_tests)
target_link_libraries(
  fsim_systemc_tlm2_backend_tests PRIVATE fsim_systemc
)
fsim_link_systemc_launcher(fsim_systemc_tlm2_backend_tests)
fsim_register_simple_test(
  fsim.systemc.tlm2_backend
  fsim_systemc_tlm2_backend_tests
  "fast;systemc;accellera;backend;tlm;tlm2;socket;blocking;nonblocking;dmi;debug;extensions;quantum;identity;protocol;positive;negative;resources"
)
add_executable(
  fsim_systemc_kernel_backend_inventory_tests
  systemc/kernel_backend_inventory_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_inventory_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_inventory_tests PRIVATE fsim_systemc
)
fsim_link_systemc_launcher(fsim_systemc_kernel_backend_inventory_tests)
fsim_register_simple_test(
  fsim.systemc.kernel_backend_inventory
  fsim_systemc_kernel_backend_inventory_tests
  "fast;systemc;accellera;backend;inventory;signal;buffer;clock;resolved;primitive;identity;protocol;positive;negative;resources"
)
add_executable(
  fsim_systemc_kernel_backend_binding_inventory_tests
  systemc/kernel_backend_binding_inventory_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_binding_inventory_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_binding_inventory_tests PRIVATE fsim_systemc
)
fsim_link_systemc_launcher(
  fsim_systemc_kernel_backend_binding_inventory_tests)
fsim_register_simple_test(
  fsim.systemc.kernel_backend_binding_inventory
  fsim_systemc_kernel_backend_binding_inventory_tests
  "fast;systemc;accellera;backend;inventory;port;export;hierarchy;multi-bind;mixed-language;alias;identity;protocol;positive;negative;resources"
)
add_executable(
  fsim_systemc_kernel_backend_observation_tests
  systemc/kernel_backend_observation_test.cpp
)
fsim_configure_test(fsim_systemc_kernel_backend_observation_tests)
target_link_libraries(
  fsim_systemc_kernel_backend_observation_tests PRIVATE fsim_systemc
)
fsim_link_systemc_launcher(fsim_systemc_kernel_backend_observation_tests)
fsim_register_simple_test(
  fsim.systemc.kernel_backend_observation
  fsim_systemc_kernel_backend_observation_tests
  "fast;systemc;accellera;backend;debugger;safe-point;inventory;report;tlm;transaction;custom-channel;protocol;positive;negative;resources"
)

add_executable(
  fsim_systemc_accellera_corpus_tests
  systemc/accellera_systemc_corpus_test.cpp
)
fsim_configure_test(fsim_systemc_accellera_corpus_tests)
target_link_libraries(
  fsim_systemc_accellera_corpus_tests
  PRIVATE fsim_systemc_accellera_runtime
)
fsim_link_systemc_launcher(fsim_systemc_accellera_corpus_tests)
add_test(
  NAME fsim.systemc.accellera_corpus
  COMMAND fsim_systemc_accellera_corpus_tests
)
set_tests_properties(
  fsim.systemc.accellera_corpus
  PROPERTIES
    PASS_REGULAR_EXPRESSION "FSIM SystemC corpus PASS"
    FAIL_REGULAR_EXPRESSION "Assertion failed;Fatal:;Error:"
    LABELS "systemc;accellera;corpus;upstream;multiple-roots;arbitrary-width;port;export;channel;clock;event;tlm;tlm1;tlm2;throughput;memory;backpressure;teardown;positive;resources;linux;windows"
)

set(FSIM_SYSTEMC_UPSTREAM_CORPUS_ROOT
  "${FSIM_SYSTEMC_OFFICIAL_SOURCE_DIR}")
function(fsim_add_systemc_upstream_corpus_test target test_name source pass_regex)
  set(upstream_source "${FSIM_SYSTEMC_UPSTREAM_CORPUS_ROOT}/${source}")
  set_source_files_properties(
    "${upstream_source}"
    PROPERTIES COMPILE_DEFINITIONS "sc_main=fsim_systemc_upstream_entry"
  )
  add_executable(
    "${target}"
    "${upstream_source}"
    systemc/accellera_upstream_sc_main.cpp
  )
  target_compile_features("${target}" PRIVATE cxx_std_20)
  target_link_libraries(
    "${target}" PRIVATE fsim_systemc_accellera_runtime
  )
  fsim_link_systemc_launcher("${target}")
  add_test(NAME "${test_name}" COMMAND "${target}")
  set_tests_properties(
    "${test_name}"
    PROPERTIES
      PASS_REGULAR_EXPRESSION "${pass_regex}"
      FAIL_REGULAR_EXPRESSION "Assertion failed;Fatal:;Error:"
      LABELS "systemc;accellera;upstream;corpus;positive;linux;windows"
  )
endfunction()

fsim_add_systemc_upstream_corpus_test(
  fsim_systemc_upstream_simple_fifo
  fsim.systemc.upstream.simple_fifo
  examples/sysc/simple_fifo/simple_fifo.cpp
  "today!"
)
fsim_add_systemc_upstream_corpus_test(
  fsim_systemc_upstream_event_list
  fsim.systemc.upstream.event_list
  tests/systemc/1666-2011-compliance/event_list/event_list.cpp
  "Success"
)
fsim_add_systemc_upstream_corpus_test(
  fsim_systemc_upstream_tlm_fifo
  fsim.systemc.upstream.tlm_fifo
  tests/tlm/tlm_fifo_get_if/tlm_fifo_get_if.cpp
  "consumer get: 19"
)

add_test(
  NAME fsim.systemc.shared-runtime-contract
  COMMAND
    "${CMAKE_COMMAND}"
    "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
    "-DFSIM_TARGET_MANIFEST=${FSIM_SYSTEMC_RUNTIME_TARGET_MANIFEST}"
    "-DFSIM_BRIDGE_LIBRARY=$<TARGET_FILE:fsim_systemc_accellera_runtime>"
    "-DFSIM_UPSTREAM_LIBRARY=$<TARGET_FILE:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckSystemCSharedRuntime.cmake"
)
set_tests_properties(
  fsim.systemc.shared-runtime-contract
  PROPERTIES LABELS "fast;systemc;accellera;runtime;shared;targets;cmake;pkgconfig;install"
)

add_executable(
  fsim_systemc_abi_c_tests
  systemc/systemc_abi_c_test.c
)
target_compile_features(fsim_systemc_abi_c_tests PRIVATE c_std_11)
set_target_properties(
  fsim_systemc_abi_c_tests
  PROPERTIES C_EXTENSIONS OFF
)
target_include_directories(
  fsim_systemc_abi_c_tests
  PRIVATE "${PROJECT_SOURCE_DIR}/include"
)
fsim_enable_warnings(fsim_systemc_abi_c_tests)
fsim_configure_test_platform(fsim_systemc_abi_c_tests)
add_test(NAME fsim.systemc.abi-c COMMAND fsim_systemc_abi_c_tests)

function(fsim_configure_macro_systemc_plugin target)
  target_compile_features(${target} PRIVATE cxx_std_20)
  target_link_libraries(${target} PRIVATE fsim_systemc_plugin_exports)
  fsim_enable_warnings(${target})
  set_target_properties(
    ${target}
    PROPERTIES
      PREFIX ""
      CXX_VISIBILITY_PRESET hidden
      VISIBILITY_INLINES_HIDDEN YES
  )
endfunction()

add_library(
  fsim_test_macro_systemc_plugin
  MODULE
    systemc/macro_plugin.cpp
    systemc/macro_plugin_extra.cpp
)
fsim_configure_macro_systemc_plugin(
  fsim_test_macro_systemc_plugin)

add_library(
  fsim_test_duplicate_macro_systemc_plugin
  MODULE
    systemc/macro_plugin.cpp
    systemc/macro_plugin_extra.cpp
)
target_compile_definitions(
  fsim_test_duplicate_macro_systemc_plugin
  PRIVATE FSIM_TEST_DUPLICATE_EXPORT=1
)
fsim_configure_macro_systemc_plugin(
  fsim_test_duplicate_macro_systemc_plugin)

add_library(
  fsim_test_throwing_systemc_plugin
  MODULE
  systemc/throwing_plugin.cpp
)

add_library(
  fsim_test_error_systemc_plugin
  MODULE
  systemc/error_plugin.cpp
)
target_compile_features(fsim_test_error_systemc_plugin PRIVATE cxx_std_20)
target_include_directories(
  fsim_test_error_systemc_plugin
  PRIVATE "${PROJECT_SOURCE_DIR}/include"
)
fsim_enable_warnings(fsim_test_error_systemc_plugin)
set_target_properties(
  fsim_test_error_systemc_plugin
  PROPERTIES
    PREFIX ""
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)

add_library(
  fsim_test_empty_systemc_plugin
  MODULE
  systemc/empty_plugin.cpp
)

add_library(
  fsim_test_no_factory_systemc_plugin
  MODULE
  systemc/no_factory_plugin.cpp
)
target_compile_features(
  fsim_test_no_factory_systemc_plugin PRIVATE cxx_std_20)
target_include_directories(
  fsim_test_no_factory_systemc_plugin
  PRIVATE "${PROJECT_SOURCE_DIR}/include"
)
fsim_enable_warnings(fsim_test_no_factory_systemc_plugin)
set_target_properties(
  fsim_test_no_factory_systemc_plugin
  PROPERTIES
    PREFIX ""
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)
target_compile_features(fsim_test_empty_systemc_plugin PRIVATE cxx_std_20)
target_include_directories(
  fsim_test_empty_systemc_plugin
  PRIVATE "${PROJECT_SOURCE_DIR}/include"
)
fsim_enable_warnings(fsim_test_empty_systemc_plugin)
set_target_properties(
  fsim_test_empty_systemc_plugin
  PROPERTIES
    PREFIX ""
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)
target_compile_features(fsim_test_throwing_systemc_plugin PRIVATE cxx_std_20)
target_include_directories(
  fsim_test_throwing_systemc_plugin
  PRIVATE "${PROJECT_SOURCE_DIR}/include"
)
fsim_enable_warnings(fsim_test_throwing_systemc_plugin)
set_target_properties(
  fsim_test_throwing_systemc_plugin
  PROPERTIES
    PREFIX ""
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)

add_executable(fsim_systemc_plugin_tests systemc/plugin_loader_test.cpp)
fsim_configure_test(fsim_systemc_plugin_tests)
target_link_libraries(fsim_systemc_plugin_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.systemc.plugin
  COMMAND
    fsim_systemc_plugin_tests
    "$<TARGET_FILE:fsim_test_throwing_systemc_plugin>"
    "$<TARGET_FILE:fsim_test_error_systemc_plugin>"
    "$<TARGET_FILE:fsim_test_empty_systemc_plugin>"
    "$<TARGET_FILE:fsim_test_macro_systemc_plugin>"
    "$<TARGET_FILE:fsim_test_duplicate_macro_systemc_plugin>"
    "$<TARGET_FILE:fsim_test_no_factory_systemc_plugin>"
)

add_executable(
  fsim_systemc_compiler_tests
  systemc/plugin_compiler_test.cpp
)
fsim_configure_test(fsim_systemc_compiler_tests)
target_compile_definitions(
  fsim_systemc_compiler_tests
  PRIVATE FSIM_TEST_CXX_COMPILER="${CMAKE_CXX_COMPILER}"
          FSIM_TEST_SOURCE_ROOT="${PROJECT_SOURCE_DIR}"
)
target_link_libraries(fsim_systemc_compiler_tests PRIVATE fsim_systemc)
add_test(NAME fsim.systemc.compiler COMMAND fsim_systemc_compiler_tests)

add_executable(
  fsim_systemc_incremental_tests
  systemc/incremental_compiler_test.cpp
)
fsim_configure_test(fsim_systemc_incremental_tests)
target_link_libraries(fsim_systemc_incremental_tests PRIVATE fsim_systemc)
add_test(
  NAME fsim.systemc.incremental
  COMMAND fsim_systemc_incremental_tests
)

add_executable(
  fsim_systemc_matrix_tests
  systemc/plugin_matrix_test.cpp
)
fsim_configure_test(fsim_systemc_matrix_tests)
set(FSIM_TEST_CXX_OPTIONS "")
if(CMAKE_CXX_COMPILER_ARG1)
  separate_arguments(
    FSIM_TEST_CXX_COMPILER_ARG1_OPTIONS
    NATIVE_COMMAND "${CMAKE_CXX_COMPILER_ARG1}"
  )
  list(APPEND
    FSIM_TEST_CXX_OPTIONS
    ${FSIM_TEST_CXX_COMPILER_ARG1_OPTIONS}
  )
endif()
if(CMAKE_CXX_FLAGS)
  separate_arguments(
    FSIM_TEST_CXX_GLOBAL_OPTIONS
    NATIVE_COMMAND "${CMAKE_CXX_FLAGS}"
  )
  list(APPEND FSIM_TEST_CXX_OPTIONS ${FSIM_TEST_CXX_GLOBAL_OPTIONS})
endif()
set(FSIM_TEST_CXX_COMPILER_PATH "${CMAKE_CXX_COMPILER}")
if(NOT WIN32 AND FSIM_TEST_CXX_OPTIONS)
  set(FSIM_TEST_CXX_WRAPPER_COMMAND "${CMAKE_CXX_COMPILER}")
  set(FSIM_TEST_CXX_WRAPPER_ARGUMENTS "")
  foreach(FSIM_TEST_CXX_OPTION IN LISTS FSIM_TEST_CXX_OPTIONS)
    string(REPLACE "\\" "\\\\" FSIM_TEST_CXX_OPTION_ESCAPED "${FSIM_TEST_CXX_OPTION}")
    string(REPLACE "\"" "\\\"" FSIM_TEST_CXX_OPTION_ESCAPED "${FSIM_TEST_CXX_OPTION_ESCAPED}")
    string(REPLACE "$" "\\$" FSIM_TEST_CXX_OPTION_ESCAPED "${FSIM_TEST_CXX_OPTION_ESCAPED}")
    string(REPLACE "`" "\\`" FSIM_TEST_CXX_OPTION_ESCAPED "${FSIM_TEST_CXX_OPTION_ESCAPED}")
    string(APPEND
      FSIM_TEST_CXX_WRAPPER_ARGUMENTS
      " \"${FSIM_TEST_CXX_OPTION_ESCAPED}\""
    )
  endforeach()
  set(
    FSIM_TEST_CXX_COMPILER_PATH
    "${CMAKE_CURRENT_BINARY_DIR}/fsim-test-cxx-compiler"
  )
  configure_file(
    "${PROJECT_SOURCE_DIR}/tests/systemc/test_cxx_compiler.in"
    "${FSIM_TEST_CXX_COMPILER_PATH}"
    @ONLY
  )
  file(
    CHMOD "${FSIM_TEST_CXX_COMPILER_PATH}"
    PERMISSIONS
      OWNER_READ OWNER_WRITE OWNER_EXECUTE
      GROUP_READ GROUP_EXECUTE
      WORLD_READ WORLD_EXECUTE
  )
endif()
target_compile_definitions(
  fsim_systemc_matrix_tests
  PRIVATE
    FSIM_TEST_CXX_COMPILER="${FSIM_TEST_CXX_COMPILER_PATH}"
)
target_link_libraries(fsim_systemc_matrix_tests PRIVATE fsim_systemc)
fsim_register_simple_test(
  fsim.systemc.matrix
  fsim_systemc_matrix_tests
  "systemc;compiler;cache;lifecycle;accellera;portability"
)

if(FSIM_WITH_LLVM)
  find_package(Threads REQUIRED)
  add_executable(fsim_application_cone_fusion_tests app/cone_fusion_test.cpp)
  fsim_configure_test(fsim_application_cone_fusion_tests)
  target_link_libraries(
    fsim_application_cone_fusion_tests PRIVATE fsim_application)
  add_test(
    NAME fsim.application.cone-fusion
    COMMAND fsim_application_cone_fusion_tests)
  set_tests_properties(
    fsim.application.cone-fusion
    PROPERTIES LABELS "fast;application;systemverilog;cone-fusion;llvm")

  add_executable(fsim_application_static_kernel_tests app/static_kernel_test.cpp)
  fsim_configure_test(fsim_application_static_kernel_tests)
  target_link_libraries(
    fsim_application_static_kernel_tests PRIVATE fsim_application)
  add_test(
    NAME fsim.application.static-kernel
    COMMAND fsim_application_static_kernel_tests)
  set_tests_properties(
    fsim.application.static-kernel
    PROPERTIES LABELS "fast;application;systemverilog;static-kernel;llvm")

  add_executable(fsim_application_static_kernel_vhdl_tests
    app/static_kernel_vhdl_test.cpp)
  fsim_configure_test(fsim_application_static_kernel_vhdl_tests)
  target_link_libraries(
    fsim_application_static_kernel_vhdl_tests PRIVATE fsim_application)
  add_test(
    NAME fsim.application.static-kernel-vhdl
    COMMAND fsim_application_static_kernel_vhdl_tests)
  set_tests_properties(
    fsim.application.static-kernel-vhdl
    PROPERTIES LABELS "fast;application;vhdl;static-kernel;llvm")
  # The same fixture with every wide register outside the register file's
  # chunks: dynamic part inserts into wide Logic9 registers take the
  # generic tier's in-place path (StaticKernel::wide_part_insert).
  add_test(
    NAME fsim.application.static-kernel-vhdl-generic-wide
    COMMAND ${CMAKE_COMMAND} -E env FSIM_KERNEL_WIDE_MASK=0
      $<TARGET_FILE:fsim_application_static_kernel_vhdl_tests>)
  set_tests_properties(
    fsim.application.static-kernel-vhdl-generic-wide
    PROPERTIES LABELS "fast;application;vhdl;static-kernel;llvm")

  add_executable(fsim_application_static_kernel_behavioral_tests
    app/static_kernel_behavioral_test.cpp)
  fsim_configure_test(fsim_application_static_kernel_behavioral_tests)
  target_link_libraries(
    fsim_application_static_kernel_behavioral_tests PRIVATE fsim_application)
  add_test(
    NAME fsim.application.static-kernel-behavioral
    COMMAND fsim_application_static_kernel_behavioral_tests)
  set_tests_properties(
    fsim.application.static-kernel-behavioral
    PROPERTIES LABELS "fast;application;systemverilog;static-kernel;llvm")
endif()

if(TARGET fsim_application)
  add_executable(
    fsim_code_coverage_control_tests
    app/code_coverage_control_test.cpp
  )
  fsim_configure_test(fsim_code_coverage_control_tests)
  # ${FSIM_CLI_LIBRARY}: make_cli_services, for the CLI runs.
  target_link_libraries(
    fsim_code_coverage_control_tests
    PRIVATE fsim_application fsim_cli ${FSIM_CLI_LIBRARY})
  fsim_register_simple_test(
    fsim.application.code-coverage-control
    fsim_code_coverage_control_tests
    "fast;application;coverage;project;cli;schema;resource"
  )

  add_executable(
    fsim_code_coverage_application_tests
    app/code_coverage_application_test.cpp
  )
  fsim_configure_test(fsim_code_coverage_application_tests)
  target_link_libraries(
    fsim_code_coverage_application_tests PRIVATE fsim_application)
  fsim_register_simple_test(
    fsim.application.code-coverage
    fsim_code_coverage_application_tests
    "fast;application;coverage;debug;interpreter;saturation;instance"
  )
  add_test(
    NAME fsim.coverage.run-counts
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_WORK_DIR=${PROJECT_BINARY_DIR}/tests/coverage-run-counts"
      -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckCoverageRunCounts.cmake")
  set_tests_properties(fsim.coverage.run-counts
    PROPERTIES LABELS "fast;coverage;systemverilog;static-kernel")

  add_executable(
    fsim_vpi_application_tests
    app/vpi_application_test.cpp
  )
  fsim_configure_test(fsim_vpi_application_tests)
  target_link_libraries(
    fsim_vpi_application_tests PRIVATE fsim_application)
  fsim_register_simple_test(
    fsim.application.vpi
    fsim_vpi_application_tests
    "fast;application;verilog;vpi;hierarchy;value;callback;control;llvm"
  )

  add_executable(
    fsim_tf_plugin_application_tests
    app/tf_plugin_application_test.cpp
  )
  fsim_configure_test(fsim_tf_plugin_application_tests)
  target_compile_definitions(
    fsim_tf_plugin_application_tests
    PRIVATE
      FSIM_TF_LINK_PROBE_PLUGIN_PATH="$<TARGET_FILE:fsim_tf_link_probe_plugin>"
  )
  target_link_libraries(
    fsim_tf_plugin_application_tests PRIVATE fsim_application)
  add_dependencies(
    fsim_tf_plugin_application_tests fsim_tf_link_probe_plugin)
  fsim_register_simple_test(
    fsim.application.tf-plugin
    fsim_tf_plugin_application_tests
    "fast;application;tf;pli;plugin;registration;task;function;verilog;systemverilog;profile;positive;negative;resource;portability"
  )

  add_executable(
    fsim_tf_scheduler_application_tests
    app/tf_scheduler_application_test.cpp
  )
  fsim_configure_test(fsim_tf_scheduler_application_tests)
  target_compile_definitions(
    fsim_tf_scheduler_application_tests
    PRIVATE
      FSIM_TF_LINK_PROBE_PLUGIN_PATH="$<TARGET_FILE:fsim_tf_link_probe_plugin>"
  )
  target_link_libraries(
    fsim_tf_scheduler_application_tests PRIVATE fsim_application fsim_tf
  )
  add_dependencies(
    fsim_tf_scheduler_application_tests fsim_tf_link_probe_plugin
  )
  fsim_register_simple_test(
    fsim.application.tf-scheduler
    fsim_tf_scheduler_application_tests
    "fast;application;runtime;tf;scheduler;coordination;ordering;transactional;synchronization;delay;output;control;positive;negative"
  )

  add_executable(
    fsim_acc_scheduler_application_tests
    app/acc_scheduler_application_test.cpp
  )
  fsim_configure_test(fsim_acc_scheduler_application_tests)
  target_link_libraries(
    fsim_acc_scheduler_application_tests PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.acc-scheduler
    fsim_acc_scheduler_application_tests
    "fast;application;runtime;acc;pli;scheduler;parallel;coordination;ordering;observation;mutation;traversal;callback;transactional;positive;negative;resource;portability"
  )

  add_executable(
    fsim_uvm_phase_tlm_application_tests
    app/uvm_phase_tlm_application_test.cpp
    app/uvm_conformance_inventory.cpp
    app/uvm_phase_tlm_register_probe.cpp
    app/uvm_phase_tlm_sequence_probe.cpp
    app/uvm_process_limits.cpp
  )
  fsim_configure_test(fsim_uvm_phase_tlm_application_tests)
  target_link_libraries(
    fsim_uvm_phase_tlm_application_tests PRIVATE fsim_application)
  if(FSIM_UVM_1_2_SOURCE_DIR AND FSIM_UVM_2020_3_1_SOURCE_DIR)
    # Each release's matrix runs as four parts side by side: direct (its own
    # work directory), compile (the fixture whose object the optimization
    # parts elaborate), o0 and o2. Every part keeps the 7200-second limit.
    function(fsim_add_uvm_phase_tlm_parts name release)
      set(work "${PROJECT_BINARY_DIR}/uvm-phase-tlm-example/${release}")
      foreach(part IN ITEMS direct compile o0 o2)
        set(part_work "${work}/staged")
        if(part STREQUAL "direct")
          set(part_work "${work}/direct")
        endif()
        add_test(
          NAME ${name}.${part}
          COMMAND
            "${CMAKE_COMMAND}"
            "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim_uvm_phase_tlm_application_tests>"
            "-DFSIM_WORK_DIR=${part_work}"
            "-DFSIM_RELEASE=${release}"
            "-DFSIM_PHASE_TLM_PART=${part}"
            -P "${PROJECT_SOURCE_DIR}/cmake/RunUvmPhaseTlmExample.cmake"
        )
        set_tests_properties(${name}.${part}
          PROPERTIES
            LABELS "slow;application;systemverilog;uvm;artifact;llvm;debug;trace"
            TIMEOUT 7200
        )
      endforeach()
      # Compiling and building the project against the precompiled UVM
      # library is the heaviest stage, twice an elaboration or simulation
      # stage: the direct and compile parts count as two processors against
      # `ctest -j` (the memory peak was not re-measured for the library).
      set_tests_properties(${name}.direct ${name}.compile
        PROPERTIES PROCESSORS 2)
      set_tests_properties(${name}.compile
        PROPERTIES FIXTURES_SETUP ${name}.object)
      set_tests_properties(${name}.o0 ${name}.o2
        PROPERTIES FIXTURES_REQUIRED ${name}.object)
    endfunction()
    fsim_add_uvm_phase_tlm_parts(fsim.application.uvm_phase_tlm.1_2
      uvm-1.2)
    fsim_add_uvm_phase_tlm_parts(fsim.application.uvm_phase_tlm.2020_3_1
      uvm-2020.3.1)
  endif()

  add_executable(
    fsim_trace_api_application_tests
    app/trace_api_application_test.cpp
  )
  fsim_configure_test(fsim_trace_api_application_tests)
  target_link_libraries(
    fsim_trace_api_application_tests
    PRIVATE fsim_application fsim_cli fsim_api ${FSIM_CLI_LIBRARY}
  )
  fsim_register_simple_test(
    fsim.application.trace_api
    fsim_trace_api_application_tests
    "fast;trace;vcd;fst;api"
  )

  add_executable(
    fsim_trace_archive_application_tests
    app/trace_archive_application_test.cpp
  )
  fsim_configure_test(fsim_trace_archive_application_tests)
  target_link_libraries(
    fsim_trace_archive_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.trace_archive
    fsim_trace_archive_application_tests
    "fast;trace;vcd;fst;artifact"
  )

  add_executable(
    fsim_trace_format_application_tests
    app/trace_format_application_test.cpp
  )
  fsim_configure_test(fsim_trace_format_application_tests)
  target_link_libraries(
    fsim_trace_format_application_tests
    PRIVATE ${FSIM_CLI_LIBRARY}
  )
  fsim_register_simple_test(
    fsim.application.trace_format
    fsim_trace_format_application_tests
    "fast;trace;vcd;fst;systemverilog"
  )

  add_executable(
    fsim_trace_hierarchy_application_tests
    app/trace_hierarchy_application_test.cpp
  )
  fsim_configure_test(fsim_trace_hierarchy_application_tests)
  target_include_directories(
    fsim_trace_hierarchy_application_tests
    PRIVATE "${PROJECT_SOURCE_DIR}/src/app"
  )
  target_link_libraries(
    fsim_trace_hierarchy_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.trace_hierarchy
    fsim_trace_hierarchy_application_tests
    "fast;trace;vcd;fst;verilog;systemverilog;vhdl;systemc;mixed-language;hierarchy;provenance;alias"
  )

  add_executable(
    fsim_trace_observation_application_tests
    app/trace_observation_application_test.cpp
  )
  fsim_configure_test(fsim_trace_observation_application_tests)
  target_include_directories(
    fsim_trace_observation_application_tests
    PRIVATE "${PROJECT_SOURCE_DIR}/src/app"
  )
  target_link_libraries(
    fsim_trace_observation_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.trace_observation
    fsim_trace_observation_application_tests
    "fast;trace;vcd;fst;callbacks;uvm;class;container;coverage;assertion;sdf;atomic;negative"
  )

  add_executable(
    fsim_scv_trace_application_tests
    app/scv_trace_application_test.cpp
  )
  fsim_configure_test(fsim_scv_trace_application_tests)
  target_include_directories(
    fsim_scv_trace_application_tests
    PRIVATE "${PROJECT_SOURCE_DIR}/src/app"
  )
  target_link_libraries(
    fsim_scv_trace_application_tests
    PRIVATE fsim_application
  )
  add_test(
    NAME fsim.application.scv_trace
    COMMAND fsim_scv_trace_application_tests
  )
  set_tests_properties(
    fsim.application.scv_trace
    PROPERTIES
      TIMEOUT 1200
      LABELS "fast;application;scv;systemc;tlm;trace;vcd;fst;debugger;selection;callbacks;backpressure;lifecycle;positive;negative"
  )

  # The SystemC trace pipeline is reached only from this test: built into
  # it, the simulation library does not include <systemc> (whose static
  # objects need the Accellera runtime loaded with every command).
  add_executable(
    fsim_systemc_trace_application_tests
    app/systemc_trace_application_test.cpp
    "${PROJECT_SOURCE_DIR}/src/app/application_systemc_trace.cpp"
  )
  fsim_configure_test(fsim_systemc_trace_application_tests)
  target_include_directories(
    fsim_systemc_trace_application_tests
    PRIVATE "${PROJECT_SOURCE_DIR}/src/app"
  )
  target_link_libraries(
    fsim_systemc_trace_application_tests
    PRIVATE fsim_application
  )
  fsim_link_systemc_launcher(fsim_systemc_trace_application_tests)
  fsim_register_simple_test(
    fsim.application.systemc_trace
    fsim_systemc_trace_application_tests
    "fast;systemc;accellera;trace;vcd;fst;dirty;post-update;selection;snapshot;alias;wide;backpressure;lifecycle"
  )

  add_executable(
    fsim_trace_control_application_tests
    app/trace_control_application_test.cpp
  )
  fsim_configure_test(fsim_trace_control_application_tests)
  target_include_directories(
    fsim_trace_control_application_tests
    PRIVATE "${PROJECT_SOURCE_DIR}/src/app"
  )
  target_link_libraries(
    fsim_trace_control_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.trace_control
    fsim_trace_control_application_tests
    "fast;trace;vcd;fst;selection;debugger;tcl;snapshot;lifecycle;deterministic;negative"
  )

  add_executable(
    fsim_fst_corpus_tests
    app/fst_corpus_test.cpp
  )
  fsim_configure_test(fsim_fst_corpus_tests)
  target_link_libraries(
    fsim_fst_corpus_tests
    PRIVATE fsim_application
  )
  add_test(
    NAME fsim.application.fst_corpus
    COMMAND
      fsim_fst_corpus_tests
      "${PROJECT_SOURCE_DIR}/tests/fixtures/fst"
  )
  set_tests_properties(
    fsim.application.fst_corpus
    PROPERTIES LABELS "fast;trace;vcd;fst;corpus;reader;equivalence;values;alias;mixed-language;selection;callbacks;phase;artifact;relocation;compression;negative;lifecycle"
  )
  add_test(
    NAME fsim.fst-closure
    COMMAND
      "${CMAKE_COMMAND}"
      "-DFSIM_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
      "-DFSIM_BINARY_DIR=${PROJECT_BINARY_DIR}"
      "-DFSIM_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
      "-DFSIM_OUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/fst-closure-evidence"
      -DFSIM_DEDUPLICATED_CTEST=ON
      -P "${PROJECT_SOURCE_DIR}/cmake/RunFstClosure.cmake"
  )
  set_tests_properties(
    fsim.fst-closure
    PROPERTIES
      LABELS "fast;fst;closure;corpus;retained-logs;vcd;reader;equivalence;phase;artifact;relocation;negative;portability"
      TIMEOUT 7200
  )

  # The names fsim's projected IEEE packages declare for each VHDL standard,
  # for the name-agreement check against the derived per-standard sources
  # (fsim.ieee-name-agreement).
  add_executable(
    fsim_vhdl_ieee_projection_names_tool
    app/vhdl_ieee_projection_names_tool.cpp
  )
  fsim_configure_test(fsim_vhdl_ieee_projection_names_tool)
  target_link_libraries(
    fsim_vhdl_ieee_projection_names_tool
    PRIVATE fsim_application
  )

  option(
    FSIM_MERGE_APPLICATION_TESTS
    "Merge application cases into a small number of selectable test hosts"
    ON
  )

  if(FSIM_MERGE_APPLICATION_TESTS)
    set(
      fsim_application_test_hosts
      fsim_application_tests
      fsim_application_tests_1
      fsim_application_tests_2
      fsim_application_tests_3
    )
    foreach(application_shard RANGE 0 3)
      list(GET fsim_application_test_hosts ${application_shard} test_host)
      add_executable(
        ${test_host}
        app/application_case_dispatch.cpp
      )
      fsim_configure_test(${test_host})
      target_compile_definitions(
        ${test_host}
        PRIVATE
          FSIM_APPLICATION_SHARD=${application_shard}
          FSIM_APPLICATION_WITH_TCL=$<BOOL:${FSIM_WITH_TCL}>
          FSIM_MERGED_APPLICATION_TESTS=1
      )
      target_link_libraries(
        ${test_host}
        PRIVATE
          fsim_application
          fsim_boost_pfr_headers
          fsim_cli
      )
    endforeach()
    # Shards 0, 1, and 3 hold cases that run the CLI and need its
    # composition root; a case moved elsewhere fails to link without it.
    foreach(test_host IN ITEMS
        fsim_application_tests fsim_application_tests_1 fsim_application_tests_3)
      target_link_libraries(${test_host} PRIVATE ${FSIM_CLI_LIBRARY})
    endforeach()

    function(
      fsim_add_application_case
      application_shard
      case_name
      case_source
      test_name
    )
      list(GET fsim_application_test_hosts ${application_shard} test_host)
      set_property(
        SOURCE "${case_source}"
        APPEND PROPERTY
          COMPILE_DEFINITIONS
            "main=fsim_application_case_${case_name}"
      )
      target_sources(${test_host} PRIVATE "${case_source}")
      add_test(
        NAME "${test_name}"
        COMMAND ${test_host} "${case_name}"
      )
      if(ARGN)
        set_tests_properties(
          "${test_name}"
          PROPERTIES LABELS "${ARGN}"
        )
      endif()
    endfunction()

    fsim_add_application_case(
      0 core app/application_test.cpp fsim.application)
    add_test(
      NAME fsim.application.core_simulation
      COMMAND fsim_application_tests core_simulation
    )
    add_test(
      NAME fsim.application.core_mixed
      COMMAND fsim_application_tests core_mixed
    )
    add_test(
      NAME fsim.application.core_multiple_roots
      COMMAND fsim_application_tests core_multiple_roots
    )
    add_test(
      NAME fsim.application.core_preprocessing_cli
      COMMAND fsim_application_tests core_preprocessing_cli
    )
    add_test(
      NAME fsim.application.core_non_project_cli
      COMMAND fsim_application_tests core_non_project_cli
    )
    set_tests_properties(
      fsim.application.core_simulation
      fsim.application.core_mixed
      fsim.application.core_multiple_roots
      fsim.application.core_preprocessing_cli
      fsim.application.core_non_project_cli
      PROPERTIES LABELS "application;core;sanitizer-isolation"
    )
    fsim_add_application_case(
      0 specialization app/application_specialization_case.cpp
      fsim.application.specialization
      fast specialization hierarchy cache llvm)
    fsim_add_application_case(
      0 artifact_phases app/application_artifact_case.cpp
      fsim.application.artifact_phases
      fast artifact portability uvm)
    fsim_add_application_case(
      0 classes app/application_classes_case.cpp
      fsim.application.classes
      class uvm artifact llvm debug cache)
    # The class integration runs as parallel parts: the engines (above),
    # the native cache, the artifacts with the relocated library, and the
    # multiple roots; app/application_test.cpp dispatches each by name.
    foreach(class_part IN ITEMS native_cache artifacts multiple_roots)
      add_test(
        NAME fsim.application.classes_${class_part}
        COMMAND fsim_application_tests classes_${class_part}
      )
      set_tests_properties(
        fsim.application.classes_${class_part}
        PROPERTIES LABELS "class;uvm;artifact;llvm;debug;cache"
      )
    endforeach()
    fsim_add_application_case(
      0 class_hir_failure_routes
      app/application_class_hir_failure_routes_case.cpp
      fsim.application.class_hir_failure_routes
      fast class hir exception llvm)
    fsim_add_application_case(
      0 class_hir_reports app/application_class_hir_reports_case.cpp
      fsim.application.class_hir_reports
      fast class hir report exception llvm)
    fsim_add_application_case(
      0 systemc_matrix app/application_systemc_matrix_test.cpp
      fsim.application.systemc_matrix
      systemc compiler cache lifecycle threads llvm debug portability)
    # The SystemC matrix runs as parallel parts; the fixture methods live in
    # app/application_test.cpp, which dispatches each part by case name.
    set(fsim_systemc_matrix_parts
      core
      hierarchy_1
      hierarchy_2
      hierarchy_3
      hierarchy_4
      lifecycle
      named_objects
      threads_methods
      method_tops
      event_channels
      scheduling)
    foreach(matrix_part IN LISTS fsim_systemc_matrix_parts)
      add_test(
        NAME fsim.application.systemc_matrix_${matrix_part}
        COMMAND fsim_application_tests systemc_matrix_${matrix_part}
      )
      set_tests_properties(
        fsim.application.systemc_matrix_${matrix_part}
        PROPERTIES
          LABELS "systemc;compiler;cache;lifecycle;threads;llvm;debug;portability"
          TIMEOUT 1800
      )
    endforeach()
    target_sources(
      fsim_application_tests
      PRIVATE
        app/application_test_cli.cpp
        app/application_test_cli_trace.cpp
        app/application_test_artifact_phases.cpp
        app/application_test_artifact_verilog.cpp
        app/application_test_fixture.cpp
        app/application_test_mixed.cpp
        app/application_test_multiple_roots.cpp
        app/application_test_non_project_cli.cpp
        app/application_test_simulation.cpp
        app/application_test_classes.cpp
        app/application_test_uvm_virtual.cpp
        app/application_test_source_updates.cpp
        app/application_test_sources_common.cpp
        app/application_test_sources_mixed.cpp
        app/application_test_sources_systemc.cpp
        app/application_test_specialization.cpp
        app/application_test_support.cpp
        app/application_test_systemc.cpp
        app/application_test_systemc_scheduling.cpp
    )
    fsim_add_application_case(
      0 expressions app/expression_application_test.cpp
      fsim.application.expressions fast expressions)
    target_sources(
      fsim_application_tests
      PRIVATE app/expression_application_advanced_test.cpp)
    fsim_add_application_case(
      0 sv_hierarchy app/sv_hierarchy_application_test.cpp
      fsim.application.sv_hierarchy fast systemverilog hierarchy)
    fsim_add_application_case(
      0 scoped_locals app/scoped_local_application_test.cpp
      fsim.application.scoped_locals fast scoped-locals)
    fsim_add_application_case(
      0 specify app/specify_application_test.cpp
      fsim.application.specify
      fast specify timing systemverilog vhdl hierarchy llvm debugger vcd)
    fsim_add_application_case(
      0 call_safe_points app/call_safe_point_application_test.cpp
      fsim.application.call_safe_points fast call-safe-points)
    fsim_add_application_case(
      0 named_events app/named_event_application_test.cpp
      fsim.application.named_events fast named-events)
    fsim_add_application_case(
      0 fork app/fork_application_test.cpp
      fsim.application.fork fast fork systemverilog cache debugger)
    fsim_add_application_case(
      0 display app/display_application_test.cpp
      fsim.application.display fast display)
    fsim_add_application_case(
      0 random app/random_application_test.cpp
      fsim.application.random fast random)
    fsim_add_application_case(
      0 plusargs app/plusarg_application_test.cpp
      fsim.application.plusargs fast plusargs)
    fsim_add_application_case(
      0 system_command app/system_command_application_test.cpp
      fsim.application.system_command fast system-command)
    fsim_add_application_case(
      0 stochastic_queues app/stochastic_queue_application_test.cpp
      fsim.application.stochastic_queues fast stochastic-queues)
    fsim_add_application_case(
      0 pla app/pla_application_test.cpp
      fsim.application.pla fast pla)
    fsim_add_application_case(
      0 vcd_control app/vcd_control_application_test.cpp
      fsim.application.vcd_control fast vcd systemverilog)
    fsim_add_application_case(
      0 coverage app/coverage_application_test.cpp
      fsim.application.coverage fast coverage)
    fsim_add_application_case(
      0 assertions app/assertion_application_test.cpp
      fsim.application.assertions fast assertions)
    target_sources(
      fsim_application_tests
      PRIVATE
        app/assertion_application_checker.cpp
        app/assertion_application_advanced_test.cpp
        app/assertion_application_controls_coverage.cpp)
    fsim_add_application_case(
      0 line_directives app/line_directive_application_test.cpp
      fsim.application.line_directives fast line-directives)
    fsim_add_application_case(
      0 time app/time_application_test.cpp
      fsim.application.time fast time)
    fsim_add_application_case(
      0 delay_modes app/delay_mode_application_test.cpp
      fsim.application.delay_modes fast delay-modes)
    fsim_add_application_case(
      0 transition_delays app/transition_delay_application_test.cpp
      fsim.application.transition_delays fast transition-delays)
    fsim_add_application_case(
      0 procedural_assignments app/procedural_assignment_application_test.cpp
      fsim.application.procedural_assignments fast procedural-assignments)
    fsim_add_application_case(
      0 resolution app/resolution_application_test.cpp
      fsim.application.resolution fast resolution mixed-language)

    fsim_add_application_case(
      1 sv_parameter_sizing app/sv_parameter_sizing_application_test.cpp
      fsim.application.sv_parameter_sizing fast parameters systemverilog)
    fsim_add_application_case(
      1 sv_type_parameters app/sv_type_parameter_application_test.cpp
      fsim.application.sv_type_parameters fast parameters systemverilog)
    fsim_add_application_case(
      1 sv_string_parameters app/sv_string_parameter_application_test.cpp
      fsim.application.sv_string_parameters fast parameters strings systemverilog)
    fsim_add_application_case(
      1 sv_interfaces app/sv_interface_application_test.cpp
      fsim.application.sv_interfaces
      fast interfaces packages systemverilog cache debugger vcd)
    fsim_add_application_case(
      1 sv_functions app/sv_function_application_test.cpp
      fsim.application.sv_functions fast functions systemverilog cache)
    fsim_add_application_case(
      1 sv_tasks app/sv_task_application_test.cpp
      fsim.application.sv_tasks fast tasks systemverilog cache)
    fsim_add_application_case(
      1 sv_callable_closure app/sv_callable_closure_application_test.cpp
      fsim.application.sv_callable_closure
      fast functions tasks systemverilog cache debugger vcd)
    fsim_add_application_case(
      1 sv_suspending_tasks app/sv_suspending_task_application_test.cpp
      fsim.application.sv_suspending_tasks
      fast tasks timing systemverilog cache)
    fsim_add_application_case(
      1 sv_mutable_strings app/sv_mutable_string_application_test.cpp
      fsim.application.sv_mutable_strings
      fast strings tasks timing systemverilog cache debugger)
    fsim_add_application_case(
      1 sv_containers app/sv_container_application_test.cpp
      fsim.application.sv_containers
      fast containers tasks timing systemverilog cache)
    fsim_add_application_case(
      1 synchronization app/synchronization_application_test.cpp
      fsim.application.synchronization
      fast synchronization mailbox semaphore systemverilog cache)
    fsim_add_application_case(
      1 ordering_interactions app/ordering_interaction_application_test.cpp
      fsim.application.ordering_interactions
      fast named-events containers ordering shuffle systemverilog cache)
    fsim_add_application_case(
      1 kernel_ownership app/kernel_ownership_application_test.cpp
      fsim.application.kernel_ownership
      fast ordering systemverilog debugger)
    add_test(
      NAME fsim.application.sv_container_capacity
      COMMAND fsim_application_tests_1 sv_container_capacity)
    set_tests_properties(
      fsim.application.sv_container_capacity
      PROPERTIES
        LABELS "fast;containers;systemverilog;llvm"
        TIMEOUT 120)
    fsim_add_application_case(
      1 sv_files app/sv_file_application_test.cpp
      fsim.application.sv_files
      fast files strings tasks timing systemverilog cache debugger)
    fsim_add_application_case(
      1 sv_preprocessor_generate
      app/sv_preprocessor_generate_application_test.cpp
      fsim.application.sv_preprocessor_generate
      fast preprocessor generate systemverilog)
    fsim_add_application_case(
      1 sv_aggregate_multidimensional
      app/sv_aggregate_multidimensional_application_test.cpp
      fsim.application.sv_aggregate_multidimensional
      fast aggregates containers systemverilog cache debugger)
    fsim_add_application_case(
      1 sv_conformance app/sv_conformance_application_test.cpp
      fsim.application.sv_conformance
      fast conformance systemverilog expressions statements processes
      functions tasks timing assertions strings files containers memories
      cache llvm)

    fsim_add_application_case(
      2 vhdl_type_generics app/vhdl_type_generic_application_test.cpp
      fsim.application.vhdl_type_generics fast generics vhdl cache hierarchy)
    fsim_add_application_case(
      2 vhdl_function_generics app/vhdl_function_generic_application_test.cpp
      fsim.application.vhdl_function_generics
      fast functions generics vhdl cache hierarchy)
    fsim_add_application_case(
      2 vhdl_overloads app/vhdl_overload_application_test.cpp
      fsim.application.vhdl_overloads
      fast functions procedures packages vhdl cache)
    fsim_add_application_case(
      2 vhdl_procedure_generics app/vhdl_procedure_generic_application_test.cpp
      fsim.application.vhdl_procedure_generics
      fast procedures generics vhdl cache hierarchy)
    fsim_add_application_case(
      2 vhdl_procedure_waits app/vhdl_procedure_wait_application_test.cpp
      fsim.application.vhdl_procedure_waits
      fast procedures timing vhdl llvm)
    fsim_add_application_case(
      2 vhdl_package_generics app/vhdl_package_generic_application_test.cpp
      fsim.application.vhdl_package_generics
      fast packages functions procedures generics vhdl cache hierarchy)
    fsim_add_application_case(
      2 vhdl_generic_subprograms
      app/vhdl_generic_subprogram_application_test.cpp
      fsim.application.vhdl_generic_subprograms
      fast functions procedures generics vhdl cache hierarchy)
    fsim_add_application_case(
      2 vhdl_configurations app/vhdl_configuration_application_test.cpp
      fsim.application.vhdl_configurations
      fast configurations vhdl cache hierarchy debugger)
    fsim_add_application_case(
      2 vhdl_analysis_order app/vhdl_analysis_order_application_test.cpp
      fsim.application.vhdl_analysis_order
      fast analysis-order packages contexts configurations vhdl)
    fsim_add_application_case(
      2 vhdl_psl app/vhdl_psl_application_test.cpp
      fsim.application.vhdl_psl
      fast vhdl psl timing llvm cache)
    fsim_add_application_case(
      2 vhdl_components app/vhdl_component_application_test.cpp
      fsim.application.vhdl_components
      fast components vhdl cache hierarchy debugger)
    fsim_add_application_case(
      2 vhdl_integer_shifts app/vhdl_integer_shift_application_test.cpp
      fsim.application.vhdl_integer_shifts fast vhdl integer expressions)
    fsim_add_application_case(
      2 vhdl_logic9 app/vhdl_logic9_application_test.cpp
      fsim.application.vhdl_logic9 fast vhdl logic9 resolution)
    fsim_add_application_case(
      2 vhdl_numeric app/vhdl_numeric_application_test.cpp
      fsim.application.vhdl_numeric fast vhdl packages numeric)
    fsim_add_application_case(
      2 vhdl_2019_integer app/vhdl_2019_integer_application_test.cpp
      fsim.application.vhdl_2019_integer
      fast vhdl vhdl2019 integer llvm cache)
    fsim_add_application_case(
      2 vhdl_fixed app/vhdl_fixed_application_test.cpp
      fsim.application.vhdl_fixed fast vhdl packages fixed)
    fsim_add_application_case(
      2 vhdl_float app/vhdl_float_application_test.cpp
      fsim.application.vhdl_float fast vhdl packages floating)
    fsim_add_application_case(
      2 vhdl_ieee_integration app/vhdl_ieee_integration_application_test.cpp
      fsim.application.vhdl_ieee_integration
      fast vhdl packages contexts integration)
    target_sources(
      fsim_application_tests_2
      PRIVATE app/vhdl_ieee_integration_vhdl2019.cpp)
    fsim_add_application_case(
      2 vhdl_vital_delays app/vhdl_vital_delay_application_test.cpp
      fsim.application.vhdl_vital_delays
      fast vhdl vital timing delay llvm cache vcd)
    fsim_add_application_case(
      2 vhdl_records app/vhdl_record_application_test.cpp
      fsim.application.vhdl_records fast vhdl records logic9)
    fsim_add_application_case(
      2 vhdl_package_records app/vhdl_package_record_application_test.cpp
      fsim.application.vhdl_package_records fast vhdl records packages logic9)

    fsim_add_application_case(
      3 vhdl_record_aggregates app/vhdl_record_aggregate_application_test.cpp
      fsim.application.vhdl_record_aggregates
      fast vhdl records aggregates packages logic9)
    fsim_add_application_case(
      3 vhdl_subtypes app/vhdl_subtype_application_test.cpp
      fsim.application.vhdl_subtypes
      fast vhdl subtypes packages hierarchy integer logic9)
    fsim_add_application_case(
      3 vhdl_enumerations app/vhdl_enumeration_application_test.cpp
      fsim.application.vhdl_enumerations
      fast vhdl enumerations packages hierarchy cache vcd)
    fsim_add_application_case(
      3 vhdl_arrays app/vhdl_array_application_test.cpp
      fsim.application.vhdl_arrays
      fast vhdl arrays packages hierarchy cache vcd)
    fsim_add_application_case(
      3 vhdl_attributes app/vhdl_attribute_application_test.cpp
      fsim.application.vhdl_attributes
      fast vhdl attributes arrays enumerations integer cache)
    fsim_add_application_case(
      3 vhdl_composite_operations
      app/vhdl_composite_operation_application_test.cpp
      fsim.application.vhdl_composite_operations
      fast vhdl records arrays expressions cache)
    fsim_add_application_case(
      3 vhdl_advanced_types
      app/vhdl_advanced_type_application_test.cpp
      fsim.application.vhdl_advanced_types
      fast vhdl access protected physical cache debugger vcd)
    fsim_add_application_case(
      3 run_state app/run_state_application_test.cpp
      fsim.application.run_state fast save-restart)
    fsim_add_application_case(
      3 vhdl_projected app/vhdl_projected_application_test.cpp
      fsim.application.vhdl_projected fast vhdl projected-waveforms)
    fsim_add_application_case(
      3 systemc_datatypes app/systemc_datatype_application_test.cpp
      fsim.application.systemc_datatypes fast systemc datatypes)
    fsim_add_application_case(
      3 systemc_tlm1 app/systemc_tlm_application_test.cpp
      fsim.application.systemc_tlm1
      fast systemc accellera tlm tlm1 tlm2 fifo socket blocking nonblocking
      dmi debug extensions quantum transport analysis cache)
    fsim_add_application_case(
      3 mixed_conversions app/mixed_conversion_application_test.cpp
      fsim.application.mixed_conversions
      fast mixed-language conversions cache debugger vcd hir differential
      object library design artifact determinism)
    fsim_add_application_case(
      3 typed_boundaries app/typed_boundary_application_test.cpp
      fsim.application.typed_boundaries
      fast semantic hir designir vhdl systemverilog mixed-language systemc
      cache debugger vcd portability)

    set_tests_properties(
      fsim.application.scoped_locals
      PROPERTIES TIMEOUT 60
    )
    set_tests_properties(
      fsim.application.systemc_matrix
      PROPERTIES TIMEOUT 60
    )
    set_tests_properties(
      fsim.application.sv_containers
      PROPERTIES TIMEOUT 1200
    )
    set_tests_properties(
      fsim.application.vhdl_psl
      PROPERTIES TIMEOUT 1200
    )
    set_tests_properties(
      fsim.application.artifact_phases
      fsim.application.typed_boundaries
      PROPERTIES TIMEOUT 1200
    )
    if(
      WIN32
      AND (
        MSVC
        OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
      )
    )
      set_tests_properties(
        fsim.application
        PROPERTIES TIMEOUT 600
      )
    endif()

    if(FSIM_WITH_TCL)
      fsim_add_application_case(
        3 tcl app/tcl_application_test.cpp
        fsim.application.tcl fast tcl)
      if(FSIM_WITH_BUNDLED_TCL)
        add_test(
          NAME fsim.tcl.fetched-relocation
          COMMAND
            "${CMAKE_COMMAND}"
            "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
            "-DFSIM_TCL_LIBRARY_DIR=${FSIM_FETCHED_TCL_LIBRARY_DIR}"
            "-DFSIM_TCL_LIBRARY_VERSION=${FSIM_TCL_LIBRARY_VERSION}"
            "-DFSIM_STAGE_DIR=${CMAKE_CURRENT_BINARY_DIR}/fetched-tcl-stage"
            "-DFSIM_SYSTEMC_BRIDGE_LIBRARY=$<TARGET_FILE:fsim_systemc_accellera_runtime>"
            "-DFSIM_SYSTEMC_UPSTREAM_LIBRARY=$<TARGET_FILE:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>"
            -P
            "${PROJECT_SOURCE_DIR}/cmake/CheckFetchedTclRelocation.cmake"
        )
        set_tests_properties(
          fsim.tcl.fetched-relocation
          PROPERTIES LABELS "fast;tcl;cmake"
        )
      endif()
    endif()
  else()
  add_executable(
    fsim_expression_application_tests
    app/expression_application_test.cpp
    app/expression_application_advanced_test.cpp
  )
  fsim_configure_test(fsim_expression_application_tests)
  target_link_libraries(
    fsim_expression_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.expressions
    fsim_expression_application_tests
    "fast;expressions"
  )

  add_executable(
    fsim_sv_hierarchy_application_tests
    app/sv_hierarchy_application_test.cpp
  )
  fsim_configure_test(fsim_sv_hierarchy_application_tests)
  target_link_libraries(
    fsim_sv_hierarchy_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_hierarchy
    fsim_sv_hierarchy_application_tests
    "fast;systemverilog;hierarchy"
  )

  add_executable(
    fsim_sv_parameter_sizing_application_tests
    app/sv_parameter_sizing_application_test.cpp
  )
  fsim_configure_test(
    fsim_sv_parameter_sizing_application_tests
  )
  target_link_libraries(
    fsim_sv_parameter_sizing_application_tests
    PRIVATE fsim_application
  )
fsim_register_simple_test(
  fsim.application.sv_parameter_sizing
  fsim_sv_parameter_sizing_application_tests
  "fast;parameters;systemverilog"
)

add_executable(
  fsim_sv_type_parameter_application_tests
  app/sv_type_parameter_application_test.cpp
)
fsim_configure_test(fsim_sv_type_parameter_application_tests)
target_link_libraries(
  fsim_sv_type_parameter_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sv_type_parameters
  fsim_sv_type_parameter_application_tests
  "fast;parameters;systemverilog"
)

add_executable(
  fsim_sv_string_parameter_application_tests
  app/sv_string_parameter_application_test.cpp
)
fsim_configure_test(fsim_sv_string_parameter_application_tests)
target_link_libraries(
  fsim_sv_string_parameter_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.sv_string_parameters
  fsim_sv_string_parameter_application_tests
  "fast;parameters;strings;systemverilog"
)

add_executable(
  fsim_vhdl_type_generic_application_tests
  app/vhdl_type_generic_application_test.cpp
)
fsim_configure_test(fsim_vhdl_type_generic_application_tests)
target_link_libraries(
  fsim_vhdl_type_generic_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_type_generics
  fsim_vhdl_type_generic_application_tests
  "fast;generics;vhdl;cache;hierarchy"
)

add_executable(
  fsim_vhdl_function_generic_application_tests
  app/vhdl_function_generic_application_test.cpp
)
fsim_configure_test(fsim_vhdl_function_generic_application_tests)
target_link_libraries(
  fsim_vhdl_function_generic_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_function_generics
  fsim_vhdl_function_generic_application_tests
  "fast;functions;generics;vhdl;cache;hierarchy"
)

add_executable(
  fsim_vhdl_overload_application_tests
  app/vhdl_overload_application_test.cpp
)
fsim_configure_test(fsim_vhdl_overload_application_tests)
target_link_libraries(
  fsim_vhdl_overload_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_overloads
  fsim_vhdl_overload_application_tests
  "fast;functions;procedures;packages;vhdl;cache"
)

add_executable(
  fsim_vhdl_procedure_generic_application_tests
  app/vhdl_procedure_generic_application_test.cpp
)
fsim_configure_test(fsim_vhdl_procedure_generic_application_tests)
target_link_libraries(
  fsim_vhdl_procedure_generic_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_procedure_generics
  fsim_vhdl_procedure_generic_application_tests
  "fast;procedures;generics;vhdl;cache;hierarchy"
)

add_executable(
  fsim_vhdl_procedure_wait_application_tests
  app/vhdl_procedure_wait_application_test.cpp
)
fsim_configure_test(fsim_vhdl_procedure_wait_application_tests)
target_link_libraries(
  fsim_vhdl_procedure_wait_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_procedure_waits
  fsim_vhdl_procedure_wait_application_tests
  "fast;procedures;timing;vhdl;llvm"
)

add_executable(
  fsim_vhdl_package_generic_application_tests
  app/vhdl_package_generic_application_test.cpp
)
fsim_configure_test(fsim_vhdl_package_generic_application_tests)
target_link_libraries(
  fsim_vhdl_package_generic_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_package_generics
  fsim_vhdl_package_generic_application_tests
  "fast;packages;functions;procedures;generics;vhdl;cache;hierarchy"
)

add_executable(
  fsim_vhdl_generic_subprogram_application_tests
  app/vhdl_generic_subprogram_application_test.cpp
)
fsim_configure_test(
  fsim_vhdl_generic_subprogram_application_tests)
target_link_libraries(
  fsim_vhdl_generic_subprogram_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_generic_subprograms
  fsim_vhdl_generic_subprogram_application_tests
  "fast;functions;procedures;generics;vhdl;cache;hierarchy"
)

add_executable(
  fsim_vhdl_configuration_application_tests
  app/vhdl_configuration_application_test.cpp
)
fsim_configure_test(
  fsim_vhdl_configuration_application_tests)
target_link_libraries(
  fsim_vhdl_configuration_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_configurations
  fsim_vhdl_configuration_application_tests
  "fast;configurations;vhdl;cache;hierarchy;debugger"
)

add_executable(
  fsim_vhdl_component_application_tests
  app/vhdl_component_application_test.cpp
)
fsim_configure_test(
  fsim_vhdl_component_application_tests)
target_link_libraries(
  fsim_vhdl_component_application_tests
  PRIVATE fsim_application
)
fsim_register_simple_test(
  fsim.application.vhdl_components
  fsim_vhdl_component_application_tests
  "fast;components;vhdl;cache;hierarchy;debugger"
)

  add_executable(
    fsim_scoped_local_application_tests
    app/scoped_local_application_test.cpp
  )
  fsim_configure_test(fsim_scoped_local_application_tests)
  target_link_libraries(
    fsim_scoped_local_application_tests
    PRIVATE fsim_application
  )
  add_test(
    NAME fsim.application.scoped_locals
    COMMAND fsim_scoped_local_application_tests
  )
  set_tests_properties(
    fsim.application.scoped_locals
    PROPERTIES
      LABELS "fast;scoped-locals"
      TIMEOUT 120
  )

  add_executable(
    fsim_specify_application_tests
    app/specify_application_test.cpp
  )
  fsim_configure_test(fsim_specify_application_tests)
  target_link_libraries(
    fsim_specify_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.specify
    fsim_specify_application_tests
    "fast;specify;timing;systemverilog;vhdl;hierarchy;llvm;debugger;vcd"
  )

  add_executable(
    fsim_call_safe_point_application_tests
    app/call_safe_point_application_test.cpp
  )
  fsim_configure_test(fsim_call_safe_point_application_tests)
  target_link_libraries(
    fsim_call_safe_point_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.call_safe_points
    fsim_call_safe_point_application_tests
    "fast;call-safe-points"
  )

  add_executable(
    fsim_sv_interface_application_tests
    app/sv_interface_application_test.cpp
  )
  fsim_configure_test(fsim_sv_interface_application_tests)
  target_link_libraries(
    fsim_sv_interface_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_interfaces
    fsim_sv_interface_application_tests
    "fast;interfaces;packages;systemverilog;cache;debugger;vcd"
  )

  add_executable(
    fsim_sv_function_application_tests
    app/sv_function_application_test.cpp
  )
  fsim_configure_test(fsim_sv_function_application_tests)
  target_link_libraries(
    fsim_sv_function_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_functions
    fsim_sv_function_application_tests
    "fast;functions;systemverilog;cache"
  )

  add_executable(
    fsim_sv_task_application_tests
    app/sv_task_application_test.cpp
  )
  fsim_configure_test(fsim_sv_task_application_tests)
  target_link_libraries(
    fsim_sv_task_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_tasks
    fsim_sv_task_application_tests
    "fast;tasks;systemverilog;cache"
  )

  add_executable(
    fsim_sv_callable_closure_application_tests
    app/sv_callable_closure_application_test.cpp
  )
  fsim_configure_test(fsim_sv_callable_closure_application_tests)
  target_link_libraries(
    fsim_sv_callable_closure_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_callable_closure
    fsim_sv_callable_closure_application_tests
    "fast;functions;tasks;systemverilog;cache;debugger;vcd"
  )

  add_executable(
    fsim_sv_suspending_task_application_tests
    app/sv_suspending_task_application_test.cpp
  )
  fsim_configure_test(
    fsim_sv_suspending_task_application_tests
  )
  target_link_libraries(
    fsim_sv_suspending_task_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_suspending_tasks
    fsim_sv_suspending_task_application_tests
    "fast;tasks;timing;systemverilog;cache"
  )

  add_executable(
    fsim_sv_mutable_string_application_tests
    app/sv_mutable_string_application_test.cpp
  )
  fsim_configure_test(
    fsim_sv_mutable_string_application_tests
  )
  target_link_libraries(
    fsim_sv_mutable_string_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_mutable_strings
    fsim_sv_mutable_string_application_tests
    "fast;strings;tasks;timing;systemverilog;cache;debugger"
  )

  add_executable(
    fsim_sv_container_application_tests
    app/sv_container_application_test.cpp
  )
  fsim_configure_test(fsim_sv_container_application_tests)
  target_link_libraries(
    fsim_sv_container_application_tests
    PRIVATE fsim_application
  )
  add_test(
    NAME fsim.application.sv_containers
    COMMAND fsim_sv_container_application_tests
  )
  add_test(
    NAME fsim.application.sv_container_capacity
    COMMAND fsim_sv_container_application_tests capacity
  )
  set_tests_properties(
    fsim.application.sv_container_capacity
    PROPERTIES
      LABELS "fast;containers;systemverilog;llvm"
      TIMEOUT 60
  )
  set_tests_properties(
    fsim.application.sv_containers
    PROPERTIES
      LABELS "fast;containers;tasks;timing;systemverilog;cache"
      # LLVM-disabled sanitizer builds retain one complete semantic/debugger
      # pass and avoid redundant compiled/O2 aliases. Twenty minutes preserves
      # hosted-runner headroom while keeping future stalls diagnostic.
      TIMEOUT 1200
  )

  add_executable(
    fsim_sv_file_application_tests
    app/sv_file_application_test.cpp
  )
  fsim_configure_test(fsim_sv_file_application_tests)
  target_link_libraries(
    fsim_sv_file_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_files
    fsim_sv_file_application_tests
    "fast;files;strings;tasks;timing;systemverilog;cache;debugger"
  )

  add_executable(
    fsim_named_event_application_tests
    app/named_event_application_test.cpp
  )
  fsim_configure_test(fsim_named_event_application_tests)
  target_link_libraries(
    fsim_named_event_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.named_events
    fsim_named_event_application_tests
    "fast;named-events"
  )

  add_executable(
    fsim_fork_application_tests
    app/fork_application_test.cpp
  )
  fsim_configure_test(fsim_fork_application_tests)
  target_link_libraries(
    fsim_fork_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.fork
    fsim_fork_application_tests
    "fast;fork;systemverilog;cache;debugger"
  )

  add_executable(
    fsim_synchronization_application_tests
    app/synchronization_application_test.cpp
  )
  fsim_configure_test(fsim_synchronization_application_tests)
  target_link_libraries(
    fsim_synchronization_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.synchronization
    fsim_synchronization_application_tests
    "fast;synchronization;mailbox;semaphore;systemverilog;cache"
  )

  add_executable(
    fsim_ordering_interaction_application_tests
    app/ordering_interaction_application_test.cpp
  )
  fsim_configure_test(fsim_ordering_interaction_application_tests)
  target_link_libraries(
    fsim_ordering_interaction_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.ordering_interactions
    fsim_ordering_interaction_application_tests
    "fast;named-events;containers;ordering;shuffle;systemverilog;cache"
  )

  add_executable(
    fsim_kernel_ownership_application_tests
    app/kernel_ownership_application_test.cpp
  )
  fsim_configure_test(fsim_kernel_ownership_application_tests)
  target_link_libraries(
    fsim_kernel_ownership_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.kernel_ownership
    fsim_kernel_ownership_application_tests
    "fast;ordering;systemverilog;debugger"
  )

  add_executable(
    fsim_display_application_tests
    app/display_application_test.cpp
  )
  fsim_configure_test(fsim_display_application_tests)
  target_link_libraries(
    fsim_display_application_tests
    PRIVATE ${FSIM_CLI_LIBRARY}
  )
  fsim_register_simple_test(
    fsim.application.display
    fsim_display_application_tests
    "fast;display"
  )

  add_executable(
    fsim_random_application_tests
    app/random_application_test.cpp
  )
  fsim_configure_test(fsim_random_application_tests)
  target_link_libraries(
    fsim_random_application_tests
    PRIVATE ${FSIM_CLI_LIBRARY}
  )
  fsim_register_simple_test(
    fsim.application.random
    fsim_random_application_tests
    "fast;random"
  )

  add_executable(
    fsim_plusarg_application_tests
    app/plusarg_application_test.cpp
  )
  fsim_configure_test(fsim_plusarg_application_tests)
  target_link_libraries(
    fsim_plusarg_application_tests
    PRIVATE ${FSIM_CLI_LIBRARY}
  )
  fsim_register_simple_test(
    fsim.application.plusargs
    fsim_plusarg_application_tests
    "fast;plusargs"
  )

  add_executable(
    fsim_system_command_application_tests
    app/system_command_application_test.cpp
  )
  fsim_configure_test(fsim_system_command_application_tests)
  target_link_libraries(
    fsim_system_command_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.system_command
    fsim_system_command_application_tests
    "fast;system-command"
  )

  add_executable(
    fsim_stochastic_queue_application_tests
    app/stochastic_queue_application_test.cpp
  )
  fsim_configure_test(fsim_stochastic_queue_application_tests)
  target_link_libraries(
    fsim_stochastic_queue_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.stochastic_queues
    fsim_stochastic_queue_application_tests
    "fast;stochastic-queues"
  )

  add_executable(
    fsim_pla_application_tests
    app/pla_application_test.cpp
  )
  fsim_configure_test(fsim_pla_application_tests)
  target_link_libraries(
    fsim_pla_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.pla
    fsim_pla_application_tests
    "fast;pla"
  )

  add_executable(
    fsim_vcd_control_application_tests
    app/vcd_control_application_test.cpp
  )
  fsim_configure_test(fsim_vcd_control_application_tests)
  target_link_libraries(
    fsim_vcd_control_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vcd_control
    fsim_vcd_control_application_tests
    "fast;vcd;systemverilog"
  )

  add_executable(
    fsim_coverage_application_tests
    app/coverage_application_test.cpp
  )
  fsim_configure_test(fsim_coverage_application_tests)
  target_link_libraries(
    fsim_coverage_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.coverage
    fsim_coverage_application_tests
    "fast;coverage"
  )

  add_executable(
    fsim_assertion_application_tests
    app/assertion_application_checker.cpp
    app/assertion_application_controls_coverage.cpp
    app/assertion_application_advanced_test.cpp
    app/assertion_application_test.cpp
  )
  fsim_configure_test(fsim_assertion_application_tests)
  target_link_libraries(
    fsim_assertion_application_tests
    PRIVATE ${FSIM_CLI_LIBRARY}
  )
  fsim_register_simple_test(
    fsim.application.assertions
    fsim_assertion_application_tests
    "fast;assertions"
  )

  add_executable(
    fsim_line_directive_application_tests
    app/line_directive_application_test.cpp
  )
  fsim_configure_test(fsim_line_directive_application_tests)
  target_link_libraries(
    fsim_line_directive_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.line_directives
    fsim_line_directive_application_tests
    "fast;line-directives"
  )

  add_executable(
    fsim_sv_preprocessor_generate_application_tests
    app/sv_preprocessor_generate_application_test.cpp
  )
  fsim_configure_test(
    fsim_sv_preprocessor_generate_application_tests
  )
  target_link_libraries(
    fsim_sv_preprocessor_generate_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_preprocessor_generate
    fsim_sv_preprocessor_generate_application_tests
    "fast;preprocessor;generate;systemverilog"
  )

  add_executable(
    fsim_sv_aggregate_multidimensional_application_tests
    app/sv_aggregate_multidimensional_application_test.cpp
  )
  fsim_configure_test(
    fsim_sv_aggregate_multidimensional_application_tests
  )
  target_link_libraries(
    fsim_sv_aggregate_multidimensional_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.sv_aggregate_multidimensional
    fsim_sv_aggregate_multidimensional_application_tests
    "fast;aggregates;containers;systemverilog;cache;debugger"
  )

  add_executable(
    fsim_time_application_tests
    app/time_application_test.cpp
  )
  fsim_configure_test(fsim_time_application_tests)
  target_link_libraries(
    fsim_time_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.time
    fsim_time_application_tests
    "fast;time"
  )

  add_executable(
    fsim_delay_mode_application_tests
    app/delay_mode_application_test.cpp
  )
  fsim_configure_test(fsim_delay_mode_application_tests)
  target_link_libraries(
    fsim_delay_mode_application_tests
    PRIVATE
      ${FSIM_CLI_LIBRARY}
      fsim_cli
  )
  fsim_register_simple_test(
    fsim.application.delay_modes
    fsim_delay_mode_application_tests
    "fast;delay-modes"
  )

  add_executable(
    fsim_transition_delay_application_tests
    app/transition_delay_application_test.cpp
  )
  fsim_configure_test(fsim_transition_delay_application_tests)
  target_link_libraries(
    fsim_transition_delay_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.transition_delays
    fsim_transition_delay_application_tests
    "fast;transition-delays"
  )

  add_executable(
    fsim_procedural_assignment_application_tests
    app/procedural_assignment_application_test.cpp
  )
  fsim_configure_test(fsim_procedural_assignment_application_tests)
  target_link_libraries(
    fsim_procedural_assignment_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.procedural_assignments
    fsim_procedural_assignment_application_tests
    "fast;procedural-assignments"
  )

  add_executable(
    fsim_resolution_application_tests
    app/resolution_application_test.cpp
  )
  fsim_configure_test(fsim_resolution_application_tests)
  target_link_libraries(
    fsim_resolution_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.resolution
    fsim_resolution_application_tests
    "fast;resolution;mixed-language"
  )

  add_executable(
    fsim_mixed_conversion_application_tests
    app/mixed_conversion_application_test.cpp
  )
  fsim_configure_test(fsim_mixed_conversion_application_tests)
  target_link_libraries(
    fsim_mixed_conversion_application_tests
    PRIVATE fsim_application
  )
  add_test(
    NAME fsim.application.mixed_conversions
    COMMAND fsim_mixed_conversion_application_tests
  )
  set(
    fsim_mixed_conversion_labels
    fast mixed-language conversions cache debugger vcd hir differential
    object library design artifact determinism
  )
  set_tests_properties(
    fsim.application.mixed_conversions
    PROPERTIES
      LABELS "${fsim_mixed_conversion_labels}"
  )

  add_executable(
    fsim_typed_boundary_application_tests
    app/typed_boundary_application_test.cpp
  )
  fsim_configure_test(fsim_typed_boundary_application_tests)
  target_link_libraries(
    fsim_typed_boundary_application_tests
    PRIVATE fsim_application
  )
  add_test(
    NAME fsim.application.typed_boundaries
    COMMAND fsim_typed_boundary_application_tests
  )
  set_tests_properties(
    fsim.application.typed_boundaries
    PROPERTIES
      LABELS
        "fast;semantic;hir;designir;vhdl;systemverilog;mixed-language;systemc;cache;debugger;vcd;portability"
      TIMEOUT 1200
  )

  add_executable(
    fsim_systemc_datatype_application_tests
    app/systemc_datatype_application_test.cpp
  )
  fsim_configure_test(fsim_systemc_datatype_application_tests)
  target_link_libraries(
    fsim_systemc_datatype_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.systemc_datatypes
    fsim_systemc_datatype_application_tests
    "fast;systemc;datatypes"
  )

  add_executable(
    fsim_systemc_tlm1_application_tests
    app/systemc_tlm_application_test.cpp
  )
  fsim_configure_test(fsim_systemc_tlm1_application_tests)
  target_link_libraries(
    fsim_systemc_tlm1_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.systemc_tlm1
    fsim_systemc_tlm1_application_tests
    "fast;systemc;accellera;tlm;tlm1;tlm2;fifo;socket;blocking;nonblocking;dmi;debug;extensions;quantum;transport;analysis;cache"
  )

  add_executable(
    fsim_vhdl_integer_shift_application_tests
    app/vhdl_integer_shift_application_test.cpp
  )
  fsim_configure_test(
    fsim_vhdl_integer_shift_application_tests
  )
  target_link_libraries(
    fsim_vhdl_integer_shift_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_integer_shifts
    fsim_vhdl_integer_shift_application_tests
    "fast;vhdl;integer;expressions"
  )

  add_executable(
    fsim_vhdl_logic9_application_tests
    app/vhdl_logic9_application_test.cpp
  )
  fsim_configure_test(
    fsim_vhdl_logic9_application_tests
  )
  target_link_libraries(
    fsim_vhdl_logic9_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_logic9
    fsim_vhdl_logic9_application_tests
    "fast;vhdl;logic9;resolution"
  )

  add_executable(
    fsim_vhdl_record_application_tests
    app/vhdl_record_application_test.cpp
  )
  fsim_configure_test(
    fsim_vhdl_record_application_tests
  )
  target_link_libraries(
    fsim_vhdl_record_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_records
    fsim_vhdl_record_application_tests
    "fast;vhdl;records;logic9"
  )

  add_executable(
    fsim_vhdl_package_record_application_tests
    app/vhdl_package_record_application_test.cpp
  )
  fsim_configure_test(
    fsim_vhdl_package_record_application_tests
  )
  target_link_libraries(
    fsim_vhdl_package_record_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_package_records
    fsim_vhdl_package_record_application_tests
    "fast;vhdl;records;packages;logic9"
  )

  add_executable(
    fsim_vhdl_record_aggregate_application_tests
    app/vhdl_record_aggregate_application_test.cpp
  )
  fsim_configure_test(
    fsim_vhdl_record_aggregate_application_tests
  )
  target_link_libraries(
    fsim_vhdl_record_aggregate_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_record_aggregates
    fsim_vhdl_record_aggregate_application_tests
    "fast;vhdl;records;aggregates;packages;logic9"
  )

  add_executable(
    fsim_vhdl_subtype_application_tests
    app/vhdl_subtype_application_test.cpp
  )
  fsim_configure_test(
    fsim_vhdl_subtype_application_tests
  )
  target_link_libraries(
    fsim_vhdl_subtype_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_subtypes
    fsim_vhdl_subtype_application_tests
    "fast;vhdl;subtypes;packages;hierarchy;integer;logic9"
  )

  add_executable(
    fsim_vhdl_enumeration_application_tests
    app/vhdl_enumeration_application_test.cpp
  )
  fsim_configure_test(
    fsim_vhdl_enumeration_application_tests
  )
  target_link_libraries(
    fsim_vhdl_enumeration_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_enumerations
    fsim_vhdl_enumeration_application_tests
    "fast;vhdl;enumerations;packages;hierarchy;cache;vcd"
  )

  add_executable(
    fsim_vhdl_array_application_tests
    app/vhdl_array_application_test.cpp
  )
  fsim_configure_test(
    fsim_vhdl_array_application_tests
  )
  target_link_libraries(
    fsim_vhdl_array_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_arrays
    fsim_vhdl_array_application_tests
    "fast;vhdl;arrays;packages;hierarchy;cache;vcd"
  )

  add_executable(
    fsim_vhdl_attribute_application_tests
    app/vhdl_attribute_application_test.cpp
  )
  fsim_configure_test(fsim_vhdl_attribute_application_tests)
  target_link_libraries(
    fsim_vhdl_attribute_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_attributes
    fsim_vhdl_attribute_application_tests
    "fast;vhdl;attributes;arrays;enumerations;integer;cache"
  )

  add_executable(
    fsim_vhdl_composite_operation_application_tests
    app/vhdl_composite_operation_application_test.cpp
  )
  fsim_configure_test(fsim_vhdl_composite_operation_application_tests)
  target_link_libraries(
    fsim_vhdl_composite_operation_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_composite_operations
    fsim_vhdl_composite_operation_application_tests
    "fast;vhdl;records;arrays;expressions;cache"
  )

  # #128: save and restore of a running simulation on the reference evaluator
  # and on engine v4.
  add_executable(
    fsim_run_state_application_tests
    app/run_state_application_test.cpp
  )
  fsim_configure_test(fsim_run_state_application_tests)
  target_link_libraries(
    fsim_run_state_application_tests
    PRIVATE fsim_application fsim_boost_pfr_headers
  )
  fsim_register_simple_test(
    fsim.application.run_state
    fsim_run_state_application_tests
    "fast;save-restart"
  )

  add_executable(
    fsim_vhdl_projected_application_tests
    app/vhdl_projected_application_test.cpp
  )
  fsim_configure_test(fsim_vhdl_projected_application_tests)
  target_link_libraries(
    fsim_vhdl_projected_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_projected
    fsim_vhdl_projected_application_tests
    "fast;vhdl;projected-waveforms"
  )

  add_executable(
    fsim_vhdl_advanced_type_application_tests
    app/vhdl_advanced_type_application_test.cpp
  )
  fsim_configure_test(fsim_vhdl_advanced_type_application_tests)
  target_link_libraries(
    fsim_vhdl_advanced_type_application_tests
    PRIVATE fsim_application
  )
  fsim_register_simple_test(
    fsim.application.vhdl_advanced_types
    fsim_vhdl_advanced_type_application_tests
    "fast;vhdl;access;protected;physical;cache;debugger;vcd"
  )

  add_executable(
    fsim_application_tests
    app/application_test.cpp
    app/application_test_artifact_phases.cpp
    app/application_test_artifact_verilog.cpp
    app/application_test_cli.cpp
    app/application_test_cli_trace.cpp
    app/application_test_fixture.cpp
    app/application_test_mixed.cpp
    app/application_test_multiple_roots.cpp
    app/application_test_non_project_cli.cpp
    app/application_test_simulation.cpp
    app/application_test_classes.cpp
    app/application_test_uvm_virtual.cpp
    app/application_test_source_updates.cpp
    app/application_test_sources_common.cpp
    app/application_test_sources_mixed.cpp
    app/application_test_sources_systemc.cpp
    app/application_test_specialization.cpp
    app/application_test_support.cpp
    app/application_test_systemc.cpp
    app/application_test_systemc_scheduling.cpp
  )
  fsim_configure_test(fsim_application_tests)
  target_link_libraries(fsim_application_tests PRIVATE fsim_application)
  add_test(NAME fsim.application COMMAND fsim_application_tests)
  add_test(
    NAME fsim.application.class_hir_failure_routes
    COMMAND fsim_application_tests class_hir_failure_routes
  )
  set_tests_properties(
    fsim.application.class_hir_failure_routes
    PROPERTIES LABELS "fast;class;hir;exception;llvm"
  )
  add_test(
    NAME fsim.application.class_hir_reports
    COMMAND fsim_application_tests class_hir_reports
  )
  set_tests_properties(
    fsim.application.class_hir_reports
    PROPERTIES LABELS "fast;class;hir;report;exception;llvm"
  )
  set_tests_properties(fsim.application PROPERTIES TIMEOUT 1200)
  if(
    WIN32
    AND (
      MSVC
      OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
    )
  )
    set_tests_properties(
      fsim.application
      PROPERTIES TIMEOUT 600
    )
  endif()

  if(FSIM_WITH_TCL)
    add_executable(
      fsim_tcl_application_tests
      app/tcl_application_test.cpp
    )
    fsim_configure_test(fsim_tcl_application_tests)
    target_link_libraries(
      fsim_tcl_application_tests
      PRIVATE fsim_tcl
    )
    fsim_register_simple_test(
      fsim.application.tcl
      fsim_tcl_application_tests
      "fast;tcl"
    )
    if(FSIM_WITH_BUNDLED_TCL)
      add_test(
        NAME fsim.tcl.fetched-relocation
        COMMAND
          "${CMAKE_COMMAND}"
          "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
          "-DFSIM_TCL_LIBRARY_DIR=${FSIM_FETCHED_TCL_LIBRARY_DIR}"
          "-DFSIM_TCL_LIBRARY_VERSION=${FSIM_TCL_LIBRARY_VERSION}"
          "-DFSIM_STAGE_DIR=${CMAKE_CURRENT_BINARY_DIR}/fetched-tcl-stage"
          "-DFSIM_SYSTEMC_BRIDGE_LIBRARY=$<TARGET_FILE:fsim_systemc_accellera_runtime>"
          "-DFSIM_SYSTEMC_UPSTREAM_LIBRARY=$<TARGET_FILE:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>"
          -P
          "${PROJECT_SOURCE_DIR}/cmake/CheckFetchedTclRelocation.cmake"
      )
      set_tests_properties(
        fsim.tcl.fetched-relocation
        PROPERTIES LABELS "fast;tcl;cmake"
      )
    endif()
  endif()

  endif()

  if(FSIM_ENABLE_ALLOCATION_PROFILING)
    add_executable(
      fsim_allocation_profile_tests
      app/allocation_profile_test.cpp
      ${PROJECT_SOURCE_DIR}/src/app/allocation_profile.cpp
      ${PROJECT_SOURCE_DIR}/src/app/allocation_profile_global_new.cpp
    )
    fsim_configure_test(fsim_allocation_profile_tests)
    target_include_directories(
      fsim_allocation_profile_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
    add_test(
      NAME fsim.application.allocation_profile
      COMMAND fsim_allocation_profile_tests)
    set_tests_properties(
      fsim.application.allocation_profile
      PROPERTIES LABELS "fast;application;allocation;portability")
  endif()

  add_executable(
    fsim_cli_diagnostic_color_tests
    app/cli_diagnostic_color_test.cpp
  )
  fsim_configure_test(fsim_cli_diagnostic_color_tests)
  target_link_libraries(fsim_cli_diagnostic_color_tests PRIVATE fsim_cli)
  fsim_register_simple_test(
    fsim.cli.diagnostic-color
    fsim_cli_diagnostic_color_tests
    "fast;cli;diagnostic")

  if(FSIM_WITH_TCL)
    add_executable(fsim_tcl_completion_tests app/tcl_completion_test.cpp)
    fsim_configure_test(fsim_tcl_completion_tests)
    target_include_directories(
      fsim_tcl_completion_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/app")
    target_link_libraries(fsim_tcl_completion_tests PRIVATE fsim_tcl)
    fsim_register_simple_test(
      fsim.application.tcl-completion
      fsim_tcl_completion_tests
      "fast;tcl;completion")

    foreach(tcl_case IN ITEMS
        references workspace_commands object_commands debugger_commands
        debugger_owned_signals completion_adapter console transcript)
      add_executable(
        fsim_tcl_${tcl_case}_tests
        "app/tcl_${tcl_case}_test.cpp"
      )
      fsim_configure_test(fsim_tcl_${tcl_case}_tests)
      target_include_directories(
        fsim_tcl_${tcl_case}_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/app")
      target_link_libraries(fsim_tcl_${tcl_case}_tests PRIVATE fsim_tcl)
      if(tcl_case STREQUAL "completion_adapter")
        # A static Tcl lives inside the shared fsim_tcl, which
        # exports its API; a second copy would split the interpreter state.
        get_target_property(tcl_type fsim_tcl_dependency TYPE)
        get_target_property(tcl_location fsim_tcl_dependency IMPORTED_LOCATION)
        if(FSIM_SUBSYSTEM_LIBRARY_TYPE STREQUAL "SHARED"
            AND (tcl_type STREQUAL "STATIC_LIBRARY" OR tcl_location MATCHES "\\.a$"))
          target_include_directories(fsim_tcl_completion_adapter_tests PRIVATE
            $<TARGET_PROPERTY:fsim_tcl_dependency,INTERFACE_INCLUDE_DIRECTORIES>)
          target_compile_definitions(fsim_tcl_completion_adapter_tests PRIVATE
            $<TARGET_PROPERTY:fsim_tcl_dependency,INTERFACE_COMPILE_DEFINITIONS>)
        else()
          target_link_libraries(
            fsim_tcl_completion_adapter_tests PRIVATE fsim_tcl_dependency)
        endif()
      endif()
      if(tcl_case STREQUAL "debugger_commands"
          OR tcl_case STREQUAL "debugger_owned_signals")
        add_test(
          NAME fsim.application.tcl-${tcl_case}
          COMMAND "${CMAKE_COMMAND}"
            "-DFSIM_TEST_EXECUTABLE=$<TARGET_FILE:fsim_tcl_${tcl_case}_tests>"
            "-DFSIM_TEST_WORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}"
            -P "${PROJECT_SOURCE_DIR}/cmake/RunTclDebuggerTest.cmake")
        set_tests_properties(fsim.application.tcl-${tcl_case}
          PROPERTIES LABELS "fast;tcl")
      else()
        fsim_register_simple_test(
          fsim.application.tcl-${tcl_case}
          fsim_tcl_${tcl_case}_tests
          "fast;tcl")
      endif()
    endforeach()
  endif()

  add_executable(
    fsim_api_tests
    api/api_test.cpp
    api/api_systemc_test.cpp
    api/api_mapped_library_test.cpp
    api/api_multiple_root_test.cpp
    api/api_lexical_scope_test.cpp
    api/api_sdf_vital_test.cpp
  )
  fsim_configure_test(fsim_api_tests)
  target_link_libraries(
    fsim_api_tests PRIVATE fsim_api fsim_application ${FSIM_CLI_LIBRARY})
  add_test(NAME fsim.api COMMAND fsim_api_tests)
  set_tests_properties(fsim.api PROPERTIES TIMEOUT 120)

  add_executable(fsim_schema_identity_test api/schema_identity_test.cpp)
  fsim_configure_test(fsim_schema_identity_test)
  target_include_directories(
    fsim_schema_identity_test PRIVATE "${PROJECT_SOURCE_DIR}/src/compiler"
  )
  fsim_register_simple_test(
    fsim.schema-identity
    fsim_schema_identity_test
    "abi;schema;artifact;checkpoint;positive;fast"
  )

  add_executable(
    fsim_release_assertion_witness
    cmake/release_assertion_witness.cpp
  )
  fsim_configure_test(fsim_release_assertion_witness)
  fsim_register_simple_test(
    fsim.contract.release-test-assertions
    fsim_release_assertion_witness
    "contract;release;assertion;cmake;positive;fast"
  )

  add_executable(fsim_api_header_c_test api/api_header_c_test.c)
  target_compile_features(fsim_api_header_c_test PRIVATE c_std_11)
  target_link_libraries(fsim_api_header_c_test PRIVATE fsim_api)
  set_target_properties(
    fsim_api_header_c_test
    PROPERTIES LINKER_LANGUAGE CXX
  )
  fsim_configure_test_platform(fsim_api_header_c_test)
  add_test(NAME fsim.api.c_header COMMAND fsim_api_header_c_test)

  add_executable(
    fsim_api_abi_tests
    api/api_abi_c_test.c
    api/api_abi_cpp_test.cpp
  )
  target_compile_features(
    fsim_api_abi_tests
    PRIVATE c_std_11 cxx_std_20
  )
  target_link_libraries(fsim_api_abi_tests PRIVATE fsim_api)
  fsim_configure_test(fsim_api_abi_tests)
  fsim_register_simple_test(
    fsim.api.abi
    fsim_api_abi_tests
    "api;abi;c;cxx;runtime;positive;negative;fast"
  )

  if(WIN32)
    # The API tests load libfsim_api from beside themselves.
    fsim_copy_library_beside(fsim_api fsim_api_tests
      fsim_api_header_c_test fsim_api_abi_tests)
  endif()

  # Batch 188A Change 19 is an inventory over existing focused tests. Keep the
  # selection as a label so CTest schedules each test directly and reports its
  # own failure instead of hiding the matrix behind a wrapper process.
  set(FSIM_BATCH188A_CHANGE19_TESTS
    fsim.semantic
    fsim.elaboration
    fsim.library.artifact
    fsim.artifact.object
    fsim.artifact.design
    fsim.application.systemverilog_hir
    fsim.application.hir_lowering
    fsim.application.compiled_hir_cache
    fsim.application.mixed_conversions
    fsim.application.artifact_phases
    fsim.application.classes
    fsim.application.assertions
    fsim.application.coverage
    fsim.application.transition_delays
    fsim.application.specify
    fsim.application.sv_type_parameters
    fsim.application.vhdl_package_generics
    fsim.application.vhdl_configurations
    fsim.diagnostics-catalog
    fsim.ast-lifetime-governance
    fsim.v3-schema-freeze
    fsim.v3-v2-input-rejection
    fsim.portable-object-schema-freeze
    fsim.design-library-schema-freeze
    fsim.nested-portable-schema-freeze
    fsim.abi-schema-reference
    fsim.abi-schema-evidence-matrix
    fsim.contract.artifact-resources
    fsim.source-hidden-relocation-contract
  )
  list(LENGTH FSIM_BATCH188A_CHANGE19_TESTS
    FSIM_BATCH188A_CHANGE19_TEST_COUNT)
  if(NOT FSIM_BATCH188A_CHANGE19_TEST_COUNT EQUAL 29)
    message(FATAL_ERROR
      "Batch 188A Change 19 inventory must contain exactly 29 tests")
  endif()
  set(FSIM_BATCH188A_CHANGE19_UNIQUE_TESTS
    ${FSIM_BATCH188A_CHANGE19_TESTS})
  list(REMOVE_DUPLICATES FSIM_BATCH188A_CHANGE19_UNIQUE_TESTS)
  list(LENGTH FSIM_BATCH188A_CHANGE19_UNIQUE_TESTS
    FSIM_BATCH188A_CHANGE19_UNIQUE_TEST_COUNT)
  if(NOT FSIM_BATCH188A_CHANGE19_UNIQUE_TEST_COUNT EQUAL
      FSIM_BATCH188A_CHANGE19_TEST_COUNT)
    message(FATAL_ERROR
      "Batch 188A Change 19 inventory contains a duplicate test")
  endif()
  foreach(FSIM_BATCH188A_CHANGE19_TEST IN LISTS
      FSIM_BATCH188A_CHANGE19_TESTS)
    if(NOT TEST "${FSIM_BATCH188A_CHANGE19_TEST}")
      message(FATAL_ERROR
        "Batch 188A Change 19 test is not registered: "
        "${FSIM_BATCH188A_CHANGE19_TEST}")
    endif()
    set_property(
      TEST "${FSIM_BATCH188A_CHANGE19_TEST}"
      APPEND PROPERTY LABELS "batch188a-change19")
  endforeach()
endif()

# Recursive closure drivers remain directly invokable when retained evidence is
# requested. In an ordinary CTest regression their witnesses are fixtures, so
# every underlying test executes once and the driver only records fixture
# completion instead of starting nested CTest processes.
set(FSIM_RECURSIVE_CLOSURE_TESTS
  fsim.systemc.accellera_closure
  fsim.scv.closure
  fsim.sdf-closure
  fsim.sdf-application-closure
  fsim.sdf-vital-closure
  fsim.vhdl-standard-mode-closure-matrix
  fsim.verilog-systemverilog-standard-mode-closure-matrix
  fsim.systemverilog-closure-matrix
  fsim.verilog-closure-matrix
  fsim.fst-closure)
list(APPEND FSIM_RECURSIVE_CLOSURE_TESTS
  fsim.offline-producer-consumer-closure
  fsim.clean-machine-install-closure
  fsim.compatibility-smoke-closure)

function(fsim_append_fixture_setup FSIM_TEST FSIM_FIXTURE)
  if(TEST "${FSIM_TEST}")
    set_property(
      TEST "${FSIM_TEST}"
      APPEND PROPERTY FIXTURES_SETUP "${FSIM_FIXTURE}")
  endif()
endfunction()

function(fsim_require_fixture_witnesses FSIM_DRIVER FSIM_FIXTURE)
  if(NOT TEST "${FSIM_DRIVER}")
    return()
  endif()
  set_tests_properties(
    "${FSIM_DRIVER}" PROPERTIES FIXTURES_REQUIRED "${FSIM_FIXTURE}")
  foreach(FSIM_WITNESS IN LISTS ARGN)
    fsim_append_fixture_setup("${FSIM_WITNESS}" "${FSIM_FIXTURE}")
  endforeach()
endfunction()

function(fsim_require_fixture_regex FSIM_DRIVER FSIM_FIXTURE FSIM_REGEX)
  get_property(FSIM_REGISTERED_TESTS DIRECTORY PROPERTY TESTS)
  set(FSIM_WITNESSES)
  foreach(FSIM_WITNESS IN LISTS FSIM_REGISTERED_TESTS)
    list(FIND FSIM_RECURSIVE_CLOSURE_TESTS "${FSIM_WITNESS}"
      FSIM_CLOSURE_INDEX)
    if(FSIM_CLOSURE_INDEX EQUAL -1 AND FSIM_WITNESS MATCHES "${FSIM_REGEX}")
      list(APPEND FSIM_WITNESSES "${FSIM_WITNESS}")
    endif()
  endforeach()
  fsim_require_fixture_witnesses(
    "${FSIM_DRIVER}" "${FSIM_FIXTURE}" ${FSIM_WITNESSES})
endfunction()

fsim_require_fixture_regex(
  fsim.systemc.accellera_closure fsim_systemc_accellera_closure_witnesses
  "^fsim\\.(systemc\\.(accellera_corpus|upstream\\.(simple_fifo|event_list|tlm_fifo)|shared_runtime|compatibility|kernel_backend_.*|tlm[12]_backend|shared-runtime-contract|abi-c|plugin|compiler|incremental|matrix)|systemc-accellera-(inventory|portability-contract)|systemc-upstream-provenance|systemc-portability-contract|installed-public-contract|contract\\.systemc-resources|application\\.(systemc_trace|systemc_matrix(_[a-z0-9_]+)?|systemc_datatypes|systemc_tlm1|typed_boundaries|artifact_phases))$")
fsim_require_fixture_regex(
  fsim.offline-producer-consumer-closure
  fsim_offline_producer_consumer_closure_witnesses
  "^fsim\\.(source-package-manifest|binary-install-ownership|installed-public-contract|installed-pkg-config-consumer|artifact\\.(object|design)|library\\.artifact|application\\.artifact_phases|source-hidden-relocation-contract|systemc\\.(compiler|incremental)|scv\\.(plugin_compiler|artifact|installed_consumer)|systemc-upstream-provenance|scv-upstream-provenance|scv-patch-governance)$")
fsim_require_fixture_regex(
  fsim.clean-machine-install-closure
  fsim_clean_machine_install_closure_witnesses
  "^fsim\\.(binary-install-ownership|installed-public-contract|installed-pkg-config-consumer|application|non-project-restartability-contract|library\\.artifact|sdf-application-inventory|sdf-vital-inventory|application\\.(sdf_control|sdf_vital_corpus|systemc_matrix(_[a-z0-9_]+)?)|artifact\\.(object|design)|application\\.artifact_phases|source-hidden-relocation-contract|application\\.(trace_control|fst_corpus|vcd_control)|tool-portability-contract)$")
fsim_require_fixture_regex(
  fsim.compatibility-smoke-closure
  fsim_compatibility_smoke_closure_witnesses
  "^fsim\\.(systemc\\.(compatibility|compiler|incremental|kernel_backend_(execution|session)|tlm[12]_backend|shared-runtime-contract|plugin|abi-c)|systemc-portability-contract|scv\\.(compatibility|plugin_compiler|artifact|backend_protocol|backend_transport|recording|installed_consumer)|runtime\\.transaction_record|runtime|application\\.vpi|foreign-abi-freeze|native-producer-policy|schema-producer-diagnostics|cache-corruption-isolation-contract)$")
fsim_require_fixture_regex(
  fsim.scv.closure fsim_scv_closure_witnesses
  "^fsim\\.(scv(-.*)?|scv\\..*|application\\.scv_.*|runtime\\.transaction_record|diagnostics-catalog)$")
fsim_require_fixture_regex(
  fsim.sdf-closure fsim_sdf_closure_witnesses
  "^fsim\\.(frontend\\.sdf.*|application\\.sdf_.*|application$|application\\.artifact_phases$|project$|library\\.artifact$|artifact\\.design$|diagnostics-catalog$|translation-unit-structure$|sdf-inventory$|contract\\.artifact-resources$)")
fsim_require_fixture_regex(
  fsim.sdf-application-closure fsim_sdf_application_closure_witnesses
  "^fsim\\.(application\\.(sdf_(application_corpus|path_timing|interconnect_timing|mixed_verilog|mixed_systemverilog|mixed_systemc|mixed_resolution|foreign_interfaces|vital_observability|vital_archive|vital_phases|delay_modes|primary_timing_checks|secondary_timing_checks|condition_timing|pulse_timing|precedence|scheduling|drive_timing|reannotation|control|effective_archive|observability)|specify|resolution|vpi|vcd_control)|library\\.artifact|artifact\\.(object|design)|cache|api|api\\.c_header|diagnostics-catalog|translation-unit-structure|sdf-application-inventory|contract\\.artifact-resources)$")
fsim_require_fixture_witnesses(
  fsim.sdf-vital-closure fsim_sdf_vital_closure_witnesses
  fsim.application.sdf_vital_corpus
  fsim.application.sdf_vital_models
  fsim.application.sdf_mixed_resolution
  fsim.application.sdf_vital_archive
  fsim.application.sdf_vital_phases
  fsim.contract.artifact-resources)
fsim_require_fixture_witnesses(
  fsim.vhdl-standard-mode-closure-matrix
  fsim_vhdl_standard_mode_closure_witnesses
  fsim.vhdl-standard-mode-inventory
  fsim.frontend
  fsim.application.vhdl_ieee_integration
  fsim.application.vhdl_numeric
  fsim.application.vhdl_logic9
  fsim.application.artifact_phases
  fsim.application.static-kernel
  fsim.api
  fsim.api.c_header
  fsim.tcl.version-selection
  fsim.msvc-debug-contract
  fsim.msvc-release-contract
  fsim.windows-llvm-contract
  fsim.tool-portability-contract
  fsim.contract.language-resources)
fsim_require_fixture_witnesses(
  fsim.verilog-systemverilog-standard-mode-closure-matrix
  fsim_verilog_systemverilog_standard_mode_closure_witnesses
  fsim.verilog-systemverilog-standard-mode-inventory
  fsim.frontend
  fsim.application.sv_conformance
  fsim.application.typed_boundaries
  fsim.application.artifact_phases
  fsim.application.static-kernel
  fsim.application.vpi
  fsim.application.tcl
  fsim.api
  fsim.api.c_header
  fsim.runtime
  fsim.msvc-debug-contract
  fsim.msvc-release-contract
  fsim.windows-llvm-contract
  fsim.tool-portability-contract
  fsim.contract.language-resources)
fsim_require_fixture_witnesses(
  fsim.systemverilog-closure-matrix
  fsim_systemverilog_closure_witnesses
  fsim.semantic
  fsim.application.systemverilog_hir
  fsim.frontend
  fsim.elaboration
  fsim.library.artifact
  fsim.application.static-kernel
  fsim.application.vpi
  fsim.application.artifact_phases
  fsim.application.classes
  fsim.application.classes_native_cache
  fsim.application.classes_artifacts
  fsim.application.classes_multiple_roots
  fsim.application.expressions
  fsim.application.sv_containers
  fsim.application.assertions
  fsim.application.random
  fsim.application.coverage
  fsim.application.sv_files
  fsim.application.sv_preprocessor_generate
  fsim.application.sv_hierarchy
  fsim.application.sv_interfaces
  fsim.application.sv_conformance
  fsim.application.transition_delays
  fsim.application.specify
  fsim.application.sdf_endpoint_resolution
  fsim.application.sdf_drive_timing
  fsim.application.typed_boundaries
  fsim.uvm-phase-tlm-matrix
  fsim.runtime)
fsim_require_fixture_witnesses(
  fsim.verilog-closure-matrix fsim_verilog_closure_witnesses
  fsim.application.systemverilog_hir
  fsim.frontend
  fsim.library.artifact
  fsim.elaboration
  fsim.application.static-kernel
  fsim.application.vpi
  fsim.application
  fsim.application.specialization
  fsim.application.artifact_phases
  fsim.application.expressions
  fsim.application.specify
  fsim.application.fork
  fsim.application.display
  fsim.application.line_directives
  fsim.application.transition_delays
  fsim.application.procedural_assignments
  fsim.application.resolution
  fsim.application.ordering_interactions
  fsim.application.sv_files
  fsim.application.typed_boundaries
  fsim.api
  fsim.api.c_header
  fsim.runtime)
fsim_require_fixture_witnesses(
  fsim.fst-closure fsim_fst_closure_witnesses
  fsim.application.fst_corpus
  fsim.application.trace_control
  fsim.application.trace_observation
  fsim.application.vcd_control
  fsim.application.core_non_project_cli
  fsim.application.trace_archive
  fsim.artifact.design
  fsim.runtime.fst_reader
  fsim.fst-portability-contract)

# Self-checking language-compliance fixtures, one per closed LRM gap, run
# through the CLI on every runtime engine.
if(TARGET fsim)
  file(GLOB compliance_fixtures CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/*.sv"
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/*.v"
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/*.vhd")
  set(compliance_engines interpreter)
  if(FSIM_WITH_LLVM)
    list(APPEND compliance_engines v4)
  endif()
  # The engines share each fixture's compile and elaboration
  # (run_compliance.cmake, FSIM_ENGINES).
  string(REPLACE ";" "," compliance_engine_list "${compliance_engines}")
  foreach(compliance_fixture IN LISTS compliance_fixtures)
    get_filename_component(compliance_name "${compliance_fixture}" NAME_WE)
    foreach(compliance_engine IN LISTS compliance_engines)
      set(compliance_test
        "fsim.compliance.${compliance_name}.${compliance_engine}")
      add_test(
        NAME "${compliance_test}"
        COMMAND "${CMAKE_COMMAND}"
          "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
          "-DFSIM_FIXTURE=${compliance_fixture}"
          "-DFSIM_ENGINE=${compliance_engine}"
          "-DFSIM_ENGINES=${compliance_engine_list}"
          -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake")
      set_tests_properties("${compliance_test}" PROPERTIES
        LABELS "application;compliance"
        TIMEOUT 300)
    endforeach()
  endforeach()
  # Guard of the several-tops mode of run_compliance.cmake (test corpus
  # consolidation, owner 2026-12-20): a topic file whose first top prints no
  # PASS and whose second reports an error fails, naming both tops.
  add_test(
    NAME fsim.compliance-runner-several-tops-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake")
  set_tests_properties(fsim.compliance-runner-several-tops-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "== top 1 ga: did not print PASS.*== top 2 gb: reported an error.*== top 4 gd: did not print the expected report"
    FAIL_REGULAR_EXPRESSION "== top 3 gc"
    TIMEOUT 300)
  # The run-time and elaboration error runners' several cases: each failing
  # case is named, a passing case is not (test corpus consolidation).
  add_test(
    NAME fsim.runtime-error-runner-several-cases-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/runtime_cases_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/runtime_errors/run_runtime_error.cmake")
  set_tests_properties(fsim.runtime-error-runner-several-cases-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "== case 2 rb: ran without a run-time error.*== case 3 rc: failed on interpreter without"
    FAIL_REGULAR_EXPRESSION "== case 1 ra"
    TIMEOUT 300)
  add_test(
    NAME fsim.elaboration-error-runner-several-cases-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/elaboration_cases_fail.vhd"
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/elaboration_errors/run_elaboration_error.cmake")
  set_tests_properties(fsim.elaboration-error-runner-several-cases-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "== case 2 eb: was accepted at elaboration.*== case 3 ec: reported FSIM-ELAB-VHARRAYSEL-003 without.*== case 4 ed: failed without error"
    FAIL_REGULAR_EXPRESSION "== case 1 ea"
    TIMEOUT 300)
  add_test(
    NAME fsim.analysis-error-runner-several-cases-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/analysis_cases_fail.vhd"
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/analysis_errors/run_analysis_error.cmake")
  set_tests_properties(fsim.analysis-error-runner-several-cases-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "== case 2 FSIM-VHDL-TYPE-001: failed without.*== case 3 FSIM-VHDL-TYPE-001: reported 2 errors, expected only.*== case 4 FSIM-VHDL-TYPE-001: did not report FSIM-VHDL-TYPE-001 at line.*== case 5 FSIM-VHDL-TYPE-001: reported FSIM-VHDL-TYPE-001 without.*== error reports outside every case's lines"
    FAIL_REGULAR_EXPRESSION "== case 1 "
    TIMEOUT 300)
  # The runners' file checks, on inputs each guard derives in the build tree
  # (run_runner_guard.cmake): a case header after a blank line fails the file
  # instead of going unchecked; a section without its top, a top named twice
  # and a top declared in two sections fail the file; two architectures of
  # one entity run as two tops of one section;
  # only an error report meets a case's code (audit of the consolidation).
  add_test(
    NAME fsim.runtime-error-runner-late-header-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/runtime_errors/run_runtime_error.cmake"
      -DGUARD_MODE=blank_line
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/runtime_cases_fail.vhd"
      -DGUARD_LINE=2
      -DFSIM_ENGINE=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.runtime-error-runner-late-header-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "a 'fsim-expect' line after the header block"
    TIMEOUT 300)
  add_test(
    NAME fsim.elaboration-error-runner-late-header-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/elaboration_errors/run_elaboration_error.cmake"
      -DGUARD_MODE=blank_line
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/elaboration_cases_fail.vhd"
      -DGUARD_LINE=2
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.elaboration-error-runner-late-header-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "a 'fsim-expect' line after the header block"
    TIMEOUT 300)
  add_test(
    NAME fsim.analysis-error-runner-late-header-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/analysis_errors/run_analysis_error.cmake"
      -DGUARD_MODE=blank_line
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/analysis_cases_fail.vhd"
      -DGUARD_LINE=2
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.analysis-error-runner-late-header-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "a 'fsim-expect' line after the header block"
    TIMEOUT 300)
  add_test(
    NAME fsim.compliance-runner-section-without-top-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=drop_top
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-section-without-top-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "4 sections for 3 tops"
    TIMEOUT 300)
  add_test(
    NAME fsim.compliance-runner-top-named-twice-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=top=gd "
      "-DGUARD_TO=top=gc "
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-top-named-twice-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "top 'gc' is named twice"
    TIMEOUT 300)
  # Two architectures of one entity are two tops of its one section (owner
  # decision 2026-12-21): ga(t) never prints PASS while ga(t2) does, so each
  # architecture is elaborated and run on its own; the same architecture named
  # twice still fails the file.
  add_test(
    NAME fsim.compliance-runner-two-architectures-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=top=ga "
      "-DGUARD_TO=top=ga(t) top=ga(t2) "
      "-DGUARD_FROM_2=architecture t of ga is begin"
      "-DGUARD_TO_2=architecture t2 of ga is begin process begin report \"PASS\"; report \"ga t2 runs\" severity error; wait; end process; end architecture; architecture t of ga is begin"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-two-architectures-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "== top 1 ga\\(t\\): did not print PASS.*== top 2 ga\\(t2\\): reported an error.*== top 3 gb: reported an error.*== top 5 gd: did not print the expected report"
    FAIL_REGULAR_EXPRESSION "== top 4 |named twice|sections for|declared in|declares"
    TIMEOUT 300)
  add_test(
    NAME fsim.compliance-runner-architecture-named-twice-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=top=ga "
      "-DGUARD_TO=top=ga(t) top=work.GA(T) "
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-architecture-named-twice-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "top 'ga\\(t\\)' is named twice"
    TIMEOUT 300)
  # The error runners take their cases' tops by the same rule
  # (FsimComplianceTops.cmake): a case top named twice fails the file.
  add_test(
    NAME fsim.runtime-error-runner-top-named-twice-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/runtime_errors/run_runtime_error.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=top=rb std"
      "-DGUARD_TO=top=RA std"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/runtime_cases_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.runtime-error-runner-top-named-twice-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "top 'ra' is named twice"
    TIMEOUT 300)
  add_test(
    NAME fsim.elaboration-error-runner-top-named-twice-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/elaboration_errors/run_elaboration_error.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=top=eb std"
      "-DGUARD_TO=top=work.ea std"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/elaboration_cases_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.elaboration-error-runner-top-named-twice-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "top 'ea' is named twice"
    TIMEOUT 300)
  add_test(
    NAME fsim.compliance-runner-architecture-unnamed-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=top=ga "
      "-DGUARD_TO=top=ga(t) top=ga "
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-architecture-unnamed-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "unit 'ga' is a top 2 times; each of its tops names its architecture"
    TIMEOUT 300)
  add_test(
    NAME fsim.compliance-runner-architecture-unnamed-first-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=top=ga "
      "-DGUARD_TO=top=ga top=ga(t) "
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-architecture-unnamed-first-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "unit 'ga' is a top 2 times; each of its tops names its architecture"
    TIMEOUT 300)
  add_test(
    NAME fsim.compliance-runner-top-in-two-sections-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=entity gd is end entity;"
      "-DGUARD_TO=entity gc is end entity;"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-top-in-two-sections-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "top 'gc' is declared in 2 sections"
    TIMEOUT 300)
  add_test(
    NAME fsim.compliance-runner-section-of-two-tops-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=entity gd is end entity;"
      "-DGUARD_TO=entity gx is end entity;"
      "-DGUARD_FROM_2=entity gc is end entity;"
      "-DGUARD_TO_2=entity gc is end entity; entity gd is end entity;"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-section-of-two-tops-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "section 3 declares 2 of the header's tops"
    TIMEOUT 300)
  add_test(
    NAME fsim.compliance-runner-one-top-with-sections-guard
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake"
      -DGUARD_MODE=replace
      "-DGUARD_FROM=top=ga top=gb top=gc top=gd "
      "-DGUARD_TO=top=ga "
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/two_tops_fail.vhd"
      -DFSIM_ENGINE=interpreter
      -DFSIM_ENGINES=interpreter
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
  set_tests_properties(fsim.compliance-runner-one-top-with-sections-guard PROPERTIES
    LABELS "application;compliance;negative"
    PASS_REGULAR_EXPRESSION "4 sections for one top"
    TIMEOUT 300)
  # The stand-in compiler of this guard is a POSIX shell script.
  if(NOT WIN32)
    add_test(
      NAME fsim.analysis-error-runner-fatal-report-guard
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_RUNNER=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/analysis_errors/run_analysis_error.cmake"
        -DGUARD_MODE=fatal_report
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance_runner_guard/run_runner_guard.cmake")
    set_tests_properties(fsim.analysis-error-runner-fatal-report-guard PROPERTIES
      LABELS "application;compliance;negative"
      PASS_REGULAR_EXPRESSION "== case 1 FSIM-VHDL-TYPE-001: failed without FSIM-VHDL-TYPE-001"
      FAIL_REGULAR_EXPRESSION "== case 2 "
      TIMEOUT 300)
  endif()
  # The bytecode tier deoptimizes at the 12th write-back the kernel elided
  # where it also elided loads (FSIM_STATIC_KERNEL_TEST_DEOPT=12, in the
  # fixture's second activation, after arr and cnt changed): the reference
  # evaluator runs it on the registers the hand-over refreshed from their
  # containers (elide_container_round_trips, sync_behavioral_registers).
  if(FSIM_WITH_LLVM)
    # Generated code keeping VHDL bodies' registers in LLVM locals (opt-in):
    # a projected write's helper reads the registers its operation names
    # from the register file (KF-1218-36).
    # The setting is part of the command, so it is no copy of
    # fsim.application.vhdl_logic9 (CheckCTestCommandUniqueness).
    if(FSIM_MERGE_APPLICATION_TESTS)
      set(fsim_logic9_locals_target fsim_application_tests_2)
      set(fsim_logic9_locals_arguments vhdl_logic9)
    else()
      set(fsim_logic9_locals_target fsim_vhdl_logic9_application_tests)
      set(fsim_logic9_locals_arguments)
    endif()
    add_test(
      NAME fsim.application.vhdl_logic9.vhdl_locals
      COMMAND "${CMAKE_COMMAND}" -E env FSIM_STATIC_KERNEL_VHDL_LOCALS=1
        $<TARGET_FILE:${fsim_logic9_locals_target}> ${fsim_logic9_locals_arguments})
    set_tests_properties(fsim.application.vhdl_logic9.vhdl_locals PROPERTIES
      LABELS "fast;vhdl;logic9;resolution;llvm")
    add_test(
      NAME fsim.compliance.bf_protected_array_kept.forced_deopt
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_protected_array_kept.vhd"
        "-DFSIM_ENGINE=v4"
        "-DFSIM_ENGINES=v4"
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake")
    set_tests_properties(fsim.compliance.bf_protected_array_kept.forced_deopt PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300
      ENVIRONMENT "FSIM_STATIC_KERNEL_TEST_DEOPT=12;FSIM_STATIC_KERNEL_LAZY_RUNS=1000000")
    # The same on a second run, from the bodies the first recorded.
    add_test(
      NAME fsim.compliance.bf_protected_array_kept.forced_deopt_cached
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_protected_array_kept.vhd"
        -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunForcedDeoptCachedCase.cmake")
    set_tests_properties(fsim.compliance.bf_protected_array_kept.forced_deopt_cached PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300)
    # Operation-tier code compiled by one run is linked by the next one
    # without the code generator (the warm manifest's late entries).
    add_test(
      NAME fsim.compliance.bf_vhdl_thread_procedure_waits.late_cached
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_vhdl_thread_procedure_waits.vhd"
        "-DFSIM_TOP=bf_vhdl_thread_procedure_waits"
        -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunLateTemplateCachedCase.cmake")
    set_tests_properties(fsim.compliance.bf_vhdl_thread_procedure_waits.late_cached PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300)
    # Two-state generated code that installs after three bytecode runs of
    # one member (synchronously, so at a fixed run): those runs leave X
    # planes in registers the code then reads; the marks are checked again
    # after each bytecode run (R55-P1; R57-P2: the default lane catches the
    # old build only when the lazy compile is slow enough).
    add_test(
      NAME fsim.compliance.bf_vhdl_two_state_code_after_kernel_bytecode_run.lazy_after_three
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_vhdl_two_state_code_after_kernel_bytecode_run.vhd"
        "-DFSIM_ENGINE=v4"
        "-DFSIM_ENGINES=v4"
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake")
    set_tests_properties(fsim.compliance.bf_vhdl_two_state_code_after_kernel_bytecode_run.lazy_after_three PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300
      ENVIRONMENT "FSIM_STATIC_KERNEL_LAZY_RUNS=3;FSIM_STATIC_KERNEL_SYNC_LAZY=1")
    # A heap object's field read loads only the field's words, in generated
    # code from the first activation (window_wide_reads).
    add_test(
      NAME fsim.compliance.bf_vhdl_heap_field_walk.native
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_vhdl_heap_field_walk.vhd"
        "-DFSIM_ENGINE=v4"
        "-DFSIM_ENGINES=v4"
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake")
    set_tests_properties(fsim.compliance.bf_vhdl_heap_field_walk.native PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300
      ENVIRONMENT "FSIM_STATIC_KERNEL_LAZY_RUNS=0")
    # A procedure's signal parameter's 'EVENT, 'LAST_VALUE and RISING_EDGE,
    # and a bus-functional procedure waiting for clock edges through it, on
    # every run of a workspace (the later ones restore the kernel image):
    # bytecode bodies, then generated code from the first activation.
    foreach(rerun_mode IN ITEMS default native)
      set(rerun_lazy)
      if(rerun_mode STREQUAL "native")
        set(rerun_lazy "-DFSIM_LAZY_RUNS=0")
      endif()
      add_test(
        NAME fsim.compliance.bf_vhdl_signal_param_event_rerun.rerun_${rerun_mode}
        COMMAND "${CMAKE_COMMAND}"
          "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
          "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_vhdl_signal_param_event_rerun.vhd"
          "-DFSIM_TOP=bf_vhdl_signal_param_event_rerun"
          "-DFSIM_RUNS=3"
          ${rerun_lazy}
          -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunTwiceCase.cmake")
      set_tests_properties(fsim.compliance.bf_vhdl_signal_param_event_rerun.rerun_${rerun_mode}
        PROPERTIES LABELS "application;compliance;vhdl" TIMEOUT 400)
    endforeach()
    # Deletes in the middle of an associative array of wide elements by the
    # bytecode tier and by generated code (inline: the same shorter side
    # moves, the runtime only when the front gap has no room), which move
    # the shorter side of the elements (erase_key_slot).
    add_test(
      NAME fsim.compliance.bf_sv_associative_middle_erase.native
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_sv_associative_middle_erase.sv"
        "-DFSIM_ENGINE=v4"
        "-DFSIM_ENGINES=v4"
        "-DFSIM_TEST_ENVIRONMENT=FSIM_STATIC_KERNEL_LAZY_RUNS=0"
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake")
    set_tests_properties(fsim.compliance.bf_sv_associative_middle_erase.native PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300)
    add_test(
      NAME fsim.compliance.bf_sv_associative_middle_erase.bytecode
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_sv_associative_middle_erase.sv"
        "-DFSIM_ENGINE=v4"
        "-DFSIM_ENGINES=v4"
        "-DFSIM_TEST_ENVIRONMENT=FSIM_STATIC_KERNEL_NATIVE=0"
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/run_compliance.cmake")
    set_tests_properties(fsim.compliance.bf_sv_associative_middle_erase.bytecode PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300)
    # A private array of records read and written a field at a time in
    # place: generated code, then forced deopts (RunInPlacePartsCase.cmake).
    add_test(
      NAME fsim.compliance.bf_protected_record_array_in_place.in_place
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/bf_protected_record_array_in_place.vhd"
        -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunInPlacePartsCase.cmake")
    set_tests_properties(fsim.compliance.bf_protected_record_array_in_place.in_place PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300)
  endif()
endif()

# The compiler-phase trace channels (docs/trace-channels.md) on one VHDL
# design: FSIM_TRACE and FSIM_TRACE_FILE select and collect the records.
if(TARGET fsim)
  add_test(
    NAME fsim.trace-channels.vhdl
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/trace_channels/trace_channels.vhd"
      -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunTraceChannelsCase.cmake")
  set_tests_properties(fsim.trace-channels.vhdl PROPERTIES
    LABELS "application;vhdl;trace-channels;positive"
    TIMEOUT 300)
endif()

# std.env.STOP inside directly run subprogram programs, resumed from Tcl
# (owner Q-H4-OWNER-3): the interpreter and the kernel alike.
if(TARGET fsim)
  set(stop_resume_engines interpreter)
  if(FSIM_WITH_LLVM)
    list(APPEND stop_resume_engines v4)
  endif()
  foreach(stop_resume_engine IN LISTS stop_resume_engines)
    add_test(
      NAME fsim.stop-resume.${stop_resume_engine}
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/stop_resume/bf_stop_in_subprogram.vhd"
        "-DFSIM_ENGINE=${stop_resume_engine}"
        -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunStopResumeCase.cmake")
    set_tests_properties(fsim.stop-resume.${stop_resume_engine} PROPERTIES
      LABELS "application;vhdl;positive"
      TIMEOUT 300)
    # A STOP between two field writes a protected method makes to its
    # private array of records in place (generated code from the first
    # activation).
    add_test(
      NAME fsim.stop-resume.in_place.${stop_resume_engine}
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/stop_resume/bf_stop_in_place.vhd"
        "-DFSIM_ENGINE=${stop_resume_engine}"
        "-DFSIM_TOP=bf_stop_in_place"
        "-DFSIM_RUNS=2"
        "-DFSIM_EXPECTED=: PASS"
        -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunStopResumeCase.cmake")
    set_tests_properties(fsim.stop-resume.in_place.${stop_resume_engine} PROPERTIES
      LABELS "application;vhdl;positive"
      TIMEOUT 300
      ENVIRONMENT "FSIM_STATIC_KERNEL_LAZY_RUNS=0")
    # A STOP in a procedure with an inout LINE, resumed four times: the
    # process resumes on the reference evaluator and its operation tier
    # with the LINE heap the kernel holds.
    add_test(
      NAME fsim.stop-resume.line_inout.${stop_resume_engine}
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${PROJECT_SOURCE_DIR}/tests/fixtures/stop_resume/bf_stop_line_inout.vhd"
        "-DFSIM_ENGINE=${stop_resume_engine}"
        "-DFSIM_TOP=bf_stop_line_inout"
        "-DFSIM_RUNS=5"
        "-DFSIM_EXPECTED=: PASS"
        -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunStopResumeCase.cmake")
    set_tests_properties(fsim.stop-resume.line_inout.${stop_resume_engine} PROPERTIES
      LABELS "application;vhdl;positive"
      TIMEOUT 300)
  endforeach()
endif()

# One guard per verify_index owner whose index has writers after its build
# (gate BD2 K6, batch D2): FSIM_VERIFY_LOOKUP_CORRUPT=<owner> makes the owner
# check a wrong copy of its index; the run must abort in verify mode and pass
# without it (CheckVerifyIndexGuard.cmake runs the three ways).
if(TARGET fsim)
  add_test(
    NAME fsim.elaboration.verify-index-guard-active-binds
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_SOURCE=${PROJECT_SOURCE_DIR}/tests/fixtures/verify_lookup/bind_guard.sv"
      -DFSIM_OWNER=active-binds
      -DFSIM_SITE=ActiveBindStack::by_spelling_
      -DFSIM_TOP=VerifyBindTop
      "-DFSIM_STEPS=compile$<SEMICOLON>elaborate"
      "-DFSIM_COMPILE_OPTIONS=-q"
      "-DFSIM_ELABORATE_OPTIONS=-q$<SEMICOLON>--no-aot$<SEMICOLON>--top"
      "-DFSIM_WORK_DIR=${PROJECT_BINARY_DIR}/tests/verify-index-guard/active-binds"
      -P "${PROJECT_SOURCE_DIR}/tests/cmake/CheckVerifyIndexGuard.cmake")
  set_tests_properties(fsim.elaboration.verify-index-guard-active-binds
    PROPERTIES LABELS "application;elaboration;systemverilog;verify-lookup;negative"
    TIMEOUT 300)
endif()

# Designs whose run must stop with a run-time error, each with the text the
# error must contain named in its header, on every runtime engine.
if(TARGET fsim)
  file(GLOB runtime_error_fixtures CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/runtime_errors/*.sv"
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/runtime_errors/*.vhd")
  foreach(runtime_error_fixture IN LISTS runtime_error_fixtures)
    get_filename_component(runtime_error_name "${runtime_error_fixture}" NAME_WE)
    foreach(runtime_error_engine IN LISTS compliance_engines)
      set(runtime_error_test
        "fsim.runtime-error.${runtime_error_name}.${runtime_error_engine}")
      add_test(
        NAME "${runtime_error_test}"
        COMMAND "${CMAKE_COMMAND}"
          "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
          "-DFSIM_FIXTURE=${runtime_error_fixture}"
          "-DFSIM_ENGINE=${runtime_error_engine}"
          -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/runtime_errors/run_runtime_error.cmake")
      set_tests_properties("${runtime_error_test}" PROPERTIES
        LABELS "application;compliance"
        TIMEOUT 120)
    endforeach()
  endforeach()
endif()

# Invalid VHDL and SystemVerilog units that analysis (`fsim compile`) must reject, each with the
# diagnostic code named in its header.
if(TARGET fsim)
  file(GLOB analysis_error_fixtures CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/analysis_errors/*.vhd"
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/analysis_errors/*.sv")
  foreach(analysis_error_fixture IN LISTS analysis_error_fixtures)
    get_filename_component(analysis_error_name "${analysis_error_fixture}" NAME_WE)
    add_test(
      NAME "fsim.analysis-error.${analysis_error_name}"
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${analysis_error_fixture}"
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/analysis_errors/run_analysis_error.cmake")
    set_tests_properties("fsim.analysis-error.${analysis_error_name}" PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 120)
  endforeach()
endif()

# Compile orders around a VHDL package body (IEEE 1076-2019 4.7, 4.8, 13.5).
if(TARGET fsim)
  foreach(package_body_order IN ITEMS
      replace_body deferred_a deferred_b deferred_c deferred_d deferred_e
      xlib_replace_body xlib_object_independent xlib_generic)
    add_test(
      NAME "fsim.package-body-order.${package_body_order}"
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/package_body_order"
        "-DFSIM_SCENARIO=${package_body_order}"
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/package_body_order/RunPackageBodyOrder.cmake")
    set_tests_properties("fsim.package-body-order.${package_body_order}" PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 300)
  endforeach()
endif()

# Invalid SystemVerilog designs that elaboration must reject, each with the
# diagnostic code, top and required text named in its header.
if(TARGET fsim)
  file(GLOB elaboration_error_fixtures CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/elaboration_errors/*.sv"
    "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/elaboration_errors/*.vhd")
  foreach(elaboration_error_fixture IN LISTS elaboration_error_fixtures)
    get_filename_component(elaboration_error_name
      "${elaboration_error_fixture}" NAME_WE)
    add_test(
      NAME "fsim.elaboration-error.${elaboration_error_name}"
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${elaboration_error_fixture}"
        -P "${PROJECT_SOURCE_DIR}/tests/fixtures/compliance/elaboration_errors/run_elaboration_error.cmake")
    set_tests_properties("fsim.elaboration-error.${elaboration_error_name}"
      PROPERTIES
      LABELS "application;compliance"
      TIMEOUT 120)
  endforeach()
endif()

# A component-nested block configuration must select the architecture named
# by the component's explicit entity binding.
if(TARGET fsim)
  set(vhdl_block_configuration_dir
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl_block_configuration")
  add_test(
    NAME fsim.vhdl-block-configuration.matching-bound-architecture
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${vhdl_block_configuration_dir}/matching_bound_architecture_batch59.vhd"
      -P "${vhdl_block_configuration_dir}/run_compile_only.cmake")
  set_tests_properties(
    fsim.vhdl-block-configuration.matching-bound-architecture PROPERTIES
    LABELS "application;compliance;vhdl"
    TIMEOUT 120)
endif()

# Legal and illegal type-mark visibility controls exercise direct and
# use-visible declarations during VHDL source analysis.
if(TARGET fsim)
  set(vhdl_type_mark_visibility_dir
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl_type_mark_visibility")
  add_test(
    NAME fsim.vhdl-type-mark-visibility.legal-controls
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${vhdl_type_mark_visibility_dir}/legal_direct_qualified_and_overloaded_batch59.vhd"
      -P "${vhdl_type_mark_visibility_dir}/run_compile_only.cmake")
  set_tests_properties(
    fsim.vhdl-type-mark-visibility.legal-controls PROPERTIES
    LABELS "application;compliance;vhdl"
    TIMEOUT 120)

  add_test(
    NAME fsim.vhdl-type-mark-visibility.explicit-library-mask
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE_DIR=${vhdl_type_mark_visibility_dir}"
      -P "${vhdl_type_mark_visibility_dir}/run_explicit_library_mask.cmake")
  set_tests_properties(
    fsim.vhdl-type-mark-visibility.explicit-library-mask PROPERTIES
    LABELS "application;compliance;vhdl"
    TIMEOUT 120)
endif()

# Compile-only VHDL controls exercise legal signal-name forms that currently
# reach a bounded function-lowering diagnostic. They verify analysis does not
# reclassify those calls as overload-resolution failures.
if(TARGET fsim)
  file(GLOB vhdl_compile_only_fixtures CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl_compile_only/*.vhd")
  foreach(vhdl_compile_only_fixture IN LISTS vhdl_compile_only_fixtures)
    get_filename_component(vhdl_compile_only_name
      "${vhdl_compile_only_fixture}" NAME_WE)
    set(vhdl_compile_only_test
      "fsim.vhdl-compile-only.${vhdl_compile_only_name}")
    add_test(
      NAME "${vhdl_compile_only_test}"
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${vhdl_compile_only_fixture}"
        -P
        "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl_compile_only/run_compile_only.cmake")
    set_tests_properties("${vhdl_compile_only_test}" PROPERTIES
      LABELS "application;compliance;vhdl"
      TIMEOUT 120)
  endforeach()
endif()

# The scheduling contract is kept as a source-only CLI corpus so both runtime
# engines run the same independent-oracle transcripts from fresh workspaces.
if(TARGET fsim)
  foreach(witness_engine IN ITEMS interpreter v4)
    if(witness_engine STREQUAL "interpreter")
      set(witness_name fsim.application.systemverilog-scheduling-witnesses)
    elseif(FSIM_WITH_LLVM)
      set(witness_name
        "fsim.application.systemverilog-scheduling-witnesses.${witness_engine}")
    else()
      continue()
    endif()
    set(witness_runtime "${witness_engine}")
    set(witness_optimization O2)
    add_test(
      NAME "${witness_name}"
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/scheduling"
        "-DFSIM_SCHEDULING_ENGINE=${witness_runtime}"
        "-DFSIM_SCHEDULING_OPTIMIZATION=${witness_optimization}"
        -P
        "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/scheduling/run_fsim.cmake"
    )
    set_tests_properties("${witness_name}" PROPERTIES
      LABELS "application;systemverilog;scheduling;witness"
      TIMEOUT 600)
  endforeach()
endif()

# Persisted static-kernel images: recorded by elaborate --aot, restored by
# simulate, and checked against a fresh build under FSIM_VERIFY_ARTIFACT=1.
if(FSIM_WITH_LLVM)
  # Cached code links without the generator on x86-64 hosts (Q-C2-7).
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set(fsim_warm_link_host 1)
  else()
    set(fsim_warm_link_host 0)
  endif()
  add_test(
    NAME fsim.application.static-kernel-image
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_image"
      "-DFSIM_SCHEDULING_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/scheduling"
      "-DFSIM_WARM_LINK=${fsim_warm_link_host}"
      -P
      "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_image/run_kernel_image.cmake"
  )
  set_tests_properties(fsim.application.static-kernel-image PROPERTIES
    LABELS "application;systemverilog;static-kernel;llvm;cache;positive"
    TIMEOUT 600)
endif()

# VHDL delta collapsing: each witness is simulated with and without it and
# on the reference scheduler, and the exit status, transcript and
# diagnostics must be equal.
if(FSIM_WITH_LLVM)
  add_test(
    NAME fsim.application.static-kernel-delta-collapse
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/delta_collapse"
      -P
      "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/delta_collapse/run_delta_collapse.cmake"
  )
  set_tests_properties(fsim.application.static-kernel-delta-collapse PROPERTIES
    LABELS "application;vhdl;systemverilog;static-kernel;llvm;positive"
    TIMEOUT 600)
endif()

# String formatting ($sformatf, $sformat, $swrite, VHDL TextIO WRITE,
# TO_HSTRING/TO_OSTRING), $realtime and VHDL NOW in the v4 kernel's own
# instructions on every kernel tier, printing what the interpreter prints.
if(FSIM_WITH_LLVM)
  add_test(
    NAME fsim.application.static-kernel-format
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_format"
      -P
      "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_format/run_kernel_format.cmake"
  )
  set_tests_properties(fsim.application.static-kernel-format PROPERTIES
    LABELS "application;systemverilog;static-kernel;llvm;string;positive"
    TIMEOUT 600)
endif()

# $monitor and $strobe of signals the v4 kernel holds, on every kernel tier,
# printing what the interpreter prints with the signals kept kernel slots.
if(FSIM_WITH_LLVM)
  add_test(
    NAME fsim.application.static-kernel-monitor
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_monitor"
      -P
      "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_monitor/run_kernel_monitor.cmake"
  )
  set_tests_properties(fsim.application.static-kernel-monitor PROPERTIES
    LABELS "application;systemverilog;static-kernel;llvm;monitor;positive"
    TIMEOUT 600)
endif()
add_test(
  NAME fsim.application.vcd-var-types
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/vcd_var_types"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/vcd_var_types/run_vcd_var_types.cmake"
)
set_tests_properties(fsim.application.vcd-var-types PROPERTIES
  LABELS "application;systemverilog;vcd;trace;positive"
  TIMEOUT 300)

# STRING allocators with run-time ranges and STRING aggregates with range
# choices, on the v4 kernel and the interpreter.
add_test(
  NAME fsim.application.vhdl-string-allocators
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/string_allocators"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/string_allocators/run_string_allocators.cmake"
)
set_tests_properties(fsim.application.vhdl-string-allocators PROPERTIES
  LABELS "application;vhdl;access;static-kernel;positive"
  TIMEOUT 300)
# TIME'VALUE (IEEE 1076-2019 16.2.2): a physical literal of TIME in a
# string, converted to the resolution limit with truncation toward zero
# (5.2.4.2), on the compiled kernel and the interpreter.
add_test(
  NAME fsim.application.vhdl-time-value
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/time_value"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/time_value/run_time_value.cmake"
)
set_tests_properties(fsim.application.vhdl-time-value PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 300)

add_test(
  NAME fsim.application.vhdl-string-shaped
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/string_shaped"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/string_shaped/run_string_shaped.cmake"
)
set_tests_properties(fsim.application.vhdl-string-shaped PROPERTIES
  LABELS "application;vhdl;access;static-kernel;positive"
  TIMEOUT 300)

# real, shortreal, realtime and time variables held by the v4 kernel on
# every kernel tier, printing what the interpreter prints.
if(FSIM_WITH_LLVM)
  add_test(
    NAME fsim.application.static-kernel-real
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_real"
      -P
      "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_real/run_kernel_real.cmake"
  )
  set_tests_properties(fsim.application.static-kernel-real PROPERTIES
    LABELS "application;systemverilog;static-kernel;llvm;real;positive"
    TIMEOUT 600)
endif()

# Code coverage counts in the v4 kernel's own instructions (hits and
# toggles, SystemVerilog and VHDL) on every kernel tier, as the interpreter
# counts them.
if(FSIM_WITH_LLVM)
  add_test(
    NAME fsim.application.static-kernel-coverage
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_coverage"
      -P
      "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_coverage/run_kernel_coverage.cmake"
  )
  set_tests_properties(fsim.application.static-kernel-coverage PROPERTIES
    LABELS "application;vhdl;systemverilog;static-kernel;llvm;coverage;positive"
    TIMEOUT 600)
endif()

# Clock domain analysis: derived, gated and asynchronous-reset clocks are
# classified (FSIM_PROFILE_KERNEL_DOMAINS), and the kernel run matches the
# reference scheduler.
if(FSIM_WITH_LLVM)
  add_test(
    NAME fsim.application.static-kernel-clock-domains
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/clock_domains"
      -P
      "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/clock_domains/run_clock_domains.cmake"
  )
  set_tests_properties(fsim.application.static-kernel-clock-domains PROPERTIES
    LABELS "application;vhdl;systemverilog;static-kernel;llvm;positive"
    TIMEOUT 600)
endif()

# Standard-logic functions on VHDL std_logic in ports driven from
# SystemVerilog equal the same entity driven from VHDL.
add_test(
  NAME fsim.application.vhdl-logic-port-from-systemverilog
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/vhdl_logic_port"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/vhdl_logic_port/run_vhdl_logic_port.cmake"
)
set_tests_properties(fsim.application.vhdl-logic-port-from-systemverilog PROPERTIES
  LABELS "application;vhdl;systemverilog;positive"
  TIMEOUT 600)

# SystemVerilog <-> VHDL std_logic ports under the cross-language contract:
# in ports at time zero, VHDL out/inout drivers of SystemVerilog nets from
# their port defaults, and weak 'L'/'H'/'W' on a shared bus.
add_test(
  NAME fsim.application.vhdl-port-time0-from-systemverilog
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/vhdl_port_time0"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/vhdl_port_time0/run_vhdl_port_time0.cmake"
)
set_tests_properties(fsim.application.vhdl-port-time0-from-systemverilog PROPERTIES
  LABELS "application;vhdl;systemverilog;mixed-language;positive"
  TIMEOUT 600)

# 'H', 'L', 'W' and '-' computed, stored, compared and combined in the v4
# kernel's registers, narrow and wide, against the IEEE 1164 tables; also
# under FSIM_KERNEL_VERIFY.
add_test(
  NAME fsim.application.vhdl-weak-values
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/weak_values"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/weak_values/run_weak_values.cmake"
)
set_tests_properties(fsim.application.vhdl-weak-values PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# Range-constrained STD_ULOGIC and CHARACTER subtypes (X01, UX01, X01Z,
# `character range 'q' to 'z'`) start at T'LEFT for signals and variables;
# their scalar attributes are STD_ULOGIC literals; CHARACTER'IMAGE of a
# control character is its identifier. Interpreter, kernel, verified kernel
# and reference scheduler.
add_test(
  NAME fsim.application.vhdl-subtype-left
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/subtype_left"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/subtype_left/run_subtype_left.cmake"
)
set_tests_properties(fsim.application.vhdl-subtype-left PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A binding indication's port map may carry conversion functions (IEEE
# 1076-2019 7.3.2.2, 6.5.7.1): in the actual part reading the component's
# port, in the formal part driving it; in a configuration specification and
# in a configuration declaration. Interpreter and compiled kernel.
add_test(
  NAME fsim.application.vhdl-binding-conversions
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/binding_conversions"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/binding_conversions/run_binding_conversions.cmake"
)
set_tests_properties(fsim.application.vhdl-binding-conversions PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# The simulate.engine configuration key (workspace fsim.tcl) picks the engine
# of `fsim simulate`; --engine wins over it; a bad value is rejected.
add_test(
  NAME fsim.application.simulate-engine-config
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/engine_config"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/engine_config/run_engine_config.cmake"
)
set_tests_properties(fsim.application.simulate-engine-config PROPERTIES
  LABELS "application;tcl;positive"
  TIMEOUT 600)

# Character literals that STD_ULOGIC and IEEE.VITAL_MEMORY's symbol type both
# declare ('1', 'Z') stay STD_ULOGIC/BIT values in IEEE.STD_LOGIC_1164 calls
# folded at elaboration when VITAL_MEMORY is used (12.3-12.5). Interpreter,
# kernel, verified kernel and reference scheduler.
add_test(
  NAME fsim.application.vhdl-vital-literal-visibility
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/vital_literal_visibility"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/vital_literal_visibility/run_vital_literal_visibility.cmake"
)
set_tests_properties(fsim.application.vhdl-vital-literal-visibility PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A use clause of the design unit being elaborated does not reach the
# declarations of a package it uses (IEEE 1076-2019 12.3, 12.4): a package's
# literals and constants fold with the package's own visibility when the top
# unit also uses packages (another user package, IEEE.VITAL_MEMORY) that
# declare the same literals. Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-package-use-visibility
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/package_use_visibility"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/package_use_visibility/run_package_use_visibility.cmake"
)
set_tests_properties(fsim.application.vhdl-package-use-visibility PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# The "=" of a generic type is the operation of its actual's type (IEEE
# 1076-2019 5.8.2, 6.5.3.1): an explicit "=" declared with the actual's type
# hides its predefined equality (12.3) in a generic package's instances,
# whatever the instantiating unit's use clauses make visible; an actual type
# without one keeps the predefined "=". VHDL-2008 and VHDL-2019; interpreter,
# kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-generic-type-operators
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/generic_type_operators"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/generic_type_operators/run_generic_type_operators.cmake"
)
set_tests_properties(fsim.application.vhdl-generic-type-operators PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A character literal of BOOLEAN, BIT, CHARACTER or STD_ULOGIC folds by the
# type its context gives it (IEEE 1076-2019 9.3.2, 12.5): 'POS, 'VAL,
# 'IMAGE and 'VALUE, the bounds of STD_LOGIC_1164's subtypes, array types
# indexed by them (literal indices and slice bounds by position), and loops
# over them, in several workspace directories; STD.STANDARD's types named
# `standard.character` after `use std.standard;` or `use std.all;`.
# Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-intrinsic-literal-context
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/intrinsic_literal_context"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/intrinsic_literal_context/run_intrinsic_literal_context.cmake"
)
set_tests_properties(fsim.application.vhdl-intrinsic-literal-context PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A for-loop parameter over CHARACTER or a declared enumeration type is a
# value of that type (IEEE 1076-2019 10.10): a case selector, an operand of a
# concatenation and a comparison, an actual choosing among overloads, the
# source of an assignment and the argument of 'POS, 'VAL and 'IMAGE, in
# ascending and descending loops. Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-enumeration-loop-parameter
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/enumeration_loop_parameter"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/enumeration_loop_parameter/run_enumeration_loop_parameter.cmake"
)
set_tests_properties(fsim.application.vhdl-enumeration-loop-parameter PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A for-loop parameter over BOOLEAN is a BOOLEAN wherever its name is used,
# for a range given by the type mark, literals, attributes of BOOLEAN or of a
# subtype of it, or a subtype's type mark (IEEE 1076-2019 10.10, 5.2.1,
# 16.2.2). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-boolean-loop-parameter
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/boolean_loop_parameter"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/boolean_loop_parameter/run_boolean_loop_parameter.cmake"
)
set_tests_properties(fsim.application.vhdl-boolean-loop-parameter PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A name denotes a type, subtype or literal of STD.STANDARD by visibility,
# never by its spelling: unused user types named BOOLEAN and CHARACTER,
# STD.STANDARD.T and STANDARD.T as type marks and attribute prefixes, and
# CHARACTER literals compared at elaboration (IEEE 1076-2019 12.3, 12.4,
# 13.2, 16.3). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-standard-identity
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/standard_identity"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/standard_identity/run_standard_identity.cmake"
)
set_tests_properties(fsim.application.vhdl-standard-identity PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# STD_ULOGIC generics, constants and literals folded at elaboration keep all
# nine values (IEEE 1076-2019 16.7): generate conditions on 'Z', 'H', 'L'
# and 'W', STD_ULOGIC'POS/VAL/SUCC, a table lookup, a case generate. Interpreter,
# kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-std-ulogic-positions
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/std_ulogic_positions"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/std_ulogic_positions/run_std_ulogic_positions.cmake"
)
set_tests_properties(fsim.application.vhdl-std-ulogic-positions PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# Elaboration-time folding of STD_ULOGIC values (IEEE 1076-2019 16.7, 9.4.3,
# 11.8): the scalar IEEE.STD_LOGIC_1164 subprograms in generate conditions,
# elements of string-literal constants, and generic actuals that are
# attributes, functions or other generics. Interpreter, kernel and verified
# kernel.
add_test(
  NAME fsim.application.vhdl-std-ulogic-folding
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/std_ulogic_folding"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/std_ulogic_folding/run_std_ulogic_folding.cmake"
)
set_tests_properties(fsim.application.vhdl-std-ulogic-folding PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A type declared with the name BIT_VECTOR is not STD.STANDARD.BIT_VECTOR (IEEE
# 1076-2019 12.3, 12.4): its elements, slices, aggregates and record fields
# keep their own type beside the predefined one. Interpreter, kernel and
# verified kernel.
add_test(
  NAME fsim.application.vhdl-bit-vector-homograph
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/bit_vector_homograph"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/bit_vector_homograph/run_bit_vector_homograph.cmake"
)
set_tests_properties(fsim.application.vhdl-bit-vector-homograph PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A case statement over a user-declared one-dimensional array of BIT,
# STD_ULOGIC or an enumeration of character literals takes its string-literal
# choices in the selector's type (IEEE 1076-2019 9.3.2, 10.9), whatever the
# direction of the index range. Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-user-array-case
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/user_array_case"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/user_array_case/run_user_array_case.cmake"
)
set_tests_properties(fsim.application.vhdl-user-array-case PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A string literal that fits the vector formals of several overloads of an
# IEEE.STD_LOGIC_1164 function is ambiguous (IEEE 1076-2019 9.3.2, 12.5): the
# literal's own characters do not choose; a qualified expression does (9.3.5).
add_test(
  NAME fsim.application.vhdl-ambiguous-string-literal
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/ambiguous_string_literal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/ambiguous_string_literal/run_ambiguous_string_literal.cmake"
)
set_tests_properties(fsim.application.vhdl-ambiguous-string-literal PROPERTIES
  LABELS "application;vhdl;negative"
  TIMEOUT 600)

# Types the design declares as SFIXED, UFIXED and FLOAT are not the IEEE
# fixed- and floating-point types (IEEE 1076-2019 12.3, 12.4). Interpreter,
# kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-provided-type-homograph
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/provided_type_homograph"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/provided_type_homograph/run_provided_type_homograph.cmake"
)
set_tests_properties(fsim.application.vhdl-provided-type-homograph PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# Elaboration has no fixed size caps: an enumeration of more than 64
# character literals and a chain of 100 subtypes fold like small ones (IEEE
# 1076-2019 5.2.2, 6.3). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-no-fixed-caps
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/no_fixed_caps"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/no_fixed_caps/run_no_fixed_caps.cmake"
)
set_tests_properties(fsim.application.vhdl-no-fixed-caps PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# The type mark of a qualified expression and of an external name's subtype
# indication names the type or subtype it denotes where it is written (IEEE
# 1076-2019 9.3.5, 8.7, 12.3, 12.4); a subtype keeps its constraint, and an
# inner declaration hides an outer one. Interpreter, kernel and verified
# kernel.
add_test(
  NAME fsim.application.vhdl-qualified-type-mark
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/qualified_type_mark"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/qualified_type_mark/run_qualified_type_mark.cmake"
)
set_tests_properties(fsim.application.vhdl-qualified-type-mark PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# The open kind of a file is a static FILE_OPEN_KIND value, a constant included
# (IEEE 1076-2019 6.4.2.5, 14.3). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-file-open-kind-static
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/file_open_kind_static"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/file_open_kind_static/run_file_open_kind_static.cmake"
)
set_tests_properties(fsim.application.vhdl-file-open-kind-static PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# Nonblocking assignments to static variables (function, initial block) and
# declaration assignments that read variables (IEEE 1800-2023 6.8, 6.21, 10.4.2,
# 13.4.4). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.sv-nba-statics
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_nba_statics"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_nba_statics/run_sv_nba_statics.cmake"
)
set_tests_properties(fsim.application.sv-nba-statics PROPERTIES
  LABELS "application;systemverilog;positive"
  TIMEOUT 600)

# Legality of nonblocking assignments: automatic variables, function
# delays, dynamic-array elements per standard (IEEE 1800-2023 6.21, 10.4.2,
# 13.4.4).
add_test(
  NAME fsim.application.sv-nba-rules
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_nba_rules"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_nba_rules/run_sv_nba_rules.cmake"
)
set_tests_properties(fsim.application.sv-nba-rules PROPERTIES
  LABELS "application;systemverilog;negative"
  TIMEOUT 600)

# The variable a nonblocking assignment writes is the innermost declaration of
# its root identifier visible at the statement: static and automatic locals of
# one name in sibling blocks, locals hiding module variables, void functions
# (IEEE 1800-2023 6.21, 10.4.2, 23.9). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.sv-nba-scopes
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_nba_scopes"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_nba_scopes/run_sv_nba_scopes.cmake"
)
set_tests_properties(fsim.application.sv-nba-scopes PROPERTIES
  LABELS "application;systemverilog;negative;positive"
  TIMEOUT 600)

# Named-event arrays through typedefs, larger than 65,536 events and selected
# hierarchically in loop generate blocks, and hierarchical names through
# escaped identifiers holding '.' and '[' (IEEE 1800-2023 5.6.1, 7.4, 15.5,
# 23.6, 23.8). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.sv-event-paths
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_event_paths"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_event_paths/run_sv_event_paths.cmake"
)
set_tests_properties(fsim.application.sv-event-paths PROPERTIES
  LABELS "application;systemverilog;positive"
  TIMEOUT 600)

# Names written with `::` and escaped identifiers holding `::` (IEEE
# 1800-2023 5.6.1, 8.23, 8.25, 26.3), and a typedef inherited through a
# type-parameter base (8.13; F-BE-06). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.sv-scoped-names
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_scoped_names"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_scoped_names/run_sv_scoped_names.cmake"
)
set_tests_properties(fsim.application.sv-scoped-names PROPERTIES
  LABELS "application;systemverilog;positive"
  TIMEOUT 600)

# A task call in `fork ... join_none` runs in a thread of its own and its
# delay and event waits suspend only that thread (IEEE 1800-2023 9.3.2, 9.4,
# 15.5.1); the thread's class property writes after the waits land. Interpreter,
# kernel, verified kernel and the kernel with every procedure hosted.
add_test(
  NAME fsim.application.sv-fork-task-calls
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_fork_task_calls"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_fork_task_calls/run_sv_fork_task_calls.cmake"
)
set_tests_properties(fsim.application.sv-fork-task-calls PROPERTIES
  LABELS "application;systemverilog;positive"
  TIMEOUT 600)

# Nonblocking assignments to elements of fixed, dynamic, queue and associative
# string arrays (IEEE 1800-2023 7.4, 10.4.2). Interpreter, kernel and verified
# kernel.
add_test(
  NAME fsim.application.sv-nba-string-elements
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_nba_string_elements"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_nba_string_elements/run_sv_nba_string_elements.cmake"
)
set_tests_properties(fsim.application.sv-nba-string-elements PROPERTIES
  LABELS "application;systemverilog;positive"
  TIMEOUT 600)

# Package variables whose declaration assignments read variables or call
# functions are initialized before any procedure starts, in declaration order
# and package dependency order (IEEE 1800-2023 6.8, 6.21, 10.5). Interpreter,
# kernel and verified kernel.
add_test(
  NAME fsim.application.sv-package-initializers
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_package_initializers"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_package_initializers/run_sv_package_initializers.cmake"
)
set_tests_properties(fsim.application.sv-package-initializers PROPERTIES
  LABELS "application;systemverilog;positive"
  TIMEOUT 600)

# Static variable declaration initializers that are not elaboration constants
# initialize plain, resolved and aggregate targets before any procedure is
# armed: no event for a SystemVerilog procedure, no transaction for a VHDL
# process (IEEE 1800-2023 6.8, 6.21). Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.sv-initializer-targets
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_initializer_targets"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/sv_initializer_targets/run_sv_initializer_targets.cmake"
)
set_tests_properties(fsim.application.sv-initializer-targets PROPERTIES
  LABELS "application;systemverilog;mixed;positive"
  TIMEOUT 600)

# A design's compiled objects are ordered, linked and given their IEEE
# packages by the units they define, not by checksums that carry the
# workspace path: compile, elaborate and simulate report the same in several
# workspace directories. Interpreter, kernel and verified kernel.
add_test(
  NAME fsim.application.vhdl-workspace-object-order
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/workspace_object_order"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/workspace_object_order/run_workspace_object_order.cmake"
)
set_tests_properties(fsim.application.vhdl-workspace-object-order PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# A package in a header that separately compiled sources include links as
# one package; differing copies are refused at compile.
add_test(
  NAME fsim.application.workspace-shared-header
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/workspace_shared_header"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/workspace_shared_header/run_shared_header.cmake"
)
set_tests_properties(fsim.application.workspace-shared-header PROPERTIES
  LABELS "application;workspace;positive"
  TIMEOUT 600)

# Wide and nine-value operations the v4 kernel compiles inline, with no
# runtime helper: weak 128-element vectors (dynamic selects, part inserts,
# signal assignment), shifts and rotates with a signed amount, VHDL integer
# arithmetic, numeric_std division, the matching equality, a VHDL-93 shared
# variable, SystemVerilog division, modulo, power and dynamic part
# selects of a wide variable, wide-result dynamic part selects, and dynamic
# part-select writes to array elements (byte lanes of a memory). The interpreter, the kernel, the kernel under
# FSIM_KERNEL_VERIFY and the reference scheduler must all equal the
# hand-derived .expected files.
add_test(
  NAME fsim.application.inline-ops-vhdl
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=inline_ops
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Weak values ('H', 'L', 'W') of a constant assigned with a delay, by
# transport, to a resolved signal (IEEE 1076-2019 10.5.2.2, 14.7.3.2): the
# projected transaction carries the nine values into the resolution
# (values checked with nvc 1.23.1).
add_test(
  NAME fsim.application.inline-ops-weak-projected
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=weak_projected
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-shared-variable
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=shared_variable
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=1993
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Protected-object variables edited in place (owner Q-C3-1): methods edit
# elements, call other methods of the same object (which read, edit or
# replace the whole variable) and read again; a heap of records behind an
# access type; two objects of one type; another process after a wait.
add_test(
  NAME fsim.application.inline-ops-protected-views
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=protected_views
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-systemverilog
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=inline_arith
    -DFSIM_LANGUAGE=sv
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-part-select-wide
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=part_select_wide
    -DFSIM_LANGUAGE=sv
    -DFSIM_FORBID_GENERIC=DynamicPartSelect
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-mem-part
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=mem_part
    -DFSIM_LANGUAGE=sv
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Wide moves into a resolved net and reversed part selects of an ascending
# source, which the kernel does not fuse into one word-level move (wide_load,
# wide_alu and wide_store instead), and concatenations of a VHDL-driven
# nine-value net with SystemVerilog constants (a Logic9 operand of a Logic4
# result reads through coerce_weak).
add_test(
  NAME fsim.application.inline-ops-wide-move
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_move
    -DFSIM_LANGUAGE=sv
    -DFSIM_FORBID_GENERIC=DynamicPartSelect
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Concurrent-assertion evaluators compile to native member code (IEEE
# 1800-2023 16.14): no member of the run may report the operation tier, and
# the monitor's tick and outcome pop (SvaOperation) and the sampled-value
# reads (ReadSignal: $sampled, $rose, $fell, $past) are kernel instructions,
# never the operation helper (task #186 stage 2). The outcome reports of the
# directives (Display, a library operation) keep their helper.
add_test(
  NAME fsim.application.inline-ops-assertion-members
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_members
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation|register_width|wide_host_read|display_source|width_conflict)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal\;Binary\;Branch\;Concatenate\;Extract\;Insert\;ConditionalSelect\;LogicalBinary\;LogicalNot\;Reduction\;CopyRegister\;WriteBlocking\;WriteUpdate\;WaitRegion"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The attempt automaton of a concurrent assertion directive as generated code
# (IEEE 1800-2023 16.7-16.14; task #186): the plans of sequences, `not`,
# implications, followed-by, `cover sequence`, `disable iff` and the sampled
# value functions run in the kernel's own code (no `reason=effect:sva_tick`
# host tick; the growth of the attempt block is the one helper that stays).
# FSIM_KERNEL_SVA_CHECK ticks a reference monitor on a copy of the block after
# every generated tick and fails the run when the blocks differ. The counts
# are derived from the stimulus table by an independent evaluation of the
# semantics (see the fixture).
add_test(
  NAME fsim.application.inline-ops-assertion-automaton
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_automaton
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation|register_width|wide_host_read|display_source|width_conflict)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Recursive properties (IEEE 1800-2023 16.12.17) as generated code: the
# plan's back edges are calls through the record's node, and instances give
# way to the operand their outcome now is; FSIM_KERNEL_SVA_CHECK compares
# every generated tick with the host monitor.
add_test(
  NAME fsim.application.inline-ops-assertion-recursive
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_recursive
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Delay and repetition bounds that differ per instance of one plan text are
# read from the attempt block's bounds region by the generated automaton
# (layout 5); the ticks stay in generated code.
add_test(
  NAME fsim.application.inline-ops-assertion-bounds
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_bounds
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    -DFSIM_FORBID_NOT_COMPILED=assertion
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Multiclocked sequences (16.13.1: `##1 @(c)`, `##0 @(c)`, several clocks,
# a repetition before the clock change) run in generated code too; the clock
# words of the attempt block and the threads' clock and switching state are
# checked against the host monitor (FSIM_KERNEL_SVA_CHECK).
add_test(
  NAME fsim.application.inline-ops-assertion-multiclock
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_multiclock
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Multiclocked properties whose root is not a sequence (16.13.2, 16.13.3,
# 16.16): implications, followed-by, the property operators, if-else,
# nexttime, always, eventually, until, the abort operators and disable iff
# across two and three clocks. Their instances start at points of the trace
# and align to the ticks of their clocks in generated code too; the records
# are checked against the host monitor (FSIM_KERNEL_SVA_CHECK).
add_test(
  NAME fsim.application.inline-ops-assertion-multiclock-property
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_multiclock_property
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The assertion action controls (20.11: PassOn/PassOff, NonvacuousOn,
# VacuousOff, FailOn/FailOff, as tasks and as $assertcontrol) skip the pass
# or fail statement itself, not only its output, for assert and cover
# directives and expect statements: the outcome pop of the directive's block
# reports the switched-off outcome apart, in generated code too.
add_test(
  NAME fsim.application.inline-ops-assertion-action-control
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_action_control
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    -DFSIM_FORBID_NOT_COMPILED=assertion
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The assertion control tasks select by assertion type, directive type,
# levels and a list of scopes or assertions, with Lock and Unlock (20.11):
# concurrent assertions on the monitor and the earlier evaluator, immediate,
# observed and final deferred assertions and covers (a Kill flushes a queued
# deferred report, an Off does not), and expect statements, which On, Off
# and Kill leave alone. Generated code reads each assertion's control word.
add_test(
  NAME fsim.application.inline-ops-assertion-control-scope
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_control_scope
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The list items of the assertion control tasks name scopes and assertions
# as elaboration resolved them (IEEE 1800-2023 20.11, 23.6, 23.8; gate BE
# R5): instance array elements and loop generate blocks by constant index,
# named blocks, a task, a named process block, absolute and relative names.
add_test(
  NAME fsim.application.inline-ops-assertion-control-names
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_control_names
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Properties with local variables (IEEE 1800-2023 16.10) on the concurrent-
# property monitor: match items, flow through or/and, repetition, a wide
# local, conditional and negation, initialization assignments, local formal
# arguments, a local as an instance's actual, sampled values, disable iff
# ending an attempt in flight between two ticks (16.12), and accept_on,
# reject_on and a sampled disable condition around a property with locals
# (16.12.14). Generated code runs the monitor and answers its expression
# requests (no sva_tick helper); FSIM_KERNEL_SVA_CHECK compares every tick,
# its locals, memo and calls with the host monitor. The expected values are
# derived in the fixture.
add_test(
  NAME fsim.application.inline-ops-assertion-locals
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_locals
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# String and real local variables (16.10; a string local's words hold its
# value's number in the site's string table), a multiclocked property's
# initialization assignment at its leading clock's tick (16.13.7) and an
# expect statement with locals and a subroutine call (16.17, 16.11), whose
# procedure reads the design's sampled values for them. The expected values
# are derived in the fixture.
add_test(
  NAME fsim.application.inline-ops-assertion-local-types
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_local_types
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The assertion controls of immediate and deferred assertions (20.11): the
# pass and fail statements as the report is queued, Off leaving a queued
# deferred report to mature and Kill flushing it, final deferred ones; and
# Kill against Off of a concurrent attempt in progress.
add_test(
  NAME fsim.application.inline-ops-assertion-control-actions
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_control_actions
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The violation reports of unique, unique0 and priority case statements are
# assertion types 32, 64 and 128 of the assertion controls (20.11): On, Off,
# Kill and Lock apply to them, the convenience tasks do not.
add_test(
  NAME fsim.application.inline-ops-assertion-control-violation
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_control_violation
    -DFSIM_LANGUAGE=sv
    -DFSIM_REPORTS=warnings
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# unique, unique0 and priority if report their violations (12.4.2), and
# case and if violations wait in the pending violation report queue: they
# mature in the Observed region and a flush point drops them (12.4.2.1).
add_test(
  NAME fsim.application.inline-ops-assertion-violation-queue
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_violation_queue
    -DFSIM_LANGUAGE=sv
    -DFSIM_REPORTS=warnings
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The violation reports of the unique, unique0 and priority forms of case,
# casex, casez, case inside and case matches (12.5.3, 12.6.1), each maturing
# in the Observed region of its own time step (12.5.3.1).
add_test(
  NAME fsim.application.inline-ops-assertion-violation-case
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_violation_case
    -DFSIM_LANGUAGE=sv
    -DFSIM_REPORTS=warnings
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A deferred assertion's action may call a void function or a function
# whose value is discarded (16.4).
add_test(
  NAME fsim.application.inline-ops-assertion-deferred-call
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_deferred_call
    -DFSIM_LANGUAGE=sv
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# `always @(cb)` waits for the clocking event of the clocking block
# (14.13), with and without iff.
add_test(
  NAME fsim.application.inline-ops-clocking-event-process
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=clocking_event_process
    -DFSIM_LANGUAGE=sv
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# disable iff reads current values and disables the attempts in progress
# whenever it is true, between ticks and within a time step too (16.12,
# 16.15), with $assertcontrol Kill (20.11). The disable net is a host signal
# whose commit disables the monitor's attempts; the monitor stays compiled.
add_test(
  NAME fsim.application.inline-ops-assertion-async-disable
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_async_disable
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# accept_on and reject_on check their abort condition with sampled values at
# every time step of an attempt, sync_accept_on and sync_reject_on only at
# the clock's ticks (16.12.14): the abort net's change wakes the monitor at
# the start of the next time step; the monitor stays compiled.
add_test(
  NAME fsim.application.inline-ops-assertion-async-abort
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_async_abort
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A disable condition with a value change function becomes true at the start
# of a time step between the ticks (16.9.3, 16.12): the monitor evaluates at
# every time step of an attempt and stays compiled.
add_test(
  NAME fsim.application.inline-ops-assertion-disable-sampled
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_disable_sampled
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# An expect statement's disable iff disables its attempt at once and the
# statement completes in that time step (16.12, 16.17).
add_test(
  NAME fsim.application.inline-ops-assertion-expect-disable
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_expect_disable
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Clocking events are the same clock only when identical (16.13.1,
# 16.16.1): resolved names, edges and iff conditions, not spellings. A
# module-scope property's clk inside a generate block that declares its own
# clk is another clock; `top.clk` and `posedge (clk)` are clk's.
add_test(
  NAME fsim.application.inline-ops-assertion-clock-identity
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_clock_identity
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    -DFSIM_FORBID_NOT_COMPILED=assertion
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The clocks of a multiclocked property report their ticks through tick bits
# their clock processes set, as a single clock does (16.13): asynchronous
# aborts (16.12.14) and a disable condition with a value change function
# (16.12, 16.9.3) act between the ticks, and the monitor stays compiled (no
# event's triggered state in its tick).
add_test(
  NAME fsim.application.inline-ops-assertion-multiclock-abort
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_multiclock_abort
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-assertion-multiclock-abort-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_multiclock_abort
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# An expect statement's asynchronous aborts and a disable condition that
# reads a variable of its procedure end its attempt between the clock's
# ticks, and the statement completes there (16.17, 16.12.14, 16.12).
add_test(
  NAME fsim.application.inline-ops-assertion-expect-abort
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_expect_abort
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-assertion-expect-abort-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_expect_abort
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Procedural concurrent assertions with asynchronous aborts, multiclocked
# and singly clocked (16.14.6, 16.12.14): the procedure's enable is consumed
# at the leading clock's tick its attempt starts at.
add_test(
  NAME fsim.application.inline-ops-assertion-procedural-abort
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_procedural_abort
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-assertion-procedural-abort-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_procedural_abort
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Sampled value functions that take the assertion's clock (16.9.3) are
# kernel reads of their histories in the monitors of covers and asserts, an
# asynchronous abort's monitor too: no ReadSignal through the helper.
add_test(
  NAME fsim.application.inline-ops-assertion-inferred-clock
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_inferred_clock
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-assertion-inferred-clock-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_inferred_clock
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A program's continuous assignments run in the Reactive region (24.3.1,
# 24.3.2), and its concurrent assertions keep the scheduling of design code:
# default and explicit disable iff with current values, a disable operand
# that design code changes in the tick's Active region (the hidden disable
# net runs in the Active region), and an asynchronous reject_on (16.12,
# 16.12.14, 16.15) give the same ticks in a program as in a module.
add_test(
  NAME fsim.application.inline-ops-assertion-program-disable
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_program_disable
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-assertion-program-disable-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_program_disable
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A top-level program with a continuous assignment and disable iff
# elaborates (only its severity tasks run at elaboration, 20.11) and runs
# them (24.3.1, 16.12, 16.15).
add_test(
  NAME fsim.application.inline-ops-assertion-program-root
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_program_root
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-assertion-program-root-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_program_root
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A $assertcontrol control_type outside Table 20-5, and a negative levels
# argument of a control task, is a warning and the call has no effect; the
# run continues (20.11, 21.7.1.2).
add_test(
  NAME fsim.application.inline-ops-assertion-control-type-warning
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=assertion_control_type_warning
    -DFSIM_LANGUAGE=sv
    -DFSIM_REPORTS=warnings
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Sampled values of a 100 bit signal ($sampled, $past with a depth, $rose,
# $fell, $stable, $changed) are chunked kernel reads (KOp::wide_load sub 4
# and 5, KOp::sva_sampled_load aux 2), not host reads.
add_test(
  NAME fsim.application.inline-ops-sampled-wide
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_wide
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation|register_width|wide_host_read|display_source|width_conflict)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal\;Binary"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Sampled values of std_logic nets driven by a VHDL top level: the nine value
# rings are read by the kernel ($rose, $fell and $stable/$changed over nine
# value codes; $sampled and $past into SystemVerilog registers through the
# Logic4 mapping of IEEE 1800-2023 21.2.1.3: H reads as 1, L as 0). A plain
# read in procedural code maps the same way in every engine.
add_test(
  NAME fsim.application.inline-ops-sampled-logic9
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_logic9
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The same with FSIM_V4_STRICT=1: no process of the compiled runs, the one
# under FSIM_KERNEL_VERIFY included, runs on the reference interpreter (the
# VHDL kernel hosts the SystemVerilog assertion processes on native code).
add_test(
  NAME fsim.application.inline-ops-sampled-logic9-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_logic9
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Value change functions with an explicit clocking event read in time steps
# that are not ticks of that clock, in procedural code and in assertions of
# another clock: the time step's sampled value against the sample of the
# most recent strictly prior tick (16.9.3), inline in the compiled kernel
# (the Preponed words and the history ring); then the same with Logic9 nets
# of a VHDL top level (nine-value rings of one and of two chunks). The
# -strict runs set FSIM_V4_STRICT=1 (no process on the reference
# interpreter in a compiled run).
add_test(
  NAME fsim.application.inline-ops-sampled-between-ticks
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_between_ticks
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-sampled-between-ticks-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_between_ticks
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-sampled-between-ticks-logic9
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_between_ticks_logic9
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-sampled-between-ticks-logic9-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_between_ticks_logic9
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation\;ReadSignal"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The global clocking future functions (16.9.4): $future_gclk is a plain read
# of the signal in the kernel; the comparing forms read the host.
add_test(
  NAME fsim.application.inline-ops-sampled-gclk
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_gclk
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_GENERIC=SvaOperation"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The comparing global clocking functions (16.9.4) on std_logic nets of a
# VHDL top level: a SystemVerilog reader compares the mapped values (21.2.1.3
# / UG900), so '0' -> 'L', 'H' -> '1' and 'Z' -> 'Z' are steady; the
# comparing forms read the host, as in sampled-gclk. The -strict run sets
# FSIM_V4_STRICT=1.
add_test(
  NAME fsim.application.inline-ops-sampled-gclk-logic9
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_gclk_logic9
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-sampled-gclk-logic9-strict
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_gclk_logic9
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1\;FSIM_V4_STRICT=1"
    -DFSIM_FORBID_EFFECT=sva_tick
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=SvaOperation"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A glitching clock (two rising edges in one time step) with a change of
# the sampled signal between them. IEEE 1800-2023 16.5 leaves such a clock
# undefined; fsim ticks an assertion once per time step, and the compiled
# kernel's inline sampled reads ($past, $sampled; task #186 stage 2) match
# the interpreter and FSIM_KERNEL_VERIFY on it (engine parity, 16.9.3).
add_test(
  NAME fsim.application.inline-ops-sampled-glitch
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_glitch
    -DFSIM_LANGUAGE=sv
    # $time in the action blocks is an inline load of the kernel's time.
    -DFSIM_FORBID_GENERIC=SystemVerilogMath
    "-DFSIM_FORBID_REASON=tier:not_compiled:(assertion|operation)"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-concat-logic9
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=concat_logic9
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    -DFSIM_FORBID_GENERIC=Concatenate\;ReadSignal\;WriteUpdate
    -DFSIM_FORBID_EFFECT=wide_load\;wide_concat\;wide_store
    # The undriven nine-value signal feeding the SystemVerilog input port is
    # a kernel signal (IEEE 1076-2019 14.7.5.2: it keeps its initial value).
    -DFSIM_MIN_OWNED=4
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-concat-logic9-narrow
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=concat_logic9_narrow
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    -DFSIM_FORBID_GENERIC=Concatenate
    # The undriven nine-value signal feeding the SystemVerilog input port is
    # a kernel signal (IEEE 1076-2019 14.7.5.2: it keeps its initial value).
    -DFSIM_MIN_OWNED=6
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-sv-shift-logic9
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sv_shift_logic9
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    -DFSIM_FORBID_GENERIC=Shift
    # The undriven nine-value signal feeding the SystemVerilog input port is
    # a kernel signal (IEEE 1076-2019 14.7.5.2: it keeps its initial value).
    -DFSIM_MIN_OWNED=8
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-poly-call
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=poly_call
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-deep-call
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=deep_call
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=recursive_call\;frame_not_isolated
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-deep-frames
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=deep_frames
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=recursive_call\;recursive_frame_storage\;frame_not_isolated
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-recursive-storage
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=recursive_storage
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=recursive_call\;recursive_frame_storage\;frame_not_isolated
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-family-access
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=family_access
    -DFSIM_LANGUAGE=sv
    -DFSIM_FORBID_GENERIC=ReadSignal\;WriteUpdate\;WriteUpdateSlice
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-part-slice-resolved
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=part_slice_resolved
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_GENERIC=WriteUpdateDynamicPartSlice
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A std_logic signal several VHDL processes drive is resolved in generated
# code (the std_logic_1164 resolution_table over the drivers of each element,
# IEEE 1076-2019 14.7.3.2): a scalar, a vector, a vector of 70 elements, all
# 81 value pairs, and the initial resolution of '-' and '-' (14.7.5.2). The
# kernel run must not store any of those signals through the host
# (reason=host:store_host, host:wide_store), and the interpreter, the kernel,
# the verified kernel and the reference scheduler equal the hand-derived
# reports.
add_test(
  NAME fsim.application.inline-ops-resolved-drivers
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=resolved_drivers
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The same with drivers that cover different elements of a 130-element and an
# 8-element vector: an element only one process drives keeps that driver's
# value (also '-'), the others resolve.
add_test(
  NAME fsim.application.inline-ops-resolved-partial
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=resolved_partial
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Elements of a std_logic_vector that no process drives keep the default
# value (IEEE 1076-2019 14.7.3.2): a 130-element vector whose drivers overlap
# (resolved in generated code) and an 8-element one whose drivers are disjoint
# (no resolution), each with undriven elements, stay kernel-owned.
add_test(
  NAME fsim.application.inline-ops-resolved-holes
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=resolved_holes
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A guarded assignment to a signal that is not guarded leaves its driver
# unchanged while the guard is false (IEEE 1076-2019 11.6): the equivalent
# process has no disconnection branch. The kernel owns the signals.
add_test(
  NAME fsim.application.inline-ops-guarded-unguarded
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=guarded_unguarded
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A guarded bus of a resolved subtype of the design's own with a 2 ns
# disconnection: a later value deletes a pending null transaction, a value
# reconnects a disconnected driver, and null transactions of one cycle take
# effect together (IEEE 1076-2019 7.4, 10.5.2.2, 11.6, 14.7.2, 14.7.3.2).
# The bus's value with no connected driver, the function's result for a
# null array, is a constant elaboration evaluates: no program for it is
# left off the compiled kernel.
add_test(
  NAME fsim.application.inline-ops-guarded-user-bus
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=guarded_user_bus
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Guarded signals of a resolved subtype of the design's own, a register and
# a bus, with guarded assignments and null waveform elements of processes:
# the compiled kernel runs the function over the connected drivers, and with
# none a bus takes the function's result for a null array and a register
# keeps its value (IEEE 1076-2019 6.4.2.3, 10.5.2.2, 14.7.3.2).
add_test(
  NAME fsim.application.inline-ops-guarded-user-register
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=guarded_user_register
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Guarded std_logic signals: a disconnected driver of a bus contributes no
# value (all drivers off gives the resolution of a null array, 'Z'), a
# register keeps its last value, a null waveform element and a disconnection
# specification schedule null transactions, and a slice block disconnects
# only its bits (IEEE 1076-2019 6.4.2.3, 6.9, 10.5.2.2, 11.6, 14.7.3.2);
# traced, the kernel publishes the same values to the host.
add_test(
  NAME fsim.application.inline-ops-guarded-std-logic
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=guarded_std_logic
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Resolution functions the design declares run as compiled kernel code
# (IEEE 1076-2019 4.6, 14.7.3.2), a guarded register's programs for fewer
# connected drivers too; guarded drivers disconnect and reconnect (11.6,
# 14.7.2), and a register keeps its value with none connected.
add_test(
  NAME fsim.application.inline-ops-user-resolved
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=user_resolved
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Signals of resolved subtypes the design declares whose drivers are all
# processes are kernel-owned: the kernel holds each driver's value and runs
# the resolution function in the update phase, once for the round's
# changes, delayed and transport transactions included (IEEE 1076-2019 4.6,
# 14.7.3.2, 14.7.5.2); traced, it publishes the same values to the host.
add_test(
  NAME fsim.application.inline-ops-user-resolved-kernel
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=user_resolved_kernel
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_NOT_COMPILED=register_width
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The same for resolution functions over STD_ULOGIC: the kernel keeps the
# signal's nine states and passes the drivers' STD_ULOGIC values to the
# function (IEEE 1076-2019 4.6, 14.7.3.2), for a scalar, an array of
# resolved elements and a vector resolved as a whole.
add_test(
  NAME fsim.application.inline-ops-user-resolved-nine
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=user_resolved_nine
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_NOT_COMPILED=register_width
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# An inout port of a resolved subtype is one source of its actual: its
# driving value is the resolution function over the port's own drivers (its
# default with none), its effective value the actual's (IEEE 1076-2019
# 14.7.3.2, 14.7.3.3), with a function that is not idempotent (a sum).
add_test(
  NAME fsim.application.inline-ops-user-resolved-inout
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=user_resolved_inout
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=5
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Inout ports of a resolved subtype nested two deep, the inner port the
# actual of the middle one, which is associated with a signal or with an
# element of one: each port's driving value is one source of its actual in
# the same cycle (IEEE 1076-2019 14.7.3.2, 14.7.3.3), with a sum.
add_test(
  NAME fsim.application.inline-ops-user-resolved-inout-nested
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=user_resolved_inout_nested
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=10
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The history attributes of kernel-owned signals (IEEE 1076-2019 16.2.4):
# 'EVENT, 'ACTIVE, 'LAST_VALUE, 'LAST_EVENT, 'LAST_ACTIVE and the edge
# predicates, read in the delta cycle of an update and in later ones.
add_test(
  NAME fsim.application.inline-ops-history-basic
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=history_basic
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_FORBID_GENERIC=SignalEvent\;SignalActive\;SignalLastValue\;SignalLastEvent\;SignalLastActive"
    # The kernel adds no signal to a trace (its hidden last-value signals).
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    -DFSIM_MIN_OWNED=4
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The history of kernel signals through every way they change or are
# assigned: a wired port formal, a transport delay line, a waveform, a
# resolved signal, an element of a vector and of a record (IEEE 1076-2019
# 16.2.4, 14.7.3.1).
add_test(
  NAME fsim.application.inline-ops-history-paths
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=history_paths
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_FORBID_GENERIC=SignalEvent\;SignalActive\;SignalLastValue\;SignalLastEvent\;SignalLastActive"
    # The kernel adds no signal to a trace (its hidden last-value signals).
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    -DFSIM_MIN_OWNED=6
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# S'DELAYED(T) as a kernel signal (IEEE 1076-2019 16.2.4): its driver copies
# the prefix as a transport assignment after T, one cycle later for T = 0.
add_test(
  NAME fsim.application.inline-ops-history-delayed
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=history_delayed
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_FORBID_GENERIC=SignalEvent\;SignalActive\;SignalLastValue\;SignalLastEvent\;SignalLastActive"
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A wait on S'TRANSACTION resumes for every transaction on S, also one that
# leaves its value (IEEE 1076-2019 16.2.4, 14.7.3.1).
add_test(
  NAME fsim.application.inline-ops-transaction-wait
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=transaction_wait
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_DEOPT=1
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# S'TRANSACTION is updated in the update phase of the cycle S is active,
# before any process resumes (IEEE 1076-2019 14.7.4, 14.7.5.2): a direct read
# in the next cycle sees the toggle, a copy one cycle later.
add_test(
  NAME fsim.application.inline-ops-history-transaction
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=history_transaction
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# S(i)'TRANSACTION toggles on the transactions of element i alone; S'TRANSACTION on
# any element (IEEE 1076-2019 16.2.4, 14.7.4); toggles are checked relative.
add_test(
  NAME fsim.application.inline-ops-history-transaction-element
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=history_transaction_element
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_MIN_OWNED=4
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# S'TRANSACTION in a sensitivity list and in a wait on, with an unchanged-value
# assignment (IEEE 1076-2019 16.2.4, 14.7.4, 11.3); toggles are checked relative.
add_test(
  NAME fsim.application.inline-ops-history-transaction-sensitivity
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=history_transaction_sensitivity
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_MIN_OWNED=2
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# S'STABLE(T) and S'QUIET(T) as kernel signals: the kernel evaluates them in
# the update phase of the cycle of the event or transaction on S (IEEE
# 1076-2019 16.2.4, 14.7.4).
add_test(
  NAME fsim.application.inline-ops-history-stable-quiet
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=history_stable_quiet
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_MIN_OWNED=9
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Inout ports of a resolved subtype associated with a slice and with an
# element of an array of resolved elements: each element has the port's
# driving value of its element as one source (IEEE 1076-2019 14.7.3.2).
add_test(
  NAME fsim.application.inline-ops-user-resolved-inout-slice
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=user_resolved_inout_slice
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=5
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A guarded (bus) inout port of a resolved subtype: its driving value is the
# function over its connected drivers, and over a null array with none
# (IEEE 1076-2019 6.4.2.3, 14.7.3.2); on every engine.
add_test(
  NAME fsim.application.inline-ops-guarded-user-split
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=guarded_user_split
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The two chains of the nested ports updating in different cycles.
add_test(
  NAME fsim.application.inline-ops-user-resolved-inout-nested-late
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=user_resolved_inout_nested_late
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=10
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A guarded inout port of a resolved subtype with ten drivers: the variant
# for each number of connected drivers is the function's, none is special.
add_test(
  NAME fsim.application.inline-ops-guarded-user-split-many
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=guarded_user_split_many
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The same three ports deep: every port's driving value reaches its actual in
# the cycle its source changes, the whole chain in the compiled kernel.
add_test(
  NAME fsim.application.inline-ops-user-resolved-inout-nested3
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=user_resolved_inout_nested3
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=7
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Conversion functions on an inout port of an unresolved subtype: the port's
# driving value converted on its way to the actual and the actual's effective
# value converted on its way back, in the same cycle (IEEE 1076-2019 6.5.7.1,
# 14.7.3.2, 14.7.3.3).
add_test(
  NAME fsim.application.inline-ops-conv-integer
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_integer
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A type conversion in the formal part and a conversion function in the
# actual part of an inout port between two integer types (IEEE 1076-2019
# 6.5.7.1, 9.3.6).
add_test(
  NAME fsim.application.inline-ops-conv-type
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_type
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Conversion functions on an inout port of a resolved subtype of the design's
# own: the conversion of the port's driving value is one source of the actual,
# the conversion of the actual's effective value is the port's, and no source
# of it (IEEE 1076-2019 6.5.7.1, 14.7.3.2, 14.7.3.3). The design has three
# signals (w, the port p and its driving value); the conversions are no
# signals of their own (gate BE R5), and the kernel owns all three.
add_test(
  NAME fsim.application.inline-ops-conv-user-resolved
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_user_resolved
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# `inv(p) => inv(w)` on an inout std_logic port leaves w at its inverted
# driving value and not at 'U': the conversion of the actual is no source of
# the port (IEEE 1076-2019 6.5.7.1, 14.7.3.2, 14.7.3.3, 14.7.5.2).
add_test(
  NAME fsim.application.inline-ops-conv-std-logic
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_std_logic
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The same with another driver on the actual: the converted driving value is
# one source of w, resolved with the other by std_logic_1164's function.
add_test(
  NAME fsim.application.inline-ops-conv-std-logic-shared
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_std_logic_shared
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A conversion function in the actual part only of an inout port of an
# unresolved subtype: `p => f(w)` (IEEE 1076-2019 6.5.7.1).
add_test(
  NAME fsim.application.inline-ops-conv-actual-integer
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_actual_integer
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The same for a resolved subtype of the design's own.
add_test(
  NAME fsim.application.inline-ops-conv-actual-user-resolved
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_actual_user_resolved
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A std_logic actual driven by a process, by the conversion of an inout
# port's driving value and by the conversion of an out port (IEEE 1076-2019
# 6.5.7.1, 14.7.3.2).
add_test(
  NAME fsim.application.inline-ops-conv-std-logic-mixed
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_std_logic_mixed
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=4
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Type conversions between REAL and INTEGER on an inout REAL port (IEEE 1076-2019
# 6.5.7.1, 9.3.6).
add_test(
  NAME fsim.application.inline-ops-conv-real
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_real
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Conversion functions between REAL and INTEGER on an inout REAL port.
add_test(
  NAME fsim.application.inline-ops-conv-real-function
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_real_function
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=3
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A type conversion of an alias of an external name of a user integer type
# (IEEE 1076-2019 8.7, 9.3.6).
add_test(
  NAME fsim.application.inline-ops-conv-alias
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=conv_alias
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Signals no process drives keep their initial value and live in the kernel
# (IEEE 1076-2019 14.7.3.1, 14.7.5.2).
add_test(
  NAME fsim.application.inline-ops-undriven-signals
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=undriven_signals
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    "-DFSIM_FORBID_REASON=host:(store_host|wide_store)"
    -DFSIM_MIN_OWNED=6
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Guarded signals of a composite and of a nine-value resolved subtype of the
# design's own: a driver whose elements are all null is no source, however
# the null transactions reach it (IEEE 1076-2019 10.5.2.2, 14.7.3.2).
add_test(
  NAME fsim.application.inline-ops-guarded-user-composite
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=guarded_user_composite
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_COMPARE_TRACE=1
    -DFSIM_FORBID_DEOPT=1
    -DFSIM_FORBID_NOT_COMPILED=register_width\;operation
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A source of a resolved signal that is a composite with null and non-null
# elements is an error of the run on every engine (IEEE 1076-2019 14.7.3.2).
add_test(
  NAME fsim.application.inline-ops-partial-null-source
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=partial_null_source
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_EXPECT_ERROR=FSIM-RUN-VHDLNULL-001
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-net-dynamic-write
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=net_dynamic_write
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-part-slice-vhdl
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=part_slice_vhdl
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_GENERIC=WriteUpdateDynamicPartSlice
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Wide and dynamic accesses the kernel compiles inline (#166): 96 bit host
# signals read and written through the register file's chunks (with and
# without the kernel's mirrors of host signals), nine-value and two-plane
# shared variables written through a variable part select or index, 128 bit
# values written through a dynamic index or part select as pieces, and 128 bit
# elements of unpacked arrays (KOp::mem_read and mem_write sub 1).
add_test(
  NAME fsim.application.inline-ops-wide-host
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_host
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_GENERIC=ReadSignal\;WriteProjected\;WriteProjectedSlice\;WriteProjectedDynamicSlice\;Extract
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-host-unmirrored
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_host
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -DFSIM_FORBID_GENERIC=ReadSignal\;WriteProjected\;WriteProjectedSlice\;WriteProjectedDynamicSlice\;Extract
    -DFSIM_KERNEL_ENV=FSIM_KERNEL_NO_MIRRORS=1
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-shared-part
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=shared_part
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=1993
    -DFSIM_FORBID_GENERIC=WriteBlockingDynamicPartSlice
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-dyn-write
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_dyn_write
    -DFSIM_LANGUAGE=sv
    -DFSIM_FORBID_GENERIC=WriteBlockingDynamicPartSlice\;WriteUpdateDynamicPartSlice
    -DFSIM_FORBID_EFFECT=store_slot_dynamic\;store_slot_part
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-container
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_container
    -DFSIM_LANGUAGE=sv
    -DFSIM_FORBID_GENERIC=ContainerRead\;WriteContainerObjectElement
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Queues, dynamic, associative and bounded queue arrays of the module that
# the v4 kernel holds as its own dynamic containers (IEEE 1800-2023 7.5,
# 7.9, 7.10): every member compiles, and only library operations (the
# displays) reach a helper.
add_test(
  NAME fsim.application.inline-ops-design-containers
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=design_containers
    -DFSIM_LANGUAGE=sv
    -DFSIM_LIBRARY_ONLY=1
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Fixed-size arrays of an automatic task that the array manipulation
# methods reach as whole values (IEEE 1800-2023 7.4, 7.12): the kernel holds
# them as its own containers, indexed by their declared ranges; every
# member compiles, and only the displays reach a helper. The task is a
# shared program: with every template compiled before the run
# (FSIM_STATIC_KERNEL_LAZY_RUNS=0), the initial process's code calls it
# directly (owner 12-10: counted at run time, none through the helper or
# the bytecode).
add_test(
  NAME fsim.application.inline-ops-fixed-containers
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=fixed_containers
    -DFSIM_LANGUAGE=sv
    -DFSIM_LIBRARY_ONLY=1
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=0\;FSIM_PROFILE_KERNEL=1"
    -DFSIM_REQUIRE_DIRECT_PROGRAM_CALLS=1
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Two instances of one module specialization whose functions read the
# instance's own port and variable: each instance's processes call its own
# function's program, never the other instance's (a process template
# replayed across the instances did: F-BF-SV-TEMPLATE-OCCURRENCE). Values
# from Vivado xsim 2025.2.1.
add_test(
  NAME fsim.application.inline-ops-module-function-instances
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=module_function_instances
    -DFSIM_LANGUAGE=sv
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Module functions shared per specialization (owner 12-10, C2): a function
# naming only a parameter is one program for the instances of one
# specialization, another for a second; functions reading a port (directly
# or through another function) or a static local stay each instance's.
# Values from Vivado xsim 2025.2.1.
add_test(
  NAME fsim.application.inline-ops-module-function-specializations
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=module_function_specializations
    -DFSIM_LANGUAGE=sv
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A package function's two-state program copy called 100000 times in a
# default (lazy) run: once the caller's code compiles, every call runs the
# copy's code directly, none through the helper (REPLAN C1 B1, R7 S7). The
# kernel run sets the default lazy threshold (FSIM_STATIC_KERNEL_LAZY_RUNS=1),
# also in the gate's bytecode lane, which holds other runs on the bytecode.
add_test(
  NAME fsim.application.inline-ops-program-calls-hot
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=program_calls_hot
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=1\;FSIM_PROFILE_KERNEL=1"
    -DFSIM_REQUIRE_DIRECT_PROGRAM_CALLS=warm
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# The same copy called with 'U' and 'X' actuals, every caller compiled
# from the start: calls with known values run directly, the others take the
# helper and the full code, each with nvc's values.
add_test(
  NAME fsim.application.inline-ops-program-calls-marks
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=program_calls_marks
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=0\;FSIM_PROFILE_KERNEL=1"
    -DFSIM_REQUIRE_DIRECT_PROGRAM_CALLS=fallback
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Nested procedures that read and write their enclosing procedure's
# variables by up-level reference (IEEE 1076-2019 4.2.1, 12.1), one with an
# out formal whose actual is such a variable (4.2.2.2: the formal's value is
# copied back last). The kernel passes the up-level variables as copies of
# the invocation (copy_windows), so with every caller compiled from the start
# each nested call runs directly from generated code, none through the
# helper or the bytecode (the values are nvc 1.23.1's).
add_test(
  NAME fsim.application.inline-ops-program-calls-windows
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=program_calls_windows
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=0\;FSIM_PROFILE_KERNEL=1"
    -DFSIM_REQUIRE_DIRECT_PROGRAM_CALLS=1
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A function reading an INTEGER field of an array of records whose other
# fields hold 'U' (IEEE 1076-2019 4.2.1, 6.4.2.2): its two-state code reads
# the array with its X planes, so with every caller compiled from the start
# each call runs directly from generated code, none through the helper or
# the bytecode (the values are nvc 1.23.1's).
add_test(
  NAME fsim.application.inline-ops-program-calls-unknown-fields
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=program_calls_unknown_fields
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=0\;FSIM_PROFILE_KERNEL=1"
    -DFSIM_REQUIRE_DIRECT_PROGRAM_CALLS=1
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Two-state functions that branch on 'U', 'X', 'Z', 0 and 1 fields of an
# array of records (IEEE 1076-2019 9.2.3, 16.7): a run reading an unknown
# field hands the read to the full code, so every call returns the value
# the field gives, on every lane (the values are nvc 1.23.1's).
add_test(
  NAME fsim.application.inline-ops-program-calls-unknown-values
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=program_calls_unknown_values
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=0"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Functions applying each kind of operation (equality, relation, addition,
# conversion, reduction, shift, index, logical, slice, record copy,
# matching equality) to STD_LOGIC_VECTOR fields holding 'U', 'X', 'Z' and
# 0/1 of an array of records (IEEE 1076-2019 9.2, 16.7, 16.8): two-state
# code reading an unknown hands over, so every lane gives nvc 1.23.1's
# values.
add_test(
  NAME fsim.application.inline-ops-program-calls-unknown-ops
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=program_calls_unknown_ops
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=0"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# ?= of wide STD_LOGIC_VECTOR array elements with a 'U' operand in two-state
# code (IEEE 1076-2019 9.2.3): the result's 'U' survives the hand-over to the
# full code, as nvc 1.23.1 prints it (audit 12-19 of the registers_known
# relaxation: X before the fix).
add_test(
  NAME fsim.application.inline-ops-program-calls-match-unknown
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=program_calls_match_unknown
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=0"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Procedures nested in a package procedure that reach its variables only as
# operands of STD.ENV operations (IEEE 1076-2019 16.5: DIR_DELETEDIR's
# status, TO_STRING of a TIME_RECORD, TIME_TO_SECONDS, SECONDS_TO_TIME):
# each call reads and writes them as nvc 1.23.1 does (audit 12-19: copying
# only the windows the operations' register lists name lost these).
add_test(
  NAME fsim.application.inline-ops-program-calls-windows-env
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=program_calls_windows_env
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2019
    "-DFSIM_KERNEL_ENV=FSIM_STATIC_KERNEL_LAZY_RUNS=0"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A chain of zero-delay signal assignments and a counter that feeds back on
# itself for 600 delta cycles (IEEE 1076-2008 14.7.5.3): 'EVENT, 'LAST_EVENT,
# 'LAST_VALUE, 'STABLE, 'TRANSACTION and a postponed process see each delta
# as the interpreter (and nvc 1.23.1) do while the kernel begins those delta
# cycles itself (Scheduler::warp_delta, at least 600 of them).
add_test(
  NAME fsim.application.inline-ops-delta-warp-chain
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=delta_warp_chain
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_PROFILE_KERNEL=1"
    -DFSIM_MIN_DELTA_WARPS=600
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A clock, a counter, a transport-delayed copy and a process waiting on
# them with conditions and timeouts (IEEE 1076-2008 10.2, 14.7.5): update
# phases, deltas, 'LAST_EVENT across time steps, NOW through TEXTIO and
# STD.ENV.FINISH mid-run as the interpreter (and nvc 1.23.1) give them while
# the kernel runs the time steps itself (StaticKernel::activate_vhdl_warp,
# at least 3000 of the run's 3999).
add_test(
  NAME fsim.application.inline-ops-delta-warp-clock
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=delta_warp_clock
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_PROFILE_KERNEL=1"
    -DFSIM_MIN_TIME_WARPS=3000
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A protected type of a package with STRING, LINE and access-to-STRING
# fields that a clocked process updates and another reads after zero-delay
# handshakes: values and times as the interpreter (and nvc) give them while
# the kernel, which owns the fields, runs the delta cycles and the time
# steps itself (I6-2-P1, owner 12-19).
add_test(
  NAME fsim.application.inline-ops-delta-warp-protected
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=delta_warp_protected
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_KERNEL_ENV=FSIM_PROFILE_KERNEL=1"
    -DFSIM_MIN_DELTA_WARPS=1000
    -DFSIM_MIN_TIME_WARPS=3000
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Two zero-delay assignments that feed each other never settle: with the
# kernel beginning the delta cycles itself the run still ends with the
# delta-cycle limit's error at the time the loop started, after the report
# before it, in the interpreter, the kernel and the verified kernel.
add_test(
  NAME fsim.application.inline-ops-delta-warp-limit
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=delta_warp_limit
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    "-DFSIM_EXPECT_ERROR=FSIM-RUN-DELTA-0001.*tick 7000000;"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Whole-array reductions and equality of fixed-size arrays beyond the dense
# storage budget (sparse: stored elements, the background's run counts, the
# dense bit-plane image; IEEE 1800-2023 7.4, 7.12.3, 7.12.4, 11.4.5) in
# compiled member code; only the displays reach a helper.
add_test(
  NAME fsim.application.inline-ops-sparse-containers
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sparse_containers
    -DFSIM_LANGUAGE=sv
    -DFSIM_LIBRARY_ONLY=1
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Class allocations and property reads and writes (IEEE 1800-2023 8.4 -
# 8.9) in compiled member code, each through its own runtime helper; the
# verified run checks the thread's random stream across each allocation
# (18.14.1).
add_test(
  NAME fsim.application.inline-ops-class-properties
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=class_properties
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# `%p` of queues, dynamic, associative, fixed and bounded arrays of an
# automatic task and of the module (IEEE 1800-2023 21.2.1.6): the display
# and $sformatf stay host calls that format the kernel's own containers;
# no member stays off the compiled kernel.
add_test(
  NAME fsim.application.inline-ops-container-pattern
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=container_pattern
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_NOT_COMPILED=[A-Za-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Fixed-size arrays of strings of an automatic task (IEEE 1800-2023 6.16,
# 7.4, 7.6): the kernel holds them as its own containers, a string element
# per text slot, indexed by their declared ranges; no member stays off the
# compiled kernel.
add_test(
  NAME fsim.application.inline-ops-fixed-strings
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=fixed_strings
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_NOT_COMPILED=[A-Za-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A reduction whose with clause reduces each row of a two-dimensional
# array (IEEE 1800-2023 7.12.3): the row copies' checked index arithmetic
# (IntegerBinary) is generated code in a SystemVerilog member.
add_test(
  NAME fsim.application.inline-ops-nested-reduction
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=nested_reduction
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    "-DFSIM_FORBID_GENERIC=IntegerBinary"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Procedural sampled value functions (IEEE 1800-2023 16.5.1, 16.9.3): the
# kernel holds the Preponed values and histories of the signals it samples,
# snapshots them in generated code, and FSIM_KERNEL_SVA_CHECK compares them
# with the host's rule at every snapshot and append.
add_test(
  NAME fsim.application.inline-ops-sampled-kernel-state
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=sampled_kernel_state
    -DFSIM_LANGUAGE=sv
    "-DFSIM_KERNEL_ENV=FSIM_KERNEL_SVA_CHECK=1"
    -DFSIM_FORBID_NOT_COMPILED=assertion
    "-DFSIM_FORBID_GENERIC=ReadSignal"
    -DFSIM_MIN_OWNED=5
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Two-dimensional fixed-size arrays of an automatic task (IEEE 1800-2023
# 7.4, 7.6): kernel-held elements, whose element accesses and whole-array
# copy are generated code (no mem_copy helper).
add_test(
  NAME fsim.application.inline-ops-automatic-arrays
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=automatic_arrays
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -DFSIM_FORBID_EFFECT=mem_copy
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Mailboxes, semaphores and automatic events (IEEE 1800-2023 15.3 - 15.5)
# in a compiled SystemVerilog member: handle, element and result registers
# take the widths the runtime writes.
add_test(
  NAME fsim.application.inline-ops-synchronization-objects
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=synchronization_objects
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Unpacked structures of an automatic task (IEEE 1800-2023 7.2): flat
# leaves the kernel holds, whose member reads and writes are generated code.
add_test(
  NAME fsim.application.inline-ops-automatic-structures
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=automatic_structures
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Unpacked structures of a module (IEEE 1800-2023 7.2, 37.17): leaves the
# host bridges to packed signals, which generated code binds and writes as
# the signals' fields.
add_test(
  NAME fsim.application.inline-ops-module-structures
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=module_structures
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Whole unpacked arrays of a module written as a whole (IEEE 1800-2023
# 10.3, 10.4): packed memories' slots copied or queued by generated code.
add_test(
  NAME fsim.application.inline-ops-whole-array-writes
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=whole_array_writes
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -DFSIM_FORBID_EFFECT=mem_copy
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Process handles (IEEE 1800-2023 9.7, 18.13) and $timeformat (20.4.2) in
# generated code: per-kind host helpers, verified runs replaying the format.
add_test(
  NAME fsim.application.inline-ops-process-services
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=process_services
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# $dist_* (IEEE 1800-2023 20.14.2) writing its seed back and tagged-union
# tag checks (11.9) in generated code; a failed check reports once, also
# under FSIM_KERNEL_VERIFY.
add_test(
  NAME fsim.application.inline-ops-dist-and-tags
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=dist_and_tags
    -DFSIM_LANGUAGE=sv
    -DFSIM_REPORTS=all
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# $sformatf with a run-time format string (IEEE 1800-2023 21.3.3) in
# generated code.
add_test(
  NAME fsim.application.inline-ops-runtime-format
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=runtime_format
    -DFSIM_LANGUAGE=sv
    -DFSIM_EXPECT_ERROR=FSIM-RUN-0001
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Force and release of host signals (IEEE 1800-2023 10.6.2) in generated
# code; verified runs replay the forced value.
add_test(
  NAME fsim.application.inline-ops-force-release
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=force_release
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# Delayed, gate-delay and inertial updates of host signals (IEEE 1800-2023
# 9.4.5, 10.3.3, 28.16) in generated code.
add_test(
  NAME fsim.application.inline-ops-delayed-writes
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=delayed_writes
    -DFSIM_LANGUAGE=sv
    "-DFSIM_FORBID_REASON=tier:not_compiled:[a-z_0-9:]+"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-thread
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_thread
    -DFSIM_LANGUAGE=sv
    -DFSIM_FORBID_GENERIC=ReadSignal\;WriteBlocking\;WriteUpdate\;WriteBlockingSlice\;CopyRegister\;LoadConstant\;UnaryNot
    -DFSIM_FORBID_EFFECT=wide_load\;wide_store\;wide_copy\;wide_const\;wide_alu
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-four-plane
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=four_plane
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=vtop
    -DFSIM_FORBID_GENERIC=WriteBlockingDynamicSlice\;WriteUpdateDynamicSlice
    -DFSIM_FORBID_EFFECT=store_slot_dynamic
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A VHDL process that drives a wide std_logic_vector inout port with the
# nine-value constants 'H', 'L' and 'Z' and a signal of all nine values, on a
# net that SystemVerilog drives too: it compiles inline in the v4 kernel at
# 65 bits, at 512 (8 chunks, unrolled) and at 513 and 1400 (word loops), with
# no helper for the stores into the kernel-resolved net.
add_test(
  NAME fsim.application.inline-ops-wide-bus-65
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_bus_65
    -DFSIM_SOURCE=wide_bus
    -DFSIM_GENERICS=W=65
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=top
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -DFSIM_FORBID_EFFECT=store_vhdl\;wide_store
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-bus-512
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_bus_512
    -DFSIM_SOURCE=wide_bus
    -DFSIM_GENERICS=W=512
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=top
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -DFSIM_FORBID_EFFECT=store_vhdl\;wide_store
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-bus-513
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_bus_513
    -DFSIM_SOURCE=wide_bus
    -DFSIM_GENERICS=W=513
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=top
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -DFSIM_FORBID_EFFECT=store_vhdl\;wide_store
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-bus-1400
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_bus_1400
    -DFSIM_SOURCE=wide_bus
    -DFSIM_GENERICS=W=1400
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=top
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -DFSIM_FORBID_EFFECT=store_vhdl\;wide_store
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# TO_HSTRING and TO_OSTRING of std_logic_vector, signed, unsigned and
# bit_vector values with mixed, all-Z, all-X and weak groups and lengths that
# are not a multiple of 4 or 3, as the STD_LOGIC_1164 and NUMERIC_STD bodies
# define them.
add_test(
  NAME fsim.application.inline-ops-hstring-groups
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=hstring_groups
    -DFSIM_LANGUAGE=vhdl
    -DFSIM_STANDARD=2008
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
# A VHDL slice assignment at a signal index of a value wider than 64 bits (65,
# 512, 513 and 1000 bits) to a kernel-resolved net that SystemVerilog drives
# too, compiled inline in 64-bit pieces with no helper.
add_test(
  NAME fsim.application.inline-ops-wide-dyn-bus-65
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_dyn_bus_65
    -DFSIM_SOURCE=wide_dyn_bus
    -DFSIM_GENERICS=W=72\;N=65
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=top
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -DFSIM_FORBID_EFFECT=store_vhdl
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-dyn-bus-512
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_dyn_bus_512
    -DFSIM_SOURCE=wide_dyn_bus
    -DFSIM_GENERICS=W=520\;N=512
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=top
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -DFSIM_FORBID_EFFECT=store_vhdl
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-dyn-bus-513
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_dyn_bus_513
    -DFSIM_SOURCE=wide_dyn_bus
    -DFSIM_GENERICS=W=524\;N=513
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=top
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -DFSIM_FORBID_EFFECT=store_vhdl
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
add_test(
  NAME fsim.application.inline-ops-wide-dyn-bus-1000
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops"
    -DFSIM_CASE=wide_dyn_bus_1000
    -DFSIM_SOURCE=wide_dyn_bus
    -DFSIM_GENERICS=W=1008\;N=1000
    -DFSIM_LANGUAGE=mixed
    -DFSIM_TOP=top
    -DFSIM_FORBID_NOT_COMPILED=register_width
    -DFSIM_FORBID_EFFECT=store_vhdl
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/inline_ops/run_inline_ops.cmake"
)
set_tests_properties(
  fsim.application.inline-ops-vhdl
  fsim.application.inline-ops-shared-variable
  fsim.application.inline-ops-protected-views
  fsim.application.inline-ops-weak-projected
  fsim.application.inline-ops-wide-host
  fsim.application.inline-ops-wide-host-unmirrored
  fsim.application.inline-ops-shared-part
  fsim.application.inline-ops-wide-dyn-write
  fsim.application.inline-ops-wide-container
  fsim.application.inline-ops-design-containers
  fsim.application.inline-ops-fixed-containers
  fsim.application.inline-ops-module-function-instances
  fsim.application.inline-ops-module-function-specializations
  fsim.application.inline-ops-program-calls-hot
  fsim.application.inline-ops-program-calls-marks
  fsim.application.inline-ops-program-calls-windows
  fsim.application.inline-ops-program-calls-unknown-fields
  fsim.application.inline-ops-program-calls-unknown-values
  fsim.application.inline-ops-program-calls-unknown-ops
  fsim.application.inline-ops-program-calls-match-unknown
  fsim.application.inline-ops-program-calls-windows-env
  fsim.application.inline-ops-delta-warp-chain
  fsim.application.inline-ops-delta-warp-clock
  fsim.application.inline-ops-delta-warp-limit
  fsim.application.inline-ops-delta-warp-protected
  fsim.application.inline-ops-sparse-containers
  fsim.application.inline-ops-class-properties
  fsim.application.inline-ops-nested-reduction
  fsim.application.inline-ops-container-pattern
  fsim.application.inline-ops-fixed-strings
  fsim.application.inline-ops-sampled-kernel-state
  fsim.application.inline-ops-automatic-arrays
  fsim.application.inline-ops-synchronization-objects
  fsim.application.inline-ops-automatic-structures
  fsim.application.inline-ops-module-structures
  fsim.application.inline-ops-whole-array-writes
  fsim.application.inline-ops-process-services
  fsim.application.inline-ops-dist-and-tags
  fsim.application.inline-ops-runtime-format
  fsim.application.inline-ops-force-release
  fsim.application.inline-ops-delayed-writes
  fsim.application.inline-ops-systemverilog
  fsim.application.inline-ops-part-select-wide
  fsim.application.inline-ops-wide-move
  fsim.application.inline-ops-concat-logic9
  fsim.application.inline-ops-assertion-members
  fsim.application.inline-ops-assertion-automaton
  fsim.application.inline-ops-assertion-recursive
  fsim.application.inline-ops-assertion-bounds
  fsim.application.inline-ops-assertion-multiclock
  fsim.application.inline-ops-sampled-wide
  fsim.application.inline-ops-sampled-logic9
  fsim.application.inline-ops-sampled-logic9-strict
  fsim.application.inline-ops-sampled-between-ticks
  fsim.application.inline-ops-sampled-between-ticks-strict
  fsim.application.inline-ops-assertion-multiclock-abort
  fsim.application.inline-ops-assertion-multiclock-abort-strict
  fsim.application.inline-ops-assertion-expect-abort
  fsim.application.inline-ops-assertion-expect-abort-strict
  fsim.application.inline-ops-assertion-procedural-abort
  fsim.application.inline-ops-assertion-procedural-abort-strict
  fsim.application.inline-ops-assertion-inferred-clock
  fsim.application.inline-ops-assertion-inferred-clock-strict
  fsim.application.inline-ops-sampled-between-ticks-logic9
  fsim.application.inline-ops-sampled-between-ticks-logic9-strict
  fsim.application.inline-ops-sampled-gclk
  fsim.application.inline-ops-sampled-gclk-logic9
  fsim.application.inline-ops-sampled-gclk-logic9-strict
  fsim.application.inline-ops-sampled-glitch
  fsim.application.inline-ops-concat-logic9-narrow
  fsim.application.inline-ops-sv-shift-logic9
  fsim.application.inline-ops-poly-call
  fsim.application.inline-ops-family-access
  fsim.application.inline-ops-part-slice-resolved
  fsim.application.inline-ops-resolved-drivers
  fsim.application.inline-ops-resolved-partial
  fsim.application.inline-ops-net-dynamic-write
  fsim.application.inline-ops-part-slice-vhdl
  fsim.application.inline-ops-wide-thread
  fsim.application.inline-ops-four-plane
  fsim.application.inline-ops-wide-bus-65
  fsim.application.inline-ops-wide-bus-512
  fsim.application.inline-ops-wide-bus-513
  fsim.application.inline-ops-wide-bus-1400
  fsim.application.inline-ops-hstring-groups
  fsim.application.inline-ops-wide-dyn-bus-65
  fsim.application.inline-ops-wide-dyn-bus-512
  fsim.application.inline-ops-wide-dyn-bus-513
  fsim.application.inline-ops-wide-dyn-bus-1000
  fsim.application.inline-ops-mem-part PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# Weak std_logic values made at run time without a constant of their own:
# std_ulogic'val of a signal and a TEXTIO read.
add_test(
  NAME fsim.application.vhdl-weak-sources
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/weak_sources"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/weak_sources/run_weak_sources.cmake"
)
set_tests_properties(fsim.application.vhdl-weak-sources PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# Arithmetic, logic, shifts, reductions, comparisons and conditionals on 65,
# 128, 200 and 256 bit values, with x and z elements, in a thread and in
# combinational members of the v4 kernel (KOp::wide_alu), against bit-by-bit
# oracles; also under FSIM_KERNEL_VERIFY.
add_test(
  NAME fsim.application.systemverilog-wide-alu
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/wide_alu"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/wide_alu/run_wide_alu.cmake"
)
set_tests_properties(fsim.application.systemverilog-wide-alu PROPERTIES
  LABELS "application;systemverilog;static-kernel;positive"
  TIMEOUT 900)

# The same for std_logic_vectors of all nine values and bit_vector shifts
# and rotations in VHDL.
add_test(
  NAME fsim.application.vhdl-wide-alu
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/wide_alu"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/wide_alu/run_wide_alu.cmake"
)
set_tests_properties(fsim.application.vhdl-wide-alu PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# Field reads and writes on 65 to 272 bit values (KOp::wide_alu extract,
# insert and dynamic_insert) in a thread and in combinational members, with
# x and z elements, against bit-by-bit oracles; also under
# FSIM_KERNEL_VERIFY.
add_test(
  NAME fsim.application.systemverilog-wide-fields
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/wide_fields"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/wide_fields/run_wide_fields.cmake"
)
set_tests_properties(fsim.application.systemverilog-wide-fields PROPERTIES
  LABELS "application;systemverilog;static-kernel;positive"
  TIMEOUT 900)

# The same for slices and elements of std_logic_vectors of all nine values.
add_test(
  NAME fsim.application.vhdl-wide-fields
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/wide_fields"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/wide_fields/run_wide_fields.cmake"
)
set_tests_properties(fsim.application.vhdl-wide-fields PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# The matching equality "?=" of std_logic_vectors of 65 to 256 elements
# holding all nine values (KOp::wide_alu vhdl_match_equal, with the 'U' of the
# result), against an element-by-element oracle and hand-derived results,
# compiled inline (no operation helper) and under FSIM_KERNEL_VERIFY.
add_test(
  NAME fsim.application.vhdl-wide-match
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/wide_match"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/wide_match/run_wide_match.cmake"
)
set_tests_properties(fsim.application.vhdl-wide-match PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# VHDL behavioral processes in the v4 kernel: wait on/until/for and their
# combinations with a timeout, zero-delay assignments (waits.vhd); delayed,
# transport, reject ... inertial and multi-element assignments with the
# projected output waveform edit rules (delays.vhd). The reports of the
# interpreter, the kernel and the kernel under FSIM_KERNEL_VERIFY equal the
# hand-derived LRM results; every process of waits.vhd is a compiled kernel
# member. FSIM_KERNEL_VERIFY replays compiled thread activations (waits.vhd,
# the SystemVerilog threads.sv, classes.sv with a blocking write, $display,
# a task call, fork-join_none, strings and files, and replay_effects.sv with
# private frame arrays, a mirrored switch output, scans into module variables
# and nonblocking writes of every element form of slot-held memories) on the
# reference evaluator with its effects
# shadowed, and an injected mismatch (FSIM_KERNEL_VERIFY_INJECT=thread) must
# be reported. mirror_reads.sv has kernel processes read wide host nets
# (several drivers resolved by the host, part-select and bit writes, a sole
# driver mirrored as it writes) through the kernel's mirrors, which the
# verified run checks against the host's values.
add_test(
  NAME fsim.application.vhdl-behavioral-process
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/behavioral_process"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/behavioral_process/run_behavioral_process.cmake"
)
set_tests_properties(fsim.application.vhdl-behavioral-process PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# A protected method's heap passed to an allocating program trades headers
# instead of being copied at each call (audit r19 F2).
add_test(
  NAME fsim.application.vhdl-heap-swap
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/heap_swap/run_heap_swap.cmake"
)
set_tests_properties(fsim.application.vhdl-heap-swap PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# A protected object's heap a program binds per activation stays a shared
# value, not kernel storage copied whole at each call (owner Q-R19-1).
add_test(
  NAME fsim.application.vhdl-heap-shared
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/heap_swap/run_heap_shared.cmake"
)
set_tests_properties(fsim.application.vhdl-heap-shared PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# A protected object's private array of records with std_logic fields: its
# methods' element parts and whole records run in place in native code, and
# record actuals pass to native program calls (closure audit item 1).
add_test(
  NAME fsim.application.vhdl-protected-in-place
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/protected_in_place/run_protected_in_place.cmake"
)
set_tests_properties(fsim.application.vhdl-protected-in-place PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# Two designs with concurrent assertions share one workspace's kernel code
# cache: the second restores a template from the first's stored object, whose
# other templates call the first design's automata.
add_test(
  NAME fsim.application.sv-kernel-shared-cache
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/kernel_shared_cache/run_kernel_shared_cache.cmake"
)
set_tests_properties(fsim.application.sv-kernel-shared-cache PROPERTIES
  LABELS "application;systemverilog;static-kernel;positive"
  TIMEOUT 600)

# One field of one element of a protected object's private array of
# records: the kernel reads it from the object's storage, fused with the
# element part select (closure audit item 1(c)).
add_test(
  NAME fsim.application.vhdl-protected-field-read
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/protected_field_read/run_protected_field_read.cmake"
)
set_tests_properties(fsim.application.vhdl-protected-field-read PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# The time and delta cycle the end of a run reports when the kernel ran the
# last time step itself.
add_test(
  NAME fsim.application.vhdl-final-delta
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/final_delta/run_final_delta.cmake"
)
set_tests_properties(fsim.application.vhdl-final-delta PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 300)

# Module-level fixed-size arrays of strings (IEEE 1800-2023 6.16, 7.4.6),
# held as kernel storage: writes, copies, patterns and indexes outside the
# bounds, with the generated code checked by LLVM's verifier.
add_test(
  NAME fsim.application.sv-fixed-string-arrays
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/systemverilog/fixed_string_arrays/run_fixed_string_arrays.cmake"
)
set_tests_properties(fsim.application.sv-fixed-string-arrays PROPERTIES
  LABELS "application;systemverilog;static-kernel;positive"
  TIMEOUT 600)
# Slices and whole-array assignments of arrays with run-time index ranges
# run on the kernel's own arrays (closure audit item 8).
add_test(
  NAME fsim.application.vhdl-shaped-native
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/shaped_native/run_shaped_native.cmake"
)
set_tests_properties(fsim.application.vhdl-shaped-native PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# The lowered-body cache relocates a program's invoker-heap type ids when
# the design's type table changes between elaborations (audit r19 F1).
add_test(
  NAME fsim.application.vhdl-body-cache-heaps
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/body_cache_heaps/run_body_cache_heaps.cmake"
)
set_tests_properties(fsim.application.vhdl-body-cache-heaps PROPERTIES
  LABELS "application;vhdl;cache;positive"
  TIMEOUT 600)

# A VHDL process's first activation goes on in its native code at a loop
# header once that code is compiled (loop entry): the run's lines, the
# hand-over count, the switch that turns it off, and the verified replay.
add_test(
  NAME fsim.application.vhdl-loop-entry
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/loop_entry"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/loop_entry/run_loop_entry.cmake"
)
set_tests_properties(fsim.application.vhdl-loop-entry PROPERTIES
  LABELS "application;vhdl;static-kernel;positive"
  TIMEOUT 600)

# The TEXTIO subprograms of IEEE.STD_LOGIC_1164 for STD_ULOGIC and
# STD_ULOGIC_VECTOR on every engine path.
add_test(
  NAME fsim.application.vhdl-std-logic-textio
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/std_logic_textio"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/std_logic_textio/run_std_logic_textio.cmake"
)
set_tests_properties(fsim.application.vhdl-std-logic-textio PROPERTIES
  LABELS "application;vhdl;positive"
  TIMEOUT 600)

# Contextual subprogram programs (REPLAN R3): a VHDL procedure with a signal
# formal of mode in and a SystemVerilog function with a `const ref` formal,
# on every engine with and without FSIM_SHARED_SUBPROGRAMS=1.
add_test(
  NAME fsim.application.contextual-subprograms
  COMMAND "${CMAKE_COMMAND}"
    "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
    "-DFSIM_FIXTURE_DIR=${PROJECT_SOURCE_DIR}/tests/fixtures/contextual_subprograms"
    -P
    "${PROJECT_SOURCE_DIR}/tests/fixtures/contextual_subprograms/run_contextual_subprograms.cmake"
)
set_tests_properties(fsim.application.contextual-subprograms PROPERTIES
  LABELS "application;vhdl;systemverilog;positive"
  TIMEOUT 600)

# Application cases can create Tcl interpreters directly or launch the CLI
# from a temporary working directory. Cover both Tcl's native initializer and
# fsim's override; the separate installed/relocation tests must remain unseeded.
if(FSIM_WITH_BUNDLED_TCL)
  get_property(application_tests DIRECTORY PROPERTY TESTS)
  foreach(application_test IN LISTS application_tests)
    if(application_test MATCHES "^fsim\\.application(\\.|$)")
      set_property(TEST "${application_test}" APPEND PROPERTY ENVIRONMENT
        "FSIM_TCL_LIBRARY=${FSIM_FETCHED_TCL_LIBRARY_DIR}"
        "TCL_LIBRARY=${FSIM_FETCHED_TCL_LIBRARY_DIR}")
    endif()
  endforeach()
endif()

# SDF backannotation of VITAL models (IEEE 1076.4-2000 5.2): the cells in
# fixtures/sdf/vital_annotation take their timing generics from SDF files at
# `fsim elaborate`, and each simulated trace is compared with the trace that
# the header comment of its test bench derives by hand (see docs/sdf.md,
# "VITAL models").
set(FSIM_SDF_VITAL_FIXTURES
  "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/sdf/vital_annotation")
# fsim_add_sdf_vital_case(NAME SOURCES SDF ROOT TOP EXPECTED [options]):
# SOURCES and SDF are "|"-separated fixture file names; the case runs on both
# engines and compares the trace with EXPECTED. The options ELABORATE_MESSAGE
# (a failing `fsim elaborate`), SIMULATE_SDF with SIMULATE_MESSAGE (a failing
# `fsim simulate --sdf`; without SIMULATE_MESSAGE the run's trace is compared)
# and DELAY_MODE select the other forms; the option
# ELABORATE_WARNING lists "|"-separated texts that `fsim elaborate` must report
# as it succeeds.
function(fsim_add_sdf_vital_case FSIM_NAME FSIM_SOURCES FSIM_SDF FSIM_ROOT
    FSIM_TOP FSIM_EXPECTED)
  cmake_parse_arguments(PARSE_ARGV 6 FSIM_CASE ""
    "ELABORATE_MESSAGE;ELABORATE_WARNING;SIMULATE_SDF;SIMULATE_MESSAGE;DELAY_MODE;DEBUG_COMMAND" "")
  set(FSIM_SOURCE_PATHS "")
  foreach(FSIM_SOURCE IN LISTS FSIM_SOURCES)
    string(APPEND FSIM_SOURCE_PATHS "|${FSIM_SDF_VITAL_FIXTURES}/${FSIM_SOURCE}")
  endforeach()
  string(SUBSTRING "${FSIM_SOURCE_PATHS}" 1 -1 FSIM_SOURCE_PATHS)
  set(FSIM_SDF_PATHS "")
  foreach(FSIM_FILE IN LISTS FSIM_SDF)
    string(APPEND FSIM_SDF_PATHS "|${FSIM_SDF_VITAL_FIXTURES}/${FSIM_FILE}")
  endforeach()
  if(NOT "${FSIM_SDF_PATHS}" STREQUAL "")
    string(SUBSTRING "${FSIM_SDF_PATHS}" 1 -1 FSIM_SDF_PATHS)
  endif()
  set(FSIM_SIMULATE_SDF_PATHS "")
  if(NOT "${FSIM_CASE_SIMULATE_SDF}" STREQUAL "")
    set(FSIM_SIMULATE_SDF_PATHS
      "${FSIM_SDF_VITAL_FIXTURES}/${FSIM_CASE_SIMULATE_SDF}")
  endif()
  set(FSIM_EXPECTED_PATH "")
  set(FSIM_ENGINES v4 interpreter)
  if(NOT "${FSIM_EXPECTED}" STREQUAL "")
    set(FSIM_EXPECTED_PATH "${FSIM_SDF_VITAL_FIXTURES}/${FSIM_EXPECTED}")
  else()
    set(FSIM_ENGINES v4)
  endif()
  foreach(FSIM_ENGINE IN LISTS FSIM_ENGINES)
    add_test(
      NAME fsim.sdf-vital.${FSIM_NAME}.${FSIM_ENGINE}
      COMMAND
        "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_SOURCES=${FSIM_SOURCE_PATHS}"
        "-DFSIM_SDF=${FSIM_SDF_PATHS}"
        "-DFSIM_SDF_ROOT=${FSIM_ROOT}"
        "-DFSIM_TOP=${FSIM_TOP}"
        "-DFSIM_ENGINE=${FSIM_ENGINE}"
        "-DFSIM_EXPECTED=${FSIM_EXPECTED_PATH}"
        "-DFSIM_DELAY_MODE=${FSIM_CASE_DELAY_MODE}"
        "-DFSIM_ELABORATE_MESSAGE=${FSIM_CASE_ELABORATE_MESSAGE}"
        "-DFSIM_ELABORATE_WARNING=${FSIM_CASE_ELABORATE_WARNING}"
        "-DFSIM_SIMULATE_SDF=${FSIM_SIMULATE_SDF_PATHS}"
        "-DFSIM_SIMULATE_MESSAGE=${FSIM_CASE_SIMULATE_MESSAGE}"
        "-DFSIM_DEBUG_COMMAND=${FSIM_CASE_DEBUG_COMMAND}"
        "-DFSIM_WORK_DIR=${PROJECT_BINARY_DIR}/tests/sdf-vital/${FSIM_NAME}-${FSIM_ENGINE}"
        -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunSdfVitalCase.cmake")
    set_tests_properties(
      fsim.sdf-vital.${FSIM_NAME}.${FSIM_ENGINE}
      PROPERTIES LABELS "fast;sdf;vital;conformance")
  endforeach()
endfunction()
fsim_add_sdf_vital_case(path-30 "cells.vhd;tb_path.vhd" "path_30.sdf"
  tb_path tb_path path.expected)
fsim_add_sdf_vital_case(path-30-max "cells.vhd;tb_path.vhd" "path_30.sdf"
  tb_path tb_path path_max.expected DELAY_MODE max)
fsim_add_sdf_vital_case(path-21 "cells.vhd;tb_path.vhd" "path_21.sdf"
  tb_path tb_path path.expected)
fsim_add_sdf_vital_case(increment "cells.vhd;tb_cells_cases.vhd"
  "increment_30.sdf" tb_increment tb_increment increment.expected)
fsim_add_sdf_vital_case(generate "cells.vhd;tb_generate.vhd" "generate_30.sdf"
  tb_generate tb_generate generate.expected)
fsim_add_sdf_vital_case(check-30 "cells.vhd;tb_check.vhd" "check_30.sdf"
  tb_check tb_check check.expected)
fsim_add_sdf_vital_case(check-21 "cells.vhd;tb_check.vhd" "check_21.sdf"
  tb_check tb_check check.expected)
# One VITAL check per bit of a bus, each reading its element of a vector
# timing generic; the SDF entry for d[1] annotates that element only.
fsim_add_sdf_vital_case(vbit-default "vbit.vhd" ""
  tb_vbit tb_vbit vbit_default.expected)
fsim_add_sdf_vital_case(vbit-30 "vbit.vhd" "vbit_30.sdf"
  tb_vbit tb_vbit vbit.expected)
fsim_add_sdf_vital_case(device "cells.vhd;tb_cells_cases.vhd" "device_30.sdf"
  tb_device tb_device device.expected)
fsim_add_sdf_vital_case(interconnect "cells.vhd;tb_cells_cases.vhd"
  "interconnect_30.sdf" tb_interconnect tb_interconnect interconnect.expected)
fsim_add_sdf_vital_case(names "names.vhd" "names_30.sdf"
  tb_names tb_names names.expected)
# No SDF file: the tipd_a delay of the concurrent VitalWireDelay must act on
# the later edges (a rises at 10 ns, falls at 30 ns), not only at time 0.
fsim_add_sdf_vital_case(wire-refire "cells.vhd;tb_path.vhd" ""
  tb_path tb_path unannotated.expected)
fsim_add_sdf_vital_case(vector-retain "vector.vhd"
  "vector_30.sdf" tb_vector tb_vector vector.expected)
fsim_add_sdf_vital_case(error-retain-restriction
  "vector.vhd" "retain_bad_30.sdf" tb_vector tb_vector ""
  ELABORATE_MESSAGE "FSIM-SDF-VITAL-011")
fsim_add_sdf_vital_case(unsupported "cells.vhd;tb_path.vhd"
  "unsupported_40.sdf" tb_path tb_path unannotated.expected)
fsim_add_sdf_vital_case(error-missing-generic "cells.vhd;tb_path.vhd"
  "missing_generic_30.sdf" tb_path tb_path ""
  ELABORATE_MESSAGE "FSIM-SDF-VITAL-002")
fsim_add_sdf_vital_case(error-too-few-values "cells.vhd;tb_path.vhd"
  "too_few_30.sdf" tb_path tb_path ""
  ELABORATE_MESSAGE "FSIM-SDF-VITAL-004")
fsim_add_sdf_vital_case(error-illegal-identifier "cells.vhd;tb_path.vhd"
  "bad_name_30.sdf" tb_path tb_path ""
  ELABORATE_MESSAGE "FSIM-SDF-VITAL-001")
# A generic of the size of a VitalDelayType01 that is a user record of two
# TIME values takes no SDF delay: only VITAL delay types do (FSIM-SDF-VITAL-003;
# IEEE 1076.4-2000 5.1.1, 9.1).
fsim_add_sdf_vital_case(error-not-vital-type "cells_record.vhd;tb_path.vhd"
  "record_30.sdf" tb_path tb_path ""
  ELABORATE_MESSAGE "FSIM-SDF-VITAL-003")
# A VITAL model that a SystemVerilog module instantiates directly: its output
# port is a standard-logic signal that a SystemVerilog net carries.
fsim_add_sdf_vital_case(direct-from-systemverilog
  "direct_core.vhd;direct_top.sv" "direct.sdf" direct_bench direct_bench
  direct.expected)
# An INTERCONNECT in the cell of a SystemVerilog parent whose destination is
# the input port of a VHDL instance sets that instance's tipd_ generic
# (IEEE 1076.4-2000 5.2.7.1.4).
fsim_add_sdf_vital_case(systemverilog-parent-interconnect
  "cells.vhd;boundary_interconnect.sv" "boundary_interconnect.sdf" bi_bench
  bi_bench boundary_interconnect.expected)
# The multiple source mode of INTERCONNECT (IEEE 1076.4-2000 5.2.7.1.5, 6.4.1):
# each source of u2.a keeps its own delays and a change is delayed by the
# source that made it.
fsim_add_sdf_vital_case(multisource "cells.vhd;tb_multisource.vhd"
  "multisource_30.sdf" tb_multisource tb_multisource multisource.expected)
# The same for a vector interconnect delay generic (tipd_a of
# VitalDelayArrayType01) whose bus port is delayed by a wire delay generate:
# the mode is entered for each element that a second source reaches.
fsim_add_sdf_vital_case(multisource-vector
  "multisource_vector.vhd" "multisource_vector_30.sdf"
  tb_multisource_vector tb_multisource_vector multisource_vector.expected)
# A globally static aggregate generic actual with a generate parameter
# (IEEE 1076-2019 14.4.2.1): the actual takes its value in the region that
# instantiates the cell.
fsim_add_sdf_vital_case(aggregate-generic "cells.vhd;tb_cells_cases.vhd" ""
  tb_aggregate tb_aggregate aggregate.expected)
fsim_add_sdf_vital_case(error-generate-path "cells.vhd;tb_generate.vhd"
  "generate_bad_30.sdf" tb_generate tb_generate ""
  ELABORATE_MESSAGE "FSIM-SDF-RESOLVE-002")
fsim_add_sdf_vital_case(error-simulate-time "cells.vhd;tb_path.vhd" ""
  tb_path tb_path ""
  SIMULATE_SDF path_30.sdf SIMULATE_MESSAGE "FSIM-SDF-VITAL-008")
# The Tcl `fsim::sdf configure` command refuses the same file.
fsim_add_sdf_vital_case(error-tcl-session "cells.vhd;tb_path.vhd" ""
  tb_path tb_path ""
  SIMULATE_SDF path_30.sdf SIMULATE_MESSAGE "FSIM-SDF-VITAL-008"
  DEBUG_COMMAND "catch {fsim::sdf configure path_30.sdf tb_path tb_path.u1 typ}")

# SDF net delays of Verilog and SystemVerilog loads (IEEE 1364-2005 16.2.4),
# each case with the trace its header derives by hand: the drivers of one
# source that differ in drive strength, a driver that also reads the net, a load
# that drives its own port, the shapes of a source's drivers (a primitive, a
# VHDL entity, a nested instance, a constant, a pull-up, selects, a port that is
# not on the net) and the nets with bidirectional switches (no delay across a
# switch).
fsim_add_sdf_vital_case(net-strength "net_strength.sv" "net_strength.sdf"
  top top net_strength.expected)
# A force and release statement of a per-source delayed net outside the load
# reaches the load after the smallest group delay (owner rule 2026-11-07).
fsim_add_sdf_vital_case(net-hdl-force "net_hdl_force.sv" "net_hdl_force.sdf"
  top top net_hdl_force.expected)
fsim_add_sdf_vital_case(net-writer-reads "net_writer_reads.sv"
  "net_writer_reads.sdf" top top net_writer_reads.expected)
fsim_add_sdf_vital_case(net-load-drives "net_load_drives.sv"
  "net_load_drives.sdf" top top net_load_drives.expected)
fsim_add_sdf_vital_case(net-sources "net_sources_cells.vhd;net_sources.sv"
  "net_sources.sdf" top top net_sources.expected
  ELABORATE_WARNING "FSIM-SDF-SESSION-005")
fsim_add_sdf_vital_case(net-switch "net_switch.sv" "net_switch.sdf"
  top top net_switch.expected
  ELABORATE_WARNING "defines no delay across a switch")
# PORT delays of the bits of one port apply in order of occurrence (IEEE
# 1364-2005 16.3): two bit records, a slice record after a whole-port record,
# and a simulation's bit record over the whole-port record of its snapshot
# (net_port_records.sv derives each trace).
fsim_add_sdf_vital_case(net-port-bits "net_port_records.sv"
  "net_port_bits.sdf" top top net_port_bits.expected)
fsim_add_sdf_vital_case(net-port-slice "net_port_records.sv"
  "net_port_slice.sdf" top top net_port_slice.expected)
fsim_add_sdf_vital_case(net-port-layer "net_port_records.sv"
  "net_port_whole.sdf" top top net_port_layer.expected
  SIMULATE_SDF net_port_bit1.sdf)

# The shipped example: a VITAL cell below a SystemVerilog boundary, annotated
# by the SDF file of its bench (examples/sdf_vital_mixed/README.md). The IOPATH
# (1:2:3) selects 2 ns, so z follows a, which is 0 at 0 ns, 1 at 10 ns and 0 at
# 30 ns, 2 ns later: 0 at 2 ns, 1 at 12 ns, 0 at 32 ns.
foreach(FSIM_ENGINE IN ITEMS v4 interpreter)
  set(FSIM_MIXED_EXAMPLE "${PROJECT_SOURCE_DIR}/examples/sdf_vital_mixed")
  add_test(
    NAME fsim.sdf-vital.example-mixed.${FSIM_ENGINE}
    COMMAND
      "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_SOURCES=${FSIM_MIXED_EXAMPLE}/vital_cell.vhd|${FSIM_MIXED_EXAMPLE}/boundary.sv|${FSIM_MIXED_EXAMPLE}/bench.sv"
      "-DFSIM_SDF=${FSIM_MIXED_EXAMPLE}/bench.sdf"
      "-DFSIM_SDF_ROOT=mixed_bench"
      "-DFSIM_TOP=mixed_bench"
      "-DFSIM_ENGINE=${FSIM_ENGINE}"
      "-DFSIM_EXPECTED=${FSIM_SDF_VITAL_FIXTURES}/mixed.expected"
      "-DFSIM_WORK_DIR=${PROJECT_BINARY_DIR}/tests/sdf-vital/example-mixed-${FSIM_ENGINE}"
      -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunSdfVitalCase.cmake")
  set_tests_properties(
    fsim.sdf-vital.example-mixed.${FSIM_ENGINE}
    PROPERTIES LABELS "fast;sdf;vital;conformance")
endforeach()

# Verilog/SystemVerilog units compiled under different standards mix in one
# design (IEEE 1800-2023 Annex C keeps each compilation under its own
# revision): a package's members are analyzed and lowered under the package's
# own standard, and only a differing compatibility profile is refused with
# FSIM-FE-STANDARD-003. Each fixture derives its expected line in a comment.
set(FSIM_MIXED_STANDARD_FIXTURES
  "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/systemverilog/mixed_standard")
function(fsim_add_mixed_standard_case FSIM_NAME FSIM_STEPS FSIM_TOP
    FSIM_EXPECTED)
  cmake_parse_arguments(PARSE_ARGV 4 FSIM_CASE "" "FAIL_MESSAGE" "")
  foreach(FSIM_ENGINE IN ITEMS v4 interpreter)
    add_test(
      NAME fsim.mixed-standard.${FSIM_NAME}.${FSIM_ENGINE}
      COMMAND
        "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_SOURCE_DIR=${FSIM_MIXED_STANDARD_FIXTURES}"
        "-DFSIM_STEPS=${FSIM_STEPS}"
        "-DFSIM_TOP=${FSIM_TOP}"
        "-DFSIM_ENGINE=${FSIM_ENGINE}"
        "-DFSIM_EXPECTED=${FSIM_EXPECTED}"
        "-DFSIM_FAIL_MESSAGE=${FSIM_CASE_FAIL_MESSAGE}"
        "-DFSIM_WORK_DIR=${PROJECT_BINARY_DIR}/tests/mixed-standard/${FSIM_NAME}-${FSIM_ENGINE}"
        -P "${PROJECT_SOURCE_DIR}/tests/cmake/RunMixedStandardCase.cmake")
    set_tests_properties(
      fsim.mixed-standard.${FSIM_NAME}.${FSIM_ENGINE}
      PROPERTIES LABELS "fast;systemverilog;conformance")
  endforeach()
endfunction()
fsim_add_mixed_standard_case(package-2017-import-2023
  "package_2017.sv@2017|import_2023.sv@2023" tb_import "MIX import 42 5")
fsim_add_mixed_standard_case(class-2009-extends-2012
  "package_class_2009.sv@2009|extends_2012.sv@2012" tb_extends
  "MIX extends 107")
fsim_add_mixed_standard_case(class-2009-super-2017
  "package_class_2009.sv@2009|super_2017.sv@2017" tb_super
  "MIX super 107")
fsim_add_mixed_standard_case(function-2023-call-2017
  "package_function_2023.sv@2023|call_2017.sv@2017" tb_call "MIX call 3")
fsim_add_mixed_standard_case(verilog-2005-top-2023-package-2012
  "leaf_2005.v@2005|package_2012.sv@2012|top_2023.sv@2023" tb_verilog
  "MIX verilog 13")
fsim_add_mixed_standard_case(profile-mismatch
  "package_sizing.sv@2017@sizing|import_plain.sv@2017" tb_profile "unused"
  FAIL_MESSAGE "FSIM-FE-STANDARD-003")

# VHDL name analysis at compile time (IEEE 1076-2019 12.3, 12.4, 8.3, 13.2):
# every name of a compiled unit resolves by visibility, whether or not the code
# is executed; FSIM-VHDL-NAME-001/002/003 are reported by `fsim compile`.
if(TARGET fsim)
  set(vhdl_name_analysis_dir
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/name_analysis")
  add_test(
    NAME fsim.vhdl-name-analysis.legal-cases
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${vhdl_name_analysis_dir}/legal_cases_2008.vhd"
      "-DFSIM_STANDARD=2008"
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/type_analysis/run_type_case.cmake")
  set_tests_properties(
    fsim.vhdl-name-analysis.legal-cases PROPERTIES
    LABELS "application;compliance;vhdl"
    TIMEOUT 120)
  add_test(
    NAME fsim.vhdl-name-analysis.to-string-1993
    COMMAND "${CMAKE_COMMAND}"
      "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
      "-DFSIM_FIXTURE=${vhdl_name_analysis_dir}/n08_to_string.vhd"
      "-DFSIM_STANDARD=1993"
      "-DFSIM_EXPECT_CODE=FSIM-VHDL-NAME-001"
      "-DFSIM_EXPECT_LINE=7"
      -P "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/type_analysis/run_type_case.cmake")
  set_tests_properties(
    fsim.vhdl-name-analysis.to-string-1993 PROPERTIES
    LABELS "application;compliance;vhdl"
    TIMEOUT 120)
endif()

# VHDL expression typing at compile time (IEEE 1076-2019 9.3, 12.5): every
# expression of a compiled unit has exactly one interpretation in its complete
# context; FSIM-VHDL-TYPE-001/002/003 are reported by `fsim compile`. Each line
# of CASES.txt is `name<TAB>file<TAB>standard<TAB>expected code | OK`; lines
# starting with `#` are comments.
if(TARGET fsim)
  set(vhdl_type_analysis_dir
    "${PROJECT_SOURCE_DIR}/tests/fixtures/vhdl/type_analysis")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${vhdl_type_analysis_dir}/CASES.txt")
  file(STRINGS "${vhdl_type_analysis_dir}/CASES.txt" vhdl_type_cases)
  list(FILTER vhdl_type_cases EXCLUDE REGEX "^#")
  foreach(vhdl_type_case IN LISTS vhdl_type_cases)
    string(REPLACE "\t" ";" vhdl_type_fields "${vhdl_type_case}")
    list(LENGTH vhdl_type_fields vhdl_type_field_count)
    if(NOT vhdl_type_field_count EQUAL 4)
      message(FATAL_ERROR "malformed type-analysis case: ${vhdl_type_case}")
    endif()
    list(GET vhdl_type_fields 0 vhdl_type_name)
    list(GET vhdl_type_fields 1 vhdl_type_file)
    list(GET vhdl_type_fields 2 vhdl_type_standard)
    list(GET vhdl_type_fields 3 vhdl_type_expected)
    string(REPLACE "_" "-" vhdl_type_test "${vhdl_type_name}")
    set(vhdl_type_expect_arguments)
    if(NOT vhdl_type_expected STREQUAL "OK")
      set(vhdl_type_expect_arguments "-DFSIM_EXPECT_CODE=${vhdl_type_expected}")
    endif()
    add_test(
      NAME fsim.vhdl-type-analysis.${vhdl_type_test}
      COMMAND "${CMAKE_COMMAND}"
        "-DFSIM_EXECUTABLE=$<TARGET_FILE:fsim>"
        "-DFSIM_FIXTURE=${vhdl_type_analysis_dir}/${vhdl_type_file}"
        "-DFSIM_STANDARD=${vhdl_type_standard}"
        ${vhdl_type_expect_arguments}
        -P "${vhdl_type_analysis_dir}/run_type_case.cmake")
    set_tests_properties(
      fsim.vhdl-type-analysis.${vhdl_type_test} PROPERTIES
      LABELS "application;compliance;vhdl"
      TIMEOUT 120)
  endforeach()
endif()

# Windows does not search sibling build directories for dependent DLLs. Every
# build-tree executable links the one process-wide fsim bridge, which in turn
# loads the one official SystemC runtime, so expose both target directories to
# CTest without copying runtime binaries into each test directory. Kept last:
# it applies to the tests registered before it (all of them).
if(WIN32)
  function(fsim_configure_windows_test_runtime directory)
    get_property(directory_tests DIRECTORY "${directory}" PROPERTY TESTS)
    if(directory_tests)
      set_tests_properties(
        ${directory_tests}
        DIRECTORY "${directory}"
        PROPERTIES
          ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:fsim_systemc_accellera_runtime>;PATH=path_list_prepend:$<TARGET_FILE_DIR:${FSIM_SYSTEMC_UPSTREAM_RUNTIME_TARGET}>")
    endif()
    get_property(child_directories
      DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
    foreach(child_directory IN LISTS child_directories)
      fsim_configure_windows_test_runtime("${child_directory}")
    endforeach()
  endfunction()
  fsim_configure_windows_test_runtime("${CMAKE_CURRENT_SOURCE_DIR}")
endif()
