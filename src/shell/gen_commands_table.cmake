# Make commands_table.c from ndmonlib's metadata/sintran_commands.txt (the commands HELP,,,
# listed on lane 2, measured 2026-11-30): the name is the first word of each line, '#' lines are
# comments. Run as: cmake -DIN=<sintran_commands.txt> -DOUT=<commands_table.c> -P gen_commands_table.cmake
file(STRINGS "${IN}" lines)
set(body "")
set(count 0)
foreach(line IN LISTS lines)
    string(STRIP "${line}" line)
    string(REGEX REPLACE "[ \t].*$" "" line "${line}")
    if(line STREQUAL "" OR line MATCHES "^#")
        continue()
    endif()
    if(NOT line MATCHES "^[A-Z0-9]+(-[A-Z0-9]+)*$")
        message(FATAL_ERROR "sintran_commands.txt: not a command name: '${line}'")
    endif()
    string(APPEND body "    \"${line}\",\n")
    math(EXPR count "${count} + 1")
endforeach()
file(WRITE "${OUT}" "/* Made by the build from ndmonlib metadata/sintran_commands.txt; do not edit. */\n"
    "#include \"commands_table.h\"\n\n"
    "const char *const g_sx_command_names[] = {\n${body}};\n\n"
    "const size_t g_sx_command_count = ${count};\n")
