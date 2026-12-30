# Installing MKW100 on a new PC

These steps are for a Windows PC that already has **WiiCompiled** (the Mario Kart Wii PC port) but nothing from MKW100 yet. MKW100 is built on your own PC from your own game files. Nothing here is downloaded as a finished game.

## What you need

- About **5 GB** of free disk space.
- An internet connection for the first build.
- Time: the first build takes a long while. Later updates are much faster.

## Step 1: Check your WiiCompiled folder

Open the folder where WiiCompiled is installed, for example `D:\Games\WiiCompiled`. It must contain all of these:

| Inside the WiiCompiled folder | What it is |
|---|---|
| `Base` | the WiiCompiled program files |
| `Toolkit` | the compiler tools |
| `BuildWorkspace\Assets\main.dol` and `BuildWorkspace\Assets\StaticR.rel` | the code from your own PAL (European) Mario Kart Wii disc |
| `BuildWorkspace\Dependencies` | libraries the build needs |
| `GameAssets\DATA` | the game data from your disc |

Use a current WiiCompiled: 0.9 or newer. Older ones (0.2.x) come with an older SDL library, and the build stops at `06_configure`. If any of them is missing, run the WiiCompiled installer again with its full build kit and let it finish. A copy that only has the game's `.exe` is not enough. Your disc must be the **PAL** version (game ID RMCP01).

Write down the folder's path; you'll need it in step 5.

## Step 2: Install the .NET SDK (version 8 or newer)

Open **PowerShell** (Start menu, type `PowerShell`) and run:

```powershell
winget install Microsoft.DotNet.SDK.8
```

Close PowerShell, open a new one, and check:

```powershell
dotnet --list-sdks
```

It must list at least one version that starts with 8 or higher. (Without winget, download the SDK, not the "runtime", from https://dotnet.microsoft.com/download.)

## Step 3: Install Git

```powershell
winget install Git.Git
```

Close PowerShell and open a new one so `git` is found. (Without winget: https://git-scm.com/download/win, default options are fine.)

## Step 4: Download MKW100

In PowerShell, go to the folder that should hold MKW100 (spaces in the path are fine) and download it:

```powershell
cd D:\Games
git clone --recurse-submodules https://github.com/vinichenzo279-wq/mkw100
```

This makes a folder `D:\Games\mkw100`. Don't forget `--recurse-submodules`: it also downloads the graphics library the build needs.

## Step 5: Build and install

Open the `mkw100` folder in Explorer and double-click **Install-MKW100.cmd**. A window opens and asks:

1. **WiiCompiled installation folder**: paste the path from step 1 and press Enter.
2. **Retro Rewind**: press Enter to skip it (or see the README if you have Retro Rewind 6).

Then it builds. It translates the game, builds the graphics layer, then compiles everything. Leave the window open until it says:

```
Installed. Run Play-MKW100.cmd. Settings and saves are kept on updates.
```

Your WiiCompiled folder is only read from; nothing in it is changed, and your normal WiiCompiled saves are left alone.

## Step 6: Play

Double-click **Play-MKW100.cmd** in the `mkw100` folder.

- On the first launch, create a new licence in the game's menus.
- Set the number of racers in **F10**, Race, or in the **Racers** row of the VS rules page.
- Press **F10** in the game for MKW100's settings (racers, teams, items, chaos, picture, sound, controls and more). They are saved in `play\UserData\Config.toml`.
- Online play is turned off.
- Big races are heavy. Start with about 100 racers and go up while "Game speed" at the bottom right stays near 100%.

## Updating later

Close the game, then double-click **Update-MKW100.cmd**. It shows what is new and asks before it does anything. Then it downloads the new version and builds it with the choices you made before.

- Your settings and saves stay. Copies of them go to `play\backups` first (the last three are kept).
- The version you had is kept too: **Previous-Version.cmd** switches back to it, and forward again.
- Did you save a race to disk (F6)? Finish it first: only the version that saved it can go on with it.
- F10 (at the top) and the first lines of the log say which version you have.

### Trying the beta

A beta is less tested. Keep the folder you have and give the beta its own. In PowerShell, in the folder that holds `mkw100`:

```powershell
git clone --recurse-submodules -b 1.2.0-beta https://github.com/vinichenzo279-wq/mkw100 mkw100-beta
```

Then double-click **Install-MKW100.cmd** in `mkw100-beta`. It builds everything once more and needs its own 5 GB.

- **Your saves:** start the beta once and close it, then copy the folder `mkw100\play\UserData\NAND` over `mkw100-beta\play\UserData\NAND`. Don't copy `Config.toml`: the folder of your saves is written in it, and the beta would use the saves of your old version.
- **Later:** start **Update-MKW100.cmd** in `mkw100-beta` again. It gets newer betas, and 1.2.0 itself when it is out. Settings and saves stay.
- **Problems:** say what you did and send `console.log` from the newest folder in `mkw100-beta\play\UserData\Logs`.

### Updating by hand

**Is there no Update-MKW100.cmd in your folder?** Then you have 1.1.0 or older. Open PowerShell in the `mkw100` folder once and run these two, then double-click **Install-MKW100.cmd**:

```powershell
git pull
git submodule update --init
```

**Coming from the racers-10k branch?** It is finished, and `git pull` there brings nothing new any more. Everything in it is now in the main version. Open PowerShell in that `mkw100` folder once and run:

```powershell
git fetch origin
git switch main
```

Then double-click **Update-MKW100.cmd**. Settings and saves stay.

## Your own Mii

Double-click **My-Mii.cmd**, choose your Mii and click **Use this Mii**. It lists the Miis Dolphin has on this PC, and opens Wii Mii files (`.mii`, `.miigx`, `.mae`, `.rsd`, `RFL_DB.dat`). Then choose it in the game: licence settings, Change Mii. Dolphin's and WheelWizard's files are only read. Miis from a 3DS, Wii U or Switch don't work.

## If something goes wrong

The window shows an error and stops. The common ones:

| Error says | What to do |
|---|---|
| `Missing game data: ...GameAssets\DATA` | The path you typed is not the WiiCompiled folder. Check step 1 and run again. |
| `Missing user-owned main.dol` / `StaticR.rel` / `original cached dependencies` | Your WiiCompiled install has no build kit. Rerun the WiiCompiled installer with it (step 1). |
| `The game files are not the ones needed` or `The game in this WiiCompiled folder is ...` | The message says what was found: another region, another revision, or a changed or damaged file. MKW100 only works with an unmodified European (PAL) disc, `RMCP01`, although WiiCompiled itself also accepts the American and Japanese ones. Run the WiiCompiled installer again with a PAL disc image, then this one. |
| `dotnet.exe not on PATH` or `no SDK installed` | Do step 2 again, then open a **new** window and rerun. |
| `git.exe is needed` | Do step 3 again, then open a new window and rerun. |
| `Aurora source (run "git submodule update --init" ...)` | You cloned without `--recurse-submodules`, or downloaded the code as a ZIP (a ZIP has no submodule). Run `git submodule update --init` in the `mkw100` folder, or clone as in step 4, then rerun. |
| `error NU1100: Unable to resolve 'YamlDotNet'` (or `Tomlyn`) | The .NET SDK could not download its packages. Check that you are online, update to the latest `mkw100` (it brings its own package source), then rerun. |
| `Close WiiCompiled.exe, then rerun the installer` | The game is still open. Close it and run the installer again. |
| `Build failed; see build-logs` | Something went wrong while compiling. Send the newest files in `mkw100\build-logs\` to whoever helps you. |

If you want to start over, delete the `install-options.json` file in the `mkw100` folder. The installer then asks for your WiiCompiled folder again.

Retro Rewind and Item Fever versions are described in `README.md`.
