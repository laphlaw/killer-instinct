#pragma once
#include "ki2_stage.h"
#include "core/render/layered_projection.h"

enum { KI2_SCENERY_PARTICLES = 200, KI2_SCENERY_PARTICLE_BYTES = 28 };

/* Explicit source-format bytes retain every narrow field, including the unused
 * bytes which the original first-free allocator clears. No host struct layout. */
typedef struct {
    uint8_t value[KI2_SCENERY_PARTICLES][KI2_SCENERY_PARTICLE_BYTES];
} Ki2SceneryParticles;

typedef struct {
    Ki2StageAsset generic;
    /* Original palette origins are at32; fades read preceding colors. */
    uint16_t additive[19][64];
} Ki2SceneryParticleAsset;

int ki2_scenery_particle_asset_open(Ki2SceneryParticleAsset *, const uint8_t *, size_t);
typedef uint32_t (*Ki2SceneryRandom)(void *);
/* Original Castle type34/08984 emitter. Random words are explicit inputs:
 * original094e8 includes the hardware CP0 Count register. */
int ki2_scenery_castle_emit(Ki2SceneryParticles *, const int32_t position[3], Ki2SceneryRandom,
                            void *);
/* Original08230/130f4, Stonehenge subtype0 trail, descriptor88012b54. */
int ki2_scenery_stone_trail(Ki2SceneryParticles *, const int32_t position[3], Ki2SceneryRandom,
                            void *);
/* Original08c5c/08c98/08cac/08e78 updates. Types12/13 retain position
 * while advancing lifetime and their stored animation increment. floor is original0f828's height
 * for type7; types10/11/14/15 do not collide with that floor. Type11 retains its original
 * stored-velocity terminal branch. Unsupported types return0. */
int ki2_scenery_particle_step(uint8_t particle[28], int32_t floor);
void ki2_scenery_particle_project(const uint8_t particle[28], const KiLayeredCamera *,
                                  int32_t point[3]);
/* Pure original03b00/03b80/03bd4/03c70 drawing for Jungle types12/13,
 * Castle types15/7 and Stonehenge type14. Jungle uses the main stage art root. The generic
 * particle group is the immutable original88090140 target, supplied separately
 * from the main stage bundle. Additive palettes retain source BGR555. */
int ki2_scenery_particle_draw(uint16_t pixels[76800], const uint8_t particle[28],
                              const int32_t point[3], const Ki2StageAsset *,
                              const Ki2SceneryParticleAsset *, unsigned stage_flags);

/* Original07bcc/130f4, Jungle sequence84 contact shedding. */
int ki2_scenery_hanging_emit(Ki2SceneryParticles *, const int32_t position[3], int horizontal,
                             Ki2SceneryRandom, void *);
/* Original03ae8/03af4: stage groups10/11, original opaque actor palette. */
int ki2_scenery_stage_particle_draw(uint16_t *, const uint8_t *, const int32_t *,
                                    const Ki2StageAsset *, const uint16_t palette[128]);

/* Original02d58: one Jungle ground-particle emission attempt. Caller invokes
 * twice after final screen rain, retaining the E9E9 byte accumulator. */
int ki2_scenery_jungle_ground(Ki2SceneryParticles *, uint8_t *counter, unsigned intensity,
                              int32_t camera_x, Ki2SceneryRandom, void *);
