#include "page.h"

#include <string.h>

#include "confirm_win.h"
#include "drv_flash.h"
#include "flash_map.h"
#include "pages_declare.h"
#include "user_assert.h"
#include "user_memory.h"
#include "user_menu.h"
#include "user_utils.h"

#ifndef SIMULATOR
#include "stm32h7xx_hal.h"
#else
#include "simulator_hal.h"
#endif

typedef struct {
    lv_obj_t *menu;
    uint32_t menuItemCount;
} SystemPageValues_t;

static void SystemPageInit(void);
static void SystemPageDeinit(void);
static void SystemPageMsgHandler(uint32_t code, void *data, uint32_t dataLen);
static void LcdSettingsCallback(lv_event_t *event);
static void VolumeSettingsCallback(lv_event_t *event);
static void ThemeSettingsCallback(lv_event_t *event);
static void WifiPageCallback(lv_event_t *event);
static void FactoryResetCallback(lv_event_t *event);
static void AboutCallback(lv_event_t *event);
static void FactoryResetOkHandler(lv_event_t *event);

Page_t g_systemPage = {
    .init = SystemPageInit,
    .deinit = SystemPageDeinit,
    .msgHandler = SystemPageMsgHandler,
    .fullScreen = false,
};

static void SystemPageInit(void)
{
    SystemPageValues_t *values = SRAM_MALLOC(sizeof(SystemPageValues_t));
    UserMenuItem_t menuItems[] = {
        {"LCD settings", LcdSettingsCallback},
        {"Volume", VolumeSettingsCallback},
        {"Theme", ThemeSettingsCallback},
        {"WiFi", WifiPageCallback},
        {"Factory Reset", FactoryResetCallback},
        {"About", AboutCallback},
    };

    memset(values, 0, sizeof(SystemPageValues_t));
    lv_obj_set_user_data(GetPageBackground(), values);
    values->menuItemCount = sizeof(menuItems) / sizeof(menuItems[0]);
    values->menu = CreateUserMenu(menuItems, values->menuItemCount);
}

static void SystemPageDeinit(void)
{
    SystemPageValues_t *values = lv_obj_get_user_data(GetPageBackground());

    if (values != NULL) {
        DestroyUserMenu(values->menu);
        SRAM_FREE(values);
    }
}

static void SystemPageMsgHandler(uint32_t code, void *data, uint32_t dataLen)
{
    UNUSED(code);
    UNUSED(data);
    UNUSED(dataLen);
}

static void LcdSettingsCallback(lv_event_t *event)
{
    UNUSED(event);
    EnterNewPage(&g_lcdSettingsPage);
}

static void VolumeSettingsCallback(lv_event_t *event)
{
    UNUSED(event);
    EnterNewPage(&g_volumeSettingsPage);
}

static void ThemeSettingsCallback(lv_event_t *event)
{
    UNUSED(event);
    EnterNewPage(&g_themeSettingsPage);
}

static void WifiPageCallback(lv_event_t *event)
{
    UNUSED(event);
    EnterNewPage(&g_wifiPage);
}

static void FactoryResetCallback(lv_event_t *event)
{
    ConfirmWin_t confirmWin = {0};

    UNUSED(event);
    confirmWin.text = "Are you sure to reset to factory settings?";
    confirmWin.OkHandler = FactoryResetOkHandler;
    CreateConfirmWin(GetPageBackground(), &confirmWin);
}

static void AboutCallback(lv_event_t *event)
{
    UNUSED(event);
    EnterNewPage(&g_aboutPage);
}

static void FactoryResetOkHandler(lv_event_t *event)
{
    UNUSED(event);
    ASSERT(FlashEraseSector(FLASH_ADDR_DEVICE_SETTINGS));
    NVIC_SystemReset();
}
