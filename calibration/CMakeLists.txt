# 共用 CubeMX 的启动文件、串口引脚和驱动，不链接四轴 main.c。
add_executable(gripper_cal
    gripper_main.c
    grip_control.c
    ../Core/Src/stm32f4xx_it.c
    ../Core/Src/stm32f4xx_hal_msp.c
    ../Core/Src/sysmem.c
    ../Core/Src/syscalls.c
    ../startup_stm32f407xx.s
)
target_link_libraries(gripper_cal PRIVATE stm32cubemx STM32_Drivers ${TOOLCHAIN_LINK_LIBRARIES})
string(REPLACE "-Map=${CMAKE_PROJECT_NAME}.map" "-Map=gripper_cal.map"
       CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
set_property(TARGET gripper_cal PROPERTY ADDITIONAL_CLEAN_FILES "gripper_cal.map")
add_custom_command(TARGET gripper_cal POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex "$<TARGET_FILE:gripper_cal>" "$<TARGET_FILE_DIR:gripper_cal>/gripper_cal.hex"
    BYPRODUCTS gripper_cal.hex
    VERBATIM
)
