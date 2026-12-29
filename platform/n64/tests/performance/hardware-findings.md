# N64 fight frame times, December 6, 2026

The eight seeded fights ran on the original game (`01c649aa`, ROM `33963b75`), the build with direct copies of complete camera images (`1c862d87`, ROM `d0e14918`) and the build that also paints eligible large fighter glows concurrently (`5db81ab8`, ROM `a08f0eae`). Each diagnostic linked the corresponding game's production objects and tagged the simulation tick shown by the video interface. Each matchup stayed on the same physical N64. The original and camera builds ran in opposite orders across the matched groups, followed by the glow build.

## Revised playable on the same physical console

All eight matchups ran on the same physical N64 with the original (`33963b75`), previous parallel-glow (`a08f0eae`) and revised (`197301b5`, commit `13e014c7`) playables. The previous and revised games used identical diagnostic hooks. The original captured the same display-window counters with an earlier harness. Each build produced 435 hits. All eight matched the winner, final game state, sound events and PCM. Each set contained 398 full 60-refresh windows covering 399.16 judged seconds. The pooled FPS includes the remaining partial windows. The earlier results below also match builds within each hardware setup.

| Hardware metric | Original | Parallel glow | Revised |
|---|---:|---:|---:|
| Time below 50 displayed FPS | 36.10 s | 35.10 s | 28.08 s |
| Time below 45 displayed FPS | 23.07 s | 14.04 s | 8.02 s |
| Time below 40 displayed FPS | 6.02 s | 4.01 s | 2.01 s |
| Whole-fight displayed FPS, weighted by time | 55.62 | 56.00 | 56.26 |

| Arena | Slow windows, parallel glow → revised | Slowest full second, displayed FPS |
|---|---:|---:|
| Tiger Shrine | 11 → 8 | 40.88 → 41.88 |
| Lava Bridge | 4 → 4 | 44.87 → 44.87 |
| Altar | 5 → 4 | 39.88 → 42.88 |
| Castle Entrance | 2 → 1 | 44.87 → 47.86 |
| Coliseum | 6 → 7 | 38.89 → 37.89 |
| Mountain Temple | 5 → 2 | 39.88 → 48.86 |
| Chicago Rooftop | 2 → 2 | 43.87 → 43.87 |
| Canyon | 0 → 0 | 50.85 → 50.85 |

The worst revised Coliseum second covered simulation ticks 230–289 after Jago’s third hit. Its longest retained submission was tick 248 at 40.92 ms, with 21.59 ms in fighters and effects, 7.90 ms in the world pass, and 1.20 ms in the HUD. Eight effect actors were live. The earlier scoped replay traced this sequence to status trails, a contact flash and a separate static spark pass.

### What the display did during the dips

A separate hardware diagnostic linked the revised game and replayed Coliseum, Tiger Shrine and Chicago Rooftop in that order. It counted submissions and displayed buffers over the same 60-refresh intervals. All three fights matched their game state, winner, hit count, sound events and PCM. Across the 20 complete windows below 50 FPS, 280 refresh intervals showed the same simulation tick as the preceding refresh. In 275 of those intervals the VI held the same buffer. Only five switched to a newly rendered copy of the same tick. In the slowest Coliseum window the engine submitted 39 frames and displayed 39 new ticks, with 21 held refreshes and zero duplicate submissions. Chicago's slowest window likewise submitted and displayed 44 new ticks. Removing duplicate renders offers little headroom during these measured dips.

Ares replayed the same inputs. It found ten slow windows across the three bouts, compared with 20 on hardware. It also showed 39 distinct submissions and 21 held refreshes in the Coliseum impact window. These timing counts describe the instrumented runs.

The permanent diagnostic repeated those three fights and added Altar on the same console. Across 23 slow windows, 319 of 327 repeated refreshes held the same buffer. All eight same-tick swaps were on Tiger Shrine. The slowest Altar window showed 43 new ticks from 43 submissions, with zero duplicate submissions. All four bouts matched the preceding gameplay and audio signatures.

## Player recording

Five earlier SummerCart logs contained 47 Chief Thunder bouts. In the latest recording, Chicago Rooftop spent 27 of 77 judged seconds below 50 submissions/s, Castle Rooftop 12 of 60 and Canyon 11 of 109. This analysis excluded partial seconds, pause-length stalls and identifiable Ultra Combo and No Mercy sequences. The exact build and options were unavailable. These recordings guided scenario selection. The before-and-after comparisons below use replayable inputs.

## Complete fights

The fights delivered 435 hits per build. All eight matched final gameplay, winner, sound events and PCM on all three builds. Of 399.16 judged seconds, time spent in complete 60-refresh windows below 50 displayed ticks per second was **37.11 s on the original, 33.10 s with the camera changes and 35.10 s with the parallel glow**. Pooled displayed cadence was 55.50, 56.09 and 56.04 respectively, including partial final windows. Time below 45 displayed FPS was 24.07, 14.04 and 14.04 seconds. Time below 40 was 7.02, 4.01 and 7.02 seconds. The sample includes several previously slow matchups and the moves that the original AI chose through the round result. [Replay seeds and case order](whole-fight-sample.json)

| Arena | Complete windows below 50, original → camera → glow | Slowest complete window, displayed FPS, original → camera → glow |
|---|---:|---:|
| Tiger Shrine | 9 → 8 → 11 | 39.88 → 39.88 → 41.88 |
| Lava Bridge | 5 → 4 → 4 | 42.88 → 45.87 → 45.87 |
| Altar | 5 → 5 → 5 | 39.89 → 40.88 → 38.89 |
| Castle Entrance | 3 → 2 → 2 | 43.87 → 44.87 → 39.88 |
| Coliseum | 6 → 7 → 6 | 35.90 → 37.89 → 38.89 |
| Mountain Temple | 4 → 4 → 5 | 40.88 → 39.88 → 38.89 |
| Chicago Rooftop | 4 → 2 → 2 | 33.90 → 44.87 → 43.87 |
| Canyon | 1 → 1 → 0 | 48.86 → 48.86 → 50.85 |

Ares measured 39, 19 and 20 slow windows across those same fights. The physical consoles measured 37, 33 and 35. The display-rate threshold is strict. A window with 50 tick changes in 60 NTSC refresh intervals measures about 49.86 FPS. Two of the three additional Tiger Shrine slow windows on the glow build contained 50 changes. Measured rates and the exact number of displayed ticks give context to threshold crossings.

A repeat of the first four matchups on hardware reversed the build order (parallel glow first, then camera). The camera and glow builds respectively had 19 and 20 slow windows and displayed 55.72 and 55.56 ticks/s over those fights. The initial hardware comparison had 19 and 22 slow windows and displayed 55.65 and 55.47 ticks/s. The measured Mountain Shrine glow saving is specific to eligible frames. The later build displayed fewer distinct ticks in both hardware runs of these four fights. Separating the glow dispatcher from the rest of the linked game requires a same-executable control.

An earlier 32-fight physical sweep over 16 arenas measured framebuffer **submissions**. The time in near-complete one-second bins at or below 50 submissions/s fell from 88.03 to 63.00 seconds. A submission can repeat a game tick. This sweep used a different set of fights and an earlier playable (`83cb210f`).

## Three-hit grounded combo

Two scripted controllers started at full health. Jago's opener and auto-double connected at ticks 41, 49 and 65. Holding the same inputs at a wider spacing gave zero hits. Both ROMs reproduced exact contact markers, gameplay and sound on hardware. From ticks 41–96 the original and latest builds displayed 59.83 → 57.69 FPS on Castle Interior, 58.76 → 58.76 on Chicago Rooftop and 59.83 → 57.69 on Lava Bridge. The latest build had one submission over 20 ms in Castle and zero in the other two. Each Castle or Lava change amounts to one fewer displayed transition over one additional refresh in this short replay. [Input sequence and contact expectations](grounded-melee.json)

## Projectile collision

Two scripted controllers made Glacius and Thunder attack at the same distance on all 17 stages. Sixteen stages produced the same midair clash at tick 66 and 120 live sparks at tick 67. On those 16 stages the `04fc3ac7` playable improved over `33963b75` in every contact-to-aftermath window (ticks 66–112). Median stage cadence moved from 39.43 to 42.73 displayed FPS. Castle Rooftop, Chicago Rooftop and Desert Rooftop reached 50 in that window. The earliest 22 ticks were slower, with a median of 29.91 on the newer build. Sky Platform produced a fighter hit with those inputs. [Controller fixture and expected events](dueling-projectiles.json)

A hardware diagnostic kept simulation, sounds, projectile bodies and stage drawing active, then omitted each paint operation separately. The following rates cover the first 22 ticks of the clash. Both paint operations contributed to the slowdown. The playable draws both effects.

| Arena | Normal | Fighter glows omitted | Sparks omitted | Both omitted |
|---|---:|---:|---:|---:|
| Boxing Gym | 29.91 | 40.79 | 47.86 | 57.23 |
| Mountain Temple | 31.34 | 41.62 | 46.23 | 59.83 |
| Lava Bridge | 32.63 | 40.79 | 43.51 | 54.39 |

## Single Phoenix during normal fighting

Each replay starts two Chief Thunders at the arena's default spacing. One throws a Phoenix at tick 75 and the other stays grounded. The console reproduced the same hit, game state, sound events and PCM on the original ROM (`33963b75`) and the revised playable (`197301b5`). The rates below use video fields from contact through the next 20 simulation ticks.

| Arena | Spacing | Hit tick | Displayed FPS, original → revised | Longest submission during contact |
|---|---:|---:|---:|---:|
| Chicago Rooftop | 192 units | 99 | 47.86 → 53.84 | 24.73 → 23.25 ms |
| Canyon | 256 units | 116 | 56.98 → 56.84 | 23.09 → 22.99 ms |

The neutral Canyon replay did not reproduce the player's reported 38 FPS. The Chicago result covers all changes between these two builds. [Chicago inputs](thunder-phoenix-chicago-rooftop.json) · [Canyon inputs](thunder-phoenix-canyon.json)

## Changes isolated on hardware

- **Flat camera images.** Across the hardware runs, all 11 matched transitions in Tiger Shrine, Mountain Temple and Coliseum moved from above 20 ms to below it. One run measured 20.51–26.57 ms before and 14.01–18.39 ms after. The renderer copies an intact display-format image when the stage descriptor already contains one. The immediate parent and camera builds matched all 9,560 fixed-frame hashes. Six extra Boxing Gym controls averaged 55.97 → 55.67 displayed FPS, so these measurements establish a saving on eligible transitions.
- **Large native fighter glows.** The CPU and RSP can paint different rows of the same unscaled glow concurrently. The change uses the existing fighter-body overlay, covers both facings and checks geometry, buffer ownership and source bounds. Separate playable-derived builds reduced the Mountain Shrine tick-60 peak from 32.95 to 29.52 ms in one facing and from 32.95 to 29.48 ms in the other. A second hardware run reduced those peaks by 3.50 and 3.86 ms. In the first run, the full 47-tick window moved from 52.35 to 53.46 displayed FPS in the first facing and stayed at 52.35 in the other. Cold Sky used the scaled fallback and matched all 116 fixed-frame hashes. [Shockwave fixture](glacius-shockwave.json)
- **Cross-stage check of the parallel glow build.** The hardware run repeated the two-controller fixture on all 17 stages with the camera and glow releases. Across the 16 actual clashes, median displayed cadence from contact through tick 112 moved from 43.40 to 44.05 FPS, with three stages reaching 50 on both builds. Total submission time beyond 20 ms fell from 2,323.80 to 2,188.40 ms. Some stages used the fallback and short windows can move by one refresh. The per-frame measurements on Mountain Shrine isolate the glow saving.
- **Fractional scaling experiment.** At Canyon ticks 60–65, a separate CPU/RSP prototype increased displayed cadence from 49.86 to 59.83 on hardware. Across ticks 50–92 it moved from 55.65 to 55.72. The six matched submission times improved by a median of 1.55 ms. Lava Bridge used its existing renderer in every trial. The playable keeps the previous scaled path.

## Release checks

The parallel glow build matched its immediate parent in all 9,560 Ares frame hashes and all 31 gameplay signatures. The repository's older image reference reported 683 changed images across 15 cases. Those same differences were present before the parallel glow change. The binary comparison reported changes in the fighter, backend and RSP fighter-body objects.

The playable passed the 148 Ares performance cases across four executable layouts, game controls, arcade ladder and practice. Its ROM occupies 66,961,408 bytes, with 16,384 bytes available below the SummerCart menu. Ares measured 40,040 bytes of free heap at startup. Four Desert cases followed by four Altar cases exercised repeated stage loading. All four Altar cases allocated the 6,816-byte compact performance log and recorded 13–16 dips each.

## A displayed dip during normal fighting

The full-fight diagnostic now saves the simulation tick seen at each of the 60 refresh intervals in the worst complete window, including its starting boundary. On hardware, Jago versus Fulgore in Coliseum displayed 39 new ticks in 1.003 seconds after Jago's third hit. Tick 246 held for three refreshes and tick 248 for two. The longest retained submission inside that window was tick 248 at 40.92 ms. Its fighter and effects pass took 21.28 ms and its HUD took 1.39 ms. Eight effects were live and the projectile-slot counter was zero. This is one reason the controller stress tests also cover the aftermath of a hit.

Two of the slowest ordinary rounds point to a different cost. In the 38.89 FPS windows on Altar and Mountain Temple, the longest retained submissions took 37.79 and 39.70 ms. The world pass accounted for 18.30 and 15.07 ms respectively. Both sampled frames had zero active effect actors. A matched Ares replay showed the camera scrolling during the low-health Danger pulse. On Mountain Temple the median world draw took 1.22 ms at an unchanged camera position, 7.72 ms at a new fractional position and 9.97 ms when the coarse backdrop also changed.

Across the latest eight hardware bouts, nine of the 35 slow windows, spanning five arenas, included at least one moving Danger backdrop in the corresponding seeded Ares replay. The replay covered 1,784 submitted frames in those 35 windows, of which 191 used that path. This counts opportunities for a shared renderer change. Only timing the same fight with the change enabled measures its effect.

## Tinting a moving backdrop during Danger

Commit `6a4e01ac` applies the low-health tint while the RDP samples an eligible flat backdrop. It keeps the result for repeated camera positions. Admission depends on the texture, drawing commands, surface format and buffer ownership. All fighters can use it. The first playable with this change had ROM hash `7f20b475` (prefix).

On hardware, the stock and experimental paths ran in the same diagnostic executable. The simulation, sound events and PCM matched on each arm. These short comparisons count distinct game poses selected by the video interface over the indicated refresh intervals.

| Fight and focus | Displayed poses, before → cached tint | Matched moving submissions | Median submission saving |
|---|---:|---:|---:|
| Altar, Fulgore / Jago, ticks 2674–2690 | 11/18 → 14/18 | 9 | 4.25 ms |
| Mountain Temple, Spinal / Orchid, ticks 3000–3023 | 15/24 → 21/24 | 11 | 7.47 ms |

The integrated game and the preceding playable matched all 9,560 reference-frame hashes when compared to one another. Twelve additional matched camera and pulse positions included a cache hit, pulse changes and the return to an untinted frame. One newly painted Mountain Temple pixel differed by a single green level. One shaken Altar frame retained different pixels in the bottom row that both builds intentionally leave uncovered. Its painted rows and the following untinted frame matched.

Ares passed game controls, the three-launch arcade ladder and practice. The ROM occupies 66,961,408 bytes, with 16,384 bytes remaining below the SummerCart menu. Free boot heap was 38,248 bytes. All four Altar runs allocated the 6,816-byte player log and recorded 13–16 dips. Only the stage object differed in the binary comparison. The 8,192-byte padded performance ROM exhausted its heap while allocating the fourth fighter cache, so this build was withheld.

Compiling the resident character-selection code for size freed 5,888 bytes. The revised playable (`197301b5`) has 44,136 bytes free at boot and the same 66,961,408-byte cartridge size. The four fighter caches retain their full capacity. The revised game passed all 148 Ares timing cases, including the 8,192-byte padded layout that had failed. Controls, the three-launch arcade ladder and practice passed. The compact player log recorded 13–14 dips in each of four Altar cases. The revised game matched the pre-tint game in all 9,560 official frame hashes and all 31 final states. Against the older repository image reference, the frame check continues to report 683 differences across 15 fights. The revised game changed only the `menu_selection.o` object relative to the tint build.

## Fighter edges and Chicago Rooftop geometry

Two changes reduce work during normal fighting. Commit `40da9d46` uses preweighted edge colors for compatible fighter textures. Eligibility follows the texture dimensions and drawing path. Commit `a2daa37a` reuses validated static geometry in Chicago Rooftop’s direct renderer. It still checks live controls each draw and invalidates cached validation when loading a Practice checkpoint.

| Isolated physical test | Cost before → after | Displayed result |
|---|---:|---|
| Jago / Fulgore, Coliseum | Fighter edge preparation and paint, 1.31 → 0.96 ms per submission | Bout 54.69 → 54.85 FPS. Six slow seconds on both builds, worst 38.89 FPS. |
| Cinder / Fulgore, Tiger Shrine | Fighter edge preparation and paint, 1.27 → 0.95 ms per submission | Bout 54.04 → 54.38 FPS. Eleven → nine slow seconds, worst 41.88 FPS. Peak submission 41.35 → 45.01 ms. |
| Orchid / Combo, Chicago Rooftop | Geometry validation, 0.659 → 0.015 ms per call | Worst full second 44.87 → 46.86 FPS in both comparisons. Two slow seconds per bout throughout. |

The Chicago experiment ran four complete fights in original, optimized, optimized, original order. The fighter test used the same seed on both builds for each bout. All pairs matched the final game state and audio output. Fighter-edge arithmetic matched across 2,459,296 inputs, and 48 comparisons of clipped and mirrored fighter draws matched the reference pictures. The combined playable matched its immediate playable predecessor on all 9,560 fixed-frame hashes and all 31 final states.

Hardware instruction samples helped identify both costs. The [fight explorer](../../hardware.md#scripted-diagnostics) now accepts a case and tick range for release-matched CPU sampling. Capture a slow and an ordinary window for the same seeded fight. Display windows and instruction samples are captured on separate replays.

### Eight matched fights on hardware

The combined game (`7f32464a`, source `a2daa37a`) replayed [eight seeded Versus fights](whole-fight-sample.json) with 435 hits. Each fight used the same console across builds. The installed and combined builds ran in opposite orders across the matched groups. All eight matched gameplay and final PCM with zero audio gaps.

| Distinct game ticks displayed on hardware | Original (`33963b75`) | Previously installed (`197301b5`) | Combined (`7f32464a`) |
|---|---:|---:|---:|
| Average across all eight fights | 55.50 FPS | 56.17 FPS | 56.56 FPS |
| Time below 50 FPS | 37.11 s | 28.08 s | 25.07 s |
| Time below 45 FPS | 24.07 s | 8.02 s | 5.01 s |
| Time below 40 FPS | 7.02 s | 2.01 s | 1.00 s |
| Worst complete second | 33.90 FPS | 38.89 FPS | 39.88 FPS |

The thresholds use 398 complete 60-refresh windows totaling 399.16 seconds. Coliseum had the lowest combined-build second. From the installed build to the combined build, slow windows fell from seven to five in Coliseum, nine to eight in Tiger Shrine, and two to one in Mountain Temple. Canyon went from zero to one, reaching 49.85 FPS. Chicago had two slow seconds on each build, with its worst improving from 43.87 to 45.87 FPS. Ares gave 17.05 → 12.04 seconds below 50 for these same two builds and fights.

On hardware, Chief Thunder's single Chicago Phoenix hit at tick 99 improved from 53.84 to 56.98 displayed FPS in the following 20 ticks. The longest submission in that window fell from 23.25 to 18.57 ms. A grounded three-hit Jago combo on the combined game displayed 57.69 FPS in Castle Interior, 58.76 in Chicago and 57.69 on Lava Bridge. A wider Castle control missed as expected. The same inputs produced those three rates on an earlier build in a separate hardware setup. Castle and Lava each had one submission above 20 ms during the combo. [Phoenix inputs](thunder-phoenix-chicago-rooftop.json) · [Grounded combo inputs](grounded-melee.json)

The playable passed Ares controls, the arcade ladder, practice and 148 performance cases across four link layouts. Its 66,961,408-byte ROM includes both announcers and fits below the SummerCart menu with 16,384 bytes free. Ares measured 43,088 bytes of free heap at boot. The historical frame check reported 683 differing hashes across 15 cases, all present in the preceding playable. The binary comparison found the expected changes to seven objects between the old game and the two rendering commits.

### RSP slot pressure after the Eyedol arena transition

The frontend uses the shared framebuffer color converter to present transition images. Arena shutdown and the handoff from the frontend to a match both release it. The RSP overlay is named `rsp_frame_color_convert`. The same overlay also supplies the Castle Rooftop lightning blend.

A matched Chief Thunder / Eyedol diagnostic rendered 120 simulation ticks in arena 14 and 240 in arena 20, then repeated the sequence. It used the ordinary match handoff and selected the layered panorama path from the crash. In the control it retained the transition converter. In the treatment it let the handoff release it. Six temporary one-slot registrations recreated pressure at panorama admission in both arms. These counts cover nonempty panorama copies during arena 20.

| Platform | Converter retained, RSP / CPU copies | Converter released, RSP / CPU copies |
|---|---:|---:|
| Ares | 0 / 60 | 83 / 0 |
| Physical N64 | 0 / 73 | 95 / 0 |

Both platforms and arms matched the final gameplay and PCM hashes in each arena, with zero audio gaps. The test measures which processor performed the copy. It does not supply an FPS estimate because it adds registration work to create slot pressure. The CPU fallback also remains available for frames where every slot is legitimately occupied.

A separate arcade diagnostic entered Chief Thunder’s final ladder bout using the debug Eyedol shortcut. It selected arena 20, exercised the layered panorama and gave Thunder a life advantage with an expired match clock. The arcade result, boss movie and character ending followed the normal session code. At the start of the character ending, the console had admitted all 2,542 panorama copies to the RSP. Ares admitted all 2,191. The production ROM passed controls, ladder entry, practice and size checks. The four-layout Ares performance sweep completed all 148 cases. Castle Interior’s dropped-combo case exceeded its historical peak-time tolerance (58.88 ms, reference 52.94 ms, allowed increase 5.00 ms).
