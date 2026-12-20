# SPDX-License-Identifier: Apache-2.0
# Code coverage reports how often each line ran. A combinational block that
# the kernel runs together with others of its module must not count a run that
# none of its own events caused (IEEE 1800-2023 9.4.2): the always_comb block
# below runs at time zero and once more, however often c changes.
cmake_minimum_required(VERSION 3.28)

foreach(variable FSIM_EXECUTABLE FSIM_WORK_DIR)
  if(NOT DEFINED ${variable})
    message(FATAL_ERROR "${variable} is required")
  endif()
endforeach()
file(REMOVE_RECURSE "${FSIM_WORK_DIR}")
file(MAKE_DIRECTORY "${FSIM_WORK_DIR}")
file(WRITE "${FSIM_WORK_DIR}/run_counts.sv" "module run_counts;
  logic [3:0] a = 1, c = 0, y;
  wire [3:0] z;
  always_comb begin
    y = a + 4'd1;
  end
  assign z = y ^ c;
  initial begin
    #1 a = 2;
    repeat (5) #1 c = c + 1;
    #1 $finish;
  end
endmodule
")
function(run_fsim)
  execute_process(COMMAND "${FSIM_EXECUTABLE}" ${ARGN}
    WORKING_DIRECTORY "${FSIM_WORK_DIR}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "fsim ${ARGN} failed (${result}): ${output}")
  endif()
  set(output "${output}" PARENT_SCOPE)
endfunction()
run_fsim(compile -q --code-coverage --standard 2017 run_counts.sv)
run_fsim(elaborate -q --code-coverage run_counts)
foreach(engine compiled interpreter)
  run_fsim(simulate --engine ${engine} --code-coverage
    --coverage-output ${engine}.fsimcov)
  run_fsim(coverage report --format lcov ${engine}.fsimcov)
  if(NOT output MATCHES "DA:5,2[\r\n]")
    message(FATAL_ERROR
      "${engine}: line 5 must have run twice, the report says: ${output}")
  endif()
endforeach()
message(STATUS "coverage run counts agree")
