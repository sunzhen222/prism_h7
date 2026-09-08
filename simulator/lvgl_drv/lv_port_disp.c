#include "lv_port_disp.h"

#include <stdbool.h>
#include <stdio.h>
#include <time.h>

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

void SimulatorDisplaySaveScreenshot(void)
{
    char timestamp[16];
    char filePath[512];
    time_t currentTime;
    struct tm *localTime;
    char *basePath;
    SDL_Surface *surface;
    size_t timestampLength;
    int pathLength;
    int result;

    currentTime = time(NULL);
    localTime = localtime(&currentTime);
    if (localTime == NULL) {
        fprintf(stderr, "screenshot time failed\n");
        return;
    }

    timestampLength = strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M%S", localTime);
    if (timestampLength == 0) {
        fprintf(stderr, "screenshot timestamp failed\n");
        return;
    }

    basePath = SDL_GetBasePath();
    if (basePath == NULL) {
        fprintf(stderr, "screenshot path failed: %s\n", SDL_GetError());
        return;
    }

    pathLength = snprintf(filePath, sizeof(filePath), "%sscreenshot_%s.bmp", basePath, timestamp);
    SDL_free(basePath);
    if (pathLength < 0 || (size_t)pathLength >= sizeof(filePath)) {
        fprintf(stderr, "screenshot path is too long\n");
        return;
    }

    surface = SDL_CreateRGBSurfaceWithFormat(0, SIMULATOR_DISPLAY_WIDTH, SIMULATOR_DISPLAY_HEIGHT, 24, SDL_PIXELFORMAT_RGB24);
    if (surface == NULL) {
        fprintf(stderr, "screenshot surface failed: %s\n", SDL_GetError());
        return;
    }

    result = SDL_RenderCopy(g_renderer, g_texture, NULL, NULL);
    if (result == 0) {
        result = SDL_RenderReadPixels(g_renderer, NULL, surface->format->format, surface->pixels, surface->pitch);
    }
    if (result == 0) {
        result = SDL_SaveBMP(surface, filePath);
    }

    SDL_FreeSurface(surface);
    SDL_RenderPresent(g_renderer);

    if (result != 0) {
        fprintf(stderr, "screenshot save failed: %s\n", SDL_GetError());
        return;
    }

    printf("screenshot saved: %s\n", filePath);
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
