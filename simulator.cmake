message(STATUS "simulator")

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)

set(SIMULATOR_DIR "${CMAKE_SOURCE_DIR}/simulator")
set(SIMULATOR_LVGL_DRIVER_DIR "${SIMULATOR_DIR}/lvgl_drv")
set(SIMULATOR_INTERFACES_DIR "${SIMULATOR_DIR}/interfaces")

set(LV_BUILD_CONF_PATH "${PORTING_DIR}/lv_conf.h" CACHE PATH "" FORCE)
# Optional LVGL widgets demo UI. Enable via: .\build.bat demo (or -DPRISM_LV_DEMO=ON).
option(PRISM_LV_DEMO "Build the LVGL widgets demo UI" OFF)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS ${PRISM_LV_DEMO} CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)

file(GLOB SIMULATOR_FILES CONFIGURE_DEPENDS "${SIMULATOR_DIR}/*.c")
file(GLOB SIMULATOR_LVGL_DRIVER_FILES CONFIGURE_DEPENDS "${SIMULATOR_LVGL_DRIVER_DIR}/*.c")
file(GLOB SIMULATOR_INTERFACE_FILES CONFIGURE_DEPENDS "${SIMULATOR_INTERFACES_DIR}/*.c")
file(GLOB UI_FRAMEWORK_FILES CONFIGURE_DEPENDS "${UI_FRAMEWORK_DIR}/*.c")
file(GLOB UI_PAGES_FILES CONFIGURE_DEPENDS "${UI_PAGES_DIR}/*.c")
file(GLOB UI_IMAGES_FILES CONFIGURE_DEPENDS "${UI_IMAGES_DIR}/*.c")
file(GLOB UI_FONTS_FILES CONFIGURE_DEPENDS "${UI_FONTS_DIR}/*.c")
file(GLOB UI_WIDGETS_FILES CONFIGURE_DEPENDS "${UI_WIDGETS_DIR}/*.c")
file(GLOB UI_THEMES_FILES CONFIGURE_DEPENDS "${UI_THEMES_DIR}/*.c")

set(SIMULATOR_APPLICATION_FILES
    "${APPLICATION_DIR}/lora_chat.c"
    "${APPLICATION_DIR}/mqtt_chat.c"
)

set(SIMULATOR_PROJECT_FILES
    "${CORE_DIR}/device_settings.c"
    "${UTILS_DIR}/user_utils.c"
    "${CHECKSUM_DIR}/crc.c"
    "${CHECKSUM_DIR}/sha256.c"
    "${CJSON_DIR}/cJSON.c"
)

add_executable(${PROJECT_NAME}
    ${SIMULATOR_FILES}
    ${SIMULATOR_LVGL_DRIVER_FILES}
    ${SIMULATOR_INTERFACE_FILES}
    ${UI_FRAMEWORK_FILES}
    ${UI_PAGES_FILES}
    ${UI_IMAGES_FILES}
    ${UI_FONTS_FILES}
    ${UI_WIDGETS_FILES}
    ${UI_THEMES_FILES}
    ${SIMULATOR_APPLICATION_FILES}
    ${SIMULATOR_PROJECT_FILES}
)

include(cmake/rust.cmake)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    SIMULATOR
    USER_UTILS_ENABLE_CJSON
    SIMULATOR_FLASH_FILE="${CMAKE_SOURCE_DIR}/simulator_flash.bin"
    SIMULATOR_FONT_FILE="${CMAKE_BINARY_DIR}/font.bin"
    SIMULATOR_UDISK_DIR="${CMAKE_SOURCE_DIR}/udisk"
)

target_compile_options(${PROJECT_NAME} PRIVATE
    -Wall
    -Wextra
    -Wno-format
    -O2
    ${SDL2_CFLAGS_OTHER}
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${SIMULATOR_INTERFACES_DIR}
    ${SIMULATOR_DIR}
    ${SIMULATOR_LVGL_DRIVER_DIR}
    ${CORE_DIR}
    ${APPLICATION_DIR}
    ${DRIVER_DIR}
    ${TASKS_DIR}
    ${TEST_DIR}
    ${UTILS_DIR}
    ${MSG_DIR}
    ${CHECKSUM_DIR}
    ${CJSON_DIR}
    ${PORTING_DIR}
    ${WIRELESS_DIR}
    ${WIFI_DIR}
    ${UI_FRAMEWORK_DIR}
    ${UI_PAGES_DIR}
    ${UI_IMAGES_DIR}
    ${UI_FONTS_DIR}
    ${UI_WIDGETS_DIR}
    ${UI_THEMES_DIR}
    ${LVGL_DIR}
    ${SDL2_INCLUDE_DIRS}
)

add_subdirectory(${LVGL_DIR})
target_compile_definitions(lvgl PRIVATE SIMULATOR)
target_compile_options(lvgl PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wno-unused-parameter>)
target_include_directories(lvgl PRIVATE ${UTILS_DIR})

if(PRISM_LV_DEMO)
    # lv_conf.h's LV_ASSERT_HANDLER_INCLUDE references user_assert.h, which lvgl_demos
    # would otherwise not find; PRISM_LV_DEMO also drives LV_USE_DEMO_WIDGETS in lv_conf.h,
    # so it must be visible to every target that includes lv_conf.h.
    target_include_directories(lvgl_demos PRIVATE ${UTILS_DIR})
    target_compile_definitions(lvgl PRIVATE PRISM_LV_DEMO)
    target_compile_definitions(lvgl_demos PRIVATE PRISM_LV_DEMO)
    target_compile_definitions(${PROJECT_NAME} PRIVATE PRISM_LV_DEMO)
endif()

target_link_directories(${PROJECT_NAME} PRIVATE ${SDL2_LIBRARY_DIRS})
target_link_options(${PROJECT_NAME} PRIVATE ${SDL2_LDFLAGS_OTHER})
target_link_libraries(${PROJECT_NAME} PRIVATE ${SDL2_LIBRARIES} lvgl::lvgl SDL2)
