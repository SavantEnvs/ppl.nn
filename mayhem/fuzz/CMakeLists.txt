# Wrapper project for the libFuzzer harnesses: builds upstream ppl.nn (x86 engine, ONNX + PMX
# front ends) as a subdirectory with the sanitizer flags from build.sh, and links each harness
# against upstream's own `pplnn_static` interface target (as tools/CMakeLists.txt does).
cmake_minimum_required(VERSION 3.14)
project(pplnn_mayhem_fuzz C CXX)

set(PPLNN_USE_X86_64 ON CACHE BOOL "" FORCE)
set(PPLNN_ENABLE_ONNX_MODEL ON CACHE BOOL "" FORCE)
set(PPLNN_ENABLE_PMX_MODEL ON CACHE BOOL "" FORCE)
set(PPLNN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PPLNN_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(PPLNN_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(PPLNN_INSTALL OFF CACHE BOOL "" FORCE)
set(PPLNN_HOLD_DEPS ON CACHE BOOL "" FORCE)

get_filename_component(PPLNN_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
add_subdirectory(${PPLNN_ROOT} pplnn)

set(FUZZ_ENGINE_FLAGS "-fsanitize=fuzzer" CACHE STRING "libFuzzer link flags")
set(STANDALONE_MAIN_OBJ "" CACHE FILEPATH "object of the run-once standalone driver")
set(LSAN_OFF_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../lsan_off.cc" CACHE FILEPATH "TU that turns LeakSanitizer off")
separate_arguments(FUZZ_ENGINE_LIST UNIX_COMMAND "${FUZZ_ENGINE_FLAGS}")

foreach(h fuzz_onnx fuzz_pmx fuzz_quant_json)
    add_executable(${h} ${CMAKE_CURRENT_SOURCE_DIR}/${h}.cc ${LSAN_OFF_SRC})
    target_link_libraries(${h} PRIVATE pplnn_static)
    target_compile_options(${h} PRIVATE ${FUZZ_ENGINE_LIST})
    target_link_options(${h} PRIVATE ${FUZZ_ENGINE_LIST})

    add_executable(${h}-standalone ${CMAKE_CURRENT_SOURCE_DIR}/${h}.cc ${LSAN_OFF_SRC}
        ${STANDALONE_MAIN_OBJ})
    target_link_libraries(${h}-standalone PRIVATE pplnn_static)
endforeach()

# The x86 kernels (ppl.kernel.cpu) compute `base + offset` on null pointers for unused operands in
# every direct-conv path (e.g. conv2d_n16cx_direct_ndarray_*_avx512), which UBSan's pointer-overflow
# check halts on for every model with a Conv. Relax only that check, only for the kernel library;
# ASan and all other UBSan checks stay halting.
if(TARGET pplkernelx86_static)
    target_compile_options(pplkernelx86_static PRIVATE -fno-sanitize=pointer-overflow)
endif()
