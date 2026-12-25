"""Shared host test environment helpers for WSL C++ and Rust verification."""
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "host"


def wsl_path(path: Path) -> str:
    return "/mnt/" + path.drive[0].lower() + path.as_posix()[2:]


def run(*arguments: str) -> str:
    result = subprocess.run(["wsl", "-d", "Ubuntu-24.04", "--", *arguments], capture_output=True)
    if result.returncode:
        raise RuntimeError(
            result.stdout.decode("utf-8", errors="replace") +
            result.stderr.decode("utf-8", errors="replace")
        )
    return result.stdout.decode("utf-8")
