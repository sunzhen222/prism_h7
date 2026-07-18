#include "startup.h"

#include "cmd_task.h"
#include "camera_task.h"
#include "cm_backtrace.h"
#include "drv_adc.h"
#include "drv_dcmi.h"
#include "drv_dfsdm.h"
#include "drv_fmc.h"
#include "drv_flash.h"
#include "drv_gpio.h"
#include "drv_i2c.h"
#include "drv_i2s.h"
#include "drv_lcd.h"
#include "drv_psram.h"
#include "drv_rng.h"
#include "drv_sd.h"
#include "drv_sys.h"
#include "drv_uart.h"
#include "hardware_version.h"
#include "software_version.h"
#include "sd_task.h"
#include "test_task.h"
#include "touch_task.h"
#include "usb_task.h"
#include "ui_task.h"
#include "user_fs.h"
#include "user_msg.h"

void Startup(void)
{
    UartInit();
    AdcInit();
    cm_backtrace_init("prism_h7", GetHardwareVersionString(),
                      GetSoftwareVersionString());
    GpioInit();
    PrintSystemInfo();
    I2cInit();
    DcmiInit();
    DfsdmInit();
    FmcInit();
    LcdInit();
    I2sInit();
    RngInit();
    FlashInit();
    FsMount();
    SdInit();
    (void)FsSdMount();
    PsramInit();
    UserMsgInit();

    CreateCmdTask();
    CreateSdTask();
    UartStart();
    CreateTestTask();
    CreateTouchTask();
    //CreateCameraTask();
    CreateUiTask();
    CreateUsbTask();
}
