#pragma once
#import <Cocoa/Cocoa.h>

/* Host-only choices: never enter KiGame, combat hashes, RNG or session mode.
 * The native loader supports independent, validated music packs; other
 * voice packs are independent. Media identity is verified before audio starts. */
@interface KiPresentationSettings : NSObject
/* original or remastered while every row matches that preset, else custom. */
@property(readonly, copy) NSString *preset;
@property(readonly, copy) NSDictionary<NSString *, NSString *> *selections;
@property(readonly, copy) NSDictionary *availableSelectionMusic;
@property(readonly, copy) NSDictionary *selectionMusic;
@property(readonly, copy) NSDictionary<NSString *, NSDictionary *> *availableMusicTracks;
@property(readonly, copy) NSDictionary<NSString *, NSDictionary *> *musicTracks;
@property(readonly, copy) NSDictionary<NSString *, NSDictionary *> *musicPacks;
@property(readonly, copy) NSDictionary<NSString *, NSDictionary *> *voicePacks;
@property(readonly, copy) NSDictionary<NSString *, NSDictionary *> *graphicsPacks;
- (BOOL)selectGraphics:(NSString *)pack error:(NSError **)error;
- (BOOL)selectVoices:(NSString *)pack error:(NSError **)error;
- (instancetype)initWithDirectory:(NSString *)directory error:(NSError **)error;
- (BOOL)selectPreset:(NSString *)preset error:(NSError **)error;
- (BOOL)selectMusic:(NSString *)pack error:(NSError **)error;
- (BOOL)selectViewport:(NSString *)viewport error:(NSError **)error;
/* ki1: the arcade's own stages; ki2 or random draw from each opponent's
 * Enhanced stage pool (KI2 stages only, or all of it). */
- (BOOL)selectStages:(NSString *)stages error:(NSError **)error;
/* enhanced: Endurance between bouts and the enhanced attract music. */
- (BOOL)selectGameplay:(NSString *)gameplay error:(NSError **)error;
- (KiPresentationSettings *)draft;
- (void)applyDraft:(KiPresentationSettings *)draft;
@end
