cmake_minimum_required(VERSION 3.16)
project(fire_alarm_host_tests LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

enable_testing()

set(TEST_INCLUDE_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/common"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/lib_fusion"
)

option(ENABLE_SANITIZERS "Enable AddressSanitizer and UBSan" OFF)

function(host_test_common target)
    target_include_directories(${target} PRIVATE ${TEST_INCLUDE_DIRS})
    if(ENABLE_SANITIZERS)
        if(MSVC)
            message(FATAL_ERROR "ENABLE_SANITIZERS is not supported with MSVC")
        endif()
        target_compile_options(${target} PRIVATE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
        )
        target_link_options(${target} PRIVATE
            -fsanitize=address,undefined
        )
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
        if(MINGW OR (UNIX AND NOT APPLE))
            target_link_libraries(${target} PRIVATE m)
        endif()
    endif()
endfunction()

add_library(proto_ndjson STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/common/proto_ndjson.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/common/proto_ndjson_json.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/common/proto_ndjson_dec.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/common/proto_ndjson_enc.c"
)
target_include_directories(proto_ndjson PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/common"
)
host_test_common(proto_ndjson)

add_library(fire_fusion STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/lib_fusion/fusion_features.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/lib_fusion/infer_fuzzy.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/lib_fusion/infer_tree.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/lib_fusion/fusion_decide.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/lib_fusion/fusion.c"
)
target_include_directories(fire_fusion PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/lib_fusion"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/common"
)
host_test_common(fire_fusion)

add_executable(test_sanity test_sanity.c)
host_test_common(test_sanity)

add_executable(test_features test_features.c)
target_link_libraries(test_features PRIVATE fire_fusion)
host_test_common(test_features)
add_test(NAME Fusion_features COMMAND test_features)

add_executable(test_fuzzy test_fuzzy.c)
target_link_libraries(test_fuzzy PRIVATE fire_fusion)
host_test_common(test_fuzzy)
add_test(NAME Fusion_fuzzy COMMAND test_fuzzy)

add_executable(test_tree test_tree.c)
target_link_libraries(test_tree PRIVATE fire_fusion)
host_test_common(test_tree)
add_test(NAME Fusion_tree COMMAND test_tree)

add_executable(test_decide test_decide.c)
target_link_libraries(test_decide PRIVATE fire_fusion)
host_test_common(test_decide)
add_test(NAME Fusion_decide COMMAND test_decide)

add_executable(test_fusion test_fusion.c)
target_link_libraries(test_fusion PRIVATE fire_fusion)
host_test_common(test_fusion)
add_test(NAME Fusion_integration COMMAND test_fusion)

add_executable(fusion_replay fusion_replay.c)
target_link_libraries(fusion_replay PRIVATE fire_fusion)
host_test_common(fusion_replay)

foreach(t proto_enc proto_dec proto_dec_err proto_asm)
    add_executable(test_${t} test_${t}.c)
    target_link_libraries(test_${t} PRIVATE proto_ndjson)
    host_test_common(test_${t})
    add_test(NAME ProtoNdjson_${t} COMMAND test_${t})
endforeach()

add_test(NAME SanityCheck COMMAND test_sanity)
