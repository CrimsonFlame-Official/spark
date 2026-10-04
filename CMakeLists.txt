cmake_minimum_required(VERSION 3.16)
project(spark VERSION 0.1.0 LANGUAGES CXX)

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

add_executable(spark_demo src/main.cpp)
target_link_libraries(spark_demo PRIVATE spark_lib)

enable_testing()
add_executable(spark_tests tests/test_spark.cpp)
target_link_libraries(spark_tests PRIVATE spark_lib)
add_test(NAME spark_tests COMMAND spark_tests)
