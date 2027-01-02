# Changelog

Every version of the Infinity Launcher, newest first. The launcher shows this file under the bell on Home.

## Unreleased

## 0.4.17 (2027-01-02)

- **Mario Kart 8 Deluxe plays online with MK8-online 0.10 too.** Pressing Play could not start that version of the recomp online.

## 0.4.16 (2027-01-02)

- **A game is checked after every update, before you play it.** Some updates of Mario Kart World and Mario Kart 8 Deluxe need the game's files built again; the launcher went straight to Play, and the game crashed. An update of a game or of its online mod now runs the game's setup too, in every game whose setup can do that without asking for your files again. It builds again only what changed, and is over quickly when nothing did.
- **An update that did not finish no longer leaves Play there.** If it fails, is cancelled or the launcher closes meanwhile, the game's button says "Set up" until its setup goes through.
- **Those games ask for their setup once after this update.** It puts right a game that was already updated without its setup.

## 0.4.15 (2027-01-01)

- **Host a match, or join one by address.** In a game that can do it, the arrow beside Play has both: you meet your friends directly, without a server. It says first that they can then see your IP address.
- **Run a game's own tools from its page.** A game can offer them in its Installation tab, such as one that brings your Miis over from an emulator or a file. The launcher shows what the tool did.
- Both appear in a game once its own update asks for them. Super Smash Bros. Ultimate will be the first.
- **Super Smash Bros. Ultimate no longer offers a launcher it does not have.** The arrow beside Play had an "Open OpenSmash-Ultimate" that only started the game.

## 0.4.14 (2027-01-01)

- **Open a game's logs folder.** The Installation tab has a button for it, and for the saves folder, in the games that name theirs.
- **Ready for more games' mods.** The Mods tab can now look after the mods of games that keep their own list of them, such as Super Smash Bros. Ultimate. The tab appears in such a game once its own update asks for it.

## 0.4.13 (2027-01-01)

- **Games on a console with its own matches say so.** When a game can also be played on a Nintendo Switch whose players only meet each other, its page says that instead of calling it cross-play. No game has this yet.
- **Another network's name cannot pass for Infinity's.** The launcher refuses a game that names one so that it looks like "Infinity" or "official".

## 0.4.12 (2027-01-01)

- **Pick another network on the Servers tab.** A game that also plays on servers that are not Infinity's now offers them there, and playing offline. If a network needs an account, its sign-in shows on the game's page only while that network is picked. The next version of Super Smash Bros. Ultimate brings OpenSmash's servers this way.
- **The Lobbies tab says when it has none for your server.** With a server picked that is not Infinity's, it says that lobbies are only available on Infinity's servers.
- **A game that restarts itself still counts as playing.** On Windows, the launcher took a game for closed when it started itself again, as Super Smash Bros. Ultimate does with its "Restart now".

## 0.4.11 (2027-01-01)

- **Play Super Smash Bros. Ultimate on Infinity's server, on OpenSmash's, or offline.** As the game's next version brings it, its settings have the choice of the network. With OpenSmash's chosen, the game's page has the sign-in to your OpenSmash account, in your browser, and the launcher keeps you signed in.
- **The launcher says when Super Smash Bros. Ultimate starts offline.** If you are not signed in, or the service did not answer, the game's page tells you so.
- **Choose the optional parts of a game's setup.** For a game whose setup has some, such as HDR, its page has a switch for each. A change counts from the next time the game is set up or updated.

## 0.4.10 (2026-12-31)

- **Choose whether Discord shows what you play.** As their next versions bring it, Infinity's games show on your Discord profile which one you are in and what you are doing there. Settings > General has one switch for all of them, on by default; a change counts from the next time you start a game.

## 0.4.9 (2026-12-30)

- **Add any recomp, not only Infinity's.** Add a game has a new option at the bottom, "Add a non-Infinity recomp": pick its folder, the program that starts it and its launch arguments, and choose its cover, icon, background and logo from SteamGridDB as you type, with an accent color to match. It then shows on Home with your other games, the last played first. Infinity leaves its files and saves where they are, and its page's settings change any of it later.
- **A recomp you add brings what it says of itself.** When its folder has a `recomplauncher.json`, Infinity uses it: the name, program and arguments are filled in for you, its settings open from the game's page, its own setup runs with your copy of the game, and its saves, logs and error messages are known. If the folder is one of Infinity's games, you are told, and can add it as that one to play online.

## 0.4.8 (2026-12-29)

- **The setup of Splatoon Raiders shows what it is doing.** The bar moves with each step of the build instead of staying where it was, and if the setup fails, the game's page says why.

## 0.4.7 (2026-12-29)

- **The launcher uses far less of the processor while it is open.** The moving border of what you are on turns only while the launcher is the active window, and a window that is still, behind another or minimised is drawn far less often.

## 0.4.6 (2026-12-29)

- **The launcher takes far less memory.** On Windows it used about 2 GB from the moment it opened; it now uses about 130 MB.

## 0.4.5 (2026-12-29)

- **See what your friends are doing in their game.** The Friends list says it in the game's own words, such as being in a crew room with 2 of 4 players, for the games that tell it.
- **Friends can call you for something.** An invitation can now say what it is for, such as help in a raid.
- **Invitations reach you outside the launcher.** When a friend invites you and the launcher is behind other windows or in the system tray, Windows or your Linux desktop shows the notification; press it to join them. In the launcher it now shows on every page, not only on Home. One that comes while you play is shown after the game, if it still waits. Settings > Notifications turns them off, and the quiet hours hold for them too.

## 0.4.4 (2026-12-29)

- **Your .nup files are joined or split for you.** When a Switch 2 game needs the base game and its update in one file and yours are separate, or the other way round, the launcher makes the files it needs. It asks first, shows every step as it goes, compares every byte with your files, and only then deletes the ones it replaced. If a file is missing, or is another game's, it says so before anything starts.
- A setup now shows how much is done, how fast it goes and the time left while it copies files too, not only while it downloads.
- **Long names in the file browser can be read whole.** The name of the file you are on, with the controller or the mouse, moves sideways to its end and back. Two files whose names differ only at the end can now be told apart.
- Opening a folder in the file browser starts at its first line, not at the line you were on in the folder before.

## 0.4.3 (2026-12-29)

- **Uninstall from the game's page.** The bin on a game's page now uninstalls it, and you choose what goes: the game's files, your saves, its settings and the game file you gave. Saves and settings stay unless you choose them. With nothing chosen the game only leaves Home, as before.
- If a game is off Home but its files are still in your library folder, choosing it in Add a game now lets you delete them.

## 0.4.2 (2026-12-28)

- A lobby shows who plays on a console: a small icon beside the name of a player on Nintendo Switch or PlayStation 5, on the lobby's card and in its list of players. It appears as each game's servers start telling which console a player is on.

## 0.4.1 (2026-12-28)

- When a game's PlayStation 5 program has an update, a red dot on PlayStation 5 and on the Installation tab says so, and you get it in that tab. Launch opens the one you have, and a new release with the very same program is no update.

## 0.4.0 (2026-12-28)

- **Platform.** The page of a game with cross-play lets you choose where to play it. Nintendo Switch says how the game is patched there and downloads Infinity's app for it; on PlayStation 5, Play becomes Launch, which gets the latest version of the game's PlayStation 5 program and opens it on your computer.
- **Tools.** A game's page has a tab with the tools its developer lists: download one, then open it or see it in its folder. Some come with the game or its mod and are ready to open, and some are web pages.
- Cross-play now says which consoles you can meet: Nintendo Switch, PlayStation 5, or both.
- The tabs of a game's page are one line that scrolls when they don't all fit, with the mouse wheel, a drag, or Q and E (LB and RB on a controller), which are now shown at its two ends. The ends fade out where there is more.

## 0.3.0 (2026-12-27)

- Home shows your games by when you last played them, the latest first.
- Closing the window leaves the launcher in the system tray. Settings > General says whether it does that or quits, and Quit on Home always ends it.
- The launcher can start with the system, in the system tray. It is off until you turn it on in Settings > General.
- A game's page says who made its recomp and who made its online mod: the owner of the repository each is installed from.
- The installation tab is simpler: a card for the recomp and one for the online mod, each with its version and its update. Other versions are under "More options".
- When a lobby opens in one of your games, the launcher tells you: inside it, or as a notification of your system while it is in the tray. Never while you play. Settings > Notifications turns it off, for all games or for some, and has quiet hours.
- In the system tray, the launcher no longer shows you online to your friends.
- When Infinity's own server for a game moves to another address, the launcher follows it even if you had picked that server by hand.
- Infinity's game servers have new addresses. The launcher takes them from Infinity's list now, SmashMP's and those of Overbright's and Friends of Duty's leaderboards too.
- Starting the launcher again shows the one that is already open instead of opening a second one.

## 0.2.1 (2026-12-27)

- Games you can play with people on a Nintendo Switch have a CROSS PLAY badge: on Home, under Add a game and on their page.
- A game's page and the choice between recomps and mods name the recomp, and the online mod too when there is one: Mario Kart 8 Deluxe is played with MK8-Online, a recomp with multiplayer of its own. A recomp without a separate mod is by the owner of the repository it is installed from.

## 0.2.0 (2026-12-26)

- Join a friend's game from the Friends list: choose a friend who is playing and press Join, and the game starts and goes straight to them. It works in games made with the Infinity SDK, for a friend whose game is open to join.
- An invitation from a friend shows on Home as it comes, and at the top of the Friends list while it waits. Join goes to your friend, or opens the game, which has the invitation.
- Rename your gamertag, and the launcher stays signed in under the new one.
- The games sign in with a key of their own that is only for playing. Removing a friend, and renaming or deleting your account, is done in the launcher or on the site instead of inside a game.
- Games made with the Infinity SDK show their rooms and servers on their page, each with Join.
- A Beholder of your own can be an http:// address, for one on your home network.
- A game's leaderboards come from the server you play it on, when that server keeps its own: pick any of them, for all time, this month or this week, and see your place. While that server is away, the page keeps what it last showed and says so.
- A player's profile shows their career in those games: their place on each leaderboard, and what else the game's server tells.
- An online mod made by somebody else comes from Infinity's list, and so does each new version of it, always as the exact file the list names. Until there is one, the game starts without the mod.
- Mods and recomps from the community say so. Infinity doesn't check them, so the launcher tells you whose it is and asks before it installs one, or puts one in the place of what you play. It asks once for each, and again if another developer takes it over. Later versions of one you said yes to come by themselves. A new game from the community is marked as new under Add a game, and has no page of its own when the launcher starts.
- When Infinity takes a version of such a mod back, the game's page says so and the game starts without it. Your settings of the mod are kept for the next version.
- The launcher's games are the ones on Infinity now: when a developer publishes a game or an online mod there, it is here within a few hours, without a new launcher. The first start of this version needs a connection to get them. After that, the list you had last stays, and the games you have work without a connection as before.
- A game that Infinity doesn't list right now isn't shown, and Home says how many of yours that is. Nothing of it is removed from your computer, and it comes back with the list.
- Games that are still on their way, like the three Forza games, are no longer on Add a game. They show up once they can be played.
- The recomp under an online mod is the version that the mod's developer named for it, and a newer one comes with the mod's next version. You can still pick another one yourself, after a warning.
- When the recomp and its online mod are by the same author, the recomp is updated together with the mod by itself.
- A game can have more than one recomp and more than one online mod, by different people. Choose yours when you add the game, or change it on the game's page under Installation. The mod you had is put away with its settings, and comes back if you choose it again. Another recomp is installed beside the one you have, which stays as it is.
- On Linux and the Steam Deck, a game without a Linux version is dimmed under Add a game, and can't be installed there. One you already have goes on as before, through Proton or Wine.
- The game's page says who made its online mod.
- A game whose multiplayer is built in, and that somebody else makes, is installed and updated only as the files on Infinity's list. You can still pick another version yourself, after a warning.
- Before you install a mod from GameBanana, the launcher says that Infinity hasn't checked it.

## 0.2.0-rc.1 (2026-12-26)

- The first try of the next version, where the games come from Infinity's own list, with mods and recomps from the community. It isn't finished: use it to help test, and keep the launcher you have for playing.
- It has a network of its own, separate from the one you play on: you sign in again, your friends there are the ones who test too, and only what is already entered there is listed: one game for now, Mario Tennis Fever. There are no online servers there yet, so nothing can be played online with it.
- The launcher you have stays as it is. This one keeps its settings, its sign-in and the games it installs in folders of their own ("Launcher Preview" and "Infinity Library Preview"), and it leaves out the games of Recomp Launcher. Let it install its own games: a folder that your other launcher uses would be shared by both. A game that keeps its saves in your user folder has the same saves in both.
- It may stop working when the new network takes the place of today's, planned for Monday, December 28. Take the next version then, or go back.
- To go back, start the launcher you had. If you installed this one in its place, type 0.1.16 in Settings, About.
- It offers you the next release candidate, and the finished version when that is out, which goes on with the settings and games of the launcher you had. The two folders of this one are then yours to delete.

## 0.1.16 (2026-12-22)

- An update that only rebuilds the game's own program (Super Smash Bros. Ultimate's) says it updates the game in about a minute, instead of a rebuild from your copy of about 45 minutes.

## 0.1.15 (2026-12-21)

- Super Smash Bros. Ultimate on players' profiles: their place, points and wins, and their mastery on each fighter.

## 0.1.14 (2026-12-21)

- A game whose lobbies the portal doesn't list says so on its Lobbies tab, instead of saying the portal can't be reached.
- A new version of a game or its online mod is offered as soon as the game library has it, instead of up to 6 hours later.

## 0.1.13 (2026-12-21)

- When a game says its built files no longer fit it (after an update, for instance), the launcher sets it up again by itself, with its own progress bar and the game files you used before, instead of the game rebuilding in a window of its own.
- Ready for games with a native Linux build whose online mod comes as one download for every system: the launcher starts the program made for the build you have, on Windows, Linux and the Steam Deck.

## 0.1.12 (2026-12-21)

- Super Smash Bros. Ultimate keeps you signed in to SmashMP when you close the launcher while you play: your wins still count and you can join the online lobby again until the game ends.

## 0.1.11 (2026-12-21)

- Super Smash Bros. Ultimate plays online on SmashMP: signed in to your Infinity account, Play starts the game online with your Infinity name, and your wins count. Not signed in, or with the server out of reach, it starts offline as before.

## 0.1.10 (2026-12-21)

- Game files picked on a shared drive (a NAS or another computer, also on Linux and the Steam Deck) are copied to the game's folder before its setup, with their progress and speed shown, instead of being read over the network, which could make a setup take many hours. A setup tried again does not copy them twice.

## 0.1.9 (2026-12-20)

- **Two new games, in beta: Diablo III: Eternal Collection and Super Smash Bros. Ultimate.** Both are on Add a game now, and the launcher tells you about them when you open it.
- **Games coming soon.** Add a game now shows the games on their way to Infinity, dimmed: Forza Horizon 2, Forza Motorsport 5 and Forza Horizon 3. Pick one to read what it is. They can't be added yet, and you'll be told when they can.
- **Beta games are marked.** A game whose online play is still being made says Beta on Add a game, on its page and when it's announced. Mario Kart 8 Deluxe is the first one out of beta.
- **New games arrive while the launcher is open.** It looks for changes to the game library every hour, not only when it starts, and takes them in without a restart the next time you're on Home with nothing running. A game that just became playable is announced then.
- **Updates keep working when GitHub says no.** When GitHub's limit for checking updates is spent, the launcher, the recomps and the online mods are checked on GitHub's release pages instead, and their files are still checked against GitHub's own fingerprints. You can also type a version, in Settings > About for the launcher and under Other versions on a game's page, and it is downloaded straight from that release, an older one too.
- **Your own file drive.** Put your game files on a small web server at home with a `drive.json` listing them, and set its address in Settings > Online > File drive. Setting a game up then checks the drive first, downloads what it has (with progress, speed and time left, picking a cut download back up where it stopped) and asks you only for what's missing. A game the drive doesn't have is set up as before.
- **Leaderboards say when they were updated.** Leaderboards, track records and the places and times on profiles are updated once an hour, and each now says when it last was: "Updated 12 min ago · every hour".

## 0.1.8 (2026-12-20)

- **Folder names with accents work from the command line.** Setting up a game with `--setup` and `--install` now uses the folder exactly as you wrote it. Before, a name like `Juegos ñ` came out garbled.

## 0.1.7 (2026-12-20)

- **New games make an entrance.** When a game joins Infinity's library, the launcher shows it to you: its art, what the project is and who made it. Take me there opens Add a game, where the new ones come first, glowing and marked NEW. Several new games come one after the other, and each is shown once.
- **Licenses are yours to accept.** When a game's setup downloads something under another company's license, such as Microsoft's compiler files, the launcher shows which one it is and where to read it, and waits for your answer. It asks once for each game, and again only if the license changes.

## 0.1.6 (2026-12-20)

- **Mario Kart World plays on Linux and the Steam Deck.** A finished setup went back to Configure and never let you play, because the launcher looked for the Windows program. If that happened to you, your game is already built: with this version it is ready to play.
- **A game picked from a network share is copied once.** On Linux, Mario Kart World now uses the very file that was copied, kept in the game's folder, with no second copy and no question about it. For the other games that copy is deleted once the setup is done, and one that didn't finish keeps it, so you don't wait for it again.
- **New games and versions without a new launcher.** The games now come from Infinity's game library. The launcher checks it each time it opens, downloads what changed and offers to restart. Without a connection it keeps the games it has.
- **Metroid Dread updates itself** like the other games Infinity builds.
- **Need for Speed Underground 2** starts from Overbright 0.14.0.
- **What an update does is said right.** Updates that only download no longer say they build the game from your copy.

## 0.1.5 (2026-12-19)

- **Need for Speed Underground 2**, with Overbright, on Windows and Linux. Point the launcher at the folder of your own copy (PC, version 1.2) and play: nothing is built, and the folder is left as it is.
- **Join a race from the launcher.** Underground 2's Lobbies tab lists the public lobbies, and Join starts the game and takes you straight into one. A lobby that is full or of another version says so. Its leaderboard is the month's points.
- **Other versions of an online mod.** A game's Installation tab lists every version of its online mod, as it did the recomp's: go back to an older one and it stays until you take the latest.
- **Pre-releases are told apart.** Alpha, beta and release candidate versions are marked as such and never installed by themselves. Turn on Offer pre-releases, under a game's online mod, to be offered the mod's.
- **Track records for Mario Kart World are in.** Every track's best time is on its leaderboard, and a player's own times, with their place on each track, are on their profile.
- **An icon of its own.** The launcher has the Infinity logo as its icon, and the updater one that tells it apart.
- **Back to the supported version** is shown only when another version of the recomp is installed.

## 0.1.4 (2026-12-19)

- **Mario Kart World's keys and buttons.** Its options have a new category, Key bindings: choose two keys or mouse buttons and the controller button for each action, or go back to the defaults. What you already chose in the game is there too.
- **Open Mario Kart World Recompiled opens it.** The second choice under Play went straight into the game, as Play does. It now opens the recomp's own launcher.
- **A game you start gets the keyboard.** A game could open without it, so a controller worked while keys such as F1 did nothing.
- **Who is playing** is shown once you're signed in: the launcher now asks Infinity at its new address for it, and for the leaderboards, lobbies and profiles.
- **A new leaderboard.** Its categories are beside it: the global one, and the season, championship and event ones still to come.
- **Track records for Mario Kart World.** Every track, its best time and who holds it. Open Mario Kart World's card on a player's profile to see their place and all their times. They show "Coming soon" until the network has them.

## 0.1.3 (2026-12-19)

- **Nothing to set up inside the game.** Every online mod now starts with your gamertag, your sign-in and your server already filled in, so you never need to choose a gamertag or a server in the game's own menus.
- **Metroid Dread from your NSP files.** Choose your `prod.keys`, the game's NSP and its update's, and the launcher extracts them and puts the update together with the game. A folder you already extracted still works.
- **Mario Kart 8 Deluxe asks for your `prod.keys` file.** Its setup opened a folder picker for it, so it ended with "prod.keys was not found". It now opens a file picker, and a missing file is said before the build starts.
- **The files you chose before are offered again.** When a setup runs again, each file it needs shows the one you gave last time: use it, or choose another. Your `prod.keys` is offered to every game that needs it.
- **Mario Tennis Fever installs.** A finished setup was shown as failed ("the setup ended but the game is not there"). If you saw that, your game is already built: with this version it is ready to play, with no need to set it up again.
- **A game you already play keeps its saves.** Pick the folder of a Mario Kart World or Mario Kart 8 Deluxe you played on its own and it opens with the saves, settings and mods it has, with no second setup. A folder you chose inside Mario Kart World is followed too.
- **Saves in two places?** The launcher asks once which ones you play with, with the date each was last used, and leaves the others as they are.
- **A disk that isn't connected** no longer gives you an empty game: the launcher tells you which folder is missing.
- **Your own game folder is safe.** Uninstalling a game whose folder you picked yourself now only takes it off Home. Its folder is deleted only if you ask for it, and your saves are kept even then, unless you choose to remove them too.
- **Saves are found wherever the game keeps them**, not only in the launcher's own place, and all of them are listed before anything is removed.
- **Updates leave your files alone.** A new version of a game no longer replaces saves, settings or mods kept beside the program.
- **Sign out, or switch to another gamertag**, in the launcher, and the games follow at their next start.
- **Your sign-in stays where it belongs.** On a server with accounts of its own, your Infinity account is not left in the game's settings.
- **The privacy policy is asked before you play**, not inside the game.
- **Mario Kart 8 Deluxe** makes your first Mii, named after your gamertag, if you have none. You can change it in MK8-online.
- **Mario Kart World** with more than one player profile: the online settings now go to the profile you play as.
- **Metroid Dread** uses your gamertag, and a server you open in the game is listed online. You can turn that off in its ONLINE tab.
- **Steam Deck and Linux:** Star Fox now gets your account and server when it runs through Proton.
- **If the server list can't be reached**, the game uses the last server it knew.

## 0.1.2 (2026-12-18)

- **What's new, under the bell.** A bell on Home opens this changelog. When a new version is out, the bell has a red dot, and its page opens with the new version on top: update now, or not now.
- **Updates are offered at start.** When a new version is out, the launcher asks once: Update, or Not now.
- **Your infinity.ini is yours.** The downloads no longer bring one, so copying a new launcher over an old one keeps where your data is. The launcher makes the file when there is none, and adds only what a new version needs to one that's there.
- **The downloads bring this changelog, the README and the license** beside the programs.
- **Settings > About shows the launcher's real version** (it said 0.0.0).

## 0.1.1 (2026-12-18)

- **Play goes straight into the game.** It skips each recomp's own launcher. For Mario Kart 8 Deluxe, the launcher takes your seat on your server, waiting in line if it's full, and the game starts online as you. You don't sign in a second time.
- **The caret beside Play** opens the recomp's own launcher instead, for every game.
- **Every online mod at its latest release.** MKWMP 2.0.17, which the official server now asks for; MTFRecompMP 0.2.2; SpaceAnimalsMP 0.3.5, which uses your Infinity sign-in; and SpyAgentMP 2.3.0.
- **Keyboard and mouse typing.** With a keyboard or mouse in hand, text fields are edited in place, with the usual shortcuts. A controller or touch still brings up the on-screen keyboard.
- **Settings > Data.** Open the launcher's data folder, or make it portable by keeping its data beside the launcher. You can also open your game library or move it to another folder or drive, with every game in it.
- **MK8-online installed by its own installer** now shows up in the launcher.
- **The updater** puts itself back if it goes missing.
- **Languages.** Hindi is no longer offered. The launcher speaks 24 languages.

## 0.1.0 (2026-12-18)

The first release: one launcher for every game in the Infinity network, on Windows, Linux and the Steam Deck.

- **One sign-in for every game.** Sign in with Discord once; every Infinity mod then plays online as you.
- **Sets your games up for you.** From your own copy of a game, it downloads the recomp, builds the game, installs the multiplayer mod and sets everything up. Games you already have, from Recomp Launcher or by hand, show up too.
- **Friends and profiles.** One friends list across every game: who's online, what they're playing, requests and invitations. Players' profiles show their games, places and friends.
- **Up to date.** Recomps and online mods take their new releases; any earlier release can be installed again from the game's page.
- **Updates itself.** A new launcher version downloads in the background and installs when the launcher closes, then starts again.
- **Controller first**, for the Steam Deck and the couch, and just as usable with a mouse and keyboard. 25 languages, light or dark.

You always supply your own copy of each game. The launcher never downloads games or asks for keys.
