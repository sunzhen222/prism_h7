#include "lv_port_disp.h"

#include <stdbool.h>
#include <stdio.h>

#include "SDL2/SDL.h"

#define SIMULATOR_DISPLAY_WIDTH  320
#define SIMULATOR_DISPLAY_HEIGHT 480

static SDL_Window *g_window;
static SDL_Renderer *g_renderer;
static SDL_Texture *g_texture;
static bool g_displayFlushEnabled = true;

static void DisplayInit(void);
static void DisplayFlush(lv_display_t *display, const lv_area_t *area,
                         uint8_t *pixelMap);

void lv_port_disp_init(void)
{
    static lv_color_t drawBuffer[SIMULATOR_DISPLAY_WIDTH * SIMULATOR_DISPLAY_HEIGHT];
    lv_display_t *display;

    DisplayInit();
    display = lv_display_create(SIMULATOR_DISPLAY_WIDTH,
                                SIMULATOR_DISPLAY_HEIGHT);
    lv_display_set_flush_cb(display, DisplayFlush);
    lv_display_set_buffers(display, drawBuffer, NULL, sizeof(drawBuffer),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
}

void disp_enable_update(void)
{
    g_displayFlushEnabled = true;
}

void disp_disable_update(void)
{
    g_displayFlushEnabled = false;
}

static void DisplayInit(void)
{
    SDL_PixelFormatEnum pixelFormat;
    int initResult;

    initResult = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER);
    if (initResult != 0) {
        printf("sdl init failed: %s\n", SDL_GetError());
        return;
    }

    g_window = SDL_CreateWindow("prism_h7 simulator",
                                SDL_WINDOWPOS_CENTERED,
                                SDL_WINDOWPOS_CENTERED,
                                SIMULATOR_DISPLAY_WIDTH,
                                SIMULATOR_DISPLAY_HEIGHT, 0);
    g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
#if LV_COLOR_DEPTH == 32
    pixelFormat = SDL_PIXELFORMAT_ARGB8888;
#elif LV_COLOR_DEPTH == 24
    pixelFormat = SDL_PIXELFORMAT_BGR24;
#elif LV_COLOR_DEPTH == 16
    pixelFormat = SDL_PIXELFORMAT_RGB565;
#else
#error "unsupported simulator color depth"
#endif
    g_texture = SDL_CreateTexture(g_renderer, pixelFormat,
                                  SDL_TEXTUREACCESS_STREAMING,
                                  SIMULATOR_DISPLAY_WIDTH,
                                  SIMULATOR_DISPLAY_HEIGHT);
}

static void DisplayFlush(lv_display_t *display, const lv_area_t *area,
                         uint8_t *pixelMap)
{
    SDL_Rect rectangle;

    if (g_displayFlushEnabled && g_texture != NULL) {
        rectangle.x = area->x1;
        rectangle.y = area->y1;
        rectangle.w = area->x2 - area->x1 + 1;
        rectangle.h = area->y2 - area->y1 + 1;
        SDL_UpdateTexture(g_texture, &rectangle, pixelMap,
                          rectangle.w * ((LV_COLOR_DEPTH + 7) / 8));
        SDL_RenderCopy(g_renderer, g_texture, NULL, NULL);
        SDL_RenderPresent(g_renderer);
    }
    lv_display_flush_ready(display);
}
