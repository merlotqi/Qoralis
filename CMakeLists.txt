cmake_minimum_required(VERSION 3.16...3.24)
project(Qoralis VERSION 0.2.0 LANGUAGES CXX C)

include(CTest)

find_package(Eigen3 REQUIRED)

add_subdirectory(qoralis)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
