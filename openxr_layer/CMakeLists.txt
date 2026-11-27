cmake_minimum_required(VERSION 3.20)

add_library(XR_APILAYER_HIPLOCOMOTION_redirect SHARED
    src/LayerInstance.hpp
    src/LayerInstance.cpp
    src/LayerExport.cpp
    src/LayerExport.def
)

target_include_directories(XR_APILAYER_HIPLOCOMOTION_redirect PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${OPENXR_INCLUDE_DIR}"
)

target_link_libraries(XR_APILAYER_HIPLOCOMOTION_redirect PRIVATE
    hiploco_common
)

target_compile_features(XR_APILAYER_HIPLOCOMOTION_redirect PRIVATE cxx_std_20)
if(MSVC)
    target_compile_definitions(XR_APILAYER_HIPLOCOMOTION_redirect PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        XR_OS_WINDOWS
        XR_NO_PROTOTYPES
    )
endif()

# Stage OpenXR API layer DLL and manifest together in $<TARGET_FILE_DIR>/openxr
set(OPENXR_STAGE_DIR "$<TARGET_FILE_DIR:XR_APILAYER_HIPLOCOMOTION_redirect>/openxr")

add_custom_command(TARGET XR_APILAYER_HIPLOCOMOTION_redirect POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${OPENXR_STAGE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:XR_APILAYER_HIPLOCOMOTION_redirect>" "${OPENXR_STAGE_DIR}/$<TARGET_FILE_NAME:XR_APILAYER_HIPLOCOMOTION_redirect>"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/XR_APILAYER_HIPLOCOMOTION_redirect.json" "${OPENXR_STAGE_DIR}/XR_APILAYER_HIPLOCOMOTION_redirect.json"
    COMMENT "Staging OpenXR implicit API layer package"
)
