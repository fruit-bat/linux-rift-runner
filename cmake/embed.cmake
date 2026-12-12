# Turns a file into a C array: cmake -DIN=x.spv -DOUT=x.h -DNAME=x -P embed.cmake
file(READ "${IN}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE "${OUT}" "// Made from ${IN} by cmake/embed.cmake\nstatic const unsigned char ${NAME}[] __attribute__((aligned(4))) = {${bytes}};\n")
