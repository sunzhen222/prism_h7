cmake_minimum_required(VERSION 3.22)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

set(CMAKE_PROJECT_NAME prism_h7)
if(NOT CMAKE_BUILD_TYPE STREQUAL "simulator" AND NOT CMAKE_TOOLCHAIN_FILE)
    include(cmake/gcc-arm-none-eabi.cmake)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(CMAKE_BUILD_TYPE STREQUAL "simulator")
    project(${CMAKE_PROJECT_NAME} LANGUAGES C)
else()
    project(${CMAKE_PROJECT_NAME} LANGUAGES C ASM)
endif()

set(SOURCE_DIR "${CMAKE_SOURCE_DIR}/src")
set(CORE_DIR "${SOURCE_DIR}/core")
set(APPLICATION_DIR "${SOURCE_DIR}/application")
set(DRIVER_DIR "${SOURCE_DIR}/driver")
set(TASKS_DIR "${SOURCE_DIR}/tasks")
set(TEST_DIR "${SOURCE_DIR}/test")
set(UTILS_DIR "${SOURCE_DIR}/utils")
set(FREERTOS_DIR "${SOURCE_DIR}/FreeRTOS")
set(FREERTOS_SOURCE_DIR "${FREERTOS_DIR}/Source")
set(ST_LIBS_DIR "${SOURCE_DIR}/st_libs")
set(HAL_DRIVER_DIR "${ST_LIBS_DIR}/STM32H7xx_HAL_Driver")
set(CMSIS_DIR "${ST_LIBS_DIR}/CMSIS")
set(USB_DEVICE_DIR "${SOURCE_DIR}/usb_device")
set(CM_BACKTRACE_DIR "${SOURCE_DIR}/cm_backtrace")
set(FATFS_DIR "${SOURCE_DIR}/fatfs")
set(MSG_DIR "${SOURCE_DIR}/msg")
set(CHECKSUM_DIR "${SOURCE_DIR}/components/checksum")
set(CJSON_DIR "${SOURCE_DIR}/components/cjson")
set(PORTING_DIR "${SOURCE_DIR}/porting")
set(WIRELESS_DIR "${SOURCE_DIR}/wireless")
set(WIFI_DIR "${SOURCE_DIR}/wifi")
set(UI_DIR "${SOURCE_DIR}/ui")
set(UI_FRAMEWORK_DIR "${UI_DIR}/framework")
set(UI_PAGES_DIR "${UI_DIR}/pages")
set(UI_IMAGES_DIR "${UI_DIR}/images")
set(UI_FONTS_DIR "${UI_DIR}/fonts")
set(UI_WIDGETS_DIR "${UI_DIR}/widgets")
set(UI_THEMES_DIR "${UI_DIR}/themes")
set(LVGL_DIR "${CMAKE_SOURCE_DIR}/third/lvgl")
set(CTAES_DIR "${CMAKE_SOURCE_DIR}/third/ctaes")
set(MINIMP3_DIR "${CMAKE_SOURCE_DIR}/third/minimp3")
set(QUIRC_DIR "${CMAKE_SOURCE_DIR}/third/quirc/lib")

if(CMAKE_BUILD_TYPE STREQUAL "simulator")
    include(simulator.cmake)
    return()
endif()

file(GLOB CORE_FILES CONFIGURE_DEPENDS "${CORE_DIR}/*.c")
file(GLOB APPLICATION_FILES CONFIGURE_DEPENDS "${APPLICATION_DIR}/*.c")
file(GLOB_RECURSE DRIVER_FILES CONFIGURE_DEPENDS "${DRIVER_DIR}/*.c")
file(GLOB TASKS_FILES CONFIGURE_DEPENDS "${TASKS_DIR}/*.c")
file(GLOB TEST_FILES CONFIGURE_DEPENDS "${TEST_DIR}/*.c")
file(GLOB UTILS_FILES CONFIGURE_DEPENDS "${UTILS_DIR}/*.c")
file(GLOB FATFS_FILES CONFIGURE_DEPENDS "${FATFS_DIR}/*.c")
file(GLOB MSG_FILES CONFIGURE_DEPENDS "${MSG_DIR}/*.c")
file(GLOB CHECKSUM_FILES CONFIGURE_DEPENDS "${CHECKSUM_DIR}/*.c")
file(GLOB CJSON_FILES CONFIGURE_DEPENDS "${CJSON_DIR}/*.c")
file(GLOB PORTING_FILES CONFIGURE_DEPENDS "${PORTING_DIR}/*.c")
file(GLOB WIRELESS_FILES CONFIGURE_DEPENDS "${WIRELESS_DIR}/*.c")
file(GLOB WIFI_FILES CONFIGURE_DEPENDS "${WIFI_DIR}/*.c")
file(GLOB_RECURSE UI_FILES CONFIGURE_DEPENDS "${UI_DIR}/*.c")
set(CTAES_FILES "${CTAES_DIR}/ctaes.c")
set(MINIMP3_FILES "${MINIMP3_DIR}/minimp3.c")
set(QUIRC_FILES
    "${QUIRC_DIR}/quirc.c"
    "${QUIRC_DIR}/identify.c"
    "${QUIRC_DIR}/decode.c"
    "${QUIRC_DIR}/version_db.c"
)
set_source_files_properties(${QUIRC_FILES}
    PROPERTIES COMPILE_OPTIONS "-Wno-unused-parameter;-Wno-sign-compare;-Wno-type-limits"
)
file(GLOB USB_APP_FILES CONFIGURE_DEPENDS "${USB_DEVICE_DIR}/App/*.c")
file(GLOB USB_TARGET_FILES CONFIGURE_DEPENDS "${USB_DEVICE_DIR}/Target/*.c")
file(GLOB CM_BACKTRACE_FILES CONFIGURE_DEPENDS "${CM_BACKTRACE_DIR}/*.c")

set(HAL_DRIVER_FILES
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_pcd.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_pcd_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_ll_usb.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_rcc.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_rcc_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_flash.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_flash_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_gpio.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_hsem.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_dma.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_dma_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_mdma.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_pwr.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_pwr_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_cortex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_adc.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_adc_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_i2c.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_i2c_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_exti.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_dcmi.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_dfsdm.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_ll_fmc.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_sram.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_i2s.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_ospi.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_rng.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_sd.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_sd_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_ll_sdmmc.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_spi.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_tim.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_tim_ex.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_uart.c
    ${HAL_DRIVER_DIR}/Src/stm32h7xx_hal_uart_ex.c
)

set(FREERTOS_FILES
    ${FREERTOS_SOURCE_DIR}/croutine.c
    ${FREERTOS_SOURCE_DIR}/event_groups.c
    ${FREERTOS_SOURCE_DIR}/list.c
    ${FREERTOS_SOURCE_DIR}/queue.c
    ${FREERTOS_SOURCE_DIR}/stream_buffer.c
    ${FREERTOS_SOURCE_DIR}/tasks.c
    ${FREERTOS_SOURCE_DIR}/timers.c
    ${FREERTOS_SOURCE_DIR}/portable/MemMang/heap_4.c
    ${FREERTOS_SOURCE_DIR}/portable/GCC/ARM_CM7/r0p1/port.c
    ${FREERTOS_DIR}/CMSIS_RTOS_V2/cmsis_os2.c
    ${FREERTOS_DIR}/rtos_expand.c
)

set(USB_LIBRARY_FILES
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Core/Src/usbd_core.c
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Core/Src/usbd_ctlreq.c
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Core/Src/usbd_ioreq.c
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class/CDC/Src/usbd_cdc.c
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class/MSC/Src/usbd_msc.c
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class/MSC/Src/usbd_msc_bot.c
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class/MSC/Src/usbd_msc_data.c
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class/MSC/Src/usbd_msc_scsi.c
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class/usbd_composite.c
)

set(LV_BUILD_CONF_PATH "${PORTING_DIR}/lv_conf.h" CACHE PATH "" FORCE)
# Optional LVGL widgets demo UI. Enable via: .\build.bat demo (or -DPRISM_LV_DEMO=ON).
option(PRISM_LV_DEMO "Build the LVGL widgets demo UI" OFF)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS ${PRISM_LV_DEMO} CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
add_subdirectory(${LVGL_DIR})

# Keep the firmware size-optimized while accelerating LVGL pixel hot paths.
set(LVGL_HOT_FILES
    "${LVGL_DIR}/src/draw/sw/blend/lv_draw_sw_blend_to_rgb565.c"
    "${LVGL_DIR}/src/draw/sw/lv_draw_sw_img.c"
    "${LVGL_DIR}/src/draw/sw/lv_draw_sw_mask.c"
    "${LVGL_DIR}/src/misc/lv_color.c"
    "${LVGL_DIR}/src/libs/tjpgd/tjpgd.c"
)
set_source_files_properties(${LVGL_HOT_FILES}
    TARGET_DIRECTORY lvgl
    PROPERTIES COMPILE_OPTIONS "-O3"
)

set_source_files_properties("${APPLICATION_DIR}/uart_display.c"
    PROPERTIES COMPILE_OPTIONS "-O3"
)

target_compile_options(lvgl PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-Wno-unused-parameter>
)

target_compile_definitions(lvgl PRIVATE
    USE_HAL_DRIVER
    STM32H723xx
)

target_include_directories(lvgl PRIVATE
    ${CORE_DIR}
    ${UTILS_DIR}
    ${FATFS_DIR}
    ${HAL_DRIVER_DIR}/Inc
    ${HAL_DRIVER_DIR}/Inc/Legacy
    ${CMSIS_DIR}/Device/ST/STM32H7xx/Include
    ${CMSIS_DIR}/Include
)

if(PRISM_LV_DEMO)
    # lv_conf.h's LV_ASSERT_HANDLER_INCLUDE references user_assert.h, which lvgl_demos
    # would otherwise not find; PRISM_LV_DEMO also drives LV_USE_DEMO_WIDGETS in lv_conf.h,
    # so it must be visible to every target that includes lv_conf.h.
    target_include_directories(lvgl_demos PRIVATE
        ${UTILS_DIR}
    )
    target_compile_definitions(lvgl PRIVATE PRISM_LV_DEMO)
    target_compile_definitions(lvgl_demos PRIVATE PRISM_LV_DEMO)
endif()

add_executable(${PROJECT_NAME}
    ${CORE_FILES}
    ${APPLICATION_FILES}
    ${DRIVER_FILES}
    ${TASKS_FILES}
    ${TEST_FILES}
    ${UTILS_FILES}
    ${FATFS_FILES}
    ${MSG_FILES}
    ${CHECKSUM_FILES}
    ${CJSON_FILES}
    ${PORTING_FILES}
    ${WIRELESS_FILES}
    ${WIFI_FILES}
    ${UI_FILES}
    ${CTAES_FILES}
    ${MINIMP3_FILES}
    ${QUIRC_FILES}
    ${USB_APP_FILES}
    ${USB_TARGET_FILES}
    ${CM_BACKTRACE_FILES}
    ${HAL_DRIVER_FILES}
    ${FREERTOS_FILES}
    ${USB_LIBRARY_FILES}
    ${SOURCE_DIR}/startup_stm32h723xx.s
    ${CM_BACKTRACE_DIR}/fault_handler/gcc/cmb_fault.S
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    USE_HAL_DRIVER
    STM32H723xx
    USER_UTILS_ENABLE_CJSON
    QUIRC_FLOAT_TYPE=float
    QUIRC_USE_TGMATH
    QUIRC_MAX_VERSION=20
    QUIRC_MAX_PAYLOAD=2304
    $<$<CONFIG:Debug>:DEBUG>
)

if(PRISM_LV_DEMO)
    target_compile_definitions(${PROJECT_NAME} PRIVATE PRISM_LV_DEMO)
endif()

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CORE_DIR}
    ${APPLICATION_DIR}
    ${DRIVER_DIR}
    ${TASKS_DIR}
    ${TEST_DIR}
    ${UTILS_DIR}
    ${FATFS_DIR}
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
    ${LVGL_DIR}/src/libs/tjpgd
    ${CTAES_DIR}
    ${MINIMP3_DIR}
    ${QUIRC_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/third/tinyjpeg
    ${CM_BACKTRACE_DIR}
    ${USB_DEVICE_DIR}/App
    ${USB_DEVICE_DIR}/Target
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Core/Inc
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class/CDC/Inc
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class/MSC/Inc
    ${USB_DEVICE_DIR}/STM32_USB_Device_Library/Class
    ${HAL_DRIVER_DIR}/Inc
    ${HAL_DRIVER_DIR}/Inc/Legacy
    ${CMSIS_DIR}/Device/ST/STM32H7xx/Include
    ${CMSIS_DIR}/Include
    ${FREERTOS_DIR}
    ${FREERTOS_SOURCE_DIR}/include
    ${FREERTOS_DIR}/CMSIS_RTOS_V2
    ${FREERTOS_SOURCE_DIR}/portable/GCC/ARM_CM7/r0p1
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    lvgl::lvgl
)

include(cmake/rust.cmake)

target_link_options(${PROJECT_NAME} PRIVATE
    # Firmware does not require executable stack, including prebuilt newlib objects.
    -Wl,-z,noexecstack
    -Wl,--wrap=memcpy
    -Wl,--wrap=memmove
    -Wl,--wrap=memset
)

set(HEX_FILE "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.hex")
set(BIN_FILE "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.bin")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${PROJECT_NAME}> ${HEX_FILE}
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${PROJECT_NAME}> ${BIN_FILE}
    COMMAND ${CMAKE_SIZE} --format=berkeley $<TARGET_FILE:${PROJECT_NAME}>
    BYPRODUCTS ${HEX_FILE} ${BIN_FILE}
    COMMENT "Generating ${PROJECT_NAME}.hex and ${PROJECT_NAME}.bin"
    VERBATIM
)
