#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "SDL2/SDL.h"
#include "device_settings.h"
#include "drv_flash.h"
#include "lora_chat.h"
#include "lv_port_disp.h"
#include "lv_port_indev.h"
#include "lv_theme_pocket.h"
#include "lvgl.h"
#include "mqtt_chat.h"
#include "page.h"
#include "pages_declare.h"
#include "play_music.h"
#include "status_bar.h"
#include "ui_font.h"
#include "ui_image.h"
#include "ui_msg_code.h"
#ifdef PRISM_LV_DEMO
#include "widgets/lv_demo_widgets.h"
#endif

/* Widget demo is enabled at build time via: .\build.bat demo (defines PRISM_LV_DEMO).
 * Without it the normal pages (home page + status bar) are used. */
#ifdef PRISM_LV_DEMO
#define UI_WIDGET_DEMO 1
#else
#define UI_WIDGET_DEMO 0
#endif

static SDL_Thread *g_tickThread;

static bool ValidateChineseFont(void)
{
    lv_font_glyph_dsc_t glyphDsc;
    const lv_font_t *font;
    bool fontReady;
    bool glyphFound;
    bool gb2312Found;
    bool valid;
    uint32_t codepoint;

    font = UiFontGetDefault();
    fontReady = UiFontIsChineseReady();
    glyphFound = lv_font_get_glyph_dsc(font, &glyphDsc, 0x4e2d, 0);
    gb2312Found = UiFontGb2312ToUnicode(0xc7e7, &codepoint);
    valid = fontReady && glyphFound && !glyphDsc.is_placeholder &&
            (glyphDsc.resolved_font != &lv_font_montserrat_14) &&
            gb2312Found && (codepoint == 0x6674);
    if (valid) {
        printf("chinese font validation passed\n");
    } else {
        printf("chinese font validation failed\n");
    }
    return valid;
}

static int TickThread(void *data)
{
    uint32_t lastTick;

    LV_UNUSED(data);
    lastTick = SDL_GetTicks();
    while (true) {
        uint32_t currentTick;
        uint32_t elapsed;

        currentTick = SDL_GetTicks();
        elapsed = currentTick - lastTick;
        if (elapsed > 0) {
            lv_tick_inc(elapsed);
            lastTick = currentTick;
        }
        SDL_Delay(1);
    }
    return 0;
}

int main(int argc, char *argv[])
{
    SDL_Event event;
#if !UI_WIDGET_DEMO
    lv_display_t *display;
    lv_theme_t *theme;
    uint32_t batteryPercent = 70;
#endif
    bool running = true;
    bool fontValid;
    bool musicFontTest;
    int compareResult;

    musicFontTest = false;
    if (argc > 1) {
        compareResult = strcmp(argv[1], "--music-font-test");
        musicFontTest = compareResult == 0;
    }
    lv_init();
    UiFontInit();
    fontValid = ValidateChineseFont();
    if (!fontValid) {
        return 1;
    }
    lv_port_disp_init();
    lv_port_indev_init();

#if UI_WIDGET_DEMO
    /* TEMPORARY: widgets demo uses LVGL's built-in default theme. */
#else
    display = lv_display_get_default();
    theme = lv_theme_pocket_init(display);
    lv_display_set_theme(display, theme);
#endif

    FlashInit();
    UiImageInit();
    DeviceSettingsInit();
    LoraChatInit();
    MqttChatInit();
    PlayMusicInit();
    TestLoraChat();
    TestMqttChat();

    g_tickThread = SDL_CreateThread(TickThread, "lv_tick", NULL);
    if (g_tickThread == NULL) {
        return 1;
    }

#if UI_WIDGET_DEMO
    lv_demo_widgets();
    (void)musicFontTest;
#else
    CreateStatusBar();
    HandleStatusBarMsg(UI_MSG_CODE_BATTERY_PERCENT, &batteryPercent, sizeof(batteryPercent));
    if (musicFontTest) {
        EnterNewPage(&g_musicPage);
    } else {
        EnterNewPage(&g_homePage);
    }
#endif

    while (running) {
        int eventAvailable;

        eventAvailable = SDL_PollEvent(&event);
        while (eventAvailable != 0) {
            switch (event.type) {
            case SDL_QUIT:
                running = false;
                break;
            case SDL_KEYDOWN:
                if (event.key.keysym.sym == SDLK_s && event.key.repeat == 0) {
                    SimulatorDisplaySaveScreenshot();
                }
                break;
            case SDL_MOUSEMOTION:
                SetTouchXY(event.motion.x, event.motion.y);
                break;
            case SDL_MOUSEBUTTONDOWN:
                SetTouchXY(event.button.x, event.button.y);
                SetTouchPressed(true);
                break;
            case SDL_MOUSEBUTTONUP:
                SetTouchXY(event.button.x, event.button.y);
                SetTouchPressed(false);
                break;
            case SDL_USEREVENT:
#if !UI_WIDGET_DEMO
                HandleCurrentPageMsg((uint32_t)event.user.code,
                                     event.user.data1,
                                     (uint32_t)(uintptr_t)event.user.data2);
                HandleStatusBarMsg((uint32_t)event.user.code,
                                   event.user.data1,
                                   (uint32_t)(uintptr_t)event.user.data2);
#endif
                free(event.user.data1);
                break;
            default:
                break;
            }
            eventAvailable = SDL_PollEvent(&event);
        }
        lv_timer_handler();
        SDL_Delay(5);
    }

    return 0;
}
