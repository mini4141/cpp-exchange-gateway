cmake_minimum_required(VERSION 3.28)
project(cpp_exchange_gateway LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(boost_asio CONFIG REQUIRED)
find_package(boost_beast CONFIG REQUIRED)
find_package(boost_json CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(GTest CONFIG REQUIRED)
find_package(benchmark CONFIG REQUIRED)
find_package(Threads REQUIRED)

set(CEG_SANITIZER "" CACHE STRING "address or thread")

add_library(ceg-warnings INTERFACE)
if(MSVC)
  # C4324: the queue indices are padded to a cache line on purpose. C4702: coroutines that loop
  # forever leave unreachable code in the Boost templates.
  target_compile_options(ceg-warnings INTERFACE /W4 /WX /wd4324 /wd4702 /permissive- /EHsc /bigobj)
  target_compile_definitions(ceg-warnings INTERFACE _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(ceg-warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Werror)
endif()
if(CEG_SANITIZER)
  add_compile_options(-fsanitize=${CEG_SANITIZER} -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${CEG_SANITIZER})
endif()

# The part between the sockets and the database. Separate, so that the unit tests and the sanitizer
# builds do not compile the network code.
add_library(ceg-pipeline STATIC gateway/fix/session.cpp)
target_include_directories(ceg-pipeline PUBLIC ${CMAKE_SOURCE_DIR})
target_link_libraries(ceg-pipeline PUBLIC Threads::Threads PRIVATE ceg-warnings)

add_library(ceg STATIC
  gateway/core/config.cpp
  gateway/fix/client.cpp
  gateway/ledger/ledger.cpp
  gateway/net/admin_server.cpp
  gateway/net/market_data_client.cpp
  gateway/net/venue_rest.cpp)
target_link_libraries(ceg PUBLIC ceg-pipeline Boost::asio Boost::beast Boost::json OpenSSL::SSL OpenSSL::Crypto
  PostgreSQL::PostgreSQL Threads::Threads PRIVATE ceg-warnings)

add_executable(ceg-gateway gateway/main.cpp)
target_link_libraries(ceg-gateway PRIVATE ceg ceg-warnings)

enable_testing()
include(GoogleTest)
add_executable(ceg-tests
  tests/fix_message_test.cpp
  tests/fix_session_test.cpp
  tests/order_state_test.cpp
  tests/pipeline_test.cpp
  tests/spsc_queue_test.cpp
  tests/strategy_test.cpp)
if(NOT CEG_SANITIZER)
  # Counts allocations by replacing operator new, which the sanitizers also do.
  target_sources(ceg-tests PRIVATE tests/hot_path_test.cpp)
endif()
target_link_libraries(ceg-tests PRIVATE ceg-pipeline ceg-warnings GTest::gtest_main)
gtest_discover_tests(ceg-tests DISCOVERY_MODE PRE_TEST)

# Needs a PostgreSQL with the migrations applied (DATABASE_URL), so it is not part of ctest.
add_executable(ceg-integration-tests tests/ledger_integration_test.cpp)
target_link_libraries(ceg-integration-tests PRIVATE ceg ceg-warnings GTest::gtest_main)

add_executable(ceg-bench bench/hot_path_bench.cpp)
target_link_libraries(ceg-bench PRIVATE ceg-pipeline ceg-warnings benchmark::benchmark_main)
