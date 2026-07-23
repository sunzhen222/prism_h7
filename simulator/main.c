#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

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

static SDL_Thread *g_tickThread;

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
    lv_display_t *display;
    lv_theme_t *theme;
    bool running = true;

    LV_UNUSED(argc);
    LV_UNUSED(argv);
    lv_init();
    lv_port_disp_init();
    lv_port_indev_init();

    display = lv_display_get_default();
    theme = lv_theme_pocket_init(display);
    lv_display_set_theme(display, theme);

    FlashInit();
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

    CreateStatusBar();
    EnterNewPage(&g_homePage);

    while (running) {
        int eventAvailable;

        eventAvailable = SDL_PollEvent(&event);
        while (eventAvailable != 0) {
            switch (event.type) {
            case SDL_QUIT:
                running = false;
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
                HandleCurrentPageMsg((uint32_t)event.user.code,
                                     event.user.data1,
                                     (uint32_t)(uintptr_t)event.user.data2);
                HandleStatusBarMsg((uint32_t)event.user.code,
                                   event.user.data1,
                                   (uint32_t)(uintptr_t)event.user.data2);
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
