/* Read access to the arcade AI data compiled into the game: strategy
 * scripts, lookup tables and command permission bytes. */

#ifndef KI_CPU_AI_DATA_H
#define KI_CPU_AI_DATA_H

#include <stdbool.h>
#include <stdint.h>

/* Reads one byte of the arcade's read-only AI data at its arcade address:
 * strategy scripts, auxiliary tables, and the command permission bytes it
 * shares with combat. Same shape as KiCpuAiVmReadByte; context is ignored.
 * Addresses outside the compiled banks, and a NULL value, return false.
 * The banks are generated at build time; nothing is read at run time. */
bool ki_cpu_ai_data_read_byte(void *context, uint32_t address, uint8_t *value);

/* 177DC script 3, length and yaw increment. */
const int32_t *ki_cpu_ai_rooftop_sweep(void);

/* E848 stage 1 and 14 initialization rows. Columns are type, world X, Z, Y, painter position and
 * fixed-scale flag. */
const int32_t (*ki_cpu_ai_castle_actors(void))[6];
const int32_t (*ki_cpu_ai_flat_actors(unsigned stage))[6];

#endif
