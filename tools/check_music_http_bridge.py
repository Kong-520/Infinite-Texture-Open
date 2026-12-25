"""Execute the injected music HTTP bridge script with a mocked Native port."""
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def main():
    result = subprocess.run(["node", str(ROOT / "tools/tests/music_http_bridge.mjs")], capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    print(result.stdout.strip())


if __name__ == "__main__":
    main()
