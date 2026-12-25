#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
void mock_assert(const char *format, ...);
#define assertf(condition, ...) ((condition) ? (void)0 : mock_assert(__VA_ARGS__))
bool debug_init_sdfs(const char *, int);
void debugf(const char *, ...);
void *asset_load(const char *, int *);
int dfs_open(const char *);
int dfs_seek(unsigned, int, int);
int dfs_size(unsigned);
int dfs_read(void *, int, int, unsigned);
int dfs_close(unsigned);
