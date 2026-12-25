#import "platform/desktop/macos/presentation_settings.h"
#include <assert.h>

int main(int argc, const char **argv) {
    @autoreleasepool {
        assert(argc == 2);
        NSString *source = @(argv[1]);
        NSError *error = nil;
        KiPresentationSettings *settings =
            [[KiPresentationSettings alloc] initWithDirectory:source error:&error];
        assert(settings && !error && [settings.preset isEqual:@"original"]);
        NSDictionary *original = settings.selections;
        // The preset is a shortcut: changing one row keeps the others and shows custom.
        assert([settings selectViewport:@"flat-16:9-poc" error:NULL]);
        assert([settings.preset isEqual:@"custom"] &&
               [settings.selections[@"music"] isEqual:@"original"]);
        assert([settings selectViewport:@"original-4:3" error:NULL]);
        assert([settings.preset isEqual:@"original"] && [settings.selections isEqual:original]);
        assert([settings selectPreset:@"remastered" error:NULL]);
        NSDictionary *canonical = settings.selections;
        assert([settings selectPreset:@"remix" error:NULL]);
        assert([settings.preset isEqual:@"remastered"] && [settings.selections isEqual:canonical]);
        assert([settings selectPreset:@"enhanced" error:NULL]);
        assert([settings.preset isEqual:@"remastered"] && [settings.selections isEqual:canonical]);
        assert([settings.selections[@"viewport"] isEqual:@"flat-16:9-poc"]);
        NSDictionary *music = settings.musicTracks;
        assert([settings.selections[@"voices"] isEqual:@"ki-enhanced"]);
        assert(settings.voicePacks[@"ki-enhanced"][@"voice.announcer.combo-breaker"]);
        assert([settings.voicePacks[@"ki-enhanced"][@"voice.announcer.crazy"][@"variants"] count] ==
               5);
        assert([settings.voicePacks[@"ki-enhanced"][@"voice.announcer.ultra"][@"variants"] count] ==
               1);
        assert([settings.selections[@"graphics"] isEqual:@"ki-enhanced"]);
        assert(settings.graphicsPacks[@"ki-enhanced"][@"combo.godlike"]);
        assert([settings selectGraphics:@"original" error:NULL]);
        assert([settings.selections[@"voices"] isEqual:@"ki-enhanced"]);
        assert([settings selectGraphics:@"ki-enhanced" error:NULL]);
        assert(![settings selectGraphics:@"missing" error:NULL]);
        assert([settings selectVoices:@"original" error:NULL]);
        assert([settings selectMusic:@"original" error:NULL]);
        assert([settings.selections[@"voices"] isEqual:@"original"]);
        assert([settings selectVoices:@"ki-enhanced" error:NULL]);
        assert([settings.selections[@"music"] isEqual:@"original"]);
        assert(![settings selectVoices:@"missing" error:NULL]);
        assert([settings selectPreset:@"enhanced" error:NULL] &&
               [settings.musicTracks isEqual:music]);
        assert([settings selectViewport:@"glacius-16:9-poc" error:NULL]);
        assert([settings.selections[@"viewport"] isEqual:@"flat-16:9-poc"] &&
               [settings.musicTracks isEqual:music]);
        assert(![settings selectViewport:@"invalid" error:NULL]);
        assert([settings.selections[@"viewport"] isEqual:@"flat-16:9-poc"]);
        assert([settings selectViewport:@"original-4:3" error:NULL]);
        assert([settings selectPreset:@"enhanced" error:NULL]);
        assert([settings.selections[@"viewport"] isEqual:@"flat-16:9-poc"]);
        assert([settings selectPreset:@"original" error:NULL]);
        assert([settings.selections[@"viewport"] isEqual:@"original-4:3"]);
        assert(original.count == 8 && [original[@"stages"] isEqual:@"ki1"] &&
               [original[@"gameplay"] isEqual:@"original"]);
        assert([settings selectPreset:@"remastered" error:&error]);
        assert([settings.preset isEqual:@"remastered"]);
        NSMutableDictionary *enhancedOriginalAudio = [original mutableCopy];
        enhancedOriginalAudio[@"viewport"] = @"flat-16:9-poc";
        enhancedOriginalAudio[@"voices"] = @"ki-enhanced";
        enhancedOriginalAudio[@"graphics"] = @"ki-enhanced";
        enhancedOriginalAudio[@"stages"] = @"random";
        enhancedOriginalAudio[@"gameplay"] = @"enhanced";
        if (settings.availableSelectionMusic) {
            assert(settings.selectionMusic);
            assert([settings selectMusic:@"original" error:NULL]);
            assert(!settings.selectionMusic && [settings.selections isEqual:enhancedOriginalAudio]);
            assert([settings.preset isEqual:@"custom"]);
            assert([settings selectMusic:settings.availableSelectionMusic[@"pack"] error:NULL]);
            assert(settings.selectionMusic);
            assert([settings selectMusic:@"original" error:NULL]);
        }
        assert([settings.selections isEqual:enhancedOriginalAudio]);
        assert(![settings selectPreset:@"missing" error:&error] && error);
        assert(![settings selectPreset:@"custom" error:NULL]);
        assert([settings.preset isEqual:@"custom"] &&
               [settings.selections isEqual:enhancedOriginalAudio]);
        assert([settings selectPreset:@"original" error:NULL]);
        assert([settings.preset isEqual:@"original"]);
        assert(![settings selectMusic:@"missing" error:NULL]);
        if (settings.availableSelectionMusic) {
            // Remastered music under Original changes only the music row.
            assert([settings selectMusic:settings.availableSelectionMusic[@"pack"] error:NULL]);
            assert([settings.preset isEqual:@"custom"] && settings.selectionMusic);
            NSMutableDictionary *originalMusic = [settings.selections mutableCopy];
            originalMusic[@"music"] = @"original";
            assert([originalMusic isEqual:original]);
            assert([settings selectMusic:@"original" error:NULL]);
            assert([settings.preset isEqual:@"original"]);
        }
        // Only Original and Remastered remain; KI2 is a stage set, not a preset.
        assert(![settings selectPreset:@"ki2" error:NULL] && [settings.preset isEqual:@"original"]);
        assert(settings.musicPacks.count <= 1 && !settings.musicPacks[@"ki2"]);
        assert([settings.selections[@"stages"] isEqual:@"ki1"]);
        assert([settings selectStages:@"ki2" error:NULL] && [settings.preset isEqual:@"custom"]);
        assert([settings selectStages:@"random" error:NULL] && [settings.preset isEqual:@"custom"]);
        assert([settings selectStages:@"ki1" error:NULL] &&
               [settings.selections isEqual:original] && [settings.preset isEqual:@"original"]);
        assert([settings selectGameplay:@"enhanced" error:NULL] &&
               [settings.preset isEqual:@"custom"] &&
               [settings.selections[@"music"] isEqual:@"original"]);
        assert(![settings selectGameplay:@"on" error:NULL] &&
               [settings.selections[@"gameplay"] isEqual:@"enhanced"]);
        assert([settings selectGameplay:@"original" error:NULL] &&
               [settings.preset isEqual:@"original"]);
        assert([settings selectPreset:@"remastered" error:NULL] &&
               [settings.selections[@"stages"] isEqual:@"random"]);
        NSDictionary *remasteredSelections = settings.selections;
        assert([settings selectStages:@"ki2" error:NULL] &&
               [settings.selections[@"stages"] isEqual:@"ki2"]);
        assert(![settings selectStages:@"ki3" error:NULL] &&
               [settings.selections[@"stages"] isEqual:@"ki2"]);
        assert([settings selectStages:@"ki1" error:NULL]);
        NSMutableDictionary *remasteredKi1 = [remasteredSelections mutableCopy];
        remasteredKi1[@"stages"] = @"ki1";
        assert([settings.selections isEqual:remasteredKi1] && [settings.preset isEqual:@"custom"]);
        assert([settings selectStages:@"random" error:NULL] &&
               [settings.preset isEqual:@"remastered"]);
        assert([settings selectPreset:@"remastered" error:NULL] &&
               [settings.selections isEqual:remasteredSelections]);

        NSString *temporary =
            [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        assert([NSFileManager.defaultManager createDirectoryAtPath:temporary
                                       withIntermediateDirectories:YES
                                                        attributes:nil
                                                             error:NULL]);
        NSString *originalPath = [source stringByAppendingPathComponent:@"original.json"];
        NSString *remasteredPath = [source stringByAppendingPathComponent:@"remastered.json"];
        NSData *originalData = [NSData dataWithContentsOfFile:originalPath];
        NSData *remasteredData = [NSData dataWithContentsOfFile:remasteredPath];
        assert([originalData writeToFile:[temporary stringByAppendingPathComponent:@"original.json"]
                              atomically:YES]);
        NSArray *changes = @[
            @{@"schema_version" : @2},
            @{@"schema_version" : @YES},
            @{@"id" : @"wrong"},
            @{@"unknown" : @1},
            @{@"selections" : @{@"music" : @"soundtrack-a"}},
        ];
        for (NSDictionary *change in changes) {
            NSMutableDictionary *data = [[NSJSONSerialization JSONObjectWithData:remasteredData
                                                                         options:0
                                                                           error:NULL] mutableCopy];
            [data addEntriesFromDictionary:change];
            NSData *bytes = [NSJSONSerialization dataWithJSONObject:data options:0 error:NULL];
            assert([bytes writeToFile:[temporary stringByAppendingPathComponent:@"remastered.json"]
                           atomically:YES]);
            error = nil;
            assert(![[KiPresentationSettings alloc] initWithDirectory:temporary error:&error] &&
                   error);
        }
        // A future category choice must reject, even if every other category is valid.
        for (NSString *category in @[
                 @"music", @"sfx", @"voices", @"graphics", @"fmvs", @"viewport", @"stages",
                 @"gameplay"
             ]) {
            NSMutableDictionary *data =
                [[NSJSONSerialization JSONObjectWithData:remasteredData
                                                 options:NSJSONReadingMutableContainers
                                                   error:NULL] mutableCopy];
            data[@"selections"][category] = @"replacement";
            NSData *bytes = [NSJSONSerialization dataWithJSONObject:data options:0 error:NULL];
            assert([bytes writeToFile:[temporary stringByAppendingPathComponent:@"remastered.json"]
                           atomically:YES]);
            error = nil;
            assert(![[KiPresentationSettings alloc] initWithDirectory:temporary error:&error] &&
                   error);
        }
        assert([NSFileManager.defaultManager removeItemAtPath:temporary error:NULL]);
        error = nil;
        assert(![[KiPresentationSettings alloc] initWithDirectory:temporary error:&error] && error);
        puts("Native presentation model: Original/Remastered shortcut presets, custom rows, "
             "KI1/KI2/random stage sets, original/enhanced gameplay, independent music packs, "
             "transactional invalid choices passed");
        return 0;
    }
}
