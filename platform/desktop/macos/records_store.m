#include "platform/desktop/shared/records_store.h"
#include "platform/desktop/shared/controls.h"
#include <math.h>
#include <string.h>

static NSString *records_path(NSString *relative) {
    NSURL *root = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                       inDomains:NSUserDomainMask]
                      .firstObject;
    return [[root URLByAppendingPathComponent:relative] path];
}

NSString *ki_records_default_path(void) {
    return records_path(@"Killer Instinct/records.json");
}

static bool integer(id value, unsigned limit, unsigned *out) {
    if (![value isKindOfClass:NSNumber.class] ||
        CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()) {
        return false;
    }
    double n = [value doubleValue];
    if (!isfinite(n) || n < 0 || n > limit || n != floor(n)) {
        return false;
    }
    *out = (unsigned)n;
    return true;
}

static bool decode_initials(NSString *initials, char out[4]) {
    if (![initials isKindOfClass:NSString.class] || initials.length != 3) {
        return false;
    }
    const char *text = initials.UTF8String;
    if (!text || strlen(text) != 3) {
        return false;
    }
    memcpy(out, text, 4);
    return ki_record_initials_valid(out);
}

static bool decode(id value, KiRecord *entry) {
    return [value isKindOfClass:NSDictionary.class] &&
           decode_initials(value[@"initials"], entry->initials) &&
           integer(value[@"score"], UINT32_MAX, &entry->score) &&
           integer(value[@"amount"], UINT32_MAX, &entry->amount) &&
           integer(value[@"hits"], 255, &entry->hits) &&
           integer(value[@"character"], KI_RECORD_CHARACTERS - 1, &entry->character);
}

static NSDictionary *encode(const KiRecord *entry) {
    return @{
        @"initials" : @(entry->initials),
        @"score" : @(entry->score),
        @"amount" : @(entry->amount),
        @"hits" : @(entry->hits),
        @"character" : @(entry->character)
    };
}

bool ki_records_load(KiRecords *records, NSString *path) {
    if (![NSFileManager.defaultManager fileExistsAtPath:path] &&
        [path isEqualToString:ki_records_default_path()]) {
        // Read scores from earlier installs until a save writes the new path.
        path = records_path(@"KIPrototype/records.json");
    }
    if (![NSFileManager.defaultManager fileExistsAtPath:path]) {
        return true;
    }
    NSData *data = [NSData dataWithContentsOfFile:path];
    if (!data || data.length > 65536) {
        return false;
    }
    id doc = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
    unsigned version;
    if (![doc isKindOfClass:NSDictionary.class] || ![doc[@"format"] isEqual:@"KIRecords"] ||
        !integer(doc[@"version"], 3, &version) || version == 0) {
        return false;
    }
    NSArray *scores = doc[@"scores"], *combos = doc[@"combos"];
    if (![scores isKindOfClass:NSArray.class] || scores.count > KI_RECORD_SCORE_ROWS ||
        ![combos isKindOfClass:NSArray.class] || combos.count != KI_RECORD_CHARACTERS) {
        return false;
    }
    unsigned clears = 0;
    if (version >= 2 && !integer(doc[@"arcadeClears"], KI_RECORD_ARCADE_CLEAR_MASK, &clears)) {
        return false;
    }
    KiRecords candidate = {.arcade_clears = clears};
    for (unsigned i = 0; i < scores.count; ++i) {
        KiRecord *row = &candidate.scores[i];
        if (!decode(scores[i], row) || !row->score ||
            (i && !ki_records_at_least(candidate.scores[i - 1].score, row->score))) {
            return false;
        }
    }
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        NSArray *rows = combos[c];
        if (![rows isKindOfClass:NSArray.class] || rows.count > KI_RECORD_COMBO_ROWS) {
            return false;
        }
        for (unsigned i = 0; i < rows.count; ++i) {
            KiRecord *row = &candidate.combos[c][i];
            if (!decode(rows[i], row) || row->character != c || row->hits < 3) {
                return false;
            }
            if (i) {
                const KiRecord *prior = row - 1;
                if (row->hits > prior->hits || (row->hits == prior->hits &&
                                                !ki_records_at_least(prior->amount, row->amount))) {
                    return false;
                }
            }
        }
    }
    if (version == 3) {
        NSArray *speed = doc[@"speed"];
        if (![speed isKindOfClass:NSArray.class] || speed.count > KI_RECORD_SPEED_ROWS) {
            return false;
        }
        for (unsigned i = 0; i < speed.count; ++i) {
            id value = speed[i];
            unsigned time;
            if (![value isKindOfClass:NSDictionary.class] ||
                !decode_initials(value[@"initials"], candidate.speed[i].initials) ||
                !integer(value[@"centiseconds"], UINT16_MAX, &time) || !time) {
                return false;
            }
            candidate.speed[i].centiseconds = time;
        }
        if (!ki_records_speed_valid(candidate.speed)) {
            return false;
        }
    }
    *records = candidate;
    return true;
}

bool ki_records_save(const KiRecords *records, NSString *path) {
    if (!path.length) {
        return false;
    }
    NSMutableArray *scores = [NSMutableArray array], *combos = [NSMutableArray array];
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS && records->scores[i].score; ++i) {
        [scores addObject:encode(&records->scores[i])];
    }
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        NSMutableArray *rows = [NSMutableArray array];
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS && records->combos[c][i].hits; ++i) {
            [rows addObject:encode(&records->combos[c][i])];
        }
        [combos addObject:rows];
    }
    NSMutableDictionary *doc =
        [@{@"format" : @"KIRecords",
           @"version" : @1,
           @"scores" : scores,
           @"combos" : combos} mutableCopy];
    if (records->arcade_clears || records->speed[0].centiseconds) {
        doc[@"version"] = @2;
        doc[@"arcadeClears"] = @(records->arcade_clears);
    }
    if (records->speed[0].centiseconds) {
        NSMutableArray *speed = [NSMutableArray array];
        for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS && records->speed[i].centiseconds; ++i) {
            const KiSpeedRecord *row = &records->speed[i];
            [speed addObject:@{
                @"initials" : @(row->initials),
                @"centiseconds" : @(row->centiseconds)
            }];
        }
        doc[@"version"] = @3;
        doc[@"speed"] = speed;
    }
    NSData *data = [NSJSONSerialization dataWithJSONObject:doc
                                                   options:NSJSONWritingPrettyPrinted
                                                     error:NULL];
    NSString *directory = path.stringByDeletingLastPathComponent;
    if (!directory.length) {
        directory = @".";
    }
    if (!data || ![NSFileManager.defaultManager createDirectoryAtPath:directory
                                          withIntermediateDirectories:YES
                                                           attributes:nil
                                                                error:NULL]) {
        return false;
    }
    return [data writeToFile:path options:NSDataWritingAtomic error:NULL];
}

static NSString *controls_path(void) {
    return records_path(@"Killer Instinct/controls.txt");
}

bool ki_desktop_host_read_controls(char *text, size_t capacity, size_t *size) {
    NSData *data = [NSData dataWithContentsOfFile:controls_path()];
    if (!data || data.length > capacity) {
        return false;
    }
    memcpy(text, data.bytes, data.length);
    *size = data.length;
    return true;
}

bool ki_desktop_host_write_controls(const char *text, size_t size) {
    NSString *path = controls_path();
    if (![NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent
                                 withIntermediateDirectories:YES
                                                  attributes:nil
                                                       error:NULL]) {
        return false;
    }
    return [[NSData dataWithBytes:text length:size] writeToFile:path
                                                        options:NSDataWritingAtomic
                                                          error:NULL];
}
