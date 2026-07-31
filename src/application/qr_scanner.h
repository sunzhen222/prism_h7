#ifndef QR_SCANNER_H
#define QR_SCANNER_H

#include <stdbool.h>
#include <stdint.h>

#define QR_SCANNER_IMAGE_WIDTH   320
#define QR_SCANNER_IMAGE_HEIGHT  320
#define QR_SCANNER_IMAGE_X       0
#define QR_SCANNER_IMAGE_Y       80
#define QR_SCANNER_GUIDE_MARGIN  16

void QrScannerInit(void);
void QrScannerStart(void);
void QrScannerStop(void);
void QrScannerResume(void);
bool QrScannerSubmitFrame(const uint16_t *frame, uint32_t width, uint32_t height);
void QrScannerProcess(void);

#endif
