/* Host twin (P06): qrcodegen.c is network-lobby only. */
#include <stdbool.h>
#include <stdint.h>

bool qrcodegen_getModule(const uint8_t qrcode[], int x, int y) { (void)qrcode; (void)x; (void)y; return false; }

