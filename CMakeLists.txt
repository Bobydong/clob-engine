cmake_minimum_required(VERSION 3.16)
project(clob_engine LANGUAGES CXX)

add_library(clob src/clob/clob.cpp src/matching-engine/me.cpp)
target_include_directories(clob PUBLIC include)
target_compile_features(clob PUBLIC cxx_std_20)

enable_testing()

add_executable(order_book_test tests/order_book_test.cpp)
target_link_libraries(order_book_test PRIVATE clob)

add_test(NAME order_book_test COMMAND order_book_test)

add_executable(matching_engine_test tests/matching_engine_test.cpp)
target_link_libraries(matching_engine_test PRIVATE clob)
add_test(NAME matching_engine_test COMMAND matching_engine_test)

add_executable(order_book_model_test tests/order_book_model_test.cpp)
target_link_libraries(order_book_model_test PRIVATE clob)
add_test(NAME order_book_model_test COMMAND order_book_model_test)

# Tests use assert, including in Release builds.
foreach(test_target order_book_test matching_engine_test order_book_model_test)
    if(MSVC)
        target_compile_options(${test_target} PRIVATE /UNDEBUG)
    else()
        target_compile_options(${test_target} PRIVATE -UNDEBUG)
    endif()
endforeach()

option(BUILD_BENCHMARKS "Build standalone order book benchmarks" ON)
if(BUILD_BENCHMARKS)
    add_executable(order_book_benchmark benchmarks/order_book_benchmark.cpp)
    target_link_libraries(order_book_benchmark PRIVATE clob)
    target_compile_definitions(order_book_benchmark PRIVATE
        CLOB_BENCHMARK_REPORT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/benchmarks")
endif()
