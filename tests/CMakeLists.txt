cmake_minimum_required(VERSION 3.20)

add_executable(test_core src/test_core.cpp)
target_link_libraries(test_core PRIVATE hiploco_common)
add_test(NAME core_math_ipc_roles COMMAND test_core)

add_executable(test_openxr_layer src/test_openxr_layer.cpp)
target_include_directories(test_openxr_layer PRIVATE "${OPENXR_INCLUDE_DIR}")
target_link_libraries(test_openxr_layer PRIVATE hiploco_common)
target_compile_definitions(test_openxr_layer PRIVATE XR_OS_WINDOWS XR_NO_PROTOTYPES)
add_dependencies(test_openxr_layer XR_APILAYER_HIPLOCOMOTION_redirect)
add_test(
    NAME openxr_api_layer_integration
    COMMAND test_openxr_layer "$<TARGET_FILE:XR_APILAYER_HIPLOCOMOTION_redirect>"
)

add_executable(test_openvr_driver src/test_openvr_driver.cpp)
target_include_directories(test_openvr_driver PRIVATE "${OPENVR_INCLUDE_DIR}")
target_link_libraries(test_openvr_driver PRIVATE hiploco_common)
add_dependencies(test_openvr_driver driver_00hiplocomotion)
add_test(
    NAME openvr_driver_hook_integration
    COMMAND test_openvr_driver "$<TARGET_FILE:driver_00hiplocomotion>"
)
