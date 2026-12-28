# Content packs

The Enhanced preset can play music and announcer calls that are not in the
arcade game. They come in packs under [content/packs](../content/packs).
The repository holds each pack's settings (`pack.json`), a list of the
recordings it is made from (`sources.json`) and, for some album tracks, a
description of how they sound (`fingerprints.json`), but no recordings. You supply the
recordings and the setup command makes the packs from them.

| Pack | Plays | Made from |
| --- | --- | --- |
| `voices/ki-enhanced` | Enhanced combo calls and Combo Breaker, desktop; Ultra Combo and Combo Breaker on the N64 | Announcer voice files from Killer Instinct (2013), plus a Super Combo call made for this port and committed in the repository |
| `music/ki-enhanced` | Enhanced character select, credits, humiliation and stage music | Recordings cut from the albums *Killer Instinct: The Complete Soundtrack*, *Killer Instinct - Remastered, Remixed, Rare*, *Killer Instinct: Season One Soundtrack + Original Arcade Soundtrack* and *Killer Instinct Gold - Killer Cuts* |
| `graphics/ki-enhanced` | Enhanced "Crazy" and "Godlike" combo labels | The arcade game; the setup command always makes it |
| `stages/ki2` | KI2 stages | The Killer Instinct 2 arcade game, version 1.4. The setup command makes it when you give `--ki2-rom-dir`; see below |

Find the files listed below yourself. This project does not provide them or say
where to get them.

## Make the packs

Put the files in these folders of your checkout. Git ignores them.

| Folder | Put here |
| --- | --- |
| `sources/ki2013/` | The Killer Instinct (2013) voice and sound-effect files |
| `sources/soundtrack/` | The music recordings |

N64-only setup searches `sources/ki2013/` for the two announcer calls and skips
the soundtrack. Desktop setup searches both folders. Any subfolders, file
names and `.zip` files work. Docker mounts `sources/` read-only and runs
the same setup as a native build. Setup first checks each file by SHA-256.

- **Announcer calls** also match when a WAV, FLAC or AIFF file up to 8 MiB
  produces exactly the expected samples after conversion to mono 31,250 Hz
  PCM. Different tags or headers are fine. A changed sample or an extra
  frame prevents a match.

- **Whole album tracks marked *any rip*** in the lists below are recognized by
  how they sound. Any copy of the track works: MP3, AAC, FLAC, Opus or WAV, at
  any sample rate or volume, bought or ripped from the CD. Setup finds where
  the music starts in your copy, cuts the parts the game plays there, and
  brings them to the loudness of the reference. This needs the Python packages
  the setup command installs.
- **Cuts made for this port**, marked *any rip of the cut, or the album track
  holding it*, are also recognized by sound: in any copy of the cut, or
  anywhere in the longer album track it was cut from, which setup cuts it out
  of.
- **Every other file** is recognized by its SHA-256, so only a byte-identical
  copy works.

Then run the setup command as usual:

```sh
python3 tools/assets/setup.py --rom-dir /path/to/kinst
```

To use other folders, add
`--ki2013-dir DIR` or `--soundtrack-dir DIR`. The soundtrack folder can be your
whole music library: setup searches every subfolder and ignores what it does
not need. To make only the packs, run
`python3 tools/assets/build_packs.py`, or give it folders with `--source DIR`.
`build_packs.py --list` prints the files each pack needs.

For each pack the command says how many of its files it found, and names the
ones it did not. The music pack is made from the recordings that are found:
the game plays the original music wherever a missing one would play, and a
recording found later is added the next time setup runs. Any other pack is made
only when all of its files are found, because the game refuses it with files
missing. Without a pack, the game plays the original sound for everything that
pack replaces. Files already made are left alone.

Each file is converted with FFmpeg to the mono 31,250 Hz WAV the game plays.
A file recognized by its SHA-256 is then checked against the sample hash in
`sources.json`. The reference files were made with FFmpeg 8.0. Another version
that decodes to the same samples is accepted; one that does not is refused. A
part cut from a track recognized by sound is checked by its length and
loudness instead, and refused if either is off, as with a different master or
edit of the track.

The N64 needs only the calls you want. Setup handles Ultra Combo
(`ANN_ComboUltra_1.wav`) and Combo Breaker (`ANN_ComboBreaker.wav`)
independently, even when the desktop pack is incomplete. It copies each
available file to `assets/generated/audio/` as `ultra-combo.wav` or
`combo-breaker.wav`. The N64 plays the arcade call for either missing file.

## Credits music

For the desktop **Enhanced** pack, put both of these recordings from
[Killer Instinct: The Complete Soundtrack (2017)](https://store.steampowered.com/app/720530/Killer_Instinct_The_Complete_Soundtrack/)
in `sources/soundtrack/`. You can keep the album's filenames and subfolders
or use a ZIP. The numbers below follow the Steam listing.

| Track | Recording | What setup uses |
| --- | --- | --- |
| 47 | The Extreme | The ending from 1:54 onward (about 37 seconds) |
| 34 | The Way U Move | The full original recording (about 3:58). Skip the SeamlessR remix. |

Run desktop setup as usual, or run `python3 tools/assets/build_packs.py`
from the repository root to build just the packs. Setup recognizes the
recordings by sound and joins the two parts in the order above, keeping
the quiet ending of the first part. It writes `audio/credits.wav` in the
pack and leaves your recordings untouched.

If you already have the combined `credits.mp3`, you can use it alone.
Setup prefers a matching combined edit when both options are available.
If setup finds neither the edit nor both recordings, the game keeps using
arcade music for the credits. Already installed tracks stay in place.

## Add your own tracks

To add tracks of your own to a pack, write a `pack.local.json` beside its
`pack.json`. It has the same `tracks` object, with `schema_version` 1 and
nothing else. Its tracks are added to the pack, replacing any for the same cue.
Put the WAV files it names in the pack folder too. Git ignores both, so they
stay on your machine. Local tracks also play when none of the pack's own files
are installed; everything else then plays the original music:

```json
{
  "schema_version": 1,
  "tracks": {
    "music.stage.stage8.slot0": {
      "file": "audio/my-stage-main.wav",
      "loop": {"start_frame": 0, "end_frame": 2788572},
      "gain_db": -15.5
    }
  }
}
```

The files must be mono or stereo 16-bit WAV, as the other pack files are. A
mistake in the file, or a WAV it names that is missing, stops the build.

A stage cue names a stage from `content/music-cues.json`: one of its
`stage_quartets`, or one of its `ki2_stages`, such as
`music.stage.ki2-3.slot0` for the Frozen Crash Site. A KI2 stage without a
track for a slot plays the KI2 music. `music.humiliation` replaces the music
that plays while a defeated fighter dances after a humiliation.

## The files

**From** names the product: KI (2013) Classic or New announcer voice files, or
the album. For music, **Track** is the album track the recording was cut from.
A file marked *any rip* is the whole album track, recognized by sound: setup
cuts the parts it needs at the positions in `sources.json`.

A file marked *any rip of the cut, or the album track holding it* is a cut made
for this port. Setup recognizes a copy of the cut, or finds the cut inside the
longer album track. **Makes** names the files the pack plays.

To let a pack recognize another album track by sound, run
`build/asset-python/bin/python3 tools/assets/audio_match.py fingerprint TRACK`
and add what it prints to the pack's `fingerprints.json`, under the track's
SHA-256. For a cut from a longer track, add `--within`.

### `voices/ki-enhanced`

51 files for desktop. The N64 can use either of its two calls independently.

| File | From | Track | SHA-256 | Makes |
| --- | --- | --- | --- | --- |
| `ANN_TripleCombo_CS_03.wav` | KI (2013), Classic announcer |  | `2aa273acac5f222bd553de0af96add0b4605f71f03637c96f89ee0675e85ebb7` | `combo-03-triplecombo-cs-03.wav` |
| `ANN_TripleCombo_MW_01.wav` | KI (2013), New announcer |  | `11ca7cac70d01ff3fdfccfa02e2f9bc8988aa2cfe8c2a739d1154eddd829f57c` | `combo-03-triplecombo-mw-01.wav` |
| `ANN_TripleCombo_MW_02.wav` | KI (2013), New announcer |  | `62093e1b5fc547ecec94988bc278cac0973449663b910b0cc8a943397fe1e3c5` | `combo-03-triplecombo-mw-02.wav` |
| `ANN_TripleCombo_MW_03.wav` | KI (2013), New announcer |  | `3d0d1e307f2878182dbfd026080c11ca70b42c7674698ff02b80ea00678942fa` | `combo-03-triplecombo-mw-03.wav` |
| `super-combo.mp3` | made for this port, committed in `content/audio/announcer/` |  | `4ec72fe3d09aff73f3c5bfa33ac4939fbff8307273703b06051086a9e1176b75` | `combo-04-supercombo.wav` |
| `ANN_HyperCombo_MW_01.wav` | KI (2013), New announcer |  | `b7339f50c4cad1d5e50ab9653bae07ddf0946771488aadc773b279ccf4bbe054` | `combo-05-hypercombo-mw-01.wav` |
| `ANN_HyperCombo_MW_02.wav` | KI (2013), New announcer |  | `b9bce91a87ca39a63bc81c3fa3a493b406e5a233f6763c19eebf382d0f9ab3a4` | `combo-05-hypercombo-mw-02.wav` |
| `ANN_HyperCombo_MW_03.wav` | KI (2013), New announcer |  | `bb4e5e848cafb3339db99e70afc5b4bd8623ee8063cd58ec5f07661836032567` | `combo-05-hypercombo-mw-03.wav` |
| `ANN_BrutalCombo_CS_01.wav` | KI (2013), Classic announcer |  | `6d44eb518d4b863f56c0bda0e705a0f6171462b1edfb381cb370e6b3fe679e23` | `combo-06-brutalcombo-cs-01.wav` |
| `ANN_BrutalCombo_CS_02.wav` | KI (2013), Classic announcer |  | `9dacd07b01a79a504ac1e224f438a0e842cff5da5afd7f1431152715e7d9f0fc` | `combo-06-brutalcombo-cs-02.wav` |
| `ANN_BrutalCombo_CS_03.wav` | KI (2013), Classic announcer |  | `ad5b7a8537e4632bd1de4be9b4cd4fa7d43e4339c1e9519c0f3821c8b6e6a42d` | `combo-06-brutalcombo-cs-03.wav` |
| `ANN_BrutalCombo_MW_01.wav` | KI (2013), New announcer |  | `6e008d0cfe7ffda7cf83c8cd646c3423fe6a20641b1f4a284c8dfbac58d5d52c` | `combo-06-brutalcombo-mw-01.wav` |
| `ANN_BrutalCombo_MW_02.wav` | KI (2013), New announcer |  | `a0fd3c023f3a6bc47ebb1fc5a6b739aebcdada876727e395425fee26c1eace11` | `combo-06-brutalcombo-mw-02.wav` |
| `ANN_BrutalCombo_MW_03.wav` | KI (2013), New announcer |  | `575cfa1b2c241a94193e3da7e2b5945d9ba28a053b17b21cdbf66f363e37ad45` | `combo-06-brutalcombo-mw-03.wav` |
| `ANN_MasterCombo_CS_01.wav` | KI (2013), Classic announcer |  | `0ea24496144fc13f7bf66bcff608b47e83b5ba212cdd7ee8f0e3dee489c8669c` | `combo-07-mastercombo-cs-01.wav` |
| `ANN_MasterCombo_CS_02.wav` | KI (2013), Classic announcer |  | `d86d91868b15bbb41f055a442cc861d75aa23d971228cefa829dde899c0bc996` | `combo-07-mastercombo-cs-02.wav` |
| `ANN_MasterCombo_CS_03.wav` | KI (2013), Classic announcer |  | `018f02db4dac5432ae1f9f6f3ff7c1954991bd353d1c448f8eac6ab99ca57753` | `combo-07-mastercombo-cs-03.wav` |
| `ANN_AwesomeCombo_CS_01.wav` | KI (2013), Classic announcer |  | `1ba520dbdf1557fccb3aa1238830675b3acdb5740e7cc86508e8dc717abb1b59` | `combo-08-awesomecombo-cs-01.wav` |
| `ANN_AwesomeCombo_CS_02.wav` | KI (2013), Classic announcer |  | `323c528038b71ccdd7e4246258849590819d365e22e696952c6a8ed9e32e163d` | `combo-08-awesomecombo-cs-02.wav` |
| `ANN_AwesomeCombo_CS_04.wav` | KI (2013), Classic announcer |  | `0eee12712a9902599cc09a9404d40119eb20b42044574aa0b8a2bc6218171b70` | `combo-08-awesomecombo-cs-04.wav` |
| `ANN_AwesomeCombo_MW_02.wav` | KI (2013), New announcer |  | `8c677e24cb3b3936133d508c1a876e3465f9e9d9f2d95776817d42062b8f64e9` | `combo-08-awesomecombo-mw-02.wav` |
| `ANN_AwesomeCombo_MW_03.wav` | KI (2013), New announcer |  | `d74cd5049e9c1c0a36498ed3115b81de9c599a74f7ac339e0a6a1b05f6d93296` | `combo-08-awesomecombo-mw-03.wav` |
| `ANN_BlasterCombo_CS_01.wav` | KI (2013), Classic announcer |  | `82533479c33f47c931f677124c9c781da388b3228f86fcd773cc766e26f81b24` | `combo-09-blastercombo-cs-01.wav` |
| `ANN_BlasterCombo_CS_02.wav` | KI (2013), Classic announcer |  | `34cab07dbc47581b053e4cb8265591289e71b49af2f2586c347bef52dcbfe634` | `combo-09-blastercombo-cs-02.wav` |
| `ANN_BlasterCombo_CS_03.wav` | KI (2013), Classic announcer |  | `1dcde7d18a4a8432ca19680acf462594396d298839687d93d7c9ac65a829fe19` | `combo-09-blastercombo-cs-03.wav` |
| `ANN_BlasterCombo_MW_01.wav` | KI (2013), New announcer |  | `dfff9e6edb443515b889a583335a8039b1be5b12eb758ccfe00064b13967224f` | `combo-09-blastercombo-mw-01.wav` |
| `ANN_BlasterCombo_MW_02.wav` | KI (2013), New announcer |  | `c1a523b7f04f8c34599fc16a8c4a41cb6dc4d890ca1b132cf04a98aef581d2d0` | `combo-09-blastercombo-mw-02.wav` |
| `ANN_BlasterCombo_MW_03.wav` | KI (2013), New announcer |  | `2e99926b36c9671e404d21810f0517052da3c3102c89a15a3efb2f86a64a842b` | `combo-09-blastercombo-mw-03.wav` |
| `ANN_MonsterCombo_CS_02.wav` | KI (2013), Classic announcer |  | `a93a7d376cdb9d6c54eb4759ac55867bab57c85c8165920b8b0bb62c42de422e` | `combo-10-monstercombo-cs-02.wav` |
| `ANN_MonsterCombo_CS_03.wav` | KI (2013), Classic announcer |  | `73a762cf03e466ccde7b3d4588dce69a239e155be1c69be8e6233dde0e33a083` | `combo-10-monstercombo-cs-03.wav` |
| `ANN_MonsterCombo_MW_01.wav` | KI (2013), New announcer |  | `9830550b31645268c2d2cb32072707b4d78c4f9970b9d7b8769b2c31b4b1028a` | `combo-10-monstercombo-mw-01.wav` |
| `ANN_MonsterCombo_MW_02.wav` | KI (2013), New announcer |  | `f06e0b2dcc379400afa2a3c09994fe18c4df0807feb787e827a17923ea9a32ad` | `combo-10-monstercombo-mw-02.wav` |
| `ANN_MonsterCombo_MW_03.wav` | KI (2013), New announcer |  | `ac80a207b88019873e1e1f56b8d28a1a369439e6589f91b4b4d76b9fad942e1b` | `combo-10-monstercombo-mw-03.wav` |
| `ANN_KingCombo_CS_01.wav` | KI (2013), Classic announcer |  | `37176353241f9500065dcd3b63db6e0084a907dc0f057f2770f9c96519fe1c38` | `combo-11-kingcombo-cs-01.wav` |
| `ANN_KingCombo_CS_02.wav` | KI (2013), Classic announcer |  | `57f60425529321e72e8f100d3eccd0b3eba7e120e7d10fab7d9b7689e5f5d309` | `combo-11-kingcombo-cs-02.wav` |
| `ANN_KingCombo_CS_03.wav` | KI (2013), Classic announcer |  | `4055a5a94f08fa63acc4807f7991b57e13d6485a13e7ecf6cce3f097277d6334` | `combo-11-kingcombo-cs-03.wav` |
| `ANN_KingCombo_MW_01.wav` | KI (2013), New announcer |  | `45bfc7639075e62b5fe646e1e0fb0359d14000836e82b3093022a48de4fae2b7` | `combo-11-kingcombo-mw-01.wav` |
| `ANN_KingCombo_MW_02.wav` | KI (2013), New announcer |  | `b15514f1576803bc6c27bdcd93e8a35c52571a9a77718800711e49e885cec524` | `combo-11-kingcombo-mw-02.wav` |
| `ANN_KingCombo_MW_03.wav` | KI (2013), New announcer |  | `a9678aa3adf4054ddacfb36e92d34dd07c1e01cc30fc0ee353cdd47eac22113b` | `combo-11-kingcombo-mw-03.wav` |
| `ANN_KillerCombo_MW_01.wav` | KI (2013), New announcer |  | `df1dda500a364e74bdd4b489a521b2745b4c0242130864db9ae065de6f698d71` | `combo-12-17-killercombo-mw-01.wav` |
| `ANN_KillerCombo_MW_03.wav` | KI (2013), New announcer |  | `d17d782899f848c4c1da38dd0e82524ac5dce0b0a125a9664e13349962b54e50` | `combo-12-17-killercombo-mw-03.wav` |
| `ANN_ComboInsane_1.wav` | KI (2013), New announcer |  | `2615f34434e91b5d943f7864671306c3c14b0ac34c0be7613e1ccba7bbaface8` | `combo-18-29-comboinsane-1.wav` |
| `ANN_ComboInsane_3.wav` | KI (2013), New announcer |  | `268d0eee863f65a6254db67ff71766f23653c9085251ac3886608e9b8a8fe634` | `combo-18-29-comboinsane-3.wav` |
| `ANN_InsaneCombo_MW_03.wav` | KI (2013), New announcer |  | `01a3e3b94d23a47a76063989cbe93696608a8b1c643e221006dcf52cd7ba16b1` | `combo-18-29-insanecombo-mw-03.wav` |
| `ANN_CrazyCombo_MW_02.wav` | KI (2013), New announcer |  | `f3e4530ef92a9b94512f9f4f4b6dc87c00710a19a4fb9e9ddf12bf3840e005e4` | `combo-18-crazycombo-mw-02.wav` |
| `ANN_CrazyCombo_MW_03.wav` | KI (2013), New announcer |  | `7e7c1c51beacde033d3e041bdda8289ce3a3658366bbbbf5b55082856df6bd31` | `combo-18-crazycombo-mw-03.wav` |
| `ANN_GodlikeCombo_MW_01.wav` | KI (2013), New announcer |  | `665a57d54dd9f26d79fd2d8e9481e1a7834a878c1f67196b89d49fd85f516188` | `combo-30-godlikecombo-mw-01.wav` |
| `ANN_GodlikeCombo_MW_02.wav` | KI (2013), New announcer |  | `9bff3250e2c9cf7225b9daeec4045f333b72f9f15d78fe27baa51eff1578f2dd` | `combo-30-godlikecombo-mw-02.wav` |
| `ANN_ComboBreaker.wav` | KI (2013), New announcer |  | `b66d848561bb9ba069535fadff363c7c053428fb61fc28c8abc8cfa744b0bbb6` | `combo-breaker.wav` |
| `ANN_Ultimate_MW_04.wav` | KI (2013), New announcer |  | `90868f99a54f2b51a17b4930512407a3677a904b0f8cbc3188f133daeec7de01` | `combo-finisher-ultimate-mw-04.wav` |
| `ANN_ComboUltra_1.wav` | KI (2013), New announcer |  | `bd5a0895d51926594b0c13c1371070cccfa4c1d9f633607e424167a38d4bc1ae` | `combo-finisher-ultracombo-mw.wav` |

### `music/ki-enhanced`

28 files. Enhanced plays the original music wherever one is missing.

| File | From | Track | SHA-256 | Makes |
| --- | --- | --- | --- | --- |
| `01 Jago - Game Version.mp3` | *Remastered, Remixed, Rare* | Jago - Game Version | any rip | `temple-danger.wav`, `temple-end.wav`, `temple-main.wav` |
| `02 Fulgore - Game Version.mp3` | *Remastered, Remixed, Rare* | Fulgore - Game Version | any rip | `fulgore-danger.wav`, `fulgore-end.wav`, `fulgore-main.wav` |
| `03 Thunder - Game Version.mp3` | *Remastered, Remixed, Rare* | Thunder - Game Version | any rip | `thunder-danger.wav`, `thunder-end.wav`, `thunder-main.wav` |
| `04 Glacius - Game Version.mp3` | *Remastered, Remixed, Rare* | Glacius - Game Version | any rip | `glacius-danger.wav`, `glacius-end.wav`, `glacius-main.wav` |
| `03 Maya (Game Version).mp3` | *Killer Instinct Gold - Killer Cuts* | Maya (Game Version) | any rip | `ki2-maya-danger.wav`, `ki2-maya-end.wav`, `ki2-maya-main.wav` |
| `05 Sabrewulf.mp3` | *Killer Instinct Gold - Killer Cuts* | Sabrewulf | any rip | `ki2-sabrewulf-danger.wav`, `ki2-sabrewulf-end.wav`, `ki2-sabrewulf-main.wav` |
| `06 Jago (Game Version).mp3` | *Killer Instinct Gold - Killer Cuts* | Jago (Game Version) | any rip | `ki2-jago-danger.wav`, `ki2-jago-end.wav`, `ki2-jago-main.wav` |
| `08 Combo.mp3` | *Killer Instinct Gold - Killer Cuts* | Combo | any rip | `ki2-combo-danger.wav`, `ki2-combo-end.wav`, `ki2-combo-main.wav` |
| `09 Tusk.mp3` | *Killer Instinct Gold - Killer Cuts* | Tusk | any rip | `ki2-tusk-danger.wav`, `ki2-tusk-end.wav`, `ki2-tusk-main.wav` |
| `10 Kim Wu.mp3` | *Killer Instinct Gold - Killer Cuts* | Kim Wu | any rip | `ki2-kimwu-danger.wav`, `ki2-kimwu-end.wav`, `ki2-kimwu-main.wav` |
| `11 Orchid.mp3` | *Killer Instinct Gold - Killer Cuts* | Orchid | any rip | `ki2-orchid-danger.wav`, `ki2-orchid-end.wav`, `ki2-orchid-main.wav` |
| `12 Glacius.mp3` | *Killer Instinct Gold - Killer Cuts* | Glacius | any rip | `ki2-glacius-danger.wav`, `ki2-glacius-end.wav`, `ki2-glacius-main.wav` |
| `13 Fulgore.mp3` | *Killer Instinct Gold - Killer Cuts* | Fulgore | any rip | `ki2-fulgore-danger.wav`, `ki2-fulgore-end.wav`, `ki2-fulgore-main.wav` |
| `14 Spinal.mp3` | *Killer Instinct Gold - Killer Cuts* | Spinal | any rip | `ki2-spinal-danger.wav`, `ki2-spinal-end.wav`, `ki2-spinal-main.wav` |
| `15 Gargos.mp3` | *Killer Instinct Gold - Killer Cuts* | Gargos | any rip | `ki2-gargos-danger.wav`, `ki2-gargos-end.wav`, `ki2-gargos-main.wav` |
| `20 Yo Check This Out! (Original Arcade Soundtrack).mp3` | *Season One Soundtrack + Original Arcade Soundtrack* | Yo Check This Out! (Original Arcade Soundtrack) | any rip | `combo-danger.wav`, `combo-end.wav`, `combo-main.wav` |
| `21 Freeze (Original Arcade Soundtrack).mp3` | *Season One Soundtrack + Original Arcade Soundtrack* | Freeze (Original Arcade Soundtrack) | any rip | `orchid-danger.wav`, `orchid-end.wav`, `orchid-main.wav` |
| `22 Trailblazer (Original Arcade Soundtrack).mp3` | *Season One Soundtrack + Original Arcade Soundtrack* | Trailblazer (Original Arcade Soundtrack) | any rip | `cinder-danger.wav`, `cinder-end.wav`, `cinder-main.wav` |
| `23 Tooth & Claw (Original Arcade Soundtrack).mp3` | *Season One Soundtrack + Original Arcade Soundtrack* | Tooth & Claw (Original Arcade Soundtrack) | any rip | `sabrewulf-danger.wav`, `sabrewulf-end.wav`, `sabrewulf-main.wav` |
| `24 Ya Ha Haa (Original Arcade Soundtrack).mp3` | *Season One Soundtrack + Original Arcade Soundtrack* | Ya Ha Haa (Original Arcade Soundtrack) | any rip | `spinal-danger.wav`, `spinal-end.wav`, `spinal-main.wav` |
| `27 Humiliation (Original Arcade Soundtrack).mp3` | *Season One Soundtrack + Original Arcade Soundtrack* | Humiliation (Original Arcade Soundtrack) | any rip | `humiliation.wav` |
| `3-17 K.I. Feeling [Orchid] (Rave Version).mp3` | *The Complete Soundtrack* | K.I. Feeling [Orchid] (Rave Version) | any rip | `orchid-rave-danger.wav`, `orchid-rave-end.wav`, `orchid-rave-main.wav` |
| `4-14. Robin Beanland - Rumble.mp3` | *The Complete Soundtrack* | Rumble | any rip | `riptor-danger.wav`, `riptor-end.wav`, `riptor-main.wav` |
| `5-17. Robin Beanland - Character Select (Alternate Version).mp3` | *The Complete Soundtrack* | Character Select (Alternate Version) | any rip | `selection.wav` |
| [Credits music](#credits-music) | *The Complete Soundtrack* | The Extreme + The Way U Move | both recordings or the combined `credits.mp3` | `credits.wav` |
| `eyedol-danger1.mp3` | *The Complete Soundtrack* | Eyedol Danger - Part 1 | any rip of the cut, or the album track holding it | `eyedol-danger.wav` |
| `eyedol-end1.mp3` | *The Complete Soundtrack* | Eyedol Danger - Part 2 | any rip of the cut, or the album track holding it | `eyedol-end.wav` |
| `eyedol-main1.mp3` | *The Complete Soundtrack* | The Extreme - Part 1 | any rip of the cut, or the album track holding it | `eyedol-main.wav` |

### `stages/ki2`

Made from your own Killer Instinct 2 v1.4 files, as MAME's `kinst2` set: the
boot ROM `ki2-l14.u98`, the sound ROMs `ki2_l1.u10` to `ki2_l1.u36`, and the hard
disk as `kinst2.chd` or an extracted `kinst2.raw`. Files are recognized by their
contents. Give the folder to the setup command:

```sh
python3 tools/assets/setup.py --rom-dir /path/to/kinst --ki2-rom-dir /path/to/kinst2
```

[build_ki2_stage_pack.py](../tools/assets/build_ki2_stage_pack.py) rebuilds the
game's RAM after start-up from the boot ROM and disk, extracts the 13 stages and
their scenery, sound and palette data, and checks each of the 20 files against
the SHA-256 in [pack.json](../content/packs/stages/ki2/pack.json).

The **Stages** presentation setting, or `--stages`, chooses where arcade bouts
are fought. **KI1**, the Original default, uses the arcade game's stage for
each opponent. **KI2** picks one of the opponent's KI2 stages, and **Random**,
the Remastered default, picks any of the opponent's stages, KI1 or KI2. Each
opponent's stages are listed in
[enhanced-stage-assignments.json](../content/enhanced-stage-assignments.json).

Every presentation row can be set on its own. The **Preset** row is a shortcut
that sets all of them at once, and shows Custom when they match neither preset.
The **Gameplay** row, or `--gameplay`, chooses Original or Enhanced gameplay.
Enhanced, the Remastered default, adds Endurance between bouts and the enhanced
attract music.
