#pragma once
#include <stddef.h>
#include <stdint.h>
#define JOYBUS_BLOCK_SIZE 64
#define JOYBUS_IDENTIFIER_CART_EEPROM_16KBIT 0xc0
#define JOYBUS_IDENTIFY_STATUS_EEPROM_BUSY 0x80
#define TICKS_PER_SECOND 1000
#define TICKS_TO_MS(ticks) (ticks)
#define debugf(...) ((void)0)
uint64_t get_ticks(void);
void joybus_exec(const void *, void *);
void joybus_exec_cmd(int, size_t, size_t, const void *, void *);
