#!/usr/bin/env python3
"""The test suite's own test: a stand-in for the game passes, fails, crashes, hangs or is killed, and the suite must notice each. Seconds, no game needed."""
import getpass
import json
import os
import signal
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))

import run_tests  # noqa: E402
from suite import cases as kinds  # noqa: E402
from suite import system  # noqa: E402

GOOD = "1111111111111111/2222222222222222"
# What it does stands in FAKE: words, done in their order. It counts its starts in the file "starts" of its work folder.
FAKE_GAME = r"""
import os, sys, time
from pathlib import Path
starts = Path(os.environ["FAKE_COUNT"]); n = int(starts.read_text()) + 1 if starts.exists() else 1; starts.write_text(str(n))
players = int(next((a.split("=")[1] for a in sys.argv if a.startswith("--race-players=")), 12))
what = os.environ.get("FAKE", "")
nand = Path("UserData/NAND/title/rksys.dat"); nand.parent.mkdir(parents=True, exist_ok=True)
if Path("ItemFever.exe").exists() or Path("ItemFever").is_file(): nand.with_name("other.dat").write_text("save")  # as the real one
else: nand.write_text("save")
print("[runtime-config]", Path("UserData/Config.toml").resolve(), "loaded", flush=True)
if "MKW100_TEST_FRAME_LIMIT" in os.environ and os.environ["MKW100_TEST_FRAME_LIMIT"] == "60":
    print("[race-oracle] FAIL: no finish after 60 frames, stage 2"); sys.exit(2)
print("[race-oracle] frame 600 trajectory 3333333333333333 lag 0 finished 0/12", flush=True)
if "--boot-menu" in sys.argv and "MKW100_TEST_MENU_KEYS" not in os.environ:  # the start that only makes the settings
    time.sleep(1)
    if "no settings" not in what:
        pul = Path("UserData/NAND/shared2/Pulsar/RetroRewind6/RRGameSettings.pul"); pul.parent.mkdir(parents=True, exist_ok=True); pul.write_bytes(bytes(300))
    time.sleep(60)
if "hang" in what or "--slots" in sys.argv: time.sleep(60)
if "late" in what: time.sleep(0.5)
if "crash" in what and (n <= 2 or "once" not in what): os._exit(7)
print(os.environ.get("FAKE_SAY", ""), flush=True)
if "MKW100_TEST_POSITIONS_FILE" in os.environ:
    import struct
    with open(os.environ["MKW100_TEST_POSITIONS_FILE"], "wb") as file:
        for step in range(250, 370):
            me = (30.0 * max(0, step - 300) if "bump" in what else 0.0, 0.0, 60.0 * step)
            other = (5000.0 if "alone" in what else 50.0, 0.0, 60.0 * 300)
            file.write(struct.pack("<4sIII", b"POS1", step, 2, 2) + b"".join(struct.pack("<6f16x", *at, 60.0, 0.0, 0.0) for at in (me, other)))
if "bad" in what: print("[FATAL] unmapped guest read")
for i in range(players - ("lost" in what)): print(f"[race-oracle] racer {i:2d} place {i + 1:2d} time 1:40.000")
print("[race-oracle] result", "9" * 16 if "other" in what else "1" * 16, "trajectory", "2" * 16)
"""


class SuiteTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.root = Path(self.folder.name).resolve()
        play, data = self.root / "play", self.root / "DATA"
        play.mkdir(), data.mkdir()
        self.program = play / ("WiiCompiled.exe" if system.WINDOWS else "WiiCompiled")
        self.program.write_text("program"), (play / "dsp_coef.bin").write_text("x")
        self.fake = self.root / "fake.py"
        self.fake.write_text(FAKE_GAME)
        real = system.start
        patches = [mock.patch.object(system, "start", lambda command, *rest: real([sys.executable, "-I", str(self.fake), *command[1:]], *rest)),
                   mock.patch.object(system, "running_games", lambda own: []), mock.patch.dict(os.environ, {"FAKE_COUNT": str(self.root / "starts")}),
                   mock.patch("builtins.print")]
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)

    def go(self, *cases, values=None, jobs=1, patience="1", games=("base",)):
        options = run_tests.options_of(["--work", str(self.root / "work"), "--patience", patience])
        builds = {}
        for kind in games:
            play = self.root / ("play" if kind == "base" else f"play-{kind}")
            play.mkdir(exist_ok=True)
            (play / (run_tests.PROGRAMS[kind][0] + self.program.suffix)).write_text("program"), (play / "dsp_coef.bin").write_text("x")
            builds[kind] = run_tests.find_build(kind, play, None, self.root / "DATA")
        out = self.root / "work" / "runs" / str(time.monotonic_ns())
        out.mkdir(parents=True)
        suite = run_tests.Suite(options, builds, {"good": {"all": {"race 1": GOOD}}} if values is None else values, out)
        full = [{"kind": "race", "game": "base", "rounds": ["quick"], "what": "w", "same_as": "good", **case} for case in cases]
        results = suite.run(full, jobs)
        clean = run_tests.Cleaner({"<test folder>": self.root / "work", "<game files>": self.root / "DATA", "<home>": Path.home()})
        return results, run_tests.report(results, builds, "test", 60, clean)

    def test_passes_with_the_right_value(self):
        (result,), text = self.go({"name": "a"})
        self.assertEqual(result.verdict.status, kinds.PASSED)
        self.assertIn("nothing failed", text)
        self.assertRegex(text, r"\| a \| 1 \| 0:00:\d\d \|")

    def test_wrong_value_fails_and_the_round_goes_on(self):
        (a, b), text = self.go({"name": "a", "env": {"FAKE": "other"}}, {"name": "b"})
        self.assertEqual((a.verdict.status, b.verdict.status), (kinds.FAILED, kinds.PASSED))
        self.assertIsNone(a.again)
        self.assertIn(f"{'9' * 16}/{'2' * 16} instead of {GOOD}", text)

    def test_unknown_value_is_new_not_right(self):
        (result,), text = self.go({"name": "a"}, values={})
        self.assertEqual(result.verdict.status, kinds.NEW)
        self.assertIn(f"race 1 `{GOOD}`", text)

    def test_value_of_another_system_does_not_count(self):
        other = "macos" if system.NAME != "macos" else "windows"
        (result,), _ = self.go({"name": "a"}, values={"good": {other: {"race 1": "x"}}})
        self.assertEqual(result.verdict.status, kinds.NEW)

    def test_crash_stops_and_is_repeated_alone(self):
        (a, b, c), text = self.go({"name": "a"}, {"name": "b", "env": {"FAKE": "crash"}}, {"name": "c"})
        self.assertEqual((a.verdict.status, b.verdict.status, c.verdict.status), (kinds.PASSED, kinds.FAILED, kinds.SKIPPED))
        self.assertEqual(b.again.status, kinds.FAILED)
        self.assertIn("Once more, alone: FAILED", text)
        self.assertIn("the round stopped at b", text)
        self.assertIn("last lines of b.out.txt", text)

    def test_crash_that_does_not_come_back(self):
        (a,), text = self.go({"name": "a", "env": {"FAKE": "crash once"}})  # start 1 made the save, 2 crashes, 3 does not
        self.assertEqual((a.verdict.status, a.again.status), (kinds.FAILED, kinds.PASSED))
        self.assertIn("did not happen again", text)

    def test_killed_in_the_middle(self):
        real = run_tests.Suite.watch

        def watch(suite, running):
            if "hang" in running.game.environment.get("FAKE", "") and b"frame 600" in running.logs[0].read_bytes():
                running.process.kill() if system.WINDOWS else running.process.send_signal(signal.SIGKILL)
                running.process.wait()
            return real(suite, running)
        with mock.patch.object(run_tests.Suite, "watch", watch):
            (a,), _ = self.go({"name": "a", "env": {"FAKE": "hang"}})
        self.assertEqual((a.verdict.status, a.verdict.crash, a.again.status), (kinds.FAILED, True, kinds.FAILED))
        self.assertIn("ended too early", a.verdict.why)

    def test_hang_is_ended(self):
        (a,), _ = self.go({"name": "a", "env": {"FAKE": "hang"}, "minutes": 0.01})
        self.assertIn("still running", a.verdict.why)
        self.assertTrue(a.verdict.crash)

    def test_settings_file_is_waited_for(self):
        """Once the suite went on without it, and the case played another cup."""
        (a,), _ = self.go({"name": "a", "mod_settings": {"0xAB": 108}})
        self.assertEqual(a.verdict.status, kinds.PASSED)
        used = self.root / "work" / "stages" / "base-1" / "UserData" / "NAND" / run_tests.MOD_SETTINGS
        self.assertEqual(used.read_bytes()[run_tests.MOD_SETTINGS_FIRST + 0xAB], 108)

    def test_settings_file_that_never_comes(self):
        with mock.patch.dict(os.environ, {"FAKE": "no settings"}):
            (a,), _ = self.go({"name": "a", "mod_settings": {"0xAB": 108}}, patience="0.01")
        self.assertIn("did not write Retro Rewind's settings file", a.verdict.why)

    def test_online_through_a_host_with_stand_ins(self):
        """The helper that plays the other people never ends by itself."""
        started = time.monotonic()
        (a, b), _ = self.go({"name": "a", "kind": "online", "stand_ins": 11, "want": ["racer 11 place 12"]}, {"name": "b", "kind": "online", "stand_ins": 11, "want": ["not there"]}, jobs=2)
        self.assertEqual((a.verdict.status, b.verdict.status), (kinds.PASSED, kinds.FAILED))
        self.assertIn("not in the log", b.verdict.why)
        self.assertLess(time.monotonic() - started, 30)

    def test_knockout_series(self):
        """Who is out stays out, and who is left keeps everything. A crash stays a crash, whatever the size of the field was."""
        def race(number, racers, *kinds_of):
            rows = [f"[ko-roster] race: racer {i} character {c} vehicle {v} points {p}" for i, (c, v, p) in enumerate(kinds_of)]
            return "\n".join((rows + [f"[local-vs] menu race: course=0x08 racers={racers} raceNumber={number} humanCharacter=1"]) * 2) + "\n"
        left = "[ko-roster] left: racer 0 character 1 vehicle 2 points 15\n[ko-roster] left: racer 2 character 3 vehicle 4 points 10\n"
        first = race(0, 3, (1, 2, 0), (5, 6, 0), (3, 4, 0))
        says = {"right": first + left + race(1, 2, (1, 2, 15), (3, 4, 10)), "back": first + left + race(1, 3, (1, 2, 15), (5, 6, 8), (3, 4, 10)),
                "changed": first + left + race(1, 2, (1, 2, 15), (3, 5, 10)), "points": first + left + race(1, 2, (1, 2, 15), (3, 4, 0)),
                "short": first, "silent": "\n".join(line for line in (first + race(1, 2)).splitlines() if "ko-roster" not in line)}
        case = {"kind": "menus", "fields": [3, 2], "survivors": True}
        cases = [{"name": name, **case, "env": {"MKW100_TEST_MENU_KEYS": "A", "FAKE_SAY": say}} for name, say in says.items()]
        results, _ = self.go(*cases, {"name": "crash", **case, "env": {"MKW100_TEST_MENU_KEYS": "A", "FAKE_SAY": says["back"], "FAKE": "crash late"}}, jobs=2)
        why = {r.case["name"]: r.verdict.why for r in results}
        self.assertIn(results[0].verdict.status, (kinds.PASSED, kinds.NEW), why["right"])
        self.assertTrue(all(r.verdict.status == kinds.FAILED for r in results[1:]), why)
        self.assertIn("race 2 has 3 racers instead of 2", why["back"])
        self.assertIn("character 3 vehicle 4 points 10", why["changed"])
        self.assertIn("character 3 vehicle 4 points 10", why["points"])
        self.assertIn("race 2 of the series did not come", why["short"])
        self.assertIn("does not say who is left", why["silent"])
        self.assertTrue(results[-1].verdict.crash)

    def test_ghost(self):
        """A ghost drives through the others. If nobody was in its way, nothing is proved."""
        boo = {"ghost_from": [263], "same_as": None}
        results, _ = self.go({"name": "a", **boo}, {"name": "b", **boo, "env": {"FAKE": "bump"}}, {"name": "c", **boo, "env": {"FAKE": "alone"}}, jobs=2)
        why = [r.verdict.why for r in results]
        self.assertIn(results[0].verdict.status, (kinds.PASSED, kinds.NEW), why)
        self.assertEqual([r.verdict.status for r in results[1:]], [kinds.FAILED] * 2)
        self.assertIn("pushed aside: 30 units at step 300", why[1])
        self.assertIn("proves nothing", why[2])

    def test_game_that_cannot_be_started(self):
        with mock.patch.object(system, "start", side_effect=PermissionError(13, "Permission denied")):
            (a, b), text = self.go({"name": "a"}, {"name": "b"})
        self.assertEqual((a.verdict.status, a.again.status, b.verdict.status), (kinds.FAILED, kinds.FAILED, kinds.SKIPPED))
        self.assertIn("could not start: Permission denied", text)

    def test_one_suite_per_folder(self):
        first = system.lock(self.root / "running")
        self.assertTrue(first)
        self.assertIsNone(system.lock(self.root / "running"))
        first.close()
        system.lock(self.root / "running").close()

    def test_drive_gone_repeats_nothing(self):
        with mock.patch.object(system, "drive_gone", lambda code, *needed: code == 7):
            (a, b), _ = self.go({"name": "a", "env": {"FAKE": "crash"}}, {"name": "b"})
        self.assertTrue(a.verdict.gone)
        self.assertIsNone(a.again)
        self.assertEqual(b.verdict.status, kinds.SKIPPED)

    @unittest.skipUnless(system.WINDOWS, "Windows' exit code")
    def test_drive_gone_code(self):
        self.assertTrue(system.drive_gone(0xC0000006, self.root))
        self.assertFalse(system.drive_gone(0xC0000005, self.root))
        self.assertTrue(system.drive_gone(0, self.root / "not there"))

    def test_error_line_and_lost_racer_fail(self):
        (a,), _ = self.go({"name": "a", "env": {"FAKE": "bad"}})
        self.assertIn("unmapped guest read", a.verdict.why)
        (b,), _ = self.go({"name": "b", "env": {"FAKE": "lost"}})
        self.assertIn("11 racers in the results instead of 12", b.verdict.why)

    def test_harmless_line_of_koopa_cape(self):
        self.assertEqual(kinds.bad_line("FSqrt prev=(unmapped) x\n[memory] shutdown summary: no unmapped guest touches", []), "")

    def test_error_far_up_in_the_log_is_shown(self):
        log = self.root / "long.txt"
        log.write_text("start\n[FATAL] the reason\nits address\n" + "stack\n" * 300 + "the end\n")
        lines = run_tests.last_lines(log)
        self.assertEqual((lines[0], lines[1], lines[-1]), ("[FATAL] the reason", "its address", "the end"))
        self.assertLess(len(lines), 60)

    def test_known_fault_neither_fails_nor_hides(self):
        (a, b), text = self.go({"name": "a", "known_fault": "the fault", "env": {"FAKE": "crash"}}, {"name": "b"})
        self.assertEqual((a.verdict.status, b.verdict.status), (kinds.KNOWN, kinds.PASSED))
        self.assertIn("Known faults", text)
        (c,), text = self.go({"name": "c", "known_fault": "the fault"})
        self.assertIn("it is gone", text)

    def test_missing_build_is_skipped(self):
        (a,), text = self.go({"name": "a", "game": "rr"})
        self.assertEqual(a.verdict.status, kinds.SKIPPED)
        self.assertIn("no build of Retro Rewind given (--rr)", text)

    def test_save_of_a_game_that_makes_none(self):
        results, _ = self.go({"name": "a", "game": "if"}, {"name": "b", "game": "if"}, games=("if",))
        self.assertEqual({(r.verdict.status, r.verdict.why) for r in results}, {(kinds.SKIPPED, kinds.NO_SAVE)})
        self.assertEqual((self.root / "starts").read_text(), "1")
        (a,), _ = self.go({"name": "a", "game": "if"}, games=("if", "base"))
        self.assertEqual(a.verdict.status, kinds.PASSED)
        self.assertTrue((self.root / "work" / "save" / "title" / "rksys.dat").is_file())

    def test_two_at_once_in_folders_of_their_own(self):
        results, _ = self.go(*[{"name": f"c{i}", "env": {"FAKE": "late"}} for i in range(4)], jobs=2)
        self.assertEqual({r.verdict.status for r in results}, {kinds.PASSED})
        self.assertEqual(sorted(p.name for p in (self.root / "work" / "stages").iterdir()), ["base-1", "base-2"])

    def test_report_has_no_names_and_no_folders(self):
        _, text = self.go({"name": "a", "env": {"FAKE": "crash"}})
        self.assertNotIn(str(self.root), text)
        self.assertNotIn(self.root.as_posix(), text)
        clean = run_tests.Cleaner({"<home>": Path.home()})
        for line in (r"C:\Users\Some One\x\y.txt loaded", "G:/Games/mine/DATA is read", "/Users/someone/Library/x.db", "/home/someone/game/a.txt"):
            self.assertNotRegex(clean(line), "Some One|someone|Games|mine")
        if len(getpass.getuser()) > 1:
            self.assertNotIn(getpass.getuser(), clean(f"hello {getpass.getuser()}!"))

    def test_the_players_files_stay(self):
        before = {p: p.read_bytes() for p in (self.root / "play").rglob("*") if p.is_file()}
        self.go({"name": "a"})
        self.assertEqual(before, {p: p.read_bytes() for p in (self.root / "play").rglob("*") if p.is_file()})

    def test_a_folder_with_a_link_is_not_deleted(self):
        (self.root / "other").mkdir(), (self.root / "mine").mkdir()
        (self.root / "other" / "keep.txt").write_text("x")
        system.link_folder(self.root / "other", self.root / "mine" / "link")
        with self.assertRaises(OSError):
            system.remove_folder(self.root / "mine")
        system.unlink_folder(self.root / "mine" / "link")
        system.remove_folder(self.root / "mine")
        self.assertTrue((self.root / "other" / "keep.txt").exists())


class ListTest(unittest.TestCase):
    def test_cases_and_values_fit_together(self):
        cases = run_tests.load_cases()
        names = [case["name"] for case in cases]
        self.assertEqual(len(names), len(set(names)))
        for case in cases:
            self.assertIn(case["kind"], kinds.KINDS)
            self.assertIn(case["game"], run_tests.PROGRAMS)
            self.assertTrue(set(case["rounds"]) <= {"quick", "full"} and case["what"])
            self.assertIn(case.get("same_as", case["name"]), names)
        for name, entry in json.loads(run_tests.VALUES.read_text(encoding="utf-8")).items():
            self.assertIn(name, names)
            self.assertTrue(set(entry) <= {"all", "windows", "macos", "linux"})


if __name__ == "__main__":
    unittest.main()
