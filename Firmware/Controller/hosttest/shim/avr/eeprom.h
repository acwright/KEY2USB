#include <stdint.h>
extern uint8_t shim_eeprom[16];
extern int shim_eeprom_writes;
static inline uint8_t eeprom_read_byte(const uint8_t *a) { return shim_eeprom[(uintptr_t)a]; }
static inline void eeprom_update_byte(uint8_t *a, uint8_t v)
{ if (shim_eeprom[(uintptr_t)a] != v) { shim_eeprom[(uintptr_t)a] = v; shim_eeprom_writes++; } }
