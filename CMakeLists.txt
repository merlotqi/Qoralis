cmake_minimum_required(VERSION 3.10...3.24)
project(Qoralis LANGUAGES CXX C)

find_package(Eigen3 REQUIRED)

add_executable(example main.cpp)

add_subdirectory(qoralis)
