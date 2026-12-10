add_library(qoralis-model STATIC pointcloud.cpp pointcloud.hpp shift.hpp)

target_link_libraries(qoralis-model Eigen3::Eigen)
