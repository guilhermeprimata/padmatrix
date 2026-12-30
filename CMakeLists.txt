cmake_minimum_required(VERSION 3.20)
project(padmatrix C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(PMX_BUILD_TESTS "Build unit tests" ON)
option(PMX_BUILD_TOOLS "Build offline verification & acoustic calibration tool" ON)
option(PMX_ENABLE_SANITIZERS "Enable ASan + UBSan (Linux GCC/Clang)" OFF)
option(PMX_BUILD_WEB "Build Emscripten WebAssembly module" OFF)

if (CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Werror)
    if (PMX_ENABLE_SANITIZERS)
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

set(PMX_CORE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/core/pmx_voice.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/pmx_gen.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/pmx_chop.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/pmx_fx.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/pmx_storage.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/pmx_gfx.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/pmx_ui.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/pmx_engine.c"
)

add_library(pmx_core STATIC ${PMX_CORE_SOURCES})
target_include_directories(pmx_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/core/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/hal"
)
if (UNIX AND NOT EMSCRIPTEN)
    target_link_libraries(pmx_core PUBLIC m)
endif()

if (NOT EMSCRIPTEN AND NOT PMX_BUILD_WEB)
    add_library(pmx_hal_test STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/platform/test/pmx_hal_test.c"
    )
    target_include_directories(pmx_hal_test PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/hal"
        "${CMAKE_CURRENT_SOURCE_DIR}/core/include"
    )

    if (PMX_BUILD_TESTS)
        enable_testing()
        function(pmx_add_test name src)
            add_executable(${name} "${CMAKE_CURRENT_SOURCE_DIR}/${src}")
            target_link_libraries(${name} PRIVATE pmx_core pmx_hal_test)
            if (UNIX AND NOT APPLE)
                target_link_libraries(${name} PRIVATE m)
            endif()
            add_test(NAME ${name} COMMAND ${name})
        endfunction()

        pmx_add_test(test_pmx_dsp_synth  tests/unit/test_pmx_dsp_synth.c)
        pmx_add_test(test_pmx_seq_stack  tests/unit/test_pmx_seq_stack.c)
        pmx_add_test(test_pmx_perf_audio tests/unit/test_pmx_perf_audio.c)
    endif()

    if (PMX_BUILD_TOOLS)
        add_executable(pmx_verify "${CMAKE_CURRENT_SOURCE_DIR}/tools/pmx_verify.c")
        target_link_libraries(pmx_verify PRIVATE pmx_core pmx_hal_test)
        if (UNIX AND NOT APPLE)
            target_link_libraries(pmx_verify PRIVATE m)
        endif()
        set_target_properties(pmx_verify PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools")
    endif()
endif()

if (EMSCRIPTEN OR PMX_BUILD_WEB)
    add_executable(padmatrix_web "${CMAKE_CURRENT_SOURCE_DIR}/platform/web/main_web.c")
    target_include_directories(padmatrix_web PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/hal")
    target_link_libraries(padmatrix_web PRIVATE pmx_core)
    set_target_properties(padmatrix_web PROPERTIES OUTPUT_NAME "padmatrix" SUFFIX ".js")
    target_link_options(padmatrix_web PRIVATE
        "-sMODULARIZE=1"
        "-sEXPORT_NAME=PadMatrixModule"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sEXPORTED_FUNCTIONS=['_malloc','_free','_pmx_web_init','_pmx_web_process','_pmx_web_service','_pmx_web_render','_pmx_web_fb_rgba','_pmx_web_button','_pmx_web_key','_pmx_web_encoder','_pmx_web_btn_led','_pmx_web_key_led']"
        "-sEXPORTED_RUNTIME_METHODS=['HEAPF32','HEAPU8']"
    )
endif()
