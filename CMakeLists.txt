cmake_minimum_required(VERSION 3.16)
project(spark VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(third_party/ignite)
add_subdirectory(third_party/charcoal1)

add_library(spark_lib
    src/bindings.cpp
    src/event_loop.cpp
    src/spark.cpp
)
target_include_directories(spark_lib PUBLIC src)
target_link_libraries(spark_lib PUBLIC ignite_lib charcoal1_lib)

if(WIN32)
    # Real Win32 GUI browser: WinMain, message loop, no console window.
    add_executable(spark WIN32
        src/win32/browser_win32.cpp
        src/win32/http_win32.cpp
    )
    target_include_directories(spark PRIVATE src/win32)
    target_link_libraries(spark PRIVATE spark_lib wininet gdiplus)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # Zig's clang driver picks the GUI CRT startup for -mwindows but
        # leaves the PE subsystem field as console; force it explicitly.
        target_link_options(spark PRIVATE "-Wl,/subsystem:windows")
    endif()
else()
    # Console pipeline demo for non-Windows builds.
    add_executable(spark_demo src/main.cpp)
    target_link_libraries(spark_demo PRIVATE spark_lib)
endif()

enable_testing()
add_executable(spark_tests tests/test_spark.cpp)
target_link_libraries(spark_tests PRIVATE spark_lib)
add_test(NAME spark_tests COMMAND spark_tests)
