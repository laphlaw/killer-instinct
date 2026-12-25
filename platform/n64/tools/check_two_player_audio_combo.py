"""Verify private two-human audio trials without weakening the CPU combo gate."""

import json
from pathlib import Path
from analyze_real_combo import analyze
from check_cumulative_stack_benchmark import rows, same, ident
from combo_startup_policy import numeric


def validate(prepared, log, reference=None):
    meta = json.loads((prepared / "build.json").read_text())
    assert meta["two_player"]
    result = analyze(prepared, log)
    text = log.read_text()
    enabled = meta["audio_enabled"]
    same(
        rows(text, "CB_TWO_PLAYER"),
        [
            dict(
                audio=str(enabled),
                cpu_mask="0",
                ai_initialized="0",
                p2_walk_start=str(meta["p2_walk_start"]),
                p2_walk_end=str(meta["p2_walk_end"]),
            )
        ],
        "two human control",
    )
    policy = rows(text, "CB_STARTUP_SETTINGS")
    same(policy, [numeric(meta["startup_settings"])], "inherited effective startup settings")
    same(rows(text, "OPT_SETTINGS"), [], "closed menu telemetry")
    same(
        {r["text_on"] for r in result["frames"]},
        {meta["startup_settings"]["combo_text"]},
        "combo text continuity",
    )
    same([int(s["tick"]) for s in result["states"]], list(range(60, 601, 60)), "state coverage")
    sound = rows(text, "CB_SOUND_STATE")
    same([int(s["tick"]) for s in sound], list(range(60, 601, 60)), "logical sound coverage")
    assert int(sound[-1]["events"]) > 0
    epoch = text.split("CB_AUDIO_BEGIN ", 1)[1].split("CB_COMPLETE ", 1)[0]
    begin = rows(epoch, "AUDIO")[0]
    end = result["fixed_tick_audio"]
    same(begin["tick"], "0", "audio epoch start")
    quality = meta.get("audio_quality")
    dac_stride = (quality or {}).get("dac_stride", 1)
    assert dac_stride in (1, 2, 4)
    delta = int(end["samples"]) - int(begin["samples"])
    if enabled:
        assert abs(delta * dac_stride - 317861) < dac_stride, (
            "two-player output duration",
            delta,
            dac_stride,
        )
    else:
        same(delta, 0, "disabled sample generation")
    if quality and quality["kind"] in ("menu_output", "logpcm"):
        logpcm = quality["kind"] == "logpcm"
        assert quality["stride"] == (2 if logpcm else 1) and quality["lossy_authorized"] is True
        if logpcm:
            assert dac_stride == 2 and meta["audio_runtime"]["logpcm"] == 1
        clocks = rows(text, "AUDIO_QUALITY")
        assert clocks
        for r in clocks:
            for k, v in {
                "applied": str({1: 0, 2: 1, 4: 2}[dac_stride]),
                "dac_stride": str(dac_stride),
                "requested_rate": str(31250 // dac_stride),
                "source_rate": "31250",
                "buffer_samples": str(512 // dac_stride),
                "prebuffer_samples": str(4096 // dac_stride),
                "original_assets": str(int(not logpcm)),
            }.items():
                same(r[k], v, "menu output quality " + k)
        result["audio_dac"] = clocks[-1]
    elif dac_stride != 1:
        assert quality["kind"] == "cpu_pcm" and quality["lossy_authorized"] is True
        packed = meta.get("audio_runtime", {}).get("packed_output", 0)
        assert packed in (0, 1)
        clocks = rows(text, "PCM_DAC")
        assert clocks
        for r in clocks:
            for k, v in {
                "stride": "4",
                "virtual_step": str(1 if packed else 4),
                "dac_clock": "48681818",
                "dac_divisor": "6232",
                "requested_rate": "7812",
                "prebuffer_samples": "1024",
                "buffer_samples": "128",
            }.items():
                same(r[k], v, "quarter DAC " + k)
            assert int(r["buffer_samples"]) > 0 and int(r["buffer_samples"]) % 16 == 0
        result["audio_dac"] = clocks[-1]
    events = rows(epoch, "AUDIO_EVENT")
    # READY uses session ticks; normalize only its known original source.
    ready = [r for r in rows(text, "UI_PHASE") if r["phase"] == "2" and r["game_tick"] == "0"]
    assert len(ready) == 1
    origin = int(ready[0]["tick"])
    for e in events:
        if e["source"] == "8800c38c":
            e["tick"] = str(int(e["tick"]) - origin)
    if not enabled:
        # The unchanged frontend queues READY directly, bypassing the menu's
        # sound toggle. It occurs before measured phases and is never decoded.
        same(
            events,
            [
                dict(
                    tick="32",
                    source="8800c38c",
                    character="0",
                    side="0",
                    direct="1",
                    value="1388",
                    command="1388",
                    choices="1",
                )
            ],
            "OFF only queues original READY cue",
        )
        same(int(end["events"]) - int(begin["events"]), 1, "OFF READY event count")
        for key in ("samples", "pcm_fnv", "decode_us"):
            same(end[key], begin[key], "OFF unchanged " + key)
    else:
        assert events
    assert all(
        int(a[k]) == 0 for a in rows(text, "AUDIO") for k in ("missing", "gaps", "cache_errors")
    )
    assert all(
        int(v[k]) == 0 for v in rows(text, "VADPCM") for k in ("mixed_rails", "output_clamps")
    )
    result.update(
        audio_begin=begin,
        game_sample_delta=delta,
        game_audio_events=events,
        sound_states=sound,
        automenu=rows(text, "CB_AUTOMENU"),
        automenu_ready=rows(text, "CB_AUTOMENU_READY"),
        effective_policy=policy[0],
        startup_settings=meta["startup_settings"],
        sha256=result["ROM"]["sha256"],
        two_player=True,
    )
    assert result["automenu"] and len(result["automenu_ready"]) == 1
    if meta.get("audio_schedule"):
        scheduled = rows(text, "AUDIO_OVERLAP")
        assert len(scheduled) == 1
        r = scheduled[0]
        mode = meta["audio_schedule"]["enabled"]
        same(int(r["enabled"]), mode, "audio scheduling mode")
        same(r["pending"], "0", "audio scheduling endpoint")
        same(r["original_fences"], "1", "audio scheduling fences")
        same(r["fallback"], "0", "audio scheduling coverage")
        same(r["deferred"], r["consumed"], "all scheduled ticks delivered")
        assert (int(r["consumed"]) > 0) == bool(mode)
        result["audio_schedule"] = scheduled[0]
    if quality:
        assert quality["kind"] in (
            "vadpcm_density",
            "cpu_pcm",
            "menu_output",
            "logpcm",
        ) and quality["stride"] in (1, 2, 4, 16)
        if quality["stride"] == 16:
            assert quality["kind"] == "cpu_pcm" and dac_stride == 4
            same(quality["samples_per_window"], 16, "reduced PCM asset width")
        if quality["kind"] == "cpu_pcm":
            assert quality["stride"] in (4, 16) and quality["lossy_authorized"] is True
            records = rows(text, "CPU_PCM")
            assert records
            runtime = meta.get("audio_runtime", {})
            cache_bytes = runtime.get("pcm_cache_bytes", 8192)
            assert cache_bytes in (8192, 16384)
            for r in records:
                for k, v in {
                    "enabled": "1",
                    "width": str(256 // quality["stride"]),
                    "bits": "16",
                    "channels": "8",
                    "cache_bytes": str(cache_bytes),
                }.items():
                    same(r[k], v, "CPU PCM " + k)
            if "prefetch" in runtime:
                mode = runtime["prefetch"]
                assert mode in (0, 1) and cache_bytes == 16384
                prefetch = rows(text, "PCM_PREFETCH")
                assert prefetch
                for r in prefetch:
                    same(int(r["enabled"]), mode, "PCM prefetch policy")
                    same(r["extra_cache_bytes"], "8192", "PCM extra cache")
                    scheduled, consumed, late, discarded, pending = (
                        int(r[k]) for k in ("scheduled", "consumed", "late", "discarded", "pending")
                    )
                    assert (
                        scheduled == consumed + discarded + pending
                        and 0 <= late <= consumed
                        and 0 <= pending <= 8
                    )
                    if not mode:
                        assert scheduled == 0
                if mode:
                    assert int(prefetch[-1]["consumed"]) > 0
                result["audio_runtime"] = runtime
                result["pcm_prefetch"] = prefetch[-1]
            if "gain_cache" in runtime:
                mode = runtime["gain_cache"]
                assert mode in (0, 1)
                gains = rows(text, "PCM_GAIN")
                assert gains
                for r in gains:
                    same(int(r["enabled"]), mode, "PCM gain policy")
                    same(r["exact_key"], "1", "PCM gain key")
                    assert 0 <= int(r["hits"]) <= int(r["calls"])
                    if not mode:
                        same(r["hits"], "0", "disabled gain cache")
                if mode:
                    assert int(gains[-1]["hits"]) > 0
                result["pcm_gain"] = gains[-1]
            if "level_cache" in runtime:
                mode = runtime["level_cache"]
                assert mode in (0, 1)
                levels = rows(text, "PCM_LEVEL_CACHE")
                assert levels
                for r in levels:
                    same(int(r["enabled"]), mode, "PCM level cache policy")
                    same(r["timers_unchanged"], "1", "PCM level timer path")
                    calls, reused, recomputed, dirty = (
                        int(r[k]) for k in ("calls", "reused", "recomputed", "dirty")
                    )
                    assert reused + recomputed == 8 * calls and 0 <= dirty <= 255
                    if not mode:
                        assert calls == reused == recomputed == 0
                if mode:
                    assert int(levels[-1]["reused"]) > 0 and int(levels[-1]["recomputed"]) > 0
                result["pcm_level_cache"] = levels[-1]
            if "idle_dispatch" in runtime:
                mode = runtime["idle_dispatch"]
                assert mode in (0, 1)
                idle = rows(epoch, "PCM_IDLE_DISPATCH")
                assert idle and idle[0]["tick"] == "0" and idle[-1]["tick"] == "600"
                for r in idle:
                    same(r["enabled"], str(mode), "idle dispatch mode")
                    same(r["original_null_returns"], "1", "idle dispatch contract")
                    if not mode:
                        assert r["tracks_skipped"] == r["streams_skipped"] == "0"
                for k in ("tracks_skipped", "streams_skipped"):
                    assert all(int(y[k]) >= int(x[k]) for x, y in zip(idle, idle[1:]))
                    if mode:
                        assert int(idle[-1][k]) > int(idle[0][k])
                result["pcm_idle_dispatch"] = idle[-1]
            if "track_wait" in runtime:
                mode = runtime["track_wait"]
                assert mode in (0, 1)
                waits = rows(epoch, "PCM_TRACK_WAIT")
                assert waits and waits[0]["tick"] == "0" and waits[-1]["tick"] == "600"
                for r in waits:
                    same(r["enabled"], str(mode), "track wait mode")
                    same(r["immutable_rom"], "1", "track wait immutable source")
                    checks, hits, stores = (int(r[k]) for k in ("checks", "hits", "stores"))
                    assert 0 <= hits <= checks and stores >= 0
                    if not mode:
                        assert checks == hits == stores == 0
                if mode:
                    assert int(waits[-1]["hits"]) > int(waits[0]["hits"])
                    assert int(waits[-1]["stores"]) > int(waits[0]["stores"])
                    for k in ("checks", "hits", "stores"):
                        assert all(int(y[k]) >= int(x[k]) for x, y in zip(waits, waits[1:]))
                result["pcm_track_wait"] = waits[-1]
            if "packed_output" in runtime:
                mode = runtime["packed_output"]
                assert mode in (0, 1) and dac_stride == 4
                layouts = rows(text, "PCM_OUTPUT_LAYOUT")
                assert layouts
                for r in layouts:
                    for k, v in {
                        "enabled": str(mode),
                        "samples": str(60 if mode else 240),
                        "step": str(1 if mode else 4),
                        "original_virtual_window": "240",
                    }.items():
                        same(r[k], v, "PCM output layout " + k)
                    windows, elided, cleared, packed_native = (
                        int(r[k]) for k in ("windows", "elided", "native_clears", "native_packed")
                    )
                    if mode:
                        assert elided + cleared == windows and packed_native == cleared
                    else:
                        assert elided == cleared == packed_native == 0
                if mode:
                    assert int(layouts[-1]["elided"]) > 0
                result["pcm_output_layout"] = layouts[-1]
            if "native_probe_key" in runtime:
                key = runtime["native_probe_key"]
                same(key, "57f1c6", "native probe key")
                same(quality.get("native_fallback_probe"), key, "native probe quality label")
                probes = rows(epoch, "PCM_NATIVE_PROBE")
                assert probes and probes[0]["tick"] == "0" and probes[-1]["tick"] == "600"
                assert all(r["key"] == key and r["fixed_at_boot"] == "1" for r in probes)
                assert int(probes[-1]["frames"]) > int(probes[0]["frames"])
                if runtime.get("packed_output"):
                    assert int(result["pcm_output_layout"]["native_packed"]) > 0
                result["native_probe"] = probes[-1]
            if enabled:
                assert int(records[-1]["windows"]) > 0 and int(records[-1]["reads"]) > 0
            else:
                # Normal-menu audio runs before the game's sound setting takes
                # effect. OFF must stop synthesis throughout the measured epoch.
                paused = rows(epoch, "CPU_PCM")
                assert paused and paused[0]["tick"] == "0"
                for r in paused:
                    for k in ("windows", "reads", "bytes"):
                        same(r[k], paused[0][k], "disabled PCM " + k)
            assert int(records[-1]["bytes"]) == 1024 * int(records[-1]["reads"])
        if "voice_mask" in quality:
            mask = quality["voice_mask"]
            assert mask in (255, 254, 2)
            records = rows(text, "VADPCM_VOICE_MASK")
            assert records
            assert all(int(r["mask"]) == mask and r["fixed_at_boot"] == "1" for r in records)
            omitted = [int(r["omitted_windows"]) for r in records]
            assert all(y >= x for x, y in zip(omitted, omitted[1:]))
            assert (omitted[-1] > 0) == (mask != 255)
        result["audio_quality"] = quality
    runtime = meta.get("audio_runtime", {})
    if "logpcm" in runtime:
        mode = runtime["logpcm"]
        assert mode in (0, 1)
        records = rows(epoch, "LOGPCM")
        assert records and records[0]["tick"] == "0" and records[-1]["tick"] == "600"
        assert quality["kind"] == ("logpcm" if mode else "menu_output") and dac_stride == 2
        cache_bytes = 8192
        if "current_prefetch" in runtime:
            assert "logpcm_prefetch" not in runtime
            assert mode == 1 and runtime["current_prefetch"] in (0, 1)
            assert runtime["logpcm_cache_bytes"] == 16384
            cache_bytes = 16384
        if "logpcm_prefetch" in runtime:
            assert mode == 1 and runtime["logpcm_prefetch"] in (0, 1)
            assert runtime["logpcm_cache_bytes"] == 16384
            cache_bytes = 16384
            from check_audio_logpcm_prefetch import audit_log

            result["logpcm_prefetch"] = audit_log(text, runtime["logpcm_prefetch"], bool(enabled))
        for r in records:
            for k, v in {
                "enabled": str(mode),
                "width": "128",
                "bits": "8",
                "channels": "8",
                "cache_bytes": str(cache_bytes),
            }.items():
                same(r[k], v, "log PCM " + k)
            same(int(r["bytes"]), 1024 * int(r["reads"]), "log PCM transfer accounting")
            if not mode:
                assert r["reads"] == r["bytes"] == r["windows"] == "0"
        for a, b in zip(records, records[1:]):
            for k in ("reads", "bytes", "windows"):
                assert int(b[k]) >= int(a[k]), k
        if mode:
            for k in ("reads", "bytes", "windows"):
                delta = int(records[-1][k]) - int(records[0][k])
                assert delta > 0 if enabled else delta == 0
        result["logpcm"] = records[-1]
    if "exact_combined" in runtime:
        mode = runtime["exact_combined"]
        assert mode in (0, 1)
        gains = rows(text, "PCM_GAIN")
        levels = rows(text, "PCM_LEVEL_CACHE")
        assert gains and levels
        for r in gains:
            same(int(r["enabled"]), mode, "exact gain policy")
            same(r["exact_key"], "1", "exact gain key")
            assert 0 <= int(r["hits"]) <= int(r["calls"])
            if not mode:
                same(r["hits"], "0", "disabled gain reuse")
        for r in levels:
            same(int(r["enabled"]), mode, "exact level policy")
            same(r["timers_unchanged"], "1", "unchanged channel timers")
            calls, reused, recomputed, dirty = (
                int(r[k]) for k in ("calls", "reused", "recomputed", "dirty")
            )
            assert reused + recomputed == 8 * calls and 0 <= dirty <= 255
            if not mode:
                assert calls == reused == recomputed == 0
        if mode:
            assert int(levels[-1]["reused"]) > 0 and int(levels[-1]["recomputed"]) > 0
        same(
            rows(text, "AUDIO_COPY_CHECK"),
            [dict(samples="65536", passed="1")],
            "uncached stereo self-test",
        )
        result["exact_gain"] = gains[-1]
        result["exact_level_cache"] = levels[-1]
    if "event_buffer" in runtime:
        mode = runtime["event_buffer"]
        assert mode in (0, 1)
        buffers = rows(text, "AUDIO_EVENT_BUFFER")
        assert len(buffers) == 1
        b = buffers[0]
        combined = runtime.get("stream_start_buffer", 0)
        assert combined in (0, 1)
        for k, v in {
            "enabled": str(mode),
            "capacity": "256",
            "record_bytes": str(36 if combined else 32),
            "payload_bytes": str(9216 if combined else 8192),
            "dropped": "0",
            "after_audio_stop": "1",
        }.items():
            same(b[k], v, "audio event buffer " + k)
        event_count = int(end["events"]) - int(begin["events"])
        if combined:
            same(int(b["event_count"]), event_count, "captured event coverage")
            same(
                int(b["count"]), event_count + int(b["start_count"]), "combined sound log coverage"
            )
            starts = rows(epoch, "PCM_START")
            same(len(starts), int(b["start_count"]), "captured stream starts")
            st = rows(epoch, "START_TIMING")
            assert st and st[0]["tick"] == "0" and st[-1]["tick"] == "600"
            same(int(st[-1]["calls"]) - int(st[0]["calls"]), len(starts), "timed stream starts")
            for r in st:
                same(int(r["buffered"]), mode, "stream timing mode")
                same(r["included_in_audio_tick"], "1", "nested stream timing")
                same(r["ticks_per_second"], "46875000", "stream timing clock")
            for key in ("calls", "ticks"):
                assert all(int(y[key]) >= int(x[key]) for x, y in zip(st, st[1:]))
            result["audio_stream_start_timing"] = st
            result["audio_sound_log_order"] = [
                (l.split()[0], rows(l, l.split()[0])[0])
                for l in epoch.splitlines()
                if l.startswith(("AUDIO_EVENT ", "PCM_START "))
            ]
        else:
            same(int(b["count"]), event_count, "captured event coverage")
        same(rows(text, "AUDIO_EVENT_BUFFER_END"), [dict(count=b["count"])], "event flush endpoint")
        lines = text.splitlines()
        start = next(i for i, l in enumerate(lines) if l.startswith("CB_AUDIO_BEGIN "))
        stop = next(i for i, l in enumerate(lines) if l.startswith("CB_DIAGNOSTIC_STOP "))
        flush = next(i for i, l in enumerate(lines) if l.startswith("AUDIO_EVENT_BUFFER "))
        finish = next(i for i, l in enumerate(lines) if l.startswith("AUDIO_EVENT_BUFFER_END "))
        complete = next(i for i, l in enumerate(lines) if l.startswith("CB_COMPLETE "))
        assert start < stop < flush < finish < complete
        emitted = [
            i
            for i, l in enumerate(lines)
            if start < i < complete
            and l.startswith(("AUDIO_EVENT ", "PCM_START ") if combined else ("AUDIO_EVENT ",))
        ]
        same(len(emitted), int(b["count"]), "event transmission coverage")
        assert all(flush < i < finish if mode else start < i < stop for i in emitted), (
            "event transmission timing"
        )
        timing = rows(epoch, "EVENT_TIMING")
        assert timing and timing[0]["tick"] == "0" and timing[-1]["tick"] == "600"
        for r in timing:
            same(int(r["buffered"]), mode, "event timing mode")
            same(r["includes_mapping_send_log"], "1", "complete event scope")
            same(r["ticks_per_second"], "46875000", "event timing clock")
        for key in ("calls", "ticks"):
            assert all(int(y[key]) >= int(x[key]) for x, y in zip(timing, timing[1:]))
        result["audio_event_buffer"] = b
        result["audio_event_timing"] = timing
    if reference:
        ref = json.loads(reference.read_text())
        assert ref["passed"] and ref["Ares_only"] and ref["two_player"]
        ref_stride = (ref.get("audio_quality") or {}).get("dac_stride", 1)
        for key in (
            "states",
            "contacts",
            "sound_states",
            "game_audio_events",
            "automenu",
            "automenu_ready",
            "effective_policy",
        ):
            same(result[key], ref[key], key)
        if (
            "audio_sound_log_order" in result
            and "audio_sound_log_order" in ref
            and (quality == ref.get("audio_quality") or (quality or {}).get("preserves_pcm"))
        ):
            same(
                json.loads(json.dumps(result["audio_sound_log_order"])),
                ref["audio_sound_log_order"],
                "ordered sound diagnostic records",
            )
        if dac_stride == ref_stride:
            same(result["game_sample_delta"], ref["game_sample_delta"], "game_sample_delta")
        else:
            assert abs(
                result["game_sample_delta"] * dac_stride - ref["game_sample_delta"] * ref_stride
            ) < max(dac_stride, ref_stride)
        for epoch in ("audio_begin", "fixed_tick_audio"):
            same_quality = (
                quality == ref.get("audio_quality") or not quality or quality.get("preserves_pcm")
            )
            for key in ("samples", "events", "pcm_fnv", "source_silent"):
                if key == "samples" and dac_stride != ref_stride:
                    assert abs(
                        int(result[epoch][key]) * dac_stride - int(ref[epoch][key]) * ref_stride
                    ) < max(dac_stride, ref_stride), (epoch, "virtual sample clock")
                    continue
                if not same_quality and key == "pcm_fnv":
                    assert quality.get("lossy_authorized") is True
                    continue
                same(result[epoch][key], ref[epoch][key], epoch + " " + key)
        if not same_quality:
            result["lossy_reference_comparison"] = (
                "Gameplay, logical sounds, delivery order and sample duration matched; PCM intentionally differs. Same-quality hardware still requires its own Ares PCM hashes."
            )
        result["reference"] = {"path": str(reference), **ident(reference)}
    result["limits"] += (
        " Scripted versus mode with CPU mask0; OFF omits event delivery, decoding and DAC refill, retaining initialized allocations. Not exclusive CPU-cycle profiling."
    )
    return result
