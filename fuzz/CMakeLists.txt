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

file(GLOB PQXX_FUZZ_SOURCES CONFIGURE_DEPENDS fuzz_*.cxx)

foreach(source ${PQXX_FUZZ_SOURCES})
    get_filename_component(target ${source} NAME_WE)
    add_executable(${target} ${source})
    target_link_libraries(${target} PRIVATE pqxx PostgreSQL::PostgreSQL)
    target_link_options(${target} PRIVATE ${PQXX_FUZZING_ENGINE})
endforeach()
