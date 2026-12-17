cmake_minimum_required(VERSION 3.16...3.24)
project(Qoralis VERSION 0.2.0 LANGUAGES CXX C)

include(CTest)

if(MSVC)
  add_compile_options(/utf-8 /permissive- /W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
endif()

add_subdirectory(qoralis)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
