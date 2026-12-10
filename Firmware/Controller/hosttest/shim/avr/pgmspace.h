#ifndef SHIM_PGMSPACE_H
#define SHIM_PGMSPACE_H
#include <stdint.h>
#define PROGMEM
#define pgm_read_byte(a) (*(const uint8_t *)(a))
#endif
