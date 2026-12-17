cmake_minimum_required(VERSION 3.16...3.24)
project(Qoralis LANGUAGES CXX C)

include(CTest)

find_package(Eigen3 REQUIRED)

add_executable(example main.cpp)

add_subdirectory(qoralis)
