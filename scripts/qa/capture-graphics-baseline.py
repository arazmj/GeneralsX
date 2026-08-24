#!/usr/bin/env python3
"""Capture reproducible GeneralsX graphics baseline evidence.

The dependency-free workflow records screenshots, filtered graphics options,
host and Git metadata, and contributor-selected text logs. Run with --help for
the complete Generals and Zero Hour command-line interface.
"""

import argparse
import hashlib
import json
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, Iterable, List, Optional, Sequence, Tuple


GRAPHICS_OPTION_KEYS = {
    "antialiasing",
    "anisotropylevel",
    "buildingocclusion",
    "dynamiclod",
    "extraanimations",
    "fpslimit",
    "framespersecondlimit",
    "gamma",
    "heateffects",
    "idealstaticgamelod",
    "maxcameraheight",
    "maxparticlecount",
    "mincameraheight",
    "resolution",
    "showsoftwateredge",
    "showtrees",
    "staticgamelod",
    "terraindrawdistancescale",
    "texturefilter",
    "texturereduction",
    "usecloudmap",
    "usefpslimit",
    "uselightmap",
    "useshadowdecals",
    "useshadowvolumes",
}

GRAPHICS_ENVIRONMENT_KEYS = (
    "DISPLAY",
    "WAYLAND_DISPLAY",
    "XDG_SESSION_TYPE",
    "SDL_VIDEODRIVER",
    "DXVK_CONFIG_FILE",
    "DXVK_HUD",
    "DXVK_LOG_LEVEL",
    "MESA_VK_DEVICE_SELECT",
    "VK_DRIVER_FILES",
    "VK_ICD_FILENAMES",
)

TEXT_EVIDENCE_SUFFIXES = {
    "",
    ".csv",
    ".json",
    ".log",
    ".md",
    ".txt",
}


class BaselineError(Exception):
    """Raised for an explicit, contributor-actionable workflow error."""


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Capture screenshots, filtered graphics settings, host metadata, and "
            "existing text logs for a GeneralsX graphics baseline."
        )
    )
    parser.add_argument(
        "--game",
        required=True,
        choices=("generals", "zero-hour"),
        help="Game variant under test.",
    )
    parser.add_argument(
        "--runtime-dir",
        required=True,
        type=Path,
        help="Runtime/game directory containing the contributor's local installation.",
    )
    identity = parser.add_mutually_exclusive_group(required=True)
    identity.add_argument(
        "--executable",
        type=Path,
        help="Game executable, absolute or relative to --runtime-dir.",
    )
    identity.add_argument(
        "--title",
        help="Title of an already-running game window for capture-command templates.",
    )
    parser.add_argument(
        "--resolution",
        required=True,
        help="Human-readable resolution label, for example 1920x1080-windowed.",
    )
    parser.add_argument(
        "--scene",
        required=True,
        help="Stable scene label, for example zh-twilight-flame-start.",
    )
    parser.add_argument(
        "--output-dir",
        required=True,
        type=Path,
        help="Ignored repository directory or a directory outside the repository.",
    )
    parser.add_argument(
        "--replay",
        type=Path,
        help="Optional replay to record and pass as '-replay <path>' when launching.",
    )
    parser.add_argument(
        "--options-file",
        action="append",
        default=[],
        type=Path,
        help="Options.ini, SagePatch.ini, or another INI to filter (repeatable).",
    )
    parser.add_argument(
        "--evidence-file",
        action="append",
        default=[],
        type=Path,
        help="Existing text log/evidence file to copy (repeatable).",
    )
    parser.add_argument(
        "--capture-command",
        help=(
            "Screenshot command template. It must contain {output}; supported "
            "placeholders also include {title}, {game}, {resolution}, {scene}, "
            "and {runtime_dir}. The command is split without a shell."
        ),
    )
    parser.add_argument(
        "--capture-count",
        type=int,
        default=1,
        help="Number of screenshots to capture (default: 1).",
    )
    parser.add_argument(
        "--capture-interval",
        type=float,
        default=1.0,
        help="Seconds between screenshots (default: 1).",
    )
    parser.add_argument(
        "--capture-delay",
        type=float,
        default=0.0,
        help="Seconds to wait before the first screenshot (default: 0).",
    )
    parser.add_argument(
        "--launch",
        action="store_true",
        help="Launch --executable from --runtime-dir before capture.",
    )
    parser.add_argument(
        "--wait-for-exit",
        action="store_true",
        help="After capture, wait for a launched game to exit and finalize its log.",
    )
    parser.add_argument(
        "--game-arg",
        action="append",
        default=[],
        help="Argument passed to a launched game (repeatable).",
    )
    parser.add_argument(
        "--metadata-only",
        action="store_true",
        help="Validate inputs and write metadata without taking a screenshot.",
    )
    return parser.parse_args(argv)


def is_relative_to(path: Path, parent: Path) -> bool:
    try:
        path.relative_to(parent)
        return True
    except ValueError:
        return False


def resolve_existing_path(path: Path, base: Optional[Path], description: str) -> Path:
    candidate = path.expanduser()
    if not candidate.is_absolute() and base is not None:
        candidate = base / candidate
    candidate = candidate.resolve()
    if not candidate.exists():
        raise BaselineError(f"{description} does not exist: {candidate}")
    return candidate


def validate_args(args: argparse.Namespace, repo_root: Path) -> Dict[str, Any]:
    runtime_dir = resolve_existing_path(args.runtime_dir, None, "Runtime directory")
    if not runtime_dir.is_dir():
        raise BaselineError(f"Runtime directory is not a directory: {runtime_dir}")

    executable = None
    if args.executable:
        executable = resolve_existing_path(args.executable, runtime_dir, "Executable")
        if not executable.is_file():
            raise BaselineError(f"Executable is not a file: {executable}")

    if args.title is not None and not args.title.strip():
        raise BaselineError("--title must not be empty")
    if args.launch and executable is None:
        raise BaselineError("--launch requires --executable")
    if args.wait_for_exit and not args.launch:
        raise BaselineError("--wait-for-exit requires --launch")
    if args.metadata_only and args.launch:
        raise BaselineError("--metadata-only cannot be combined with --launch")
    if args.launch and not os.access(executable, os.X_OK):
        raise BaselineError(f"Executable is not runnable: {executable}")

    replay = None
    if args.replay:
        replay = resolve_existing_path(args.replay, runtime_dir, "Replay")
        if not replay.is_file():
            raise BaselineError(f"Replay is not a file: {replay}")

    if args.capture_count < 1:
        raise BaselineError("--capture-count must be at least 1")
    if args.capture_interval < 0 or args.capture_delay < 0:
        raise BaselineError("Capture delays and intervals must not be negative")
    if args.capture_command and "{output}" not in args.capture_command:
        raise BaselineError("--capture-command must contain the {output} placeholder")

    output_dir = args.output_dir.expanduser().resolve()
    if is_relative_to(output_dir, runtime_dir):
        raise BaselineError("--output-dir must not be inside the runtime/game directory")
    if is_relative_to(output_dir, repo_root):
        ignore_probe = output_dir / "graphics-baseline-ignore-check"
        ignored = subprocess.run(
            [
                "git",
                "-C",
                str(repo_root),
                "check-ignore",
                "-q",
                "--no-index",
                str(ignore_probe),
            ],
            check=False,
        )
        if ignored.returncode != 0:
            raise BaselineError(
                "Repository-local --output-dir is not ignored; use graphics-baselines/ "
                "or a directory outside the repository"
            )

    options_files = []
    for path in args.options_file:
        resolved = resolve_existing_path(path, runtime_dir, "Options file")
        if not resolved.is_file():
            raise BaselineError(f"Options file is not a file: {resolved}")
        options_files.append(resolved)

    evidence_files = []
    for path in args.evidence_file:
        resolved = resolve_existing_path(path, runtime_dir, "Evidence file")
        if not resolved.is_file():
            raise BaselineError(f"Evidence file is not a file: {resolved}")
        if resolved.suffix.lower() not in TEXT_EVIDENCE_SUFFIXES:
            raise BaselineError(
                f"Evidence must be a text log, not a game asset: {resolved.name}"
            )
        evidence_files.append(resolved)

    return {
        "runtime_dir": runtime_dir,
        "executable": executable,
        "replay": replay,
        "output_dir": output_dir,
        "options_files": options_files,
        "evidence_files": evidence_files,
    }


def slugify(value: str) -> str:
    slug = re.sub(r"[^a-zA-Z0-9._-]+", "-", value.strip()).strip("-._")
    return slug[:80] or "unnamed"


def create_run_dir(output_dir: Path, args: argparse.Namespace) -> Path:
    output_dir.mkdir(parents=True, exist_ok=True)
    timestamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    base_name = "-".join(
        (timestamp, slugify(args.game), slugify(args.resolution), slugify(args.scene))
    )
    run_dir = output_dir / base_name
    suffix = 2
    while run_dir.exists():
        run_dir = output_dir / f"{base_name}-{suffix}"
        suffix += 1
    run_dir.mkdir()
    return run_dir


def command_output(command: Sequence[str], timeout: float = 8.0) -> Optional[str]:
    if shutil.which(command[0]) is None:
        return None
    try:
        result = subprocess.run(
            command,
            check=False,
            capture_output=True,
            text=True,
            timeout=timeout,
        )
    except (OSError, subprocess.TimeoutExpired):
        return None
    output = "\n".join(part.strip() for part in (result.stdout, result.stderr) if part.strip())
    if not output:
        return None
    return output[:20000]


def git_metadata(repo_root: Path) -> Dict[str, Any]:
    def git(*arguments: str) -> Optional[str]:
        return command_output(("git", "-C", str(repo_root), *arguments))

    status = git("status", "--short")
    return {
        "sha": git("rev-parse", "HEAD"),
        "branch": git("branch", "--show-current"),
        "dirty": bool(status),
        "status": status or "",
    }


def host_metadata() -> Dict[str, Any]:
    system = platform.system()
    metadata: Dict[str, Any] = {
        "system": system,
        "release": platform.release(),
        "version": platform.version(),
        "machine": platform.machine(),
        "python": platform.python_version(),
        "environment": {
            key: os.environ[key]
            for key in GRAPHICS_ENVIRONMENT_KEYS
            if os.environ.get(key)
        },
    }

    if system == "Darwin":
        metadata["os_details"] = command_output(("sw_vers",))
        metadata["display_gpu"] = command_output(
            ("system_profiler", "SPDisplaysDataType", "-detailLevel", "mini"),
            timeout=15.0,
        )
    elif system == "Linux":
        metadata["os_details"] = command_output(("uname", "-a"))
        metadata["vulkan"] = command_output(("vulkaninfo", "--summary"))
        lspci = command_output(("lspci", "-nnk"))
        if lspci:
            blocks = re.split(r"(?m)(?=^[0-9a-fA-F]{2}:[0-9a-fA-F]{2}\\.)", lspci)
            gpu_blocks = [
                block.strip()
                for block in blocks
                if re.search(r"VGA compatible|3D controller|Display controller", block)
            ]
            metadata["gpu"] = "\n\n".join(gpu_blocks) or None
        if os.environ.get("DISPLAY"):
            metadata["display"] = command_output(("xrandr", "--current"))
        elif os.environ.get("WAYLAND_DISPLAY"):
            metadata["display"] = command_output(("wlr-randr",))
    return metadata


def default_user_data_dir(game: str) -> Optional[Path]:
    game_dir = "Generals" if game == "generals" else "GeneralsZH"
    if platform.system() == "Darwin":
        return Path.home() / "Library" / "Application Support" / "GeneralsX" / game_dir
    if platform.system() == "Linux":
        data_home = Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local" / "share"))
        return data_home / "GeneralsX" / game_dir
    return None


def find_options_files(
    args: argparse.Namespace, validated: Dict[str, Any]
) -> List[Tuple[Path, str]]:
    candidates: List[Tuple[Path, str]] = [
        (path, "explicit") for path in validated["options_files"]
    ]
    runtime_dir = validated["runtime_dir"]
    user_data_dir = default_user_data_dir(args.game)
    candidates.extend(
        (runtime_dir / name, "runtime")
        for name in ("Options.ini", "SagePatch.ini")
    )
    if user_data_dir is not None:
        candidates.extend(
            (user_data_dir / name, "user_data")
            for name in ("Options.ini", "SagePatch.ini")
        )

    unique: List[Tuple[Path, str]] = []
    seen = set()
    for candidate, source in candidates:
        resolved = candidate.expanduser().resolve()
        if resolved.is_file() and resolved not in seen:
            seen.add(resolved)
            unique.append((resolved, source))
    return unique


def filtered_graphics_options(path: Path) -> Dict[str, str]:
    values: Dict[str, str] = {}
    try:
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError as exc:
        raise BaselineError(f"Unable to read options file {path}: {exc}") from exc
    for line in lines:
        content = line.split(";", 1)[0].split("#", 1)[0].strip()
        if "=" not in content:
            continue
        key, value = (part.strip() for part in content.split("=", 1))
        if key.lower() in GRAPHICS_OPTION_KEYS:
            values[key] = value
    return values


def file_fingerprint(path: Path) -> Dict[str, Any]:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return {
        "name": path.name,
        "size_bytes": path.stat().st_size,
        "sha256": digest.hexdigest(),
    }


def copy_evidence(paths: Iterable[Path], run_dir: Path) -> List[Dict[str, Any]]:
    evidence_dir = run_dir / "evidence"
    copied = []
    for source in paths:
        evidence_dir.mkdir(exist_ok=True)
        destination = evidence_dir / slugify(source.name)
        suffix = 2
        while destination.exists():
            destination = evidence_dir / f"{source.stem}-{suffix}{source.suffix}"
            suffix += 1
        shutil.copy2(source, destination)
        item = file_fingerprint(destination)
        item["source_name"] = source.name
        item["path"] = str(destination.relative_to(run_dir))
        copied.append(item)
    return copied


def capture_command(
    args: argparse.Namespace, validated: Dict[str, Any], output: Path
) -> Tuple[List[str], str]:
    if args.capture_command:
        values = {
            "output": str(output),
            "title": args.title or "",
            "game": args.game,
            "resolution": args.resolution,
            "scene": args.scene,
            "runtime_dir": str(validated["runtime_dir"]),
        }
        try:
            rendered = args.capture_command.format(**values)
        except KeyError as exc:
            raise BaselineError(
                f"Unknown screenshot command placeholder: {exc.args[0]}"
            ) from exc
        command = shlex.split(rendered)
        if not command:
            raise BaselineError("--capture-command rendered to an empty command")
        return command, args.capture_command

    if platform.system() == "Darwin" and shutil.which("screencapture"):
        return ["screencapture", "-x", "-o", "-m", str(output)], "macOS screencapture"

    raise BaselineError(
        "No default screenshot tool is available; provide --capture-command "
        "with a {output} placeholder"
    )


def take_screenshots(
    args: argparse.Namespace, validated: Dict[str, Any], run_dir: Path
) -> List[Dict[str, Any]]:
    screenshots = []
    if args.capture_delay:
        time.sleep(args.capture_delay)
    for index in range(1, args.capture_count + 1):
        output = run_dir / f"screenshot-{index:03d}.png"
        command, method = capture_command(args, validated, output)
        try:
            result = subprocess.run(
                command,
                cwd=validated["runtime_dir"],
                check=False,
                capture_output=True,
                text=True,
            )
        except OSError as exc:
            raise BaselineError(f"Screenshot command failed to start: {exc}") from exc
        if result.returncode != 0:
            details = (result.stderr or result.stdout).strip()
            raise BaselineError(
                f"Screenshot command failed with exit code {result.returncode}: {details}"
            )
        if not output.is_file() or output.stat().st_size == 0:
            raise BaselineError(
                f"Screenshot command succeeded but did not create a non-empty file: {output}"
            )
        item = file_fingerprint(output)
        item.update({"path": output.name, "method": method})
        screenshots.append(item)
        if index != args.capture_count and args.capture_interval:
            time.sleep(args.capture_interval)
    return screenshots


def launch_game(
    args: argparse.Namespace, validated: Dict[str, Any], run_dir: Path
) -> Tuple[subprocess.Popen, List[str]]:
    command = [str(validated["executable"]), *args.game_arg]
    if validated["replay"]:
        command.extend(("-replay", str(validated["replay"])))
    runtime_log = run_dir / "game-runtime.log"
    log_handle = runtime_log.open("wb")
    try:
        process = subprocess.Popen(
            command,
            cwd=validated["runtime_dir"],
            stdout=log_handle,
            stderr=subprocess.STDOUT,
            start_new_session=True,
        )
    except OSError as exc:
        log_handle.close()
        raise BaselineError(f"Unable to launch game: {exc}") from exc
    log_handle.close()
    return process, command


def write_metadata(run_dir: Path, metadata: Dict[str, Any]) -> None:
    path = run_dir / "metadata.json"
    path.write_text(json.dumps(metadata, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def run(args: argparse.Namespace) -> Path:
    repo_root = Path(__file__).resolve().parents[2]
    validated = validate_args(args, repo_root)
    run_dir = create_run_dir(validated["output_dir"], args)
    options_files = find_options_files(args, validated)

    metadata: Dict[str, Any] = {
        "schema_version": 1,
        "status": "in_progress",
        "captured_at_utc": datetime.now(timezone.utc).isoformat(),
        "game": args.game,
        "resolution_label": args.resolution,
        "scene_label": args.scene,
        "runtime_directory_name": validated["runtime_dir"].name,
        "identity": {
            "executable": (
                file_fingerprint(validated["executable"])
                if validated["executable"]
                else None
            ),
            "window_title": args.title,
        },
        "replay": (
            file_fingerprint(validated["replay"]) if validated["replay"] else None
        ),
        "launch": {
            "requested": args.launch,
            "game_args": args.game_arg,
            "replay_argument_added": bool(args.launch and validated["replay"]),
        },
        "git": git_metadata(repo_root),
        "host": host_metadata(),
        "graphics_options": [
            {
                "file_name": path.name,
                "file_sha256": file_fingerprint(path)["sha256"],
                "source": source,
                "values": filtered_graphics_options(path),
            }
            for path, source in options_files
        ],
        "screenshots": [],
        "evidence": [],
    }
    write_metadata(run_dir, metadata)

    process = None
    try:
        if args.launch:
            process, command = launch_game(args, validated, run_dir)
            recorded_command = [Path(command[0]).name, *args.game_arg]
            if validated["replay"]:
                recorded_command.extend(("-replay", validated["replay"].name))
            metadata["launch"].update(
                {
                    "command": recorded_command,
                    "pid": process.pid,
                    "runtime_log": "game-runtime.log",
                }
            )

        metadata["evidence"] = copy_evidence(validated["evidence_files"], run_dir)

        if args.metadata_only:
            metadata["status"] = "metadata_only"
        else:
            metadata["screenshots"] = take_screenshots(args, validated, run_dir)
            metadata["status"] = "captured"

        if process is not None:
            return_code = process.poll()
            if return_code is not None and return_code != 0:
                raise BaselineError(
                    f"Launched game exited before completion with code {return_code}"
                )
            if args.wait_for_exit:
                exit_code = process.wait()
                metadata["launch"]["exit_code"] = exit_code
                metadata["launch"]["process_status"] = "exited"
                if exit_code != 0:
                    raise BaselineError(
                        f"Launched game exited with code {exit_code}"
                    )
            else:
                metadata["launch"]["process_status"] = (
                    "exited" if process.poll() is not None else "running_after_capture"
                )
        write_metadata(run_dir, metadata)
        return run_dir
    except BaselineError:
        metadata["status"] = "failed"
        if process is not None:
            metadata["launch"]["process_status"] = (
                "exited" if process.poll() is not None else "running_after_failure"
            )
        write_metadata(run_dir, metadata)
        raise


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    try:
        run_dir = run(args)
    except (BaselineError, OSError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    print(f"Graphics baseline written to: {run_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
