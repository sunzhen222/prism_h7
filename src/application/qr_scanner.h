#ifndef QR_SCANNER_H
#define QR_SCANNER_H

#include <stdbool.h>
#include <stdint.h>

#define QR_SCANNER_IMAGE_WIDTH  256
#define QR_SCANNER_IMAGE_HEIGHT 256
#define QR_SCANNER_IMAGE_X      32
#define QR_SCANNER_IMAGE_Y      112

void QrScannerInit(void);
void QrScannerStart(void);
void QrScannerStop(void);
void QrScannerResume(void);
bool QrScannerSubmitFrame(const uint16_t *frame, uint32_t width, uint32_t height);
void QrScannerProcess(void);

#endif
