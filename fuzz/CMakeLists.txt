# Targets for fuzz testing.
#
# Supports a choice of fuzz library & engine.

find_package(PostgreSQL REQUIRED)

if(DEFINED ENV{LIB_FUZZING_ENGINE})
    # LIB_FUZZING_ENGINE is a bit of command line, not a single argument.
    separate_arguments(
        PQXX_FUZZING_ENGINE UNIX_COMMAND "$ENV{LIB_FUZZING_ENGINE}")
else()
    set(PQXX_FUZZING_ENGINE "-fsanitize=fuzzer")
endif()

set(PQXX_FUZZ_TARGETS
    fuzz_connection
    fuzz_bin_copy_header
    fuzz_bool_from_string
    fuzz_censor_connection_error
    fuzz_esc_bin
    fuzz_float_from_string
    fuzz_float_to_string
    fuzz_from_bin
    fuzz_int_from_string
    fuzz_int_to_string
    fuzz_ld_from_string
    fuzz_ld_to_string
    fuzz_ll_from_string
    fuzz_ll_to_string
    fuzz_parse_bin_field
    fuzz_ull_from_string
    fuzz_ull_to_string
    fuzz_unsigned_from_string
    fuzz_unsigned_to_string
)

foreach(target ${PQXX_FUZZ_TARGETS})
    add_executable(${target} ${target}.cxx)
    target_link_libraries(${target} PRIVATE pqxx PostgreSQL::PostgreSQL)
    target_link_options(${target} PRIVATE ${PQXX_FUZZING_ENGINE})
endforeach()
