#!/usr/bin/env python3
"""Compile an input-only combo observer over the selected playable owners."""

import argparse, json, re, shlex, shutil, subprocess
from pathlib import Path
from build_background_unpack_trial import ROOT, ident


def once(s, a, b):
    assert s.count(a) == 1, (a, s.count(a))
    return s.replace(a, b)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--parent", type=Path, default=ROOT / "build/n64-playable-local-controls-283b")
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--blood-module", type=Path)
    p.add_argument("--blood-mode", type=int, choices=(0, 1, 2), default=0)
    p.add_argument("--combo-text", type=int, choices=(0, 1), default=1)
    p.add_argument("--freeze-background", type=int, choices=(0, 1), default=0)
    p.add_argument("--automenu", action="store_true")
    p.add_argument("--inherit-defaults", action="store_true")
    p.add_argument("--bounded-log", action="store_true")
    a = p.parse_args()
    assert a.blood_module or a.blood_mode == 0
    o = a.output.resolve()
    assert o.is_relative_to(ROOT / "build")
    o.mkdir(exist_ok=False)
    b = a.parent.resolve()
    parent_meta = json.loads((b / "build.json").read_text())
    if a.inherit_defaults:
        assert (
            not a.blood_module
            and a.blood_mode == 0
            and a.combo_text == 1
            and not a.freeze_background
        ), "Inherited settings cannot be overridden"
        assert ident(b / "ki-perf.z64") == parent_meta["ROM"]
        assert parent_meta["normal_playable"] and parent_meta["startup_settings"]
        for path, pin in parent_meta["pins"].items():
            assert ident(Path(path)) == pin, path
    recipe = (b / "Makefile").read_text()
    line = next(x for x in recipe.splitlines() if x.startswith("ki-perf.elf:"))
    objects = [(b / x).resolve() for x in shlex.split(line.split(":", 1)[1])]
    named = {x.name: x for x in objects}
    dfsline = next(x for x in recipe.splitlines() if x.startswith("ki-perf.z64:"))
    assets = [
        (b / x).resolve() for x in shlex.split(dfsline.split(":", 1)[1]) if x.endswith(".dfs")
    ]
    parent_headers = list(b.glob("*.h"))
    for header in parent_headers:
        shutil.copy2(header, o / header.name)
    source = Path(
        named["main.o"]
        .with_suffix(".d")
        .read_text()
        .replace("\\\n", " ")
        .split(":", 1)[1]
        .split()[0]
    )
    s = source.read_text()
    fixture = ROOT / "tests/fixtures/original-ai-fulgore-combo.json"
    f = json.loads(fixture.read_text())
    held = []
    if a.inherit_defaults:
        assert ident(source) == parent_meta["source"], (
            "Parent source does not match its playable build"
        )
    for count, p1, p2 in f["rle"]:
        assert p2 == 0
        held.extend([p1] * count)
    assert len(held) == 800 and f["native_human"] == 1 and f["cpu_native"] == 6 and f["stage"] == 3
    s = '#include "core/generated/hud_data.h"\n' + s
    s = once(
        s,
        "static KiGame game;",
        "static KiGame game;\nstatic unsigned cb_last_hits,cb_audio600;\nstatic const uint16_t cb_held[800]={"
        + ",".join(map(str, held))
        + "};",
    )
    needle = "        unsigned connected_mask=(joypad_is_connected(JOYPAD_PORT_1)?1u:0u)|(joypad_is_connected(JOYPAD_PORT_2)?2u:0u);"
    s = once(
        s,
        needle,
        needle
        + '\n        /* PRIVATE QA ONLY: Ares always connects4 gamepads. Shipping283b detection is untouched. */\n        static bool cb_connection_noted;if(!cb_connection_noted){debugf("CB_QA_CONNECTION_OVERRIDE actual=%u effective=1 shipping=0\\n",connected_mask);cb_connection_noted=true;}connected_mask=1;',
    )
    needle = "            KiTickInput record=ki_n64_tick_record(&game,step);"
    s = once(
        s,
        needle,
        """            if(frontend.active&&(frontend.session.phase==KI_SESSION_READY||frontend.session.phase==KI_SESSION_FIGHT)&&arena==3&&sim.fighters[0].character==1){
                unsigned idx=(unsigned)sim.tick+318,h=idx<800?cb_held[idx]:0,prev=idx>318&&idx<=800?cb_held[idx-1]:0,e=h&~prev;
                KiInput replay={0};replay.direction=!!(h&2)-!!(h&1);replay.up=!!(h&4);replay.down=!!(h&8);replay.attacks=h>>4;replay.pressed_attacks=e>>4;replay.pressed_up=!!(e&4);step[0]=replay;
                if(idx==431||idx==509||idx==799)debugf("COMBO_INPUT tick=%u index=%u held=%u phase=%u\\n",(unsigned)sim.tick,idx,h,frontend.session.phase);
            }
"""
        + needle,
    )
    needle = "            if(audio_enabled)ki_n64_audio_tick();"
    s = once(
        s,
        needle,
        """            if(advance&&arena==3&&sim.fighters[0].character==1&&sim.tick<=482){unsigned hits=game.combat.players[0].hits;
                if(hits!=cb_last_hits||sim.tick==482){debugf("COMBO_RESULT tick=%u hits1=%u hits2=%u life1=%u life2=%u score1=%u action1=%u error1=%u error2=%u effects_error=%u\\n",(unsigned)sim.tick,hits,game.combat.players[1].hits,game.combat.vitals[0].life_q8,game.combat.vitals[1].life_q8,game.combat.vitals[0].score,game.combat.players[0].action,game.combat.players[0].error,game.combat.players[1].error,game.effects.errors);cb_last_hits=hits;}}
"""
        + needle
        + """
            if(advance&&arena==3&&sim.fighters[0].character==1&&sim.tick==600&&!cb_audio600){cb_audio600=1;debugf("CB_AUDIO tick=600 scope=actual_game_audio normal_ready=1\\n");ki_n64_audio_report(frame,600);debugf("CB_COMPLETE tick=600 hits1=%u hits2=%u score1=%u errors1=%u errors2=%u effects_error=%u\\n",game.combat.players[0].hits,game.combat.players[1].hits,game.combat.vitals[0].score,game.combat.players[0].error,game.combat.players[1].error,game.effects.errors);}
""",
    )
    needle = "        unsigned now_vi=vi_count,total_us=TIMER_MICROS(get_ticks()-start);"
    s = once(
        s,
        needle,
        needle
        + """
        if(frontend.active&&arena==3&&characters[0]==1&&(frontend.session.phase==KI_SESSION_READY||frontend.session.phase==KI_SESSION_FIGHT)&&(unsigned)sim.tick<=610){
            unsigned t0=game.combat.announcer.timer[0],t1=game.combat.announcer.timer[1],c0=game.combat.announcer.count[0],c1=game.combat.announcer.count[1];
            bool q0=show_combo_announcements&&t0>48&&t0<160&&c0>=3&&c0<=99,q1=show_combo_announcements&&t1>48&&t1<160&&c1>=3&&c1<=99;
            unsigned id0=q0?ki_combo_flight[((159-t0)&0xfe)+1]:255,id1=q1?ki_combo_flight[((159-t1)&0xfe)+1]:255;
            debugf("CB_FRAME frame=%u tick=%u phase=%u mode=%u cpu_mask=%u stage=%u hits1=%u hits2=%u action1=%u action2=%u hit_serial=%u count1=%u timer1=%u count2=%u timer2=%u flight1=%u flight2=%u flying1=%u flying2=%u text_on=%u hud_us=%u sprite_us=%u draw_us=%u cpu_us=%u prepare_us=%u acquire_us=%u interval_us=%u total_us=%u errors1=%u errors2=%u effects_error=%u\\n",frame,(unsigned)sim.tick,frontend.session.phase,frontend.session.mode,game.combat.cpu_mask,arena,game.combat.players[0].hits,game.combat.players[1].hits,game.combat.players[0].action,game.combat.players[1].action,game.combat.hit_event.serial,c0,t0,c1,t1,id0,id1,q0&&id0<KI_COMBO_FLYING_COUNT,q1&&id1<KI_COMBO_FLYING_COUNT,show_combo_announcements,hud_us,sprite_us,draw_us,cpu_us,prepare_us,acquire_us,interval_us,total_us,game.combat.players[0].error,game.combat.players[1].error,game.effects.errors);
        }
""",
    )
    # Cheap semantic selected-state rolling hash, matching established AP fields.
    statecode = r"""static unsigned cb_last_hits,cb_audio600,cb_state_hash=2166136261u;
static void cb_fold(unsigned v){cb_state_hash=(cb_state_hash^v)*16777619u;}
static void cb_selected_state(const KiGame*g,const KiTickInput*input,unsigned rng){const KiSimulation*t=&g->simulation;
 cb_fold(t->tick);cb_fold(rng);cb_fold(input->held[0]);cb_fold(input->held[1]);
 for(unsigned p=0;p<2;++p){cb_fold(t->fighters[p].x_q8);cb_fold(t->fighters[p].elevation_q8);cb_fold(t->fighters[p].velocity_y_q8);cb_fold(t->fighters[p].facing);cb_fold(g->combat.vitals[p].life_q8);cb_fold(g->combat.vitals[p].second_bar);cb_fold(g->combat.players[p].action);cb_fold(g->combat.players[p].active);cb_fold(g->combat.players[p].hits);cb_fold(g->combat.vitals[p].score);}
 cb_fold(g->effects.active);cb_fold(g->combat.hit_event.serial);
 if(t->tick&&t->tick<=600&&t->tick%60==0)debugf("CB_STATE tick=%u digest=%08x\n",(unsigned)t->tick,cb_state_hash);
}
"""
    s = once(s, "static unsigned cb_last_hits,cb_audio600;", statecode)
    needle = "            if(advance&&arena==3&&sim.fighters[0].character==1&&sim.tick<=482)"
    s = once(
        s,
        needle,
        "            if(advance&&arena==3&&sim.fighters[0].character==1&&sim.tick<=600)cb_selected_state(&game,&record,(unsigned)original_cpu.rng_state);\n"
        + needle,
    )
    matchline = next(x for x in s.splitlines() if 'debugf("UI_MATCH character1=' in x)
    s = once(
        s,
        matchline,
        matchline
        + '\n                    if(characters[0]==1&&characters[1]==6&&arena==3&&mask==2){cb_state_hash=2166136261u;cb_last_hits=cb_audio600=0;debugf("CB_AUDIO_BEGIN tick=%u phase=%u cpu_mask=%u\\n",(unsigned)sim.tick,frontend.session.phase,mask);ki_n64_audio_report(frame,(unsigned)sim.tick);}',
    )
    if not a.inherit_defaults:
        s = once(
            s,
            "static bool show_combo_announcements=true;",
            "static bool show_combo_announcements=" + ("true" if a.combo_text else "false") + ";",
        )
    policy = (
        "    ki_n64_hud_set_combo_announcements(show_combo_announcements);freeze_background="
        + ("true" if a.freeze_background else "false")
        + ";"
    )
    module = None
    extra_pins = parent_headers
    if a.blood_module:
        module = a.blood_module.resolve()
        module = module.parent if module.is_file() else module
        meta = json.loads((module / "module.json").read_text())
        assert ident(module / "hit_effects.o") == meta["outputs"]["hit_effects.o"]
        extra_pins += [
            module / "hit_effects.o",
            module / "module.json",
            module / "blood_visual_policy.h",
        ]
        s = '#include "' + str(module / "blood_visual_policy.h") + '"\n' + s
        policy += "ki_n64_blood_mode(" + str(a.blood_mode) + ");"
        frame_line = next(x for x in s.splitlines() if 'debugf("CB_FRAME frame=' in x)
        blood = r"""
            unsigned blood[15],kept[10];ki_n64_blood_stats(blood);ki_n64_blood_retained(kept);
            debugf("CB_BLOOD frame=%u tick=%u mode=%u eligible=%u drawn=%u skipped=%u raw=%u bbox=%u load_us=%u raster_us=%u life_eligible=%u life_drawn=%u life_skipped=%u life_raw=%u life_bbox=%u life_load_us=%u life_raster_us=%u retained21=%u retained26=%u type1=%u type2=%u resource3=%u life_retained21=%u life_retained26=%u life_type1=%u life_type2=%u life_resource3=%u\n",frame,(unsigned)sim.tick,blood[0],blood[1],blood[2],blood[3],blood[4],blood[5],blood[6],blood[7],blood[8],blood[9],blood[10],blood[11],blood[12],blood[13],blood[14],kept[0],kept[1],kept[2],kept[3],kept[4],kept[5],kept[6],kept[7],kept[8],kept[9]);
"""
        s = once(s, frame_line, frame_line + blood)
    policy += (
        'debugf("CB_POLICY blood='
        + str(a.blood_mode)
        + " combo_text="
        + str(a.combo_text)
        + " freeze_background="
        + str(a.freeze_background)
        + ' private_QA=1\\n");'
    )
    if a.inherit_defaults:
        from combo_startup_policy import instrument

        s = instrument(s, parent_meta["startup_settings"])
        policy = ""
    s = once(
        s,
        "    ki_n64_frontend_boot(&frontend,characters);",
        policy + "\n    ki_n64_frontend_boot(&frontend,characters);",
    )
    if a.automenu:
        s = once(
            s,
            "static unsigned cb_last_hits,cb_audio600,cb_state_hash=2166136261u;",
            "static unsigned cb_last_hits,cb_audio600,cb_state_hash=2166136261u;\nstatic bool cb_auto_started;",
        )
        inputline = next(x for x in s.splitlines() if "joypad_buttons_t edge[2]=" in x)
        s = once(
            s,
            inputline,
            inputline
            + "\n        /* PRIVATE automenu owns all inputs; shipping controller polling is unchanged. */\n        memset(raw_pad,0,sizeof raw_pad);memset(held,0,sizeof held);memset(edge,0,sizeof edge);",
        )
        local = "                unsigned local_event=ki_n64_local_players_input("
        local_line = next(x for x in s.splitlines() if x.startswith(local))
        auto = r"""                if(frontend.session.phase==KI_SESSION_TITLE&&!cb_auto_started){menu_starts|=1;menu_confirm=true;cb_auto_started=true;debugf("CB_AUTOMENU tick=%u phase=%u word=0 start=1\n",frontend.session.ticks,frontend.session.phase);}
                else if(frontend.session.phase==KI_SESSION_SELECT){session_held[0]=session_held[1]=pressed[0]=pressed[1]=0;
                    if(frontend.session.ticks%8==0){unsigned word=frontend.session.characters[0]==1?16:1;session_held[0]=pressed[0]=word;debugf("CB_AUTOMENU tick=%u phase=%u word=%u start=0\n",frontend.session.ticks,frontend.session.phase,word);}}
"""
        s = once(s, local_line, auto + local_line)
        beginline = next(x for x in s.splitlines() if 'debugf("CB_AUDIO_BEGIN tick=' in x)
        s = once(
            s,
            beginline,
            beginline
            + '\n                    if(characters[0]==1&&characters[1]==6&&arena==3&&mask==2)debugf("CB_AUTOMENU_READY game_tick=%u session_tick=%u phase=%u p1=%u p2=%u\\n",(unsigned)sim.tick,frontend.session.ticks,frontend.session.phase,characters[0],characters[1]);',
        )
    if a.bounded_log:
        from audio_combo_bounded_log import transform

        s = transform(s)
    (o / "main.c").write_text(s)
    linked = [
        "./main.o"
        if x.name == "main.o"
        else str(module / "hit_effects.o")
        if module and x.name == "hit_effects.o"
        else str(x)
        for x in objects
    ]
    pins = {
        str(x): ident(x)
        for x in objects
        + assets
        + [source, fixture, ROOT / "core/generated/hud_data.h"]
        + extra_pins
    }
    pins.update(parent_meta["pins"] if a.inherit_defaults else {})
    pins[str(b / "build.json")] = ident(b / "build.json")
    head = recipe.split("\n.DEFAULT_GOAL := all")[0]
    head = re.sub(r"^SOURCE_DIR := .*$", "SOURCE_DIR := " + str(o), head, flags=re.M).replace(
        "OUT := " + str(b), "OUT := " + str(o)
    )
    m = (
        head
        + "\n.DEFAULT_GOAL := all\nall: ki-perf.z64\n"
        + dfsline
        + "\nki-perf.elf: "
        + " ".join(linked)
        + "\nmain.o: "
        + str(o / "main.c")
        + "\n\t$(N64_CC) $(N64_CFLAGS) -DKI_N64_HUD_BATCH=1 -MMD -MP -c $< -o $@\n"
    )
    (o / "Makefile").write_text(m)
    with (o / "build.log").open("w") as log:
        subprocess.run(
            ["make", "-j3", *[v for x in pins for v in ("-o", x)]],
            cwd=o,
            stdout=log,
            stderr=subprocess.STDOUT,
            check=True,
        )
    assert all(ident(Path(k)) == v for k, v in pins.items())
    assert (o / "ki-perf.z64").stat().st_size <= 67108864
    (o / "build.json").write_text(
        json.dumps(
            {
                "bounded_logging": a.bounded_log,
                "startup_settings": parent_meta["startup_settings"] if a.inherit_defaults else None,
                "ROM": ident(o / "ki-perf.z64"),
                "parent_ROM": ident(b / "ki-perf.z64"),
                "source": ident(o / "main.c"),
                "changed_owners": ["main.o"] + (["hit_effects.o"] if module else []),
                "automenu": a.automenu,
                "blood_mode": ("FULL", "HALF", "OFF").index(
                    parent_meta["startup_settings"]["blood"]
                )
                if a.inherit_defaults
                else a.blood_mode,
                "blood_module": str(module) if module else None,
                "combo_text": int(parent_meta["startup_settings"]["combo_text"])
                if a.inherit_defaults
                else a.combo_text,
                "freeze_background": a.freeze_background,
                "audio_begin": "Read-onlyactualUI_MATCHGame0snapshot, no coldreset. Compare600delta samples/events relative to actualepoch; prefixPCM may differ withUIlateness.",
                "pins": pins,
                "fixture": f,
                "private_QA_only_connected_mask": 1,
                "preserves": "Parent linked owners and inherited presentation settings except explicit overrides; normal UI/READY cadence, recoveredCPU P2 and actual shared contacts/announcer",
                "telemetry": "CB_FRAME is actual perrender announcer/HUD-call eligibility and measured whole HUD time, not per-glyph actual touched pixels. All logging is diagnostic overhead.",
                "runtime_verified": False,
            },
            indent=2,
        )
        + "\n"
    )
    print(o)


if __name__ == "__main__":
    main()
