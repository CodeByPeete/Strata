"""Check the optional procedural asset tool without touching a game project."""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(__file__).resolve().parents[1]
tool = root / "Games" / "BuildArcade.py"
with tempfile.TemporaryDirectory(dir=Path.cwd()) as work:
    output = Path(work) / "Arcade"
    command = [sys.executable, "-B", str(tool), str(output)]
    subprocess.run(command, cwd=work, check=True)
    for game in ["Bloomfold", "Duskwing", "Switchback", "Driftglass"]:
        for folder in ["Models", "Audio"]:
            authored = root / "Games" / game / folder
            generated = output / game / folder
            expected = {p.name for p in authored.iterdir()}
            if not expected or expected != {p.name for p in generated.iterdir() if p.stat().st_size}:
                raise RuntimeError(f"Unexpected output for {game} {folder}")
    sentinel = output / "Bloomfold" / "Models" / "Pip.glb"
    sentinel.write_bytes(b"existing project")
    retry = subprocess.run(command, cwd=work, capture_output=True)
    if retry.returncode != 2 or sentinel.read_bytes() != b"existing project":
        raise RuntimeError("Asset rebuild did not preserve an existing output directory")
