#include "ui_font.h"

#include "crc.h"
#ifdef SIMULATOR
#include <stdio.h>
#include <stdlib.h>
#else
#include "drv_flash.h"
#include "flash_map.h"
#endif

#define NOR_FONT_MAGIC          0x544E4650
#define NOR_FONT_FORMAT_VERSION 2
#define NOR_FONT_PIXEL_SIZE     14
#define NOR_FONT_BPP            4
#define NOR_FONT_GLYPH_COUNT    7540
#define NOR_FONT_LOAD_ADDRESS   0x90000000
#define NOR_FONT_MAX_SIZE       (4 * 1024 * 1024)
#define GB2312_GRID_WIDTH       94
#define GB2312_MAP_SIZE         (GB2312_GRID_WIDTH * GB2312_GRID_WIDTH)

typedef struct {
    uint32_t magic;
    uint16_t formatVersion;
    uint8_t pixelSize;
    uint8_t bpp;
    uint32_t totalSize;
    uint32_t payloadCrc;
    uint32_t glyphCount;
    uint32_t glyphDscOffset;
    uint32_t glyphBitmapOffset;
    uint32_t glyphBitmapSize;
    uint32_t loadAddress;
    int16_t lineHeight;
    int16_t baseLine;
    int16_t underlinePosition;
    uint16_t underlineThickness;
    uint32_t gb2312MapOffset;
} NorFontHeader_t;

typedef struct {
    uint32_t codepoint;
    uint32_t bitmapIndex;
    uint16_t advanceWidth;
    uint8_t boxWidth;
    uint8_t boxHeight;
    int8_t offsetX;
    int8_t offsetY;
    uint16_t reserved;
} NorFontGlyphDsc_t;

typedef struct {
    const NorFontHeader_t *header;
    const NorFontGlyphDsc_t *glyphs;
    const uint16_t *gb2312Map;
    const uint8_t *bitmap;
    int16_t verticalAdjust;
} NorFontContext_t;

_Static_assert(sizeof(NorFontHeader_t) == 48, "invalid nor font header size");
_Static_assert(sizeof(NorFontGlyphDsc_t) == 16,
               "invalid nor font glyph descriptor size");

static bool NorFontGetGlyphDsc(const lv_font_t *font,
                               lv_font_glyph_dsc_t *glyphDsc,
                               uint32_t letter, uint32_t letterNext);
static const void *NorFontGetGlyphBitmap(lv_font_glyph_dsc_t *glyphDsc,
        lv_draw_buf_t *drawBuffer);
static const NorFontHeader_t *NorFontGetHeader(uint32_t *availableSize);
static bool NorFontValidate(const NorFontHeader_t *header,
                            uint32_t availableSize);
static const NorFontGlyphDsc_t *NorFontFindGlyph(
    const NorFontContext_t *context, uint32_t codepoint, uint32_t *glyphIndex);

static lv_font_t g_uiFont14;
static lv_font_t g_chineseFont14;
static NorFontContext_t g_chineseFontContext;
static bool g_chineseFontReady;
#ifdef SIMULATOR
static uint8_t *g_simulatorFontData;
#endif

void UiFontInit(void)
{
    const NorFontHeader_t *header;
    uint32_t availableSize;
    bool fontValid;

    g_uiFont14 = lv_font_montserrat_14;
    g_chineseFontReady = false;

    header = NorFontGetHeader(&availableSize);
    if (header == NULL) {
        return;
    }
    fontValid = NorFontValidate(header, availableSize);
    if (!fontValid) {
        return;
    }

    g_chineseFontContext.header = header;
    g_chineseFontContext.glyphs = (const NorFontGlyphDsc_t *)(
                                      (const uint8_t *)header +
                                      header->glyphDscOffset);
    g_chineseFontContext.gb2312Map = (const uint16_t *)(
                                         (const uint8_t *)header +
                                         header->gb2312MapOffset);
    g_chineseFontContext.bitmap = (const uint8_t *)header +
                                  header->glyphBitmapOffset;
    g_chineseFontContext.verticalAdjust =
        (g_uiFont14.line_height - g_uiFont14.base_line) -
        (header->lineHeight - header->baseLine);

    g_chineseFont14.get_glyph_dsc = NorFontGetGlyphDsc;
    g_chineseFont14.get_glyph_bitmap = NorFontGetGlyphBitmap;
    g_chineseFont14.release_glyph = NULL;
    g_chineseFont14.line_height = g_uiFont14.line_height;
    g_chineseFont14.base_line = g_uiFont14.base_line;
    g_chineseFont14.subpx = LV_FONT_SUBPX_NONE;
    g_chineseFont14.kerning = LV_FONT_KERNING_NONE;
    g_chineseFont14.static_bitmap = 1;
    g_chineseFont14.underline_position = header->underlinePosition;
    g_chineseFont14.underline_thickness = header->underlineThickness;
    g_chineseFont14.dsc = &g_chineseFontContext;
    g_chineseFont14.fallback = NULL;
    g_chineseFont14.user_data = NULL;
    g_uiFont14.fallback = &g_chineseFont14;
    g_chineseFontReady = true;
}

const lv_font_t *UiFontGetDefault(void)
{
    return &g_uiFont14;
}

bool UiFontIsChineseReady(void)
{
    return g_chineseFontReady;
}

bool UiFontGb2312ToUnicode(uint16_t gb2312Code, uint32_t *codepoint)
{
    uint8_t highByte;
    uint8_t lowByte;
    uint32_t mapIndex;
    uint16_t mappedCodepoint;

    if (!g_chineseFontReady || (codepoint == NULL)) {
        return false;
    }
    highByte = (uint8_t)(gb2312Code >> 8);
    lowByte = (uint8_t)gb2312Code;
    if ((highByte < 0xa1) || (highByte > 0xfe) ||
            (lowByte < 0xa1) || (lowByte > 0xfe)) {
        return false;
    }
    mapIndex = (uint32_t)(highByte - 0xa1) * GB2312_GRID_WIDTH +
               lowByte - 0xa1;
    mappedCodepoint = g_chineseFontContext.gb2312Map[mapIndex];
    if (mappedCodepoint == 0) {
        return false;
    }
    *codepoint = mappedCodepoint;
    return true;
}

static bool NorFontGetGlyphDsc(const lv_font_t *font,
                               lv_font_glyph_dsc_t *glyphDsc,
                               uint32_t letter, uint32_t letterNext)
{
    const NorFontContext_t *context = font->dsc;
    const NorFontGlyphDsc_t *norGlyph;
    uint32_t glyphIndex;

    LV_UNUSED(letterNext);
    norGlyph = NorFontFindGlyph(context, letter, &glyphIndex);
    if (norGlyph == NULL) {
        return false;
    }

    glyphDsc->adv_w = (norGlyph->advanceWidth + 8) >> 4;
    glyphDsc->box_w = norGlyph->boxWidth;
    glyphDsc->box_h = norGlyph->boxHeight;
    glyphDsc->ofs_x = norGlyph->offsetX;
    glyphDsc->ofs_y = norGlyph->offsetY + context->verticalAdjust;
    glyphDsc->stride = 0;
    glyphDsc->format = LV_FONT_GLYPH_FORMAT_A4;
    glyphDsc->is_placeholder = 0;
    glyphDsc->gid.index = glyphIndex + 1;
    return true;
}

static const void *NorFontGetGlyphBitmap(lv_font_glyph_dsc_t *glyphDsc,
        lv_draw_buf_t *drawBuffer)
{
    const lv_font_t *font = glyphDsc->resolved_font;
    const NorFontContext_t *context = font->dsc;
    const NorFontGlyphDsc_t *norGlyph;
    const uint8_t *bitmap;
    uint8_t *output;
    uint32_t outputStride;
    uint32_t pixelIndex;

    if ((glyphDsc->gid.index == 0) ||
            (glyphDsc->gid.index > context->header->glyphCount)) {
        return NULL;
    }

    norGlyph = &context->glyphs[glyphDsc->gid.index - 1];
    if (norGlyph->bitmapIndex >= context->header->glyphBitmapSize) {
        return NULL;
    }

    bitmap = context->bitmap + norGlyph->bitmapIndex;
    if (glyphDsc->req_raw_bitmap) {
        return bitmap;
    }
    if (drawBuffer == NULL) {
        return NULL;
    }

    output = drawBuffer->data;
    outputStride = lv_draw_buf_width_to_stride(glyphDsc->box_w,
                   LV_COLOR_FORMAT_A8);
    pixelIndex = 0;
    for (uint32_t y = 0; y < glyphDsc->box_h; y++) {
        for (uint32_t x = 0; x < glyphDsc->box_w; x++) {
            uint8_t packedPixel = bitmap[pixelIndex >> 1];
            uint8_t opacity;

            if ((pixelIndex & 1) == 0) {
                opacity = packedPixel >> 4;
            } else {
                opacity = packedPixel & 0x0F;
            }
            output[y * outputStride + x] = opacity * 17;
            pixelIndex++;
        }
    }

    lv_draw_buf_flush_cache(drawBuffer, NULL);
    return drawBuffer;
}

static const NorFontHeader_t *NorFontGetHeader(uint32_t *availableSize)
{
#ifdef SIMULATOR
    FILE *file;
    long fileSize;
    size_t readSize;
    int seekResult;

    free(g_simulatorFontData);
    g_simulatorFontData = NULL;
    *availableSize = 0;

    file = fopen(SIMULATOR_FONT_FILE, "rb");
    if (file == NULL) {
        printf("font bin open failed: %s\n", SIMULATOR_FONT_FILE);
        return NULL;
    }
    seekResult = fseek(file, 0, SEEK_END);
    if (seekResult != 0) {
        fclose(file);
        return NULL;
    }
    fileSize = ftell(file);
    if ((fileSize < (long)sizeof(NorFontHeader_t)) ||
            (fileSize > NOR_FONT_MAX_SIZE)) {
        fclose(file);
        return NULL;
    }
    seekResult = fseek(file, 0, SEEK_SET);
    if (seekResult != 0) {
        fclose(file);
        return NULL;
    }
    g_simulatorFontData = malloc((size_t)fileSize);
    if (g_simulatorFontData == NULL) {
        fclose(file);
        return NULL;
    }
    readSize = fread(g_simulatorFontData, 1, (size_t)fileSize, file);
    fclose(file);
    if (readSize != (size_t)fileSize) {
        free(g_simulatorFontData);
        g_simulatorFontData = NULL;
        return NULL;
    }
    *availableSize = (uint32_t)fileSize;
    return (const NorFontHeader_t *)g_simulatorFontData;
#else
    *availableSize = FLASH_SIZE_FONT;
    return (const NorFontHeader_t *)(FLASH_BASE_ADDRESS + FLASH_ADDR_FONT);
#endif
}

static bool NorFontValidate(const NorFontHeader_t *header,
                            uint32_t availableSize)
{
    uint32_t glyphDscSize;
    uint32_t gb2312MapSize;
    uint32_t payloadSize;
    uint32_t payloadCrc;

    if ((header->magic != NOR_FONT_MAGIC) ||
            (header->formatVersion != NOR_FONT_FORMAT_VERSION) ||
            (header->pixelSize != NOR_FONT_PIXEL_SIZE) ||
            (header->bpp != NOR_FONT_BPP) ||
            (header->glyphCount != NOR_FONT_GLYPH_COUNT) ||
            (header->loadAddress != NOR_FONT_LOAD_ADDRESS) ||
            (header->totalSize < sizeof(NorFontHeader_t)) ||
            (header->totalSize > availableSize) ||
            (header->totalSize > NOR_FONT_MAX_SIZE)) {
        return false;
    }

    glyphDscSize = header->glyphCount * sizeof(NorFontGlyphDsc_t);
    gb2312MapSize = GB2312_MAP_SIZE * sizeof(uint16_t);
    if ((header->glyphDscOffset < sizeof(NorFontHeader_t)) ||
            (header->glyphDscOffset > header->totalSize) ||
            (glyphDscSize > header->totalSize - header->glyphDscOffset) ||
            (header->gb2312MapOffset > header->totalSize) ||
            (gb2312MapSize >
             header->totalSize - header->gb2312MapOffset) ||
            (header->glyphBitmapOffset > header->totalSize) ||
            (header->glyphBitmapSize >
             header->totalSize - header->glyphBitmapOffset)) {
        return false;
    }

    payloadSize = header->totalSize - sizeof(NorFontHeader_t);
    payloadCrc = crc32_ieee(0, (const uint8_t *)header +
                            sizeof(NorFontHeader_t), payloadSize);
    if (payloadCrc != header->payloadCrc) {
        return false;
    }
    return true;
}

static const NorFontGlyphDsc_t *NorFontFindGlyph(
    const NorFontContext_t *context, uint32_t codepoint, uint32_t *glyphIndex)
{
    uint32_t left = 0;
    uint32_t right = context->header->glyphCount;

    while (left < right) {
        uint32_t middle = left + ((right - left) / 2);
        uint32_t middleCodepoint = context->glyphs[middle].codepoint;

        if (middleCodepoint < codepoint) {
            left = middle + 1;
        } else {
            right = middle;
        }
    }

    if ((left >= context->header->glyphCount) ||
            (context->glyphs[left].codepoint != codepoint)) {
        return NULL;
    }

    *glyphIndex = left;
    return &context->glyphs[left];
}
