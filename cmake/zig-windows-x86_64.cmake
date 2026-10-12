# Cross-compile Spark for Windows x86_64 using Zig's bundled MinGW-w64
# toolchain. No Visual Studio or apt packages needed.
#
#   cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/zig-windows-x86_64.cmake \
#       -DZIG_EXE=/path/to/zig -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-win
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

find_program(ZIG_EXE zig
    PATHS "$ENV{HOME}/workspace/tools/zig"
    NO_DEFAULT_PATH)
if(NOT ZIG_EXE)
    find_program(ZIG_EXE zig REQUIRED)
endif()

set(CMAKE_C_COMPILER   "${ZIG_EXE}" cc -target x86_64-windows-gnu)
set(CMAKE_CXX_COMPILER "${ZIG_EXE}" c++ -target x86_64-windows-gnu)

# Skip link checks: the try-compile link step has nothing to do with our code.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
