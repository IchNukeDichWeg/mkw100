"""Online play only lets games of the same version meet. Windows builds get that version's id from
Build-MKW100.ps1, Mac and Linux builds from runtime/cmake/SourceId.cmake: both must give the same.

    python scripts/mkw100/test_source_id.py [--cmake PATH] [--ninja PATH]
"""
import argparse, hashlib, pathlib, re, shutil, stat, subprocess, sys, tempfile, unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = REPO / "runtime" / "cmake" / "SourceId.cmake"
CMAKE = shutil.which("cmake")
NINJA = shutil.which("ninja")


def git(where, *args):
    return subprocess.run(["git", "-C", str(where), "-c", "user.name=test", "-c", "user.email=test@localhost",
                           "-c", "core.autocrlf=false", *args], capture_output=True, text=True, check=True).stdout


def windows_paths():
    """The folders Build-MKW100.ps1 takes, in its order."""
    line = re.search(r"\$codePaths = @\(([^)]*)\)", (REPO / "Build-MKW100.ps1").read_text(encoding="utf-8")).group(1)
    return re.findall(r"'([^']+)'", line)


def windows_id(where):
    """What Build-MKW100.ps1 does for an unchanged checkout."""
    trees = git(where, "ls-tree", "HEAD", "--", *windows_paths()).replace("\r", "").strip()
    return hashlib.sha256(trees.encode()).hexdigest()[:16]


def cmake_id(where):
    out = subprocess.run([CMAKE, f"-DREPO={pathlib.Path(where).as_posix()}", "-P", str(SCRIPT)],
                         capture_output=True, text=True, check=True)
    return re.search(r"MKW100_SOURCE_ID=(\w*)", out.stdout + out.stderr).group(1)


def remove(folder):
    def writable(func, path, _):
        pathlib.Path(path).chmod(stat.S_IWRITE)
        func(path)
    shutil.rmtree(folder, onerror=writable)


class SourceId(unittest.TestCase):
    def setUp(self):
        if not CMAKE:
            self.skipTest("cmake not found: give --cmake PATH")
        self.folder = pathlib.Path(tempfile.mkdtemp(prefix="mkw100-id-"))
        self.addCleanup(remove, self.folder)
        for name in windows_paths():
            if name.endswith(".ps1"):
                (self.folder / name).write_bytes(b"one\ntwo\n")
            else:
                (self.folder / name).mkdir()
                (self.folder / name / "code.txt").write_bytes(b"one\ntwo\n")
        (self.folder / "README.md").write_bytes(b"text\n")
        git(self.folder, "init", "-q")
        git(self.folder, "add", "-A")
        git(self.folder, "commit", "-q", "-m", "first")

    def test_same_folders_in_both(self):
        text = SCRIPT.read_text(encoding="utf-8")
        self.assertEqual(re.search(r"set\(MKW100_SOURCE_ID_PATHS ([^)]*)\)", text).group(1).split(), windows_paths())

    def test_same_id_as_windows(self):
        self.assertEqual(cmake_id(self.folder), windows_id(self.folder))
        self.assertEqual(len(cmake_id(self.folder)), 16)

    def test_this_checkout(self):
        got = cmake_id(REPO)
        self.assertIn(got, ("", windows_id(REPO)))  # empty: there are changes that are not committed

    def test_line_endings_do_not_count(self):
        (self.folder / "runtime" / "code.txt").write_bytes(b"one\r\ntwo\r\n")
        self.assertEqual(cmake_id(self.folder), windows_id(self.folder))

    def test_changed_code_has_no_id(self):
        (self.folder / "runtime" / "code.txt").write_bytes(b"one\nthree\n")
        self.assertEqual(cmake_id(self.folder), "")

    def test_texts_keep_it_and_code_changes_it(self):
        before = cmake_id(self.folder)
        (self.folder / "README.md").write_bytes(b"other text\n")
        self.assertEqual(cmake_id(self.folder), before)
        git(self.folder, "commit", "-q", "-a", "-m", "text")
        self.assertEqual(cmake_id(self.folder), before)
        (self.folder / "runtime" / "code.txt").write_bytes(b"one\nthree\n")
        git(self.folder, "commit", "-q", "-a", "-m", "code")
        after = cmake_id(self.folder)
        self.assertNotEqual(after, before)
        self.assertEqual(after, windows_id(self.folder))

    def test_a_build_after_an_update_has_the_new_id(self):
        if not NINJA:
            self.skipTest("ninja not found: give --ninja PATH")
        work = pathlib.Path(tempfile.mkdtemp(prefix="mkw100-id-build-"))
        self.addCleanup(remove, work)
        (work / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.20)\nproject(t NONE)\n"
            f'include("{SCRIPT.as_posix()}")\nmkw100_source_id("{self.folder.as_posix()}" id)\n'
            'file(WRITE "${CMAKE_BINARY_DIR}/id.txt" "${id}")\nadd_custom_target(t ALL)\n', encoding="utf-8")
        run = lambda *args: subprocess.run([CMAKE, *map(str, args)], capture_output=True, text=True, check=True)
        run("-S", work, "-B", work / "b", "-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={NINJA}")
        self.assertEqual((work / "b" / "id.txt").read_text(), windows_id(self.folder))
        (self.folder / "runtime" / "code.txt").write_bytes(b"one\nthree\n")
        git(self.folder, "commit", "-q", "-a", "-m", "code")
        run("--build", work / "b")
        self.assertEqual((work / "b" / "id.txt").read_text(), windows_id(self.folder))

    def test_copy_inside_another_repository_has_no_id(self):
        copy = self.folder / "copy"
        shutil.copytree(self.folder / "runtime", copy / "runtime")
        self.assertEqual(cmake_id(copy), "")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--cmake")
    parser.add_argument("--ninja")
    known, rest = parser.parse_known_args()
    CMAKE = known.cmake or CMAKE
    NINJA = known.ninja or NINJA
    unittest.main(argv=[sys.argv[0], *rest])
