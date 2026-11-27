cmake_minimum_required(VERSION 3.20)

add_executable(HipLocomotionSetup
    src/main.cpp
)

target_link_libraries(HipLocomotionSetup PRIVATE
    hiploco_common
    advapi32
    shell32
)

target_compile_features(HipLocomotionSetup PRIVATE cxx_std_20)
if(MSVC)
    target_compile_definitions(HipLocomotionSetup PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
