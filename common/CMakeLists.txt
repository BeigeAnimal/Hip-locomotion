cmake_minimum_required(VERSION 3.20)

add_library(hiploco_common STATIC
    include/hiploco/Math.hpp
    include/hiploco/SharedState.hpp
    include/hiploco/TrackerRoles.hpp
    include/hiploco/Config.hpp
    src/Config.cpp
)

target_include_directories(hiploco_common PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(hiploco_common PUBLIC
    nlohmann_json::nlohmann_json
)

target_compile_features(hiploco_common PUBLIC cxx_std_20)
if(MSVC)
    target_compile_definitions(hiploco_common PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
endif()
