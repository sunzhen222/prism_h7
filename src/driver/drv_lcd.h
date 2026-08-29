#ifndef DRV_LCD_H
#define DRV_LCD_H

#include <stdbool.h>
#include <stdint.h>

#define LCD_DISPLAY_WIDTH  320U
#define LCD_DISPLAY_HEIGHT 480U

typedef void (*LcdDrawCompleteCallback_t)(void *argument);

void LcdInit(void);
void LcdOpen(void);
void LcdClose(bool powerOff);
bool LcdIsOpen(void);
void SetLcdBackLight(uint32_t brightness);
void LcdReset(void);

/*
 * Coordinates are inclusive. The pixel map must contain RGB565 uint16_t
 * values for the complete rectangle, in row-major order.
 */
void LcdDraw(uint16_t startX, uint16_t startY, uint16_t endX, uint16_t endY,
             const void *map);

/*
 * Starts an asynchronous MDMA transfer to the LCD data register. The map must
 * remain valid until completeCallback is called from the MDMA interrupt.
 */
bool LcdDrawDma(uint16_t startX, uint16_t startY, uint16_t endX,
                uint16_t endY, const void *map,
                LcdDrawCompleteCallback_t completeCallback, void *argument);
bool LcdDrawExternalDma(uint16_t startX, uint16_t startY, uint16_t endX, uint16_t endY, const void *map, LcdDrawCompleteCallback_t completeCallback, void *argument);
bool LcdAcquireExternalOwner(void);
void LcdReleaseExternalOwner(void);
bool LcdIsExternalOwned(void);
bool LcdWaitDma(uint32_t timeout);
bool LcdAbortExternalDma(void);

/* Changes byte swapping only while the LCD MDMA channel is idle. */
bool LcdSetDmaByteSwap(bool enable);
void LcdDmaIrqHandler(void);

/* The low 16 bits of color contain an RGB565 value. */
void LcdClear(uint16_t color);

#endif
