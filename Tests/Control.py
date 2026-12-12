"""Public editor protocol, in-memory play and exported game integration tests."""
import contextlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

EDITOR, GAME, GROUP = sys.argv[1:]
GAME = Path(GAME)


class ControlTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(dir=Path.cwd())
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.project = self.root / "Game project"
        self.path = self.project / "Scenes/Main.scene.json"

    def run_editor(self, *args, fail=False):
        result = subprocess.run([EDITOR, "--project", self.project, *args], cwd=self.root,
                                text=True, capture_output=True, timeout=30)
        self.assertEqual(result.returncode, int(fail), result.stderr)
        if fail:
            self.assertTrue(result.stderr)
        return result.stdout

    @contextlib.contextmanager
    def connect(self, mode="--rpc", new=True):
        if new:
            self.run_editor("--new")
        with subprocess.Popen([EDITOR, "--project", self.project, mode, "--width", "480", "--height", "320"],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, cwd=self.root,
                              text=True, encoding="utf-8") as process:
            self.process = process
            self.serial = 0
            try:
                yield
            finally:
                process.stdin.close()
                self.assertEqual(process.wait(timeout=10), 0)

    def send(self, value):
        print(value if isinstance(value, str) else json.dumps(value), file=self.process.stdin, flush=True)

    def receive(self):
        return json.loads(self.process.stdout.readline())

    def call(self, method, error=None, **params):
        self.serial += 1
        self.send(dict(jsonrpc="2.0", method=method, id=self.serial, params=params))
        result = self.receive()
        self.assertEqual(result["id"], self.serial)
        self.assertEqual(result["jsonrpc"], "2.0")
        if error is not None:
            self.assertEqual(result["error"]["code"], error, result)
        else:
            self.assertNotIn("error", result)
            return result["result"]

    def test_protocol(self):
        with self.connect():
            for value, code in [("{", -32700), ([], -32600), (7, -32600), ("x"*4194305, -32600)]:
                self.send(value)
                self.assertEqual(self.receive()["error"]["code"], code)
            self.call("bad", -32601)
            self.call("entity.get", -32602, id=-1)
            self.call("entity.get", -32602, id="1")
            self.call("entity.get", -32602, id=1, field="Name")
            self.call("entity.get", -32602)
            self.call("entity.get", -32000, id=42)
            self.send([dict(jsonrpc="2.0", method="project.info"),
                       dict(jsonrpc="2.0", id="a", method="entity.list", params=dict(name="Cube"))])
            self.assertEqual(self.receive(), [dict(id="a", jsonrpc="2.0", result=[dict(ID=3, Name="Cube")])])
            self.assertGreaterEqual(len(self.call("rpc.discover")), 20)
        self.run_editor("--rpc", "--mcp", fail=True)
        self.run_editor("--rpc", "--simulate", "4", fail=True)

    def test_mcp(self):
        with self.connect("--mcp"):
            self.call("tools/list", -32002)
            reply = self.call("initialize", protocolVersion="2025-06-18", capabilities={}, clientInfo={})
            self.assertIn("tools", reply["capabilities"])
            self.send(dict(jsonrpc="2.0", method="notifications/initialized"))
            self.assertTrue(any(tool["name"] == "play.step" for tool in self.call("tools/list")["tools"]))
            self.assertTrue(self.call("tools/call", name="play.step", arguments={"ticks": 1})["isError"])
            self.call("tools/call", name="play.start")
            result = self.call("tools/call", name="play.step", arguments={"ticks": 20})
            self.assertEqual(json.loads(result["content"][0]["text"])["tick"], 20)

    def test_history(self):
        with self.connect():
            initial = self.path.read_bytes()
            self.call("scene.patch", -32000, operations=[dict(op="test", path="/Entities/0/ID", value=8)])
            self.assertFalse(self.call("project.info")["canUndo"])
            self.call("prefab.spawn", -32000, path="../outside.json")
            prefab = self.project / "Prefabs/Seed.prefab.json"
            prefab.write_text('{"Name":"Seed","Mesh":{"Source":"Sphere"}}')
            self.assertEqual(self.call("prefab.spawn", path="Prefabs/Seed.prefab.json")["selected"], 4)
            self.call("entity.delete", id=4)
            self.assertEqual(self.call("edit.undo")["selected"], 4)
            self.assertFalse(self.call("edit.undo")["dirty"])
            self.assertEqual(self.call("edit.redo")["entities"], 4)
            self.assertFalse(self.call("entity.create", name="New")["canRedo"])
            self.call("scene.reload", -32000)
            self.assertEqual(initial, self.path.read_bytes())
            self.call("scene.save")
            saved = self.path.read_bytes()
            self.assertNotEqual(initial, saved)
            self.call("edit.undo")
            self.path.write_bytes(initial)
            self.call("scene.save", -32000)
            self.assertEqual(self.path.read_bytes(), initial)
            self.assertFalse(self.call("scene.reload", discard=True)["canUndo"])

    def test_hierarchy(self):
        with self.connect():
            self.call("entity.create", name="Rig")
            self.call("entity.reparent", id=3, parent=4)
            self.call("entity.reparent", -32000, id=4, parent=3)
            self.assertEqual(self.call("entity.get", id=3)["Parent"], 4)
            path = "Prefabs/Rig.prefab.json"
            self.call("prefab.save", -32000, id=4, path="../outside.prefab.json")
            self.call("prefab.save", id=4, path=path)
            saved = (self.project / path).read_bytes()
            self.call("prefab.save", -32000, id=3, path=path)
            self.assertEqual((self.project / path).read_bytes(), saved)
            self.assertEqual(self.call("prefab.spawn", path=path)["entities"], 6)
            self.assertEqual(self.call("entity.duplicate", id=4)["entities"], 8)
            self.assertEqual(self.call("entity.delete", id=4)["entities"], 6)
            self.assertEqual(self.call("edit.undo")["entities"], 8)
            self.call("entity.reparent", id=3, parent=0)
            self.assertEqual(self.call("entity.delete", id=4)["entities"], 7)
            self.assertEqual(self.call("entity.get", id=3)["Parent"], 0)

    def test_seed(self):
        with self.connect():
            script = self.project / "Scripts/Dice.lua"
            script.write_text("""local first = math.random(100000)
function on_update(self)
    scene.set(self,"transform",{position={first,math.random(100000),0}})
end""")
            self.call("scene.patch", operations=[dict(op="add", path="/Entities/2/Script",
                                                      value=dict(Source="Scripts/Dice.lua"))])
            self.call("entity.duplicate", id=3)
            self.call("scene.save")
            for bad in [0, -1, 2147483648]:
                self.call("play.start", -32602, seed=bad)
            states = []
            for seed in [692, 12, 692]:
                self.call("play.start", seed=seed)
                self.call("play.step", ticks=19)
                states.append(self.call("scene.get"))
                self.call("play.stop")
            self.assertEqual(states[0], states[2])
            self.assertNotEqual(states[0], states[1])
            self.assertNotEqual(states[0]["Entities"][2]["Transform"], states[0]["Entities"][3]["Transform"])
        self.assertEqual(states[0], json.loads(self.run_editor("--seed", "692", "--simulate", "19")))
        self.run_editor("--seed", "0", "--simulate", "1", fail=True)

    def test_hud(self):
        with self.connect():
            script = self.project / "Scripts/Hud.lua"
            patch = [dict(op="add", path="/Entities/2/Script", value=dict(Source="Scripts/Hud.lua"))]
            for bad in ['scene.pause_physics(0)', 'hud.text(0,0,20,"x",{0,1,1},"bad")', 'hud.circle(0,0,-1,{0,1,1})',
                        'hud.line(0,0,0,1,1,{1,2,1})', 'hud.rect(0,0,0,0,{1,0})',
                        'hud.rect(0/0,0,1,1,{1,1,1})', 'for i=1,2049 do hud.circle(0,0,1,{1,1,1}) end',
                        'hud.text(0,0,1,string.rep("x",16385),{1,1,1})']:
                script.write_text(bad)
                self.call("scene.patch", -32000, operations=patch)
            script.write_text('function on_update() hud.text(5,5,20,"tick",{1,1,1}) end')
            self.call("scene.patch", operations=patch)
            self.call("play.start")
            self.call("play.step", ticks=60)
            self.assertEqual(self.call("hud.read"), dict(labels=["tick"], commands=1))
            self.call("scene.save", -32000)
            self.call("play.stop")
            self.assertEqual(self.call("hud.read")["commands"], 0)
            self.assertNotIn("Hud", self.call("scene.get"))
            script.write_text('function on_update() error("intentional") end')
            self.call("play.start")
            self.call("play.step", -32000, ticks=1)
            self.assertFalse(self.call("project.info")["playing"])

    def test_driftglass(self):
        shutil.copytree(GAME, self.project)
        def event(tick, key, down=True):
            return dict(Tick=tick, Key=key, Down=down)
        with self.connect(new=False):
            self.call("scene.patch", operations=[
                dict(op="test", path="/Entities/2/Name", value="Match"),
                dict(op="replace", path="/Entities/2/Script/Properties/FirstTo", value=1)])
            self.call("play.start")
            self.assertIn("SPACE   /   SERVE", self.call("hud.read")["labels"])
            self.call("play.step", -32602, ticks=2, events=[event(0, 32), event(2, 68)])
            self.assertEqual(self.call("project.info")["tick"], 0)
            self.call("play.step", ticks=15, events=[event(0, 32), event(10, 80)])
            paused = self.call("entity.get", id=6)["Transform"]
            self.call("play.step", ticks=30)
            self.assertEqual(self.call("entity.get", id=6)["Transform"], paused)
            self.assertGreater(paused["Position"][0], 1)
            self.call("play.step", ticks=1, events=[event(0, 80, False)])
            self.call("play.step", ticks=230, events=[event(0, 80)])
            resumed = self.call("scene.get")
            self.call("play.stop")
            self.call("play.start")
            self.call("play.step", ticks=240, events=[event(0, 32)])
            self.assertEqual(self.call("scene.get"), resumed)
            self.call("play.stop")
            self.call("play.start")
            # Switch to local play. Slide the second striker up and serve along the lower edge.
            events = [event(0, 258), event(1, 32), event(1, 87), event(2, 265), event(42, 265, False)]
            self.call("play.step", ticks=92, events=events)
            labels = self.call("hud.read")["labels"]
            self.assertIn("TIDE WINS", labels)
            self.assertIn("FLARE  /  PLAYER 2", labels)
            self.call("play.step", ticks=1, events=[event(0, 82)])
            self.assertIn("SPACE   /   SERVE", self.call("hud.read")["labels"])
            self.call("play.stop")
            self.assertEqual(self.call("entity.get", id=6)["Transform"]["Position"][0], 0)
            self.call("game.export", path="Published")
            self.call("game.export", -32602, path="Published")
            self.call("game.export", -32000, path=str(self.project / "nested"))
            self.assertFalse((self.project / "nested").exists())
            self.call("scene.save")
        (self.root / "keys.json").write_text(json.dumps(events))
        args = ["--simulate", "92", "--input", "keys.json"]
        expected = self.run_editor(*args)
        self.project.rename(self.root / "Moved")
        game = self.root / "Published" / ("Game" + EDITOR.suffix)
        self.assertEqual(expected, subprocess.check_output([game, *args], text=True, cwd=self.root))
        self.assertNotEqual(subprocess.run([game, "--rpc"], cwd=self.root, stdin=subprocess.DEVNULL).returncode, 0)
        self.assertTrue((game.parent / "Fonts/Inter-SemiBold.ttf").is_file())
        self.assertFalse((game.parent / "EditorAssets").exists())

    def test_render(self):
        shutil.copytree(GAME, self.project)
        with self.connect(new=False):
            self.call("play.start")
            self.call("play.step", ticks=15, events=[dict(Tick=0, Key=32, Down=True)])
            self.call("frame.capture", -32602, path=str(self.project / "oops.png"))
            self.assertFalse((self.project / "oops.png").exists())
            self.call("frame.capture", -32602, path="bad.txt")
            self.call("frame.capture", path="a.png")
            data = (self.root / "a.png").read_bytes()
            self.assertTrue(data.startswith(b"\x89PNG"))
            self.call("frame.capture", -32602, path="a.png")
            self.call("frame.capture", -32602, path="missing/../a.png")
            self.assertEqual(data, (self.root / "a.png").read_bytes())
            self.call("frame.profile", -32602, samples=0)
            profile = self.call("frame.profile", samples=5)
            self.assertGreater(profile["instances"], profile["draws"])
            self.assertGreaterEqual(profile["p95Ms"], profile["p50Ms"])
            self.assertGreater(profile["localLights"], 0)


if __name__ == "__main__":
    EDITOR = Path(EDITOR)
    unittest.main(argv=[sys.argv[0], "ControlTests.test_" + GROUP])
