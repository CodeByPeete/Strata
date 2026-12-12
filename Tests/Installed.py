"""Install to an isolated directory and run the complete, relocated distribution."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


CMAKE, CONFIG = sys.argv[1:]
SUFFIX = ".exe" if sys.platform == "win32" else ""


class InstalledTests(unittest.TestCase):
    def run_tool(self, *args, fail=False):
        result = subprocess.run(args, cwd=self.temp, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                stdin=subprocess.DEVNULL, timeout=30)
        self.assertEqual(result.returncode, int(fail), result.stderr.decode(errors="replace"))
        if fail:
            self.assertTrue(result.stderr)
        return result.stdout

    def test_relocation(self):
        with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
            self.temp = Path(temp)
            staging = self.temp / "Install"
            package = self.temp / "Engine with spaces"
            self.run_tool(CMAKE, "--install", Path.cwd(), "--prefix", staging, "--config", CONFIG)
            staging.rename(package)
            editor = package / ("StrataEditor" + SUFFIX)
            player = package / ("StrataPlayer" + SUFFIX)
            self.assertFalse((package / "DevelopmentProject.txt").exists())
            self.run_tool(editor, "--check")
            self.assertEqual(self.run_tool(editor, "--simulate", "8"), self.run_tool(player, "--simulate", "8"))
            for title in ["Duskwing", "Bloomfold", "Switchback", "Driftglass"]:
                with self.subTest(game=title):
                    self.assertTrue((package / "EditorAssets/Games" / (title + ".png")).is_file())
                    project = package / "Games" / title
                    output = self.temp / title
                    self.run_tool(editor, "--project", project, "--check", "--export", output)
                    self.run_tool(editor, "--project", project, "--export", output, fail=True)
                    for resource in ["Fonts/Inter-SemiBold.ttf", "Shaders/Hud.frag.spv", "Licenses/Inter.txt",
                                     "Licenses/enet.txt", "Project/Credits.md"]:
                        self.assertTrue((output / resource).is_file(), resource)
                    for resource in ["EditorAssets", "StrataEditor" + SUFFIX, "DevelopmentProject.txt"]:
                        self.assertFalse((output / resource).exists(), resource)
                    keys = self.temp / "input.json"
                    keys.write_text(json.dumps([dict(Tick=0, Key=257 if title == "Switchback" else 32, Down=True)]))
                    args = ["--simulate", "120", "--input", keys, "--seed", "73"]
                    expected = self.run_tool(player, "--project", project, *args)
                    project.rename(self.temp / ("Moved " + title))
                    game = output / ("Game" + SUFFIX)
                    self.assertEqual(self.run_tool(game, *args), expected)
                    self.run_tool(game, "--mcp", fail=True)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
