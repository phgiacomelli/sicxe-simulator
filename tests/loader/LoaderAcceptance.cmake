file(MAKE_DIRECTORY "${WORK_DIR}")
file(REMOVE "${WORK_DIR}/main.obj" "${WORK_DIR}/twice.obj" "${WORK_DIR}/program.obj"
            "${WORK_DIR}/program-256.bin" "${WORK_DIR}/program-2560.bin")

function(run)
    execute_process(COMMAND ${ARGV}
        WORKING_DIRECTORY "${WORK_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if(NOT status STREQUAL "0")
        message(FATAL_ERROR "${ARGV} failed (${status}): ${errors}")
    endif()
    set(report "${output}" PARENT_SCOPE)
endfunction()

run("${ASSEMBLER}" "${FIXTURES}/main.asm" -o main.obj)
run("${ASSEMBLER}" "${FIXTURES}/twice.asm" -o twice.obj)
run("${LINKER}" --relocatable main.obj twice.obj -o program.obj)
foreach(address 256 2560)
    run("${LINKER}" --absolute "${address}" main.obj twice.obj -o "program-${address}.bin")
    if(NOT report MATCHES "Carga: (0x[0-9A-F]+)\nPC inicial: (0x[0-9A-F]+)")
        message(FATAL_ERROR "Unexpected load report: ${report}")
    endif()
    math(EXPR reported_address "${CMAKE_MATCH_1}")
    if(NOT reported_address EQUAL address)
        message(FATAL_ERROR "Expected load address ${address}, got ${reported_address}")
    endif()
    run("${CHECK_LOAD}" program.obj "program-${address}.bin" "${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
endforeach()
