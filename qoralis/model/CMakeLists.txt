add_library(qoralis-model STATIC
  src/attribute.cpp
  src/block.cpp
  src/grid.cpp
  src/local_frame.cpp
  src/pointcloud.cpp
  src/position.cpp
)
add_library(qoralis::model ALIAS qoralis-model)

target_include_directories(qoralis-model PUBLIC include)
target_compile_features(qoralis-model PUBLIC cxx_std_20)

if(BUILD_TESTING)
  add_executable(qoralis-model-tests tests/test_model.cpp)
  target_link_libraries(qoralis-model-tests PRIVATE qoralis-model)
  add_test(NAME qoralis.model COMMAND qoralis-model-tests)
endif()
