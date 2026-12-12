# Updates

The launcher keeps Parasite Client up to date. It tells you when a new version is out and installs it in one click,
but only when you click.

## How it works

1. **It looks for a new version** when it starts (after about 5 seconds) and then every 6 hours, as long as it's
   open. It does this by downloading one small file, `latest.json`, from the project's
   [GitHub releases](https://github.com/howlongtillimgone/parasite-client-bedrock/releases). That file says what the
   newest version is, where its installer is, its size and its SHA-256.
2. **If there's a newer version**, Home shows a gold **Update** box at the top of the right-hand column: the new
   version, the Minecraft version it was tested with (and yours, if it's different), and three buttons:

    | Button | What it does |
    |---|---|
    | **Update now** | Downloads the installer and installs it (below). |
    | **What's new** | Opens the release notes on GitHub. |
    | **Not now** | Hides the box until the launcher starts again. |

3. **Update now** downloads the installer (a progress bar shows how far it is), then checks it:
    - its **size** and **SHA-256** must match `latest.json` exactly;
    - its **signature**: a file with a broken signature is always refused. Once releases are signed, a signed
      launcher also refuses an installer that isn't signed by the same publisher.

    If anything doesn't match, nothing is installed: the box says why, with a **Try again** button.
4. **It installs quietly.** The launcher starts the installer without any windows and closes. The installer puts the
   new version in the same folder, keeps your `data` folder, and opens the launcher again. Activity on Home then says
   *Updated from 0.2.0 to 0.3.0*.

<figure markdown="span">
  ![Home with the Update box at the top of the right-hand column](../assets/screenshots/launcher-update.jpg){ width="900" }
  <figcaption>A new version is out: the Update box on Home.</figcaption>
</figure>

## If Minecraft is running

Updating the launcher doesn't touch a game that's already running. The game keeps the client it loaded until you
reload it. After an update, Home says so: *The game has client 0.2.0 - Reload client to use 0.3.0*. Click
**Reload client** (no need to restart Minecraft), or just carry on and the new client loads next time.

## Settings → Updates

| Control | What it does |
|---|---|
| *This is Parasite Client x.y.z* | The version you have, and what the last check found. |
| **Check for updates** | Looks right now. |
| **All releases** | Opens the list of every release on GitHub. |
| **Check for updates automatically** | On by default. Off: the launcher only looks when you click **Check for updates**. |

## Privacy

Checking for updates is one HTTPS download of `latest.json` from github.com (GitHub then serves it from its download
servers). The launcher sends nothing else: no account, no ID, no information about your PC or your game. Like any
download, GitHub sees your IP address. Switch the automatic checks off if you'd rather it didn't look at all.

## Copies built from source

A copy you built yourself (running from `bin\Release\` in the repository) never offers updates. Settings → Updates
says *Built from source*: update it with `git pull` and `.\build.ps1`.

## If an update goes wrong

| What you see | What to do |
|---|---|
| *Couldn't check for updates* | You're offline, or GitHub didn't answer. It tries again in 6 hours, or click **Check for updates**. |
| *The update didn't install: the download doesn't match its SHA-256* (or *is the wrong size*) | The download was cut short or changed on the way. Click **Try again**. If it keeps happening, download the installer from the [release page](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest) and run it. |
| *...the installer's signature is broken* or *...signed by someone else* | Don't install it. Please [open an issue](https://github.com/howlongtillimgone/parasite-client-bedrock/issues). |
| The launcher closed but didn't come back | Start it from the Start menu. The installer writes what it did to `data\logs\update-install.log`. |
| Activity says *The update didn't install: still x.y.z* | The installer didn't finish. See `data\logs\update-install.log`, or run the newest installer from the release page yourself. |
