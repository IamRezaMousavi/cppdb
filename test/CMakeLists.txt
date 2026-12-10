find_package(doctest REQUIRED)

add_executable(test_perf test_perf.cpp)
add_executable(test_basic test_basic.cpp)
add_executable(test_backend test_backend.cpp)
add_executable(test_caching test_caching.cpp)

target_link_libraries(test_perf PRIVATE cppdb::cppdb)
target_link_libraries(test_basic PRIVATE cppdb::cppdb doctest::doctest)
target_link_libraries(test_backend PRIVATE cppdb::cppdb doctest::doctest)
target_link_libraries(test_caching PRIVATE cppdb::cppdb doctest::doctest)
