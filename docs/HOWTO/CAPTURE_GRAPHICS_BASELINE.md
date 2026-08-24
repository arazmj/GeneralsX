# Capture a Graphics Baseline

Use `scripts/qa/capture-graphics-baseline.py` to collect a small, repeatable
graphics comparison bundle for Generals or Zero Hour. The workflow records:

- one or more screenshots;
- the GeneralsX Git SHA and working-tree state;
- the selected game, resolution, scene, executable or window title, and replay
  fingerprint;
- filtered graphics-related values from `Options.ini` and `SagePatch.ini`;
- OS, GPU, display, Vulkan, and graphics environment details when available;
- explicitly supplied text logs from existing game, DXVK, or platform tools.

The script does not copy the game executable, replay, INI files, retail assets,
or runtime directory. Repository-local results must be written below the
ignored `graphics-baselines/` directory.

## Prerequisites

- Python 3 from the normal GeneralsX development environment.
- A working GeneralsX or GeneralsXZH runtime containing legally obtained retail
  game files.
- macOS: the built-in `screencapture` command is used by default.
- Linux: provide an installed screenshot command with `--capture-command`.

Do not add generated baselines or proprietary game files to Git.

## Capture an Already-Running Game

Start the game, reproduce a stable camera position, then run the collector.
This macOS Zero Hour example captures the main display:

```bash
python3 scripts/qa/capture-graphics-baseline.py \
  --game zero-hour \
  --runtime-dir "$HOME/GeneralsX/GeneralsZH" \
  --title "GeneralsXZH" \
  --resolution 1920x1080-windowed \
  --scene twilight-flame-start \
  --output-dir graphics-baselines
```

On Linux, use a screenshot tool already installed on the host. The command is
split without a shell and must write `{output}`:

```bash
python3 scripts/qa/capture-graphics-baseline.py \
  --game generals \
  --runtime-dir "$HOME/GeneralsX/Generals" \
  --title "GeneralsX" \
  --resolution 1920x1080-windowed \
  --scene tournament-desert-start \
  --output-dir graphics-baselines \
  --capture-command 'gnome-screenshot -f "{output}"'
```

Other tools can be substituted, for example
`spectacle -b -n -o "{output}"` or `grim "{output}"`. Available template
placeholders are shown by `--help`; window-title selection is implemented by
the chosen command, not guessed by the collector.

## Launch a Replay

`--launch` starts the executable in the runtime directory. Repeat
`--game-arg=<value>` for normal engine arguments. When `--replay` is supplied,
the collector appends the existing `-replay <path>` engine option.

```bash
python3 scripts/qa/capture-graphics-baseline.py \
  --game zero-hour \
  --runtime-dir "$HOME/GeneralsX/GeneralsZH" \
  --executable ./GeneralsXZH \
  --replay "$HOME/.local/share/GeneralsX/GeneralsZH/Replays/baseline.rep" \
  --resolution 1920x1080-windowed \
  --scene replay-frame-1800 \
  --output-dir graphics-baselines \
  --launch \
  --capture-delay 60 \
  --game-arg=-win \
  --game-arg=-xres \
  --game-arg=1920 \
  --game-arg=-yres \
  --game-arg=1080 \
  --capture-command 'gnome-screenshot -f "{output}"'
```

Add `--wait-for-exit` when a complete `game-runtime.log` is required. Without
it, the game may remain running after capture and the metadata records that
state. Use a rendered replay, not `-headless`, for screenshot baselines.

## Record Graphics Settings and Existing Logs

The collector automatically checks the runtime directory and the normal
GeneralsX user-data directory for `Options.ini` and `SagePatch.ini`. Supply
additional files explicitly when needed:

```bash
  --options-file "/path/to/Options.ini" \
  --options-file "/path/to/SagePatch.ini"
```

Only recognized graphics values are written to `metadata.json`; the source INI
files are not copied. Add existing text evidence with repeatable
`--evidence-file` options:

```bash
  --evidence-file logs/manual_run.log \
  --evidence-file logs/dxvk.log
```

The tool copies text evidence verbatim and does not infer frame rates from
screenshots or use OCR. Use existing engine/DXVK counters and logs when
performance evidence is required. `-logToCon` is available only in debug builds;
see [Command Line Parameters](../ETC/COMMAND_LINE_PARAMETERS.md).

## Keep Captures Comparable

1. Use the same game variant, replay or map, camera position, scene label, and
   resolution label.
2. Record the same `Options.ini`, `SagePatch.ini`, game arguments, and graphics
   environment.
3. Capture several frames with `--capture-count` and `--capture-interval` when
   animation or particles matter.
4. Compare `metadata.json` before comparing screenshots.
5. Share only the generated screenshots, metadata, and reviewed text logs.
   Never attach the runtime directory, replay, executable, BIG files, maps, or
   other retail assets.

## Validate Metadata Without a Screenshot

`--metadata-only` performs input validation and writes host, Git, executable,
replay, and filtered option metadata without requiring a screenshot tool:

```bash
python3 scripts/qa/capture-graphics-baseline.py \
  --game generals \
  --runtime-dir "$HOME/GeneralsX/Generals" \
  --executable ./GeneralsX \
  --resolution metadata-check \
  --scene startup \
  --output-dir graphics-baselines \
  --metadata-only
```

Missing paths, invalid combinations, unignored repository output directories,
unsupported evidence files, and failed screenshot commands return a nonzero
exit code with an explicit error.
