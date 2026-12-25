#pragma once
#include "app_options.h"
#include "runtime/records.h"
/* A missing file is an empty cabinet. Invalid files return false without mutation. */
bool ki_records_load(KiRecords *, KiAppPath path);
bool ki_records_save(const KiRecords *, KiAppPath path);
KiAppPath ki_records_default_path(void);
