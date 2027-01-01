# Testing MKW100 online (netplay) with another computer

MKW100's online play is being tested. This page is for a friend who joins a room over the
internet. Everything runs on your own computer from your own game files, like the normal MKW100
install. Windows and Mac can be in the same room from version 1.3 on.

## 1. Get the same version

You need everything from [INSTALL.md](../../INSTALL.md). Online play is part of the normal install.

**Everybody in a room needs exactly the same version.** Before anything else, press **F10** in the
game, open **Online**, and compare the **Online version** at the bottom. It is the same on Windows
and Mac when both were built from the same version. "local changes" means that files in the folder
were changed: such a build only plays with a copy of itself.

**Already have MKW100?**

- **Windows:** double-click **MKW100.cmd** and press **Update** when it offers one. (Or double-click
  Update-MKW100.cmd.)
- **Mac:** in Terminal, in the mkw100 folder:

  ```sh
  git switch main
  git pull
  git submodule update --init
  ```

  Then build again as in INSTALL.md, "Installing on a Mac".

Play the **normal game**: online is not tested in Retro Rewind and Item Fever, and it is off in the
game with your own Gecko codes. Do you use a **My Stuff** folder? Other music and menus are fine, but
the courses, karts and items in it must be the same for everybody, or the room refuses you.

## 2. Connect the two computers

The host's computer must be reachable from yours. Pick one:

- **Tailscale (easiest, no router settings).** Both install Tailscale from tailscale.com and sign in.
  The host shares their computer with you (the machine's **Share** option in Tailscale's admin console). The host's address is the one Tailscale shows, starting with `100.`.
- **Port forwarding.** The host forwards **UDP port 7100** on their router to their computer and tells
  you their public address. This does not work if their internet provider shares one public address
  between customers (CGNAT); use Tailscale then.

In the same home network neither is needed: use the address starting with `192.168.` or `10.`.

**The host's firewall.** The first time a room opens, Windows asks whether to let WiiCompiled
through: allow it. Was the question closed or answered with no? Then nobody can join, and Windows
does not ask again. Open **Windows Security**, Firewall & network protection, "Allow an app through
firewall", and tick WiiCompiled for both kinds of network. A Mac may ask whether the game may use
the local network: allow it.

## 3. Join the room

1. **Play the course once offline first**, on both computers. The first time, the game prepares
   pictures for a while, and the others would have to wait for it.
2. Start the game: **MKW100.cmd** and **Play** on Windows, `open build-macos/Products/WiiCompiled.app`
   on a Mac.
3. In the **main menu**, press **F10** and pick **Online** (or press the online button, Nintendo WFC).
4. Type your name, pick your character and vehicle, and tick **Automatic drift** if you want it.
5. **Join a room** tab: type the host's address (for example `100.101.102.103` or
   `100.101.102.103:7100`) and press **Join**.
6. Wait in the room; the host starts each race. After a race the game goes back to the room.

The host sets the laps, the CPU racers and the items in F10 before the start. During a race nobody
can change them.

**The picture stands still?** Then the game waits for another player. The title of the window says for
whom and for how long. In fullscreen there is no title; switch to a window before the race, with
Alt+Enter in the main menu or the room, if you want to see it. Don't close the game: at the start it
can take up to two minutes, in the race a few seconds. Whoever does not answer for five seconds in the
race is out of it, and can drive in the next one. For the host it takes longer: 15 seconds when their
game is gone, up to a minute when it only hangs.

## 3b. Or: the game's own online pages (Worldwide), through the host's server

This is another way, not the same room. When the host runs **Host-OnlineServer.cmd** (an online server
for the game's own online pages; [netplay-server.md](netplay-server.md)), you need no room address and
no panel:

1. **Windows:** start **Play-Online.cmd** (not the Play button) and type the host's address when it
   asks: their public address, or their Tailscale address (100.x). It remembers it; press Enter next
   time. **Mac:** start the game from Terminal, with the host's address in place of HOST:

   ```sh
   MKW100_NETPLAY_WFC=1 MKW100_NETPLAY_LOBBY=HOST:7200 build-macos/Products/WiiCompiled.app/Contents/MacOS/WiiCompiled
   ```

2. In the main menu: **Nintendo WFC**, then **Worldwide**, then VS. You find the host (and anyone
   else searching), vote on the course together, and race; after each race you go back to the
   vote. Nobody there? Then the address or the version is not the same: this way does not say so.

The host forwards UDP 7200 and 7110-7125 instead of 7100 (or uses Tailscale). Nothing needs
forwarding on your side.

## 4. What to tell the host

- Did joining work? If the game showed a red message, what did it say?
- Did races feel smooth, or did they stutter or slow down?
- Did the game say that the race is **no longer the same on every computer**, or that somebody does not
  answer any more? When, and did you both finish in the same place?
- If something broke: send the newest log and say roughly when it happened. The host's log matters most.
  - Windows: `console.log` in the newest folder in `play\UserData\Logs` (one folder per game start).
  - Mac: the newest folder in `~/Library/Application Support/WiiCompiled/Logs`.
  - In the log, "DESYNC" marks a race that came apart, and "dropped" a player who was lost.
