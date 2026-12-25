# Arcade reference checks

Compare the port's command selector with saved traces from the arcade game.
Set `ARCADE_REFERENCE_DIR` to the capture directory and run from the
repository root.

```sh
export ARCADE_REFERENCE_DIR=/path/to/private/captures
gmake test-reference
```

The suite uses the command traces under `native-macos/commands`,
`native-macos/commands-controlled`, and
`native-macos/full-content/eyedol-command-context-v2`. It requires
`build/generated/command_data.h` from the same checkout. Receipts go under
`build/verification/`.

Keep original ROMs in a separate private directory outside this checkout. A tool
that needs them can receive `ARCADE_ROM_DIR` in the shell or an explicit
`--rom-dir`. For MAME tools, point it at the `kinst` directory inside the
private ROM search directory.

Run the native-frame and hit-effect tools separately to investigate changes.
They report differences between the port and retained captures. Use `--disk`
with the native-frame check if your extracted arcade disk is stored separately.

```sh
python3 tools/verify/verify_native_frame.py
python3 tests/reference/verify_hit_effect_state.py
```
