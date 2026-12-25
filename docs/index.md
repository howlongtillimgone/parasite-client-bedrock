---
hide:
  - navigation
  - toc
---

# Parasite Client { .pc-sr-only }

<div class="pc-hero" markdown>

![Parasite Client: overpowered in your own worlds, fair everywhere else](assets/banner.png)

[:material-download: Download](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest/download/ParasiteClient-Setup.exe){ .md-button .md-button--primary }
[Get started](getting-started/install.md){ .md-button }
[:fontawesome-brands-discord: Join the Discord](https://discord.gg/7FPT94V4gB){ .md-button }
[Browse all 129 features](using/features.md){ .md-button }
[Source on GitHub](https://github.com/howlongtillimgone/parasite-client-bedrock){ .md-button }

</div>

**Parasite Client** is an open-source mod client for **Minecraft: Bedrock Edition on Windows**. It adds a
frosted, animated HUD, a full in-game menu, a Quick Wheel, a live HUD editor and a desktop launcher. It also has a
set of overpowered features: fly, X-ray, ESP, nuker and more.

The overpowered features only ever run **in your own worlds**. A mode gate checks every frame where you are playing:
<span class="pc-mode sp">SINGLE-PLAYER</span>, <span class="pc-mode hosted">HOSTED</span> or
<span class="pc-mode server">SERVER</span>. On servers and Realms you only get fair, client-side
quality-of-life features. You can't switch that off, by design.

<div class="grid cards" markdown>

-   :material-shield-check:{ .lg } **Fair play by design**

    ---

    Every feature has a scope. The gate fails safe: if the client isn't sure where you are, it assumes a server.

    [:octicons-arrow-right-24: Modes and fair play](using/modes.md)

-   :material-view-dashboard-edit:{ .lg } **A HUD you can shape**

    ---

    36 HUD items in the ParasiteGames look: frosted panels, gliding numbers, glow and veins. Drag, snap and
    restyle them live in the game.

    [:octicons-arrow-right-24: HUD, editor and effects](using/hud.md)

-   :material-gesture-tap-button:{ .lg } **Menu, wheel and launcher**

    ---

    ++insert++ opens the in-game menu, hold ++left-alt++ for the Quick Wheel, and ++right-shift++ brings up
    the desktop launcher.

    [:octicons-arrow-right-24: Keys and controls](getting-started/keys.md)

-   :material-puzzle:{ .lg } **129 features**

    ---

    HUD info, visuals, input and chat tools for anywhere, plus movement, vision, world and combat for your
    own worlds.

    [:octicons-arrow-right-24: Feature catalogue](using/features.md)

-   :material-magnify-scan:{ .lg } **Built to survive updates**

    ---

    Game functions are found by byte signature at start-up. A missing one greys out only the features that need
    it, with a reason.

    [:octicons-arrow-right-24: Signatures and game updates](dev/signatures.md)

-   :material-test-tube:{ .lg } **Tested in the real game**

    ---

    3,172 gate and feature-logic checks, a launcher self-test, and an in-game test that drives every hook and feature in your
    own world.

    [:octicons-arrow-right-24: Testing](dev/testing.md)

</div>

## See it

<div class="grid pc-shots" markdown>

<figure markdown="span">
  ![The ParasiteGames HUD in a world](assets/screenshots/hud.jpg){ loading=lazy }
  <figcaption>The HUD: big numbers, keystrokes, compass, key binds and chunk borders</figcaption>
</figure>

<figure markdown="span">
  ![The in-game menu on the HUD page](assets/screenshots/menu-features.jpg){ loading=lazy }
  <figcaption>The in-game menu (<kbd>Insert</kbd>): feature cards with settings, stars and key binds</figcaption>
</figure>

<figure markdown="span">
  ![The Quick Wheel](assets/screenshots/quick-wheel.jpg){ loading=lazy }
  <figcaption>The Quick Wheel: hold <kbd>Left Alt</kbd>, flick towards a favourite, let go</figcaption>
</figure>

<figure markdown="span">
  ![The launcher's Home page](assets/screenshots/launcher-home.jpg){ loading=lazy }
  <figcaption>The launcher: inject, see the mode, quick toggles and profiles</figcaption>
</figure>

</div>

## Where to start

| You want to… | Read |
|---|---|
| Install it and play | [Install and first run](getting-started/install.md), then [Keys and controls](getting-started/keys.md) |
| Know what runs where | [Modes and fair play](using/modes.md) and [Server rules](using/server-rules.md) |
| Find a feature | [Feature catalogue](using/features.md) |
| Make the HUD your own | [HUD, editor and effects](using/hud.md) and [Profiles, keys and waypoints](using/profiles.md) |
| Build it or add a feature | [Building](dev/building.md), [Architecture](dev/architecture.md), [Writing a feature](dev/writing-a-feature.md) |
| Fix a problem | [Troubleshooting](reference/troubleshooting.md) and the [FAQ](reference/faq.md) |
| Ask a question, or hear about new releases | The [ParasiteGames Discord](https://discord.gg/7FPT94V4gB) has a Parasite Client area: help and chat, and every new release is posted there |

!!! warning "Not affiliated with Mojang or Microsoft"
    Parasite Client is a fan project. It isn't made, endorsed or supported by Mojang Studios or Microsoft.
    Minecraft is a trademark of Mojang Synergies AB. Respect the rules of every server you join; using any
    mod client is at your own risk.
