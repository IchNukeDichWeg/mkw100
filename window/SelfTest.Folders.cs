using System;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Threading.Tasks;

namespace Mkw100.Window
{
    // The program alone: getting MKW100 out of a small made-up Git folder on this PC, and handing over to its own window.
    sealed partial class SelfTest
    {
        void FoldersAlone()
        {
            string git = Places.FindGit();
            if (git == null) { output.WriteLine("left out: getting MKW100, because this PC has no Git"); return; }
            OnlyOurGitSettings();
            string source = Path.Combine(scratch, "source"), library = Path.Combine(scratch, "library"), target = Path.Combine(scratch, "My Games " + Accents, "MKW100"), old = Path.Combine(scratch, "old");
            Places.Repository = source;     // nothing here reaches the network, whatever goes wrong
            Test("made-up source for the download", delegate
            {
                Git(git, null, "init", "-q", "-b", "main", library);
                File.WriteAllText(Path.Combine(library, "library.txt"), "x");
                Commit(git, library);
                Git(git, null, "init", "-q", "-b", "main", source);
                foreach (string name in new[] { "Install-MKW100.ps1", "Build-MKW100.ps1" }) File.WriteAllText(Path.Combine(source, name), "");
                Git(git, source, "submodule", "add", "-q", library, "library");
                Commit(git, source);
                Git(git, null, "clone", "-q", source, old);
                PutScript(source, File.ReadAllText(fake));
                File.WriteAllText(Places.BuildScript(source), "$f = Join-Path $PSScriptRoot '..\\..\\build-window\\0123abcd'; [void](New-Item -ItemType Directory -Force $f); [IO.File]::WriteAllText(\"$f\\MKW100.exe\", ''); Write-Output \"$f\\MKW100.exe\"; exit 0");
                Commit(git, source);
            });
            Then("the program alone gets MKW100 and opens its window", delegate
            {
                OpenAlone(target);
                Shows("Where should MKW100 go?", target);
                Press("Get MKW100");
                Wait(() => shell.View == View.Working, "the working page");
                Settle();
                Must(host.Closed && host.Started.Count == 1, "the other window must open and this one close:\n" + Now + shell.Work.Log.All);
                Must(host.Started[0].StartsWith(Path.Combine(target, @"build-window\0123abcd\MKW100.exe")), host.Started[0]);
                Must(File.Exists(Path.Combine(target, @"library\library.txt")), "the library is missing");
                Same(target, Places.Remembered(), "remembered folder");
            });
            Then("a folder that is there already is only opened", delegate
            {
                OpenAlone(target);
                Shows("MKW100 is there already.");
                Press("Use this folder");
                Settle();
                Must(host.Closed && host.Started.Count == 1, Now);
            });
            Then("a folder from before 1.3 is brought up to date", delegate
            {
                OpenAlone(old);
                Must(!Places.HasWindow(old), "it must be old");
                Press("Use this folder");
                Settle();
                Must(host.Closed && Places.HasWindow(old), Now + shell.Work.Log.All);
            });
            Then("foreign files are refused, and a new folder inside is offered", delegate
            {
                string full = Path.Combine(scratch, "photos");
                Directory.CreateDirectory(full);
                File.WriteAllText(Path.Combine(full, "photo.jpg"), "x");
                OpenAlone(full);
                Shows("This folder is not empty.", "First choose a folder above.");
                Must(!Find("Get MKW100").IsEnabled, "the button must be off");
                Press("Use " + Path.Combine(full, "MKW100"));
                Settle();
                Must(Find("Get MKW100").IsEnabled, "the button must be on");
                host.Folders.Enqueue(target);
                Press("Change folder");
                Settle();
                Shows("MKW100 is there already.");
            });
            Then("a download that fails or is stopped leaves nothing behind", delegate
            {
                string place = Path.Combine(scratch, "stopped");
                Places.Repository = Path.Combine(scratch, "no such source");
                OpenAlone(place);
                Press("Get MKW100");
                Settle();
                Shows("The download stopped");
                Must(!Directory.Exists(place), "the rest must be gone");
                Places.Repository = source;
                var work = new Work();
                var download = new Download(git, Places.CheckTarget(place), work, action => shell.Root.Dispatcher.BeginInvoke(action));
                Task<JobResult> running = download.Run();
                download.Cancel();
                Wait(() => running.IsCompleted, "the download to stop");
                Must(running.Result.Cancelled && running.Result.Failure == null && !Directory.Exists(place), "stopped");
            });
            Then("a file of the player that gets into the folder meanwhile stays", delegate
            {
                string place = Path.Combine(scratch, "meanwhile"), disc = Path.Combine(place, "my disc.iso"), readme = Path.Combine(place, "Install-MKW100.ps1");
                Target empty = Places.CheckTarget(place);
                Directory.CreateDirectory(place);
                File.WriteAllText(disc, "x");
                var download = new Download(git, empty, new Work(), action => shell.Root.Dispatcher.BeginInvoke(action));
                Task<JobResult> running = download.Run();
                Wait(() => running.IsCompleted, "the download");
                Must(running.Result.Failure != null && File.Exists(disc), "between the look and the start");
                File.Delete(disc);
                foreach (string file in new[] { disc, readme })
                {
                    // It comes during the download, and the download stops: at the library, or because git finds its own file there.
                    var work = new Work();
                    Places.Repository = source;
                    Rename(library, library + " gone");
                    download = new Download(git, Places.CheckTarget(place), work, action => shell.Root.Dispatcher.BeginInvoke(action));
                    bool written = false;
                    download.Changed = delegate { if (!written && work.Step == 0) { written = true; File.WriteAllText(file, "x"); } };
                    running = download.Run();
                    Wait(() => running.IsCompleted, "the download");
                    Rename(library + " gone", library);
                    Must(written && running.Result.Failure != null, "it must fail: " + work.Log.All);
                    Same(file, string.Join("|", Directory.GetFileSystemEntries(place)), "what is left");
                    Same("x", File.ReadAllText(file), "the player's file");
                    File.Delete(file);
                }
            });
            Then("an old folder from a ZIP file is not updated by the git folder around it", delegate
            {
                string inside = Path.Combine(source, "unzipped");
                Directory.CreateDirectory(inside);
                foreach (string name in new[] { "Install-MKW100.ps1", "Build-MKW100.ps1" }) File.WriteAllText(Path.Combine(inside, name), "");
                OpenAlone(inside);
                Press("Use this folder");
                Settle();
                Shows("it was downloaded as a ZIP", "Download MKW100 again");
                Directory.Delete(inside, true);
            });
            Then("after an update a newer window takes over", delegate
            {
                Open("installed");
                host = new TestHost();
                shell = new Shell(host, new Start { Repo = target, JobScript = Places.JobScript(target), ProgramFile = Path.Combine(target, @"build-window\ffffffff\MKW100.exe") }) { PlayPause = 0 };
                shell.Go("main", shell.Begin);
                Settle();
                Press("Update Item Fever");
                Settle();
                Must(host.Closed && host.Started.Count == 1 && host.Started[0].Contains("|--after "), string.Join("\n", host.Started.ToArray()) + Now);
            });
        }

        // Nothing of this PC's own git settings, and submodules from a folder, which git refuses otherwise.
        static void OnlyOurGitSettings()
        {
            Environment.SetEnvironmentVariable("GIT_CONFIG_GLOBAL", "NUL");
            Environment.SetEnvironmentVariable("GIT_CONFIG_COUNT", "1");
            Environment.SetEnvironmentVariable("GIT_CONFIG_KEY_0", "protocol.file.allow");
            Environment.SetEnvironmentVariable("GIT_CONFIG_VALUE_0", "always");
        }

        void OpenAlone(string folder)
        {
            host = new TestHost();
            shell = new Shell(host, new Start { Found = folder });
            shell.Go("main", shell.Begin);
            Settle();
            Same(View.Get, shell.View, "page");
        }

        // A virus scanner may be looking at it.
        static void Rename(string from, string to)
        {
            Wait(delegate { try { Directory.Move(from, to); return true; } catch (IOException) { return false; } }, "the name " + to);
        }

        static void Commit(string git, string folder)
        {
            Git(git, folder, "add", "-A");
            Git(git, folder, "-c", "user.name=test", "-c", "user.email=none", "commit", "-q", "-m", "test");
        }

        static void Git(string git, string folder, params string[] arguments)
        {
            var said = new StringBuilder();
            int? code = null;
            new ChildProcess(git, arguments, folder, null, true, line => { lock (said) said.Append(line).Append('\n'); }, (ended, problem) => { lock (said) { said.Append(problem); code = ended; } }).Start();
            Wait(delegate { lock (said) return code.HasValue; }, "git");
            Must(code == 0, "git " + string.Join(" ", arguments) + ": " + said);
        }
    }
}
