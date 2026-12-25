#pragma once
#include <stdbool.h>
#include <stdint.h>
uint32_t io_read(uint32_t address);
void io_write(uint32_t address, uint32_t value);
