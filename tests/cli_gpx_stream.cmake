# Streams a GPX track with the real binary, including a run that is killed.
file(REMOVE_RECURSE "${WORKDIR}")
file(MAKE_DIRECTORY "${WORKDIR}")

execute_process(
    COMMAND "${LOGGER}" --file "${FIXTURE}" --quiet
            --gpx "${WORKDIR}/exit.gpx" --gpx-stream "${WORKDIR}/stream.gpx"
    RESULT_VARIABLE rc
    ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "nmea-logger failed (${rc}): ${err}")
endif()
file(READ "${WORKDIR}/exit.gpx" expected)
file(READ "${WORKDIR}/stream.gpx" streamed)
if(NOT streamed STREQUAL expected)
    message(FATAL_ERROR "--gpx-stream and --gpx wrote different tracks")
endif()

# A second run must not destroy the first track.
execute_process(
    COMMAND "${LOGGER}" --file "${FIXTURE}" --quiet --gpx-stream "${WORKDIR}/stream.gpx"
    RESULT_VARIABLE rc
    ERROR_VARIABLE err)
file(READ "${WORKDIR}/stream.gpx" after)
if(NOT rc EQUAL 1 OR NOT err MATCHES "cannot create GPX stream" OR NOT after STREQUAL expected)
    message(FATAL_ERROR "existing stream was not protected (${rc}): ${err}")
endif()

# The paced replay needs about 30 s; the timeout kills it on the way.
execute_process(
    COMMAND "${LOGGER}" --file "${FIXTURE}" --quiet --replay-speed 10 --gpx-stream "${WORKDIR}/killed.gpx"
    TIMEOUT 5
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out)
if(rc EQUAL 0 OR out MATCHES "summary")
    message(FATAL_ERROR "expected the replay to be killed (${rc}): ${out}")
endif()
file(READ "${WORKDIR}/killed.gpx" killed)
string(REGEX MATCHALL "<trkpt " trkpts "${killed}")
list(LENGTH trkpts n)
if(n LESS 1 OR NOT n LESS 314)
    message(FATAL_ERROR "expected part of the 314 track points, got ${n}")
endif()
set(footer "    </trkseg>\n  </trk>\n</gpx>\n")
string(FIND "${killed}" "${footer}" pos)
string(LENGTH "${footer}" footer_length)
string(LENGTH "${killed}" length)
math(EXPR end "${pos} + ${footer_length}")
if(pos EQUAL -1 OR NOT end EQUAL length)
    message(FATAL_ERROR "killed run left an incomplete GPX document")
endif()
# Everything before the closing tags must be the start of the full track.
string(SUBSTRING "${killed}" 0 ${pos} killed_body)
string(SUBSTRING "${expected}" 0 ${pos} expected_body)
if(NOT killed_body STREQUAL expected_body)
    message(FATAL_ERROR "killed run wrote different track points")
endif()
message(STATUS "GPX stream OK, ${n} points survived the kill")
