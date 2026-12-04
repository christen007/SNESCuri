# Turns a binary file into a C++ source file with an accessor function.
# Usage: cmake -DINPUT=f.bin -DOUTPUT=f.cpp -DHEADER=core/Rom.h -DFUNC=snes::RuntimeTemplate -P EmbedRuntime.cmake
file(READ "${INPUT}" HEX HEX)
string(LENGTH "${HEX}" HEXLEN)
math(EXPR BYTES "${HEXLEN} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," ARRAY "${HEX}")
string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n" ARRAY "${ARRAY}")
file(WRITE "${OUTPUT}" "// Generated from ${INPUT} - do not edit.\n#include \"${HEADER}\"\nstatic const unsigned char kData[${BYTES}] = {\n${ARRAY}};\nconst std::vector<uint8_t>& ${FUNC}() {\n    static const std::vector<uint8_t> v(kData, kData + sizeof kData);\n    return v;\n}\n")
