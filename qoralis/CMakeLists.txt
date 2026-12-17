add_library(qoralis STATIC
  core/status.cpp
  core/version.cpp
  memory/allocator.cpp
  memory/buffer.cpp
  model/attribute.cpp
  model/block.cpp
  model/grid.cpp
  model/local_frame.cpp
  model/pointcloud.cpp
  model/position.cpp
  npcf/dataset.cpp
  npcf/format.cpp
  npcf/writer.cpp
  npcf/detail/checksum.cpp
  npcf/detail/format_internal.cpp
  npcf/detail/sorter.cpp
  runtime/block_cache.cpp
  runtime/memory_manager.cpp
  runtime/resident_block.cpp
)
add_library(qoralis::qoralis ALIAS qoralis)

target_include_directories(qoralis PUBLIC "${PROJECT_SOURCE_DIR}")
target_compile_features(qoralis PUBLIC cxx_std_20)

find_path(QORALIS_LZ4_INCLUDE_DIR lz4.h)
find_library(QORALIS_LZ4_LIBRARY lz4)
if(QORALIS_LZ4_INCLUDE_DIR AND QORALIS_LZ4_LIBRARY)
  target_include_directories(qoralis PRIVATE "${QORALIS_LZ4_INCLUDE_DIR}")
  target_link_libraries(qoralis PRIVATE "${QORALIS_LZ4_LIBRARY}")
  target_compile_definitions(qoralis PRIVATE QORALIS_NPCF_HAVE_LZ4=1)
else()
  message(STATUS "LZ4 not found; NPCF compression support disabled")
endif()
