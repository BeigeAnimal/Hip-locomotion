cmake_minimum_required(VERSION 3.20)

set(MINHOOK_DIR "${CMAKE_SOURCE_DIR}/third_party/minhook")
add_library(minhook_static STATIC
    "${MINHOOK_DIR}/src/buffer.c"
    "${MINHOOK_DIR}/src/hook.c"
    "${MINHOOK_DIR}/src/trampoline.c"
    "${MINHOOK_DIR}/src/hde/hde64.c"
)
target_include_directories(minhook_static PUBLIC "${MINHOOK_DIR}/include")
target_include_directories(minhook_static PRIVATE "${MINHOOK_DIR}/src" "${MINHOOK_DIR}/src/hde")
if(MSVC)
    target_compile_options(minhook_static PRIVATE /W0)
endif()

add_library(driver_00hiplocomotion SHARED
    src/DriverFactory.cpp
    src/InputHookManager.hpp
    src/InputHookManager.cpp
    src/HipLocoDriver.hpp
    src/HipLocoDriver.cpp
)

target_include_directories(driver_00hiplocomotion PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${OPENVR_INCLUDE_DIR}"
)

target_link_libraries(driver_00hiplocomotion PRIVATE
    hiploco_common
    minhook_static
)

target_compile_features(driver_00hiplocomotion PRIVATE cxx_std_20)
if(MSVC)
    target_compile_definitions(driver_00hiplocomotion PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# Stage complete SteamVR driver layout at $<TARGET_FILE_DIR>/driver/00hiplocomotion
set(DRIVER_STAGE_DIR "$<TARGET_FILE_DIR:driver_00hiplocomotion>/driver/00hiplocomotion")

add_custom_command(TARGET driver_00hiplocomotion POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DRIVER_STAGE_DIR}/bin/win64"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/resources" "${DRIVER_STAGE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:driver_00hiplocomotion>" "${DRIVER_STAGE_DIR}/bin/win64/$<TARGET_FILE_NAME:driver_00hiplocomotion>"
    COMMENT "Staging OpenVR driver_00hiplocomotion package"
)
