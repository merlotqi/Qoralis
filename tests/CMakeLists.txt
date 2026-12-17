find_package(Threads REQUIRED)

function(qoralis_add_unit_test target source ctest_name data_subdir)
  add_executable(${target} ${source})
  target_link_libraries(${target} PRIVATE qoralis::qoralis Threads::Threads)
  add_test(NAME ${ctest_name} COMMAND ${target} "${CMAKE_CURRENT_BINARY_DIR}/test-data/${data_subdir}")
endfunction()

qoralis_add_unit_test(qoralis-core-tests unit/core/test_core.cpp qoralis.core core)
qoralis_add_unit_test(qoralis-memory-tests unit/memory/test_memory.cpp qoralis.memory memory)
qoralis_add_unit_test(qoralis-model-tests unit/model/test_model.cpp qoralis.model model)
qoralis_add_unit_test(qoralis-npcf-tests unit/npcf/test_npcf.cpp qoralis.npcf npcf)
qoralis_add_unit_test(qoralis-runtime-tests unit/runtime/test_runtime.cpp qoralis.runtime runtime)
