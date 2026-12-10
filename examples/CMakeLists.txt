add_executable(example example1.cpp)
target_link_libraries(example PRIVATE
  cppdb::cppdb
  cppdb::sqlite3
)

add_executable(example_logging examplelogging.cpp)
target_link_libraries(example_logging PRIVATE
  cppdb::cppdb
  cppdb::mysql
)
