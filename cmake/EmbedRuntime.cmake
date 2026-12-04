# Turns runtime/runtime.bin into a C++ source file with RuntimeTemplate().
# Usage: cmake -DINPUT=runtime.bin -DOUTPUT=RuntimeData.cpp -P EmbedRuntime.cmake
file(READ "${INPUT}" HEX HEX)
string(LENGTH "${HEX}" HEXLEN)
math(EXPR BYTES "${HEXLEN} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," ARRAY "${HEX}")
string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n" ARRAY "${ARRAY}")
file(WRITE "${OUTPUT}" "// Generated from runtime/runtime.bin - do not edit.\n#include \"core/Rom.h\"\nnamespace snes {\nstatic const unsigned char kRuntime[${BYTES}] = {\n${ARRAY}};\nconst std::vector<u8>& RuntimeTemplate() {\n    static const std::vector<u8> v(kRuntime, kRuntime + sizeof kRuntime);\n    return v;\n}\n}  // namespace snes\n")
