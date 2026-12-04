cmake_minimum_required(VERSION 3.20)
project(SNESCuri VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SNESCURI_WITH_STB "Decode PNG/JPG/BMP/TGA with stb_image" ON)
if(WIN32)
  option(SNESCURI_BUILD_EDITOR "Build the Windows editor (SNESCuri.exe)" ON)
else()
  option(SNESCURI_BUILD_EDITOR "Build the Windows editor (SNESCuri.exe)" OFF)
endif()

if(MSVC)
  add_compile_options(/W3 /utf-8 /MP)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redist needed
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

# ---- runtime engine (bank 0 of every exported ROM) ----
function(embed_binary BIN CPP HEADER FUNC)
  add_custom_command(
    OUTPUT ${CPP}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${BIN} -DOUTPUT=${CPP} -DHEADER=${HEADER} -DFUNC=${FUNC}
            -P ${CMAKE_SOURCE_DIR}/cmake/EmbedRuntime.cmake
    DEPENDS ${BIN} ${CMAKE_SOURCE_DIR}/cmake/EmbedRuntime.cmake
    COMMENT "Embedding ${BIN}")
endfunction()
set(RUNTIME_CPP ${CMAKE_BINARY_DIR}/generated/RuntimeData.cpp)
set(DRIVER_CPP ${CMAKE_BINARY_DIR}/generated/SpcDriverData.cpp)
embed_binary(${CMAKE_SOURCE_DIR}/runtime/runtime.bin ${RUNTIME_CPP} core/Rom.h snes::RuntimeTemplate)
embed_binary(${CMAKE_SOURCE_DIR}/runtime/spc_driver.bin ${DRIVER_CPP} core/Music.h snes::music::DriverBinary)

# ---- core library (portable) ----
add_library(snescuri_core STATIC
  src/core/Snes.cpp
  src/core/Rom.cpp
  src/core/Json.cpp
  src/core/Project.cpp
  src/core/ImageIO.cpp
  src/core/Midi.cpp
  src/core/Audio.cpp
  src/core/Music.cpp
  ${RUNTIME_CPP}
  ${DRIVER_CPP})
target_include_directories(snescuri_core PUBLIC src)
if(SNESCURI_WITH_STB)
  target_compile_definitions(snescuri_core PRIVATE SNESCURI_WITH_STB)
  target_include_directories(snescuri_core PRIVATE third_party/stb)
endif()

add_executable(snescuri-cli tools/snescuri_cli.cpp)
target_link_libraries(snescuri-cli PRIVATE snescuri_core)

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE snescuri_core)
add_test(NAME core COMMAND test_core)

# ---- editor (Windows, Dear ImGui + DirectX 11) ----
if(SNESCURI_BUILD_EDITOR)
  set(IMGUI third_party/imgui)
  add_executable(SNESCuri WIN32
    src/editor/main_win32.cpp
    src/editor/EditorApp.cpp
    src/editor/EditorMusic.cpp
    src/editor/Theme.cpp
    src/editor/Platform_win32.cpp
    src/editor/SNESCuri.rc
    ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp
    ${IMGUI}/imgui_widgets.cpp ${IMGUI}/imgui_demo.cpp
    ${IMGUI}/backends/imgui_impl_win32.cpp ${IMGUI}/backends/imgui_impl_dx11.cpp)
  target_include_directories(SNESCuri PRIVATE src ${IMGUI} ${IMGUI}/backends)
  target_compile_definitions(SNESCuri PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(SNESCuri PRIVATE snescuri_core d3d11 d3dcompiler dxgi comdlg32 shell32 ole32 dwmapi winmm)
endif()
