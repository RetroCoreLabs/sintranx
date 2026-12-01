# Make commands_table.c from commands.txt: one name per line, '#' lines are comments.
# Run as: cmake -DIN=<commands.txt> -DOUT=<commands_table.c> -P gen_commands_table.cmake
file(STRINGS "${IN}" lines)
set(body "")
set(count 0)
foreach(line IN LISTS lines)
    string(STRIP "${line}" line)
    if(line STREQUAL "" OR line MATCHES "^#")
        continue()
    endif()
    if(NOT line MATCHES "^[A-Z0-9]+(-[A-Z0-9]+)*$")
        message(FATAL_ERROR "commands.txt: not a command name: '${line}'")
    endif()
    string(APPEND body "    \"${line}\",\n")
    math(EXPR count "${count} + 1")
endforeach()
file(WRITE "${OUT}" "/* Made by the build from src/shell/commands.txt; do not edit. */\n"
    "#include \"commands_table.h\"\n\n"
    "const char *const g_sx_command_names[] = {\n${body}};\n\n"
    "const size_t g_sx_command_count = ${count};\n")
