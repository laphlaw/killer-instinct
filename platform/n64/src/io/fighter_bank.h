#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int handle;
    uint32_t raw_bytes, file_bytes, data_offset;
    uint32_t raw_prefix, prefix_address, packed_address;
    bool mixed_pages;
} KiN64FighterBank;

bool ki_n64_fighter_bank_workspace(bool needed);
bool ki_n64_fighter_bank_open(KiN64FighterBank *bank, const char *path, uint32_t bytes);
bool ki_n64_fighter_bank_read(const KiN64FighterBank *bank, uint32_t offset, void *target,
                              unsigned bytes);
