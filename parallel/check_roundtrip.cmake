# Checks one process count. For every input: compress, decompress, and compare
# the recovered file with the original byte for byte. The .sz file must also be
# identical to the one a single process writes. Run through ctest.

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
# Let Open MPI (4 and 5) start more processes than there are cores.
set(ENV{OMPI_MCA_rmaps_base_oversubscribe} 1)
set(ENV{PRTE_MCA_rmaps_default_mapping_policy} ":oversubscribe")

function(psnappy result procs)
  execute_process(
    COMMAND "${MPIEXEC}" ${NUMPROC_FLAG} ${procs} "${PSNAPPY}" ${ARGN}
    RESULT_VARIABLE code OUTPUT_VARIABLE output ERROR_VARIABLE output)
  set(${result} "${code}" PARENT_SCOPE)
  set(output "${output}" PARENT_SCOPE)
endfunction()

function(require_success code what)
  if(NOT code EQUAL 0)
    message(FATAL_ERROR "FAILED: ${what}\n${output}")
  endif()
endfunction()

function(require_same a b what)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${a}" "${b}"
    RESULT_VARIABLE code)
  if(NOT code EQUAL 0)
    message(FATAL_ERROR "FAILED: ${what}: ${a} and ${b} differ")
  endif()
endfunction()

function(make_data)
  execute_process(COMMAND "${MAKE_TEST_DATA}" ${ARGN} RESULT_VARIABLE code)
  if(NOT code EQUAL 0)
    message(FATAL_ERROR "FAILED: make_test_data ${ARGN}")
  endif()
endfunction()

# Sizes around the 64 KiB chunk boundary, files with fewer chunks than
# processes, a larger mixed file, incompressible data, and Snappy's own samples.
set(inputs)
foreach(size 0 1 65535 65536 65537 327681 10000000)
  make_data(mixed ${size} "${WORK_DIR}/mixed_${size}")
  list(APPEND inputs "${WORK_DIR}/mixed_${size}")
endforeach()
make_data(random 1000000 "${WORK_DIR}/random_1000000")
list(APPEND inputs "${WORK_DIR}/random_1000000"
  "${TESTDATA}/urls.10K" "${TESTDATA}/fireworks.jpeg")

foreach(input ${inputs})
  get_filename_component(name "${input}" NAME)
  set(reference "${WORK_DIR}/${name}.reference.sz")
  psnappy(code 1 compress "${input}" "${reference}")
  require_success("${code}" "compress ${name} with 1 process")
  foreach(batch 1 7 16)
    set(what "${name}, ${PROCS} processes, batch ${batch}")
    set(packed "${WORK_DIR}/${name}.${batch}.sz")
    set(recovered "${WORK_DIR}/${name}.${batch}.out")
    psnappy(code ${PROCS} compress "${input}" "${packed}" --batch ${batch})
    require_success("${code}" "compress ${what}")
    require_same("${reference}" "${packed}" "compress ${what}")
    psnappy(code ${PROCS} decompress "${packed}" "${recovered}" --batch ${batch})
    require_success("${code}" "decompress ${what}")
    require_same("${input}" "${recovered}" "round trip ${what}")
    message(STATUS "ok: ${what}")
  endforeach()
endforeach()

# Damaged input must be reported, and must not produce an output file.
set(good "${WORK_DIR}/mixed_10000000.reference.sz")
make_data(flip 2000000 "${good}" "${WORK_DIR}/flipped.sz")
make_data(cut 2000000 "${good}" "${WORK_DIR}/cut.sz")
foreach(bad "${WORK_DIR}/flipped.sz" "${WORK_DIR}/cut.sz" "${TESTDATA}/urls.10K")
  psnappy(code ${PROCS} decompress "${bad}" "${WORK_DIR}/bad.out")
  if(code EQUAL 0 OR EXISTS "${WORK_DIR}/bad.out")
    message(FATAL_ERROR "FAILED: damaged input ${bad} was accepted")
  endif()
  message(STATUS "ok: rejected ${bad}")
endforeach()
