"""How a case of the test suite runs and is judged. Which cases there are is in cases.json, what they must come to in values.json.

A kind of case is a generator: it yields the games to start at the same time, gets their outcomes back once all of them have ended, may
yield more, and returns a Verdict. The runner (run_tests.py) starts, watches and stops the games.
"""
from __future__ import annotations

import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Generator

PASSED, FAILED, SKIPPED, NEW, LOOK, KNOWN = "passed", "FAILED", "skipped", "new value", "please look", "known fault"

CHECKPOINT = re.compile(r"\[race-oracle\] frame (\d+) trajectory ([0-9a-f]{16})")
RESULT = re.compile(r"\[race-oracle\] result ([0-9a-f]{16}) trajectory ([0-9a-f]{16})")
RACER = re.compile(r"\[race-oracle\] racer +(\d+) place +(\d+) time")
FINISHED = re.compile(r"\[race-oracle\] finished at race frame (\d+), (\d+) racers")
PERF = re.compile(r"\[race-perf\] frames=(\d+) .*trajectory=([0-9a-f]{16})")
# Koopa Cape's own code calls an address that has no function: the game reports it with "prev=(unmapped)" and goes on, as on a Wii.
BAD = re.compile(r"(?<!prev=\()(?<!no )unmapped|is not a registered function|crash artifacts written|stale generated|\[race-oracle\] FAIL|\bFATAL\b|\bpanic\b|Unhandled|missing racer mesh|Missing indirect|broken page")
FIELD = re.compile(r"\[local-vs\] menu race: .*?racers=(\d+) raceNumber=(\d+)")
KO_ROSTER = re.compile(r"\[ko-roster\] (left|race): racer (\d+) (character \d+ vehicle \d+ points \d+)")  # with MKW100_TEST_KO_ROSTER=1
STOPPED_AT_LIMIT = re.compile(r"\[race-oracle\] FAIL: no finish after (\d+) frames")
START = re.compile(r"before GO: (\d+) of (\d+) karts moved more than 100 units, the farthest (\d+) .*?(\d+) are off the road", re.S)


@dataclass
class Game:
    """One game to start."""
    arguments: list[str]
    environment: dict[str, str] = field(default_factory=dict)
    settings: dict[str, object] = field(default_factory=dict)  # of [local_vs] in Config.toml
    label: str = ""          # part of the log's name
    save: str = "seed"       # the save folder it starts with: "seed", "empty", or "keep" (as the game before left it)
    cold: bool = False       # without the shader cache
    mod_settings: dict[int, int] | None = None  # bytes in Retro Rewind's settings file
    minutes: float = 15
    pictures: dict | None = None  # with a window; pictures of it from second "from" to second "to", one every "every" seconds
    command: list[str] | None = None  # no game: another program, run in the work folder
    helper: bool = False     # not a game that is judged: stopped when the others have ended
    build: tuple[str, Path] | None = None  # which game and its play folder, when it is none of those given
    base: bool = False       # the normal game runs this, when it is given, whatever game the case is for
    until: str = ""          # stopped, all right, as soon as this is in its log
    paths: bool = False      # records where every racer is at each step
    until_mod_settings: bool = False  # or as soon as it has written Retro Rewind's settings file


@dataclass
class Outcome:
    code: int | None
    seconds: float
    text: str                # everything it printed
    timed_out: bool = False
    reached: bool = False    # what the game was to run until is there
    gone: bool = False       # the drive went away
    saved: bool = False      # its save folder holds the game's save
    ending: str = ""         # the exit code in words
    logs: tuple[Path, ...] = ()
    paths: Path | None = None  # the recording of Game.paths


@dataclass
class Verdict:
    status: str
    why: str = ""
    values: dict[str, str] = field(default_factory=dict)
    crash: bool = False      # stop the round, repeat this case
    gone: bool = False       # the drive went away: stop, repeat nothing


Steps = Generator[list[Game], list[Outcome], Verdict]


def settings_of(case: dict) -> dict:
    return {"players": case.get("players", 12), "laps": case.get("laps", 1), **case.get("settings", {})}


def race_arguments(case: dict) -> list[str]:
    """The options of a race without a window."""
    arguments = ["--headless", f"--race-{case.get('driver', 'cpu')}", f"--race-players={case.get('players', 12)}", f"--race={case.get('course', '0x08')}"]
    if case.get("lockstep", "perf" not in case):
        arguments.append("--lockstep")
    if case.get("laps", 1):
        arguments.append(f"--race-laps={case.get('laps', 1)}")
    return arguments + case.get("args", [])


def environment_of(case: dict) -> dict[str, str]:
    environment = dict(case.get("env", {}))
    if "stop_at" in case:
        environment["MKW100_TEST_FRAME_LIMIT"] = str(case["stop_at"] + 1)
    if "perf" in case:
        environment["MKW100_TEST_PERF"] = str(case["perf"])
    if "races" in case:
        environment["MKW100_TEST_SERIES"] = str(case["races"])
    return environment


def game_of(case: dict, **more) -> Game:
    modded = {int(k, 0): v for k, v in case["mod_settings"].items()} if "mod_settings" in case else None
    arguments = [a for a in race_arguments(case) if a != "--headless" or "pictures" not in case]
    return Game(arguments, environment_of(case), settings_of(case), minutes=case.get("minutes", 15), mod_settings=modded, pictures=case.get("pictures"),
                paths="ghost_from" in case, **more)


def bad_line(text: str, allowed: list[str]) -> str:
    """The first line that must not be there."""
    for line in text.splitlines():
        if BAD.search(line) and not any(re.search(pattern, line) for pattern in allowed):
            return line.strip()
    return ""


def broken(outcome: Outcome, case: dict, codes: tuple[int, ...] = (0,)) -> Verdict | None:
    """A game that did not end as it should, or that printed an error."""
    if outcome.gone:
        return Verdict(FAILED, "drive gone: " + outcome.ending, gone=True)
    if outcome.timed_out:
        return Verdict(FAILED, f"still running after {case.get('minutes', 15)} minutes, stopped", crash=True)
    allowed = list(case.get("allow", []))
    if "stop_at" in case:
        allowed.append(STOPPED_AT_LIMIT.pattern)
    line = bad_line(outcome.text, allowed)
    if not outcome.reached and outcome.code not in codes:
        return Verdict(FAILED, f"ended too early, {outcome.ending}" + (f"; {line}" if line else ""), crash=True)
    return Verdict(FAILED, line, crash=True) if line else None


def places_wrong(text: str, players: int, races: int) -> str:
    """Every racer must have a place of their own in every race."""
    rows = [(int(a), int(b)) for a, b in RACER.findall(text)]
    if len(rows) != players * races:
        return f"{len(rows)} racers in the results instead of {players * races}"
    for race in range(races):
        part = rows[race * players:(race + 1) * players]
        if sorted(place for _, place in part) != list(range(1, players + 1)):
            return f"race {race + 1}: places are missing or taken twice"
    return ""


def words_wrong(text: str, case: dict) -> str:
    for pattern in case.get("want", []):
        if not re.search(pattern, text):
            return f"not in the log: {pattern}"
    for pattern in case.get("never", []):
        if match := re.search(pattern, text):
            return f"in the log: {match[0]}"
    for pattern, times in case.get("times", {}).items():
        if (seen := len(re.findall(pattern, text))) < times:
            return f"{seen} times in the log instead of {times}: {pattern}"
    return ""


def field_wrong(text: str, case: dict) -> str:
    """A series in which racers go out: "fields" has how many must be in each race. The flight over the course and the race both say how many."""
    if "fields" not in case:
        return ""
    seen: dict[int, set[int]] = {}
    for racers, race in FIELD.findall(text):
        seen.setdefault(int(race), set()).add(int(racers))
    for race, racers in enumerate(case["fields"]):
        if race not in seen:
            return f"race {race + 1} of the series did not come"
        if seen[race] != {racers}:
            return f"race {race + 1} has {' and '.join(map(str, sorted(seen[race])))} racers instead of {racers}"
    return ""


def survivors_wrong(text: str) -> str:
    """Who is left after a knockout ("left", before the game moves anybody) must be who starts next ("race"), with the same character, vehicle and points."""
    lists: list[tuple[str, int, list[str]]] = []  # which kind, its last racer, what they have
    for kind, racer, has in KO_ROSTER.findall(text):
        if not lists or lists[-1][0] != kind or int(racer) <= lists[-1][1]:
            lists.append((kind, int(racer), [has]))
        else:
            lists[-1] = (kind, int(racer), lists[-1][2] + [has])
    left: list[str] = []
    knockouts = compared = 0
    for kind, _, racers in lists:
        if kind == "left":
            left, knockouts = racers, knockouts + 1
        elif left:
            if gone := sorted(set(left) - set(racers)):
                return f"after knockout {knockouts} a racer who was left is missing or has changed: {gone[0]}"
            if sorted(left) != sorted(racers):
                return f"after knockout {knockouts} there are {len(racers)} racers instead of the {len(left)} who were left"
            compared += 1
    return "" if compared else "the game does not say who is left (MKW100_TEST_KO_ROSTER)"


GHOST_STEPS = 90      # so long a Boo Mushroom lasts
GHOST_JOLT = 4        # sideways, in units a step: a bump gives 10 to 30, driving on the road less than 1
GHOST_BESIDE = 260    # another kart within this distance of its middle can be what was hit
GHOST_THROUGH = 140   # and here two karts are inside each other


def ghost_wrong(recording: Path | None, starts: list[int]) -> str:
    """Your own racer uses a Boo Mushroom at each of these steps: nobody may push them aside, and somebody must have been in the way.

    The recording (position_trace.cpp): "POS1", step, stage, racers, then six floats and 16 more bytes for each racer, where they are first."""
    steps: dict[int, list[tuple[float, float, float]]] = {}
    wanted = {step for start in starts for step in range(start, start + GHOST_STEPS + 1)}
    if recording and recording.is_file():
        with recording.open("rb") as file:
            while len(head := file.read(16)) == 16:
                _, step, _, racers = struct.unpack("<4sIII", head)
                body = file.read(40 * racers)
                if step in wanted and len(body) == 40 * racers:
                    steps[step] = [struct.unpack_from("<3f", body, 40 * i) for i in range(racers)]
    if not steps:
        return "where the racers were is not recorded"
    nearest = float("inf")
    for step in sorted(steps):
        if step - 1 not in steps or step + 1 not in steps:
            continue
        before, here, after = (steps[s][0] for s in (step - 1, step, step + 1))
        others = min(sum((a - b) ** 2 for a, b in zip(here, other)) ** 0.5 for other in steps[step][1:])
        nearest = min(nearest, others)
        way, then = (here[0] - before[0], here[2] - before[2]), (after[0] - here[0], after[2] - here[2])
        speed = (way[0] ** 2 + way[1] ** 2) ** 0.5
        jolt = abs(way[0] * then[1] - way[1] * then[0]) / speed if speed > 5 else 0
        if jolt > GHOST_JOLT and others < GHOST_BESIDE:
            return f"a ghost is pushed aside: {jolt:.0f} units at step {step}, with another kart {others:.0f} away"
    return "" if nearest < GHOST_THROUGH else f"proves nothing: nobody came nearer to the ghost than {nearest:.0f} units"


def start_wrong(text: str, case: dict) -> str:
    """Karts that stand off the road at GO, or that were pushed around before it."""
    if "off_road" not in case:
        return ""
    found = START.search(text)
    if not found:
        return "the check of the start is not in the log"
    if int(found[4]) > case["off_road"]:
        return f"{found[4]} of {found[2]} karts are off the road at GO"
    if int(found[1]) > case.get("moved", case["off_road"]):
        return f"{found[1]} of {found[2]} karts moved more than 100 units before GO, the farthest {found[3]}"
    return ""


def race_values(case: dict, text: str) -> dict[str, str]:
    """What is compared with values.json: each race's result and trajectory, and the trajectory at wished steps."""
    values = {f"race {i + 1}": f"{a}/{b}" for i, (a, b) in enumerate(RESULT.findall(text))}
    steps = set(case.get("steps", []))
    if "stop_at" in case:
        steps.add(case["stop_at"])
    first = {}
    for step, trajectory in CHECKPOINT.findall(text):
        first.setdefault(int(step), trajectory)
    values.update({f"step {step}": first[step] for step in sorted(steps) if step in first})
    values.update({f"step {step}": trajectory for step, trajectory in PERF.findall(text)})
    return values


def judge_race(case: dict, outcome: Outcome) -> Verdict:
    races = case.get("races", 1)
    if wrong := broken(outcome, case, (2,) if "stop_at" in case else (0,)):
        return wrong
    values = race_values(case, outcome.text)
    if "stop_at" not in case and "perf" not in case:
        if why := places_wrong(outcome.text, case.get("players", 12), races):
            return Verdict(FAILED, why, values)
    why = ghost_wrong(outcome.paths, case["ghost_from"]) if "ghost_from" in case else ""
    why = why or words_wrong(outcome.text, case) or start_wrong(outcome.text, case)
    return Verdict(FAILED if why else PASSED, why, values)


def race(case: dict) -> Steps:
    """A race, or several in a row, from the command line."""
    (outcome,) = yield [game_of(case)]
    return judge_race(case, outcome)


def first_start(case: dict) -> Steps:
    """The very first start: no save, no shaders, no settings of an earlier game. Somebody presses A. The race must come."""
    (outcome,) = yield [game_of(case, save="empty", cold=True)]
    return judge_race(case, outcome)


def save_disk(case: dict) -> Steps:
    """A race is saved in a file, the game ends as in a crash, and the next start goes on with that race. It must end like a race without all that."""
    save, end = case["save_at"], case["end_at"]
    first = game_of(case, label="save")
    first.environment["MKW100_TEST_SAVE_DISK"] = f"{save},{end}"
    (outcome,) = yield [first]
    if wrong := broken(outcome, case):
        return wrong
    if RESULT.search(outcome.text):
        return Verdict(FAILED, "the first run came to its end although it should stop on the way")
    second = game_of(case, label="go-on", save="keep")
    second.arguments = ["--continue-race", "--headless"]
    (outcome,) = yield [second]
    if wrong := broken(outcome, case):
        return wrong
    return judge_race(case, outcome)


def online(case: dict) -> Steps:
    """Two games on this computer race each other over the network, each with its own racer setting. Both must see the same race.

    With "stand_ins": through a host, as in a room. netplay_hub.py plays so many more people in the slots after the host, and the second game joins behind them."""
    port = case.get("port", 7100)
    games = []
    if more := case.get("stand_ins", 0):
        host, guest = game_of(case, label="host"), game_of(case, label="guest")
        host.arguments += ["--netplay-view=own", f"--netplay-host=127.0.0.1:{port}", f"--netplay-humans={more + 2}", "--netplay-slot=0", "--netplay-delay=3", "--netplay-name=host"]
        # A guest brings no race of its own: the host sends it.
        guest.arguments = ["--race-auto", "--headless", "--lockstep", "--netplay-view=own", f"--netplay-join=127.0.0.1:{port}", f"--netplay-slot={more + 1}", "--netplay-name=guest"]
        hub = [sys.executable, "-I", str(Path(__file__).resolve().parents[1] / "netplay_hub.py"), "--slots", f"1-{more}", "--join", f"127.0.0.1:{port}"]
        if case.get("stand_ins_use_items"):
            hub.append("--press-item")
        games = [host, guest, Game([], command=hub, label="stand-ins", helper=True, minutes=case.get("minutes", 15))]
        case = {**case, "own_racers": []}
    for slot, own in enumerate(case["own_racers"]):
        game = game_of(case, label=f"player-{slot + 1}")
        game.settings["players"] = own
        game.arguments += ["--netplay-view=own", f"--netplay-slot={slot}", f"--netplay-port={port + slot}", "--netplay-delay=3"]
        game.arguments += [f"--netplay-peer={peer}@127.0.0.1:{port + peer}" for peer in range(len(case["own_racers"])) if peer != slot]
        games.append(game)
    outcomes = yield games
    outcomes = [outcome for outcome, game in zip(outcomes, games) if not game.helper]
    for outcome in outcomes:
        if match := re.search(r"\[netplay[^\]]*\] DESYNC.*", outcome.text):
            return Verdict(FAILED, "the games do not see the same race: " + match[0][:160])
    for outcome in outcomes:
        if wrong := broken(outcome, case):
            return wrong
    seen = [CHECKPOINT.findall(o.text) + RESULT.findall(o.text) + RACER.findall(o.text) for o in outcomes]
    if not RESULT.search(outcomes[0].text):
        return Verdict(FAILED, "no result")
    if any(other != seen[0] for other in seen[1:]):
        return Verdict(FAILED, "the games do not see the same race")
    if wrong := words_wrong("\n".join(o.text for o in outcomes), case):  # a line may be in the log of one game only
        return Verdict(FAILED, wrong)
    return judge_race({k: v for k, v in case.items() if k not in ("want", "never", "times")}, outcomes[0])


def menus(case: dict) -> Steps:
    """The game starts in its menus and goes through them by itself: a Grand Prix, its races, results and what comes after."""
    game = game_of(case)
    # A game without a window needs --boot-menu to start at all. Retro Rewind starts at its title screen all the same: written keys
    # (MKW100_TEST_MENU_KEYS) begin there, with long waits, because the game runs faster than it loads its pages.
    way = [] if "pictures" in case else ["--headless", "--boot-menu"]
    game.arguments = way + case.get("args", [])
    game.environment.setdefault("MKW100_TEST_MENU_AUTO", "1")
    game.until = case.get("until", "")
    (outcome,) = yield [game]
    size = field_wrong(outcome.text, case)
    if wrong := broken(outcome, case):
        if size and not wrong.gone:  # says more than how the series ended
            wrong.why = f"{size}; {wrong.why}"
        return wrong
    why = words_wrong(outcome.text, case) or size or (survivors_wrong(outcome.text) if case.get("survivors") else "")
    return Verdict(FAILED if why else PASSED, why, race_values(case, outcome.text))


def install(case: dict) -> Steps:
    """What a new player does: a fresh checkout, the installer, and a race with what it built. Takes the last commit, not changes that are not committed."""
    given = case["given"]
    folder, play = given["folder"], given["folder"] / "play-rr-if"
    for label, command in (("clone", ["git", "clone", "--quiet", "--no-hardlinks", "--recurse-submodules", str(given["repo"]), str(folder)]), ("install", given["command"])):
        (outcome,) = yield [Game([], command=command, label=label, minutes=90)]
        if outcome.gone:
            return Verdict(FAILED, "drive gone: " + outcome.ending, gone=True)
        if outcome.code != 0 or outcome.timed_out:
            return Verdict(FAILED, f"{label}: {outcome.ending}")
    if not play.is_dir():
        return Verdict(FAILED, "the installer ended without an error, but there is no play-rr-if")
    (outcome,) = yield [game_of(case, label="race", build=("rr-if", play))]
    return judge_race(case, outcome)


KINDS = {"install": install, "race": race, "first-start": first_start, "save-disk": save_disk, "online": online, "menus": menus}


NO_SAVE = "needs a save, and this game does not make one: give the normal game as well (--game) or a save (--save)"


def steps(case: dict, need_save: bool, need_mod_settings: bool) -> Steps:
    """A case with what has to be there before it: a save, and for some the settings file of Retro Rewind. The game makes both itself.

    The save comes from the normal game if there is one: Item Fever does not write rksys.dat."""
    if need_save and case["kind"] != "first-start":
        (outcome,) = yield [Game(["--headless", "--race-cpu", "--race-players=12", "--race=0x08", "--lockstep"], {"MKW100_TEST_FRAME_LIMIT": "60", "MKW100_TEST_MENU_PRESS": "90"},
                                 {"players": 12, "laps": 1}, label="make-save", save="empty", minutes=5, base=True)]
        if outcome.gone:
            return Verdict(FAILED, "drive gone: " + outcome.ending, gone=True)
        if not STOPPED_AT_LIMIT.search(outcome.text):
            return Verdict(FAILED, "the game did not make a save of its own (give one with --save)", crash=True)
        if not outcome.saved:
            return Verdict(SKIPPED, NO_SAVE)
    if need_mod_settings and "mod_settings" in case:
        (outcome,) = yield [Game(["--headless", "--boot-menu"], {}, {"players": 12}, label="make-settings", minutes=6, until_mod_settings=True)]
        if outcome.gone:
            return Verdict(FAILED, "drive gone: " + outcome.ending, gone=True)
        if not outcome.reached:  # without it the case would play another cup
            return Verdict(FAILED, f"the game did not write Retro Rewind's settings file: {outcome.ending}", crash=True)
    return (yield from KINDS[case["kind"]](case))
