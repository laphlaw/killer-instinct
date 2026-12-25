/* Same KIRecords JSON schema as macOS, bounded parser and atomic writes. */
#include "platform/desktop/shared/records_store.h"
#include "platform/desktop/shared/controls.h"
#include "host.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>

const char *ki_records_default_path(void) {
    return ki_sdl_data_path("records.json");
}

typedef struct {
    const char *p, *end;
} Json;

static void ws(Json *j) {
    while (j->p < j->end && isspace((unsigned char)*j->p)) {
        ++j->p;
    }
}

static bool token(Json *j, char c) {
    ws(j);
    if (j->p == j->end || *j->p != c) {
        return false;
    }
    ++j->p;
    return true;
}

static bool string(Json *j, char *out, size_t cap) {
    if (!token(j, '"')) {
        return false;
    }
    size_t n = 0;
    while (j->p < j->end && *j->p != '"') {
        unsigned c = (unsigned char)*j->p++;
        if (c < 32 || c == '\\' || n + 1 >= cap) {
            return false;
        }
        out[n++] = c;
    }
    if (!token(j, '"')) {
        return false;
    }
    out[n] = 0;
    return true;
}

static bool number(Json *j, unsigned *out) {
    ws(j);
    if (j->p == j->end || !isdigit((unsigned char)*j->p)) {
        return false;
    }
    uint64_t n = 0;
    bool zero = *j->p == '0';
    unsigned digits = 0;
    while (j->p < j->end && isdigit((unsigned char)*j->p)) {
        n = n * 10 + (*j->p++ - '0');
        if (n > UINT32_MAX || (++digits > 1 && zero)) {
            return false;
        }
    }
    *out = n;
    return true;
}

static bool record(Json *j, KiRecord *r, bool speed) {
    if (!token(j, '{')) {
        return false;
    }
    unsigned seen = 0;
    for (;;) {
        char key[32];
        if (!string(j, key, sizeof key) || !token(j, ':')) {
            return false;
        }
        unsigned bit = 0;
        if (!strcmp(key, "initials")) {
            bit = 1;
            if (!string(j, r->initials, sizeof r->initials) ||
                !ki_record_initials_valid(r->initials)) {
                return false;
            }
        } else if (!strcmp(key, "score")) {
            bit = 2;
            if (!number(j, &r->score)) {
                return false;
            }
        } else if (!strcmp(key, "amount")) {
            bit = 4;
            if (!number(j, &r->amount)) {
                return false;
            }
        } else if (!strcmp(key, "hits")) {
            bit = 8;
            if (!number(j, &r->hits) || r->hits > 255) {
                return false;
            }
        } else if (!strcmp(key, "character")) {
            bit = 16;
            if (!number(j, &r->character) || r->character >= KI_RECORD_CHARACTERS) {
                return false;
            }
        } else if (!strcmp(key, "centiseconds")) {
            unsigned time;
            bit = 32;
            if (!number(j, &time) || !time || time > UINT16_MAX) {
                return false;
            }
            r->centiseconds = time;
        } else {
            return false;
        }
        if (seen & bit) {
            return false;
        }
        seen |= bit;
        if (token(j, '}')) {
            break;
        }
        if (!token(j, ',')) {
            return false;
        }
    }
    return seen == (speed ? 33u : 31u);
}

static bool rows(Json *j, KiRecord *r, unsigned max, int character) {
    if (!token(j, '[')) {
        return false;
    }
    if (token(j, ']')) {
        return true;
    }
    for (unsigned i = 0; i < max; ++i) {
        if (!record(j, r + i, false)) {
            return false;
        }
        if (character < 0) {
            if (!r[i].score || (i && !ki_records_at_least(r[i - 1].score, r[i].score))) {
                return false;
            }
        } else if (r[i].character != (unsigned)character || r[i].hits < 3 ||
                   (i && (r[i].hits > r[i - 1].hits ||
                          (r[i].hits == r[i - 1].hits &&
                           !ki_records_at_least(r[i - 1].amount, r[i].amount))))) {
            return false;
        }
        if (token(j, ']')) {
            return true;
        }
        if (!token(j, ',')) {
            return false;
        }
    }
    return false;
}

static bool speed_rows(Json *j, KiSpeedRecord *rows) {
    if (!token(j, '[')) {
        return false;
    }
    if (token(j, ']')) {
        return true;
    }
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        KiRecord entry = {0};
        if (!record(j, &entry, true)) {
            return false;
        }
        rows[i].centiseconds = entry.centiseconds;
        memcpy(rows[i].initials, entry.initials, sizeof rows[i].initials);
        if (token(j, ']')) {
            return ki_records_speed_valid(rows);
        }
        if (!token(j, ',')) {
            return false;
        }
    }
    return false;
}

bool ki_records_load(KiRecords *records, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return errno == ENOENT;
    }
    char buf[65537];
    size_t n = fread(buf, 1, sizeof buf, f);
    bool ok = !ferror(f) && n <= 65536;
    fclose(f);
    if (!ok) {
        return false;
    }
    Json j = {buf, buf + n};
    KiRecords candidate = {0};
    unsigned seen = 0, version = 0;
    if (!token(&j, '{')) {
        return false;
    }
    for (;;) {
        char key[32];
        if (!string(&j, key, sizeof key) || !token(&j, ':')) {
            return false;
        }
        unsigned bit;
        if (!strcmp(key, "format")) {
            char format[32];
            bit = 1;
            if (!string(&j, format, sizeof format) || strcmp(format, "KIRecords")) {
                return false;
            }
        } else if (!strcmp(key, "version")) {
            bit = 2;
            if (!number(&j, &version) || version < 1 || version > 3) {
                return false;
            }
        } else if (!strcmp(key, "arcadeClears")) {
            unsigned clears;
            bit = 16;
            if (!number(&j, &clears) || clears > KI_RECORD_ARCADE_CLEAR_MASK) {
                return false;
            }
            candidate.arcade_clears = clears;
        } else if (!strcmp(key, "scores")) {
            bit = 4;
            if (!rows(&j, candidate.scores, KI_RECORD_SCORE_ROWS, -1)) {
                return false;
            }
        } else if (!strcmp(key, "combos")) {
            bit = 8;
            if (!token(&j, '[')) {
                return false;
            }
            for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
                if (c && !token(&j, ',')) {
                    return false;
                }
                if (!rows(&j, candidate.combos[c], KI_RECORD_COMBO_ROWS, c)) {
                    return false;
                }
            }
            if (!token(&j, ']')) {
                return false;
            }
        } else if (!strcmp(key, "speed")) {
            bit = 32;
            if (!speed_rows(&j, candidate.speed)) {
                return false;
            }
        } else {
            return false;
        }
        if (seen & bit) {
            return false;
        }
        seen |= bit;
        if (token(&j, '}')) {
            break;
        }
        if (!token(&j, ',')) {
            return false;
        }
    }
    ws(&j);
    if (seen != (version == 3 ? 63u : version == 2 ? 31u : 15u) || j.p != j.end) {
        return false;
    }
    *records = candidate;
    return true;
}

static void write_record(FILE *f, const KiRecord *r) {
    fprintf(f, "{\"initials\":\"%.3s\",\"score\":%u,\"amount\":%u,\"hits\":%u,\"character\":%u}",
            r->initials, r->score, r->amount, r->hits, r->character);
}

static bool write_records(FILE *f, const void *data) {
    const KiRecords *r = data;
    unsigned version = r->speed[0].centiseconds ? 3u : r->arcade_clears ? 2u : 1u;
    fprintf(f, "{\"format\":\"KIRecords\",\"version\":%u,", version);
    if (version >= 2) {
        fprintf(f, "\"arcadeClears\":%u,", (unsigned)r->arcade_clears);
    }
    fprintf(f, "\"scores\":[");
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS && r->scores[i].score; ++i) {
        if (i) {
            fputc(',', f);
        }
        write_record(f, &r->scores[i]);
    }
    fprintf(f, "],\"combos\":[");
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        if (c) {
            fputc(',', f);
        }
        fputc('[', f);
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS && r->combos[c][i].hits; ++i) {
            if (i) {
                fputc(',', f);
            }
            write_record(f, &r->combos[c][i]);
        }
        fputc(']', f);
    }
    fputc(']', f);
    if (version == 3) {
        fprintf(f, ",\"speed\":[");
        for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS && r->speed[i].centiseconds; ++i) {
            const KiSpeedRecord *row = &r->speed[i];
            fprintf(f, "%s{\"initials\":\"%.3s\",\"centiseconds\":%u}", i ? "," : "", row->initials,
                    (unsigned)row->centiseconds);
        }
        fputc(']', f);
    }
    fprintf(f, "}\n");
    return !ferror(f);
}

bool ki_records_save(const KiRecords *r, const char *path) {
    return path && *path && ki_sdl_write_stream(path, write_records, r);
}

bool ki_desktop_host_read_controls(char *text, size_t capacity, size_t *size) {
    return ki_sdl_read(ki_sdl_data_path("controls.txt"), text, capacity, size);
}

bool ki_desktop_host_write_controls(const char *text, size_t size) {
    return ki_sdl_write(ki_sdl_data_path("controls.txt"), text, size);
}
