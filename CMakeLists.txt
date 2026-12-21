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
