#include "startup.h"

#include "gallery.h"
#include "cmd_task.h"
#include "at_command.h"
#include "battery.h"
#include "background_task.h"
#include "cm_backtrace.h"
#include "drv_adc.h"
#include "drv_button.h"
#include "drv_dcmi.h"
#include "drv_fmc.h"
#include "drv_flash.h"
#include "drv_gpio.h"
#include "drv_i2c.h"
#include "drv_i2s.h"
#include "drv_lcd.h"
#include "drv_mic.h"
#include "drv_psram.h"
#include "drv_power_switch.h"
#include "drv_rng.h"
#include "drv_sd.h"
#include "drv_spi.h"
#include "drv_sys.h"
#include "drv_uart.h"
#include "hardware_version.h"
#include "device_settings.h"
#include "draw_on_lcd.h"
#include "lora.h"
#include "lora_chat.h"
#include "mqtt_chat.h"
#include "mp3_test.h"
#include "mic_test.h"
#include "qr_scanner.h"
#include "audio_task.h"
#include "software_version.h"
#include "sounds.h"
#include "sd_test.h"
#include "touch_task.h"
#include "usb_task.h"
#include "wireless_task.h"
#include "sound_meter_task.h"
#include "ui_task.h"
#include "uart_display_task.h"
#include "ui_image.h"
#include "user_fs.h"
#include "user_msg.h"
#include "save_error.h"

void Startup(void)
{
    UartInit();
    AtCommandInit();
    AdcInit();
    cm_backtrace_init("prism_h7", GetHardwareVersionString(),
                      GetSoftwareVersionString());
    GpioInit();
    PowerSwitchInit();
    PrintSystemInfo();
    I2cInit();
    DcmiInit();
    MicInit();
    FmcInit();
    LcdInit();
    FlashInit();
    UiImageInit();
    SoundsInit();
    DrawBootLogoOnLcd();
    I2sInit();
    RngInit();
    FsMount();
    SdInit();
    PsramInit();
    QrScannerInit();
    GalleryInit();
    UserMsgInit();
    DeviceSettingsInit();
    ButtonInit();
    SpiInit();
    LoraChatInit();
    MqttChatInit();
    LoraInit();
    BatteryInit();

    SdTestInit();
    Mp3TestInit();
    MicTestInit();
    CreateCmdTask();
    CreateUartDisplayTask();
    UartStart();
    SaveLastError();
    CreateAudioTask();
    CreateSoundMeterTask();
    CreateUiTask();
    CreateBackgroundTask();
    CreateWirelessTask();
    CreateTouchTask();
    CreateUsbTask();
}
