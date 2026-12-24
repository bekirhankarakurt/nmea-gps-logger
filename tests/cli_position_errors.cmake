# Replays a GLL/ZDA/GST-only log across midnight and checks both output formats.
function(expect_output_lines)
    cmake_parse_arguments(ARG "" "" "ARGS;LINES" ${ARGN})
    execute_process(
        COMMAND "${LOGGER}" --file "${FIXTURE}" ${ARG_ARGS}
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "nmea-logger failed (${rc}): ${err}")
    endif()
    foreach(expected IN LISTS ARG_LINES)
        string(FIND "${out}" "${expected}\n" pos)
        if(pos EQUAL -1)
            message(FATAL_ERROR "missing '${expected}' in output:\n${out}")
        endif()
    endforeach()
endfunction()

expect_output_lines(
    ARGS --json
    LINES
        "{\"type\":\"fix\",\"time\":\"2026-12-31T23:59:59Z\",\"lat\":39.8920000,\"lon\":32.7800000,\"quality\":\"GPS\",\"range_rms_m\":1.800,\"err_major_m\":2.100,\"err_minor_m\":1.200,\"err_orient_deg\":45.0,\"sigma_lat_m\":1.700,\"sigma_lon_m\":1.300,\"sigma_alt_m\":2.200}"
        "{\"type\":\"fix\",\"time\":\"2027-01-01T00:00:00Z\",\"lat\":39.8921000,\"lon\":32.7800000,\"quality\":\"DGPS\",\"range_rms_m\":1.900,\"sigma_lat_m\":1.800,\"sigma_lon_m\":1.400}"
        "{\"type\":\"fix\",\"time\":\"2027-01-01T00:00:02Z\",\"lat\":39.8922000,\"lon\":32.7800000,\"quality\":\"GPS\"}")

expect_output_lines(
    ARGS --replay-speed 100
    LINES
        "2026-12-31T23:59:59Z  39.892000 32.780000  sigma 1.70/1.30/2.20 m  GPS"
        "2027-01-01T00:00:00Z  39.892100 32.780000  sigma 1.80/1.40 m  DGPS"
        "2027-01-01T00:00:02Z  39.892200 32.780000  GPS"
        "sentences   11 ok, 0 rejected (0 checksum, 0 unsupported)"
        "fixes       3")
message(STATUS "position errors OK")
