if(DEFINED ESP_PLATFORM)
    idf_component_register(
        SRCS "fusion_features.c"
        INCLUDE_DIRS "."
        REQUIRES common
    )
else()
    add_library(fire_fusion STATIC "fusion_features.c")
    target_include_directories(fire_fusion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
