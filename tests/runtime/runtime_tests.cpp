// SPDX-License-Identifier: Apache-2.0
#include "runtime_test_support.hpp"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string_view>

int main(const int argc, const char* const* argv)
{
    using namespace fsim::tests::runtime;
    try {
        // `--except NAME...` runs every test but the named selections (the
        // ones ctest also registers alone, so fsim.runtime does not run them
        // a second time).
        const bool excepting = argc >= 2 && std::string_view { argv[1] } == "--except";
        std::set<std::string_view> except;
        static constexpr std::string_view selections[] {
            "vpi_reference_plugins", "region_graph", "text_files", "byte_strings",
            "vhdl_matching_equality", "executor_provenance_contract",
            "generic_queue_ordering_control", "package_static_startup",
            "aggregate_proxy_driver_family", "aggregate_proxy_driver_region_registration",
            "aggregate_proxy_leaf_publications_are_not_coalesced",
            "aggregate_proxy_leaf_write_differential",
            "aggregate_proxy_sampled_data_matches_packed_reference",
            "aggregate_proxy_sampled_clock_matches_packed_reference",
            "resolved_driver_hook_maturity_and_reentrancy",
            "element_alias_observation_atomicity",
            "aggregate_force_release_observation_atomicity",
            "aggregate_force_release_followup",
        };
        for (int at = excepting ? 2 : argc; at < argc; ++at) {
            // (A name that selects nothing is a typo in the registration.)
            if (std::ranges::find(selections, std::string_view { argv[at] })
                == std::end(selections)) {
                throw std::runtime_error { "unknown runtime test selection after --except" };
            }
            except.insert(argv[at]);
        }
        const auto run = [&](const std::string_view name) {
            return !except.contains(name);
        };
        if (argc == 2 && !excepting) {
            const std::string_view selection { argv[1] };
            if (selection == "vpi_reference_plugins") {
                test_systemverilog_vpi_reference_plugins();
                std::cout << "VPI C/C++ reference plug-in tests passed\n";
                return EXIT_SUCCESS;
            }
            if (selection == "region_graph") {
                test_region_graph();
            } else if (selection == "text_files") {
                test_simir_text_files();
            } else if (selection == "byte_strings") {
                test_systemverilog_byte_strings();
            } else if (selection == "vhdl_matching_equality") {
                test_simir_vhdl_matching_equality();
            } else if (selection == "executor_provenance_contract") {
                test_executor_provenance_contract();
            } else if (selection == "generic_queue_ordering_control") {
                test_generic_queue_ordering_control();
            } else if (selection == "package_static_startup") {
                test_package_static_startup_runtime();
            } else if (selection == "aggregate_proxy_driver_family") {
                test_aggregate_proxy_driver_family();
            } else if (
                selection == "aggregate_proxy_driver_region_registration") {
                test_aggregate_proxy_driver_region_registration();
            } else if (selection == "aggregate_proxy_leaf_publications_are_not_coalesced") {
                test_aggregate_proxy_leaf_publications_are_not_coalesced();
            } else if (
                selection == "aggregate_proxy_leaf_write_differential") {
                test_aggregate_proxy_leaf_write_differential();
            } else if (
                selection
                == "aggregate_proxy_sampled_data_matches_packed_reference") {
                test_aggregate_proxy_sampled_data_matches_packed_reference();
            } else if (
                selection
                == "aggregate_proxy_sampled_clock_matches_packed_reference") {
                test_aggregate_proxy_sampled_clock_matches_packed_reference();
            } else if (selection == "resolved_driver_hook_maturity_and_reentrancy") {
                test_simir_resolved_driver_hook_maturity_and_reentrancy();
            } else if (selection == "element_alias_observation_atomicity") {
                test_element_alias_observation_atomicity();
            } else if (
                selection == "aggregate_force_release_observation_atomicity") {
                test_aggregate_force_release_observation_atomicity();
            } else if (
                selection == "aggregate_force_release_followup") {
                test_aggregate_force_release_followup();
            } else {
                throw std::runtime_error { "unknown runtime test selection" };
            }
            std::cout << "runtime selected test passed: " << selection << '\n';
            return EXIT_SUCCESS;
        }
        if (argc != 1 && !excepting) {
            throw std::runtime_error { "invalid runtime test selection" };
        }
        // FSIM-CONFORMANCE CF-COMMON-SCHEDULER-001 source=SRC-COCOTB expectation=execute
        // FSIM-CONFORMANCE CF-COMMON-SIMIR-001 source=SRC-FSIM expectation=execute
        // FSIM-CONFORMANCE CF-COMMON-FAILURE-001 source=SRC-COCOTB expectation=contain
        // FSIM-CONFORMANCE CF-COMMON-VCD-001 source=SRC-COCOTB expectation=execute
        test_logic();
        test_packed_values();
        test_sensitivity_ranges();
        if (run("region_graph")) {
            test_region_graph();
        }
        test_process_state_storage();
        if (run("executor_provenance_contract")) {
            test_executor_provenance_contract();
        }
        test_systemverilog_scalar_values();
        test_vhdl_vhpi_host_abi();
        test_vhdl_vhpi_error_and_handles();
        test_vhdl_vhpi_hierarchy_and_names();
        test_vhdl_vhpi_types_and_constraints();
        test_vhdl_vhpi_scalar_values();
        test_vhdl_vhpi_composite_values();
        test_vhdl_vhpi_special_values();
        test_vhdl_vhpi_drivers();
        test_vhdl_vhpi_writes();
        test_vhdl_vhpi_time();
        test_vhdl_vhpi_callbacks();
        test_vhdl_vhpi_foreign();
        test_vhdl_vhpi_associations();
        test_vhdl_vhpi_io();
        test_vhdl_vhpi_checkpoint_restart_and_artifact();
        test_vhdl_vhpi_reference_plugins();
        test_vhdl_vhpi_negative_matrix();
        test_systemverilog_vpi_host_abi();
        test_systemverilog_vpi_objects_and_errors();
        test_systemverilog_vpi_scalar_type_properties();
        test_systemverilog_vpi_recursive_type_descriptors();
        test_systemverilog_vpi_checked_value_reads();
        test_systemverilog_vpi_checked_writes();
        test_systemverilog_vpi_time_service();
        test_systemverilog_vpi_callbacks();
        test_systemverilog_vpi_callback_lifecycle();
        test_systemverilog_vpi_callback_rest_state();
        test_systemverilog_vpi_checkpoint_restart_and_artifact();
        if (run("vpi_reference_plugins")) {
            test_systemverilog_vpi_reference_plugins();
        }
        test_systemverilog_vpi_control();
        test_systemverilog_vpi_reset_and_finish_control();
        test_systemverilog_vpi_assertion_api();
        test_systemverilog_vpi_io_descriptors();
        test_systemverilog_vpi_io_diagnostics_and_teardown();
        test_systemverilog_vpi_system_registration_and_execution();
        test_systemverilog_vpi_system_failures();
        test_systemverilog_vpi_system_handles_and_reentry();
        test_systemverilog_vpi_system_registration_lifecycle();
        test_systemverilog_scalar_text_and_time();
        test_systemverilog_scalar_execution_surfaces();
        test_systemverilog_chandle_registry();
        if (run("byte_strings")) {
            test_systemverilog_byte_strings();
        }
        test_vhdl_psl_attempt_engine();
        test_vhdl_psl_attempt_limits();
        test_scheduler_phase_order();
        test_scheduler_private_region_scheduler_contract();
        if (run("package_static_startup")) {
            test_package_static_startup_runtime();
        }
        test_scheduler_stop_resume();
        test_scheduler_ownership_and_failure_containment();
        test_scheduler_batch_contract();
        test_scheduler_trace();
        test_scheduler_systemverilog();
        test_scheduler_time_limit_before_future_event();
        test_scheduler_safe_point_scheduling();
        test_scheduler_delta_limit();
        test_simir();
        test_public_value_reference_snapshot_contract();
        test_simir_permanent_wait();
        test_simir_update_coalescing();
        test_simir_diagnostic_environment_snapshot();
        test_simir_native_signal_dependency_masks();
        test_simir_expressions_and_edges();
        test_simir_noninitializing_static_process();
        test_simir_initial_static_wait_activation_order();
        test_simir_static_sensitivity_cohort();
        test_simir_wide_truth_and_comparison();
        test_simir_wildcard_case_matching();
        test_simir_wildcard_equality();
        if (run("vhdl_matching_equality")) {
            test_simir_vhdl_matching_equality();
        }
        test_simir_wide_reduction_and_shift();
        test_simir_signed_shift_counts();
        test_simir_wide_unsigned_arithmetic();
        test_simir_wide_signed_arithmetic();
        test_checked_vhdl_integer_operations();
        test_simir_wide_extract_and_concatenate();
        test_simir_insert_and_partial_writes();
        test_simir_dynamic_packed_indices();
        test_simir_force_release();
        test_simir_assign_is_not_force();
        test_simir_wait_order();
        test_simir_postponed_process_ordering();
        test_simir_design_stop_identity();
        test_simir_pause_resume_lifecycle();
        test_simir_final_process_lifecycle();
        test_simir_fork_process_lifecycle();
        test_simir_synchronization_objects();
        test_simir_alternate_executor_context_and_boundaries();
        test_simir_alternate_executor_dynamic_wait();
        test_simir_timed_dynamic_wait_rearm();
        test_simir_nested_calls();
        test_simir_mutable_strings();
        if (run("text_files")) {
            test_simir_text_files();
        }
        test_simir_containers();
        if (run("element_alias_observation_atomicity")) {
            test_element_alias_observation_atomicity();
        }
        if (run("aggregate_force_release_observation_atomicity")) {
            test_aggregate_force_release_observation_atomicity();
        }
        if (run("aggregate_force_release_followup")) {
            test_aggregate_force_release_followup();
        }
        if (run("generic_queue_ordering_control")) {
            test_generic_queue_ordering_control();
        }
        if (run("aggregate_proxy_leaf_publications_are_not_coalesced")) {
            test_aggregate_proxy_leaf_publications_are_not_coalesced();
        }
        if (run("aggregate_proxy_leaf_write_differential")) {
            test_aggregate_proxy_leaf_write_differential();
        }
        if (run("aggregate_proxy_sampled_data_matches_packed_reference")) {
            test_aggregate_proxy_sampled_data_matches_packed_reference();
        }
        if (run("aggregate_proxy_sampled_clock_matches_packed_reference")) {
            test_aggregate_proxy_sampled_clock_matches_packed_reference();
        }
        if (run("aggregate_proxy_driver_family")) {
            test_aggregate_proxy_driver_family();
        }
        if (run("aggregate_proxy_driver_region_registration")) {
            test_aggregate_proxy_driver_region_registration();
        }
        test_simir_retained_commit_hook_phase_and_alias_materialization();
        if (run("resolved_driver_hook_maturity_and_reentrancy")) {
            test_simir_resolved_driver_hook_maturity_and_reentrancy();
        }
        test_systemverilog_class_heap();
        test_systemverilog_uvm_object();
        test_systemverilog_uvm_object_policies();
        test_systemverilog_uvm_packer();
        test_systemverilog_uvm_synchronization_policies();
        test_systemverilog_uvm_test_runner();
        test_systemverilog_uvm_component();
        test_systemverilog_uvm_phase();
        test_systemverilog_uvm_standard_schedule();
        test_systemverilog_uvm_function_phases();
        test_systemverilog_uvm_task_phases();
        test_systemverilog_uvm_phase_lifetime();
        test_systemverilog_uvm_quiescence();
        test_systemverilog_uvm_objection();
        test_systemverilog_uvm_objection_drains();
        test_systemverilog_uvm_tlm1();
        test_systemverilog_uvm_tlm1_execution();
        test_systemverilog_uvm_analysis();
        test_systemverilog_uvm_tlm2();
        test_systemverilog_uvm_sequence_identity();
        test_systemverilog_uvm_sequence_execution();
        test_systemverilog_uvm_sequence_arbitration();
        test_systemverilog_uvm_sequence_access_and_responses();
        test_systemverilog_uvm_sequence_macros();
        test_systemverilog_uvm_sequence_handshakes();
        test_systemverilog_uvm_sequence_roles();
        test_systemverilog_uvm_sequence_role_limits();
        test_systemverilog_uvm_virtual_sequences();
        test_systemverilog_uvm_virtual_sequence_limits();
        test_systemverilog_uvm_activity();
        test_systemverilog_uvm_callbacks_and_transactions();
        test_systemverilog_uvm_register_model();
        test_systemverilog_uvm_register_values();
        test_systemverilog_uvm_register_maps();
        test_systemverilog_uvm_register_frontdoors();
        test_systemverilog_uvm_register_predictors_and_cancellation();
        test_systemverilog_uvm_register_frontdoor_limits();
        test_systemverilog_uvm_register_user_frontdoors();
        test_systemverilog_uvm_register_backdoors();
        test_systemverilog_uvm_register_backdoor_limits();
        test_systemverilog_uvm_register_standard_sequences();
        test_systemverilog_uvm_register_standard_sequence_limits();
        test_systemverilog_uvm_register_callbacks_and_coverage();
        test_systemverilog_uvm_register_callback_coverage_limits();
        test_systemverilog_uvm_checkpoint();
        test_run_state_image();
        test_run_state();
        test_reset_executors();
        test_systemverilog_uvm_registry();
        test_systemverilog_uvm_factory();
        test_systemverilog_uvm_resource_pool();
        test_systemverilog_uvm_config_db();
        test_systemverilog_uvm_command_line();
        test_systemverilog_uvm_report();
        test_systemverilog_class_methods();
        test_systemverilog_constraint_solver();
        test_simir_alternate_executor_scheduled_word_writes();
        test_simir_alternate_executor_validated_update_word_batch();
        test_simir_alternate_executor_validated_logic9_std_logic_batch();
        test_simir_alternate_executor_native_blocking_then_update_slice();
        test_simir_alternate_executor_zero_delay_and_frame();
        test_simir_static_sensitivity_domain_cohorts();
        test_simir_alternate_executor_cpp_exception_containment();
        test_simir_alternate_executor_validation();
        test_simir_external_executor_boundary_validation();
        test_simir_validated_static_wait_completion();
        test_simir_deferred_executor_state_handoff();
        test_simir_alternate_executor_event_replacement_and_cancel();
        test_simir_alternate_executor_notify_delayed();
        test_simir_alternate_executor_primitive_channel_updates();
        test_simir_alternate_executor_signal_event_window();
        test_simir_alternate_executor_event_lists();
        test_simir_named_event_origin_cross_domain();
        test_simir_assertion_metadata();
        test_simir_execution_point_ordering();
        test_simir_system_command();
        test_simir_stochastic_queues();
        test_simir_display_output();
        test_deterministic_random_values();
        test_transition_delay_selection();
        test_simir_runtime_value_delays();
        test_simir_inertial_transition_writes();
        test_simir_net_delay_writes();
        test_simir_module_paths();
        test_simir_module_timing_checks();
        test_simir_projected_writes();
        test_vital_timing_checks();
        test_vital_delay_scheduling();
        test_vital_memory_declaration();
        test_vital_memory_path_delays();
        test_vcd();
    } catch (const std::exception& error) {
        std::cerr << "runtime test failure: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "runtime tests passed\n";
    return EXIT_SUCCESS;
}
