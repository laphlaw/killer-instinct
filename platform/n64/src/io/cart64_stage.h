#pragma once

#include <stdbool.h>
#include <stdio.h>

bool ki_n64_cart64_stage_load(FILE *file, unsigned length, void *buffer, unsigned capacity,
                              int *bytes);
