using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Parasite.Launcher.UI;

namespace Parasite.Launcher.Core
{
    /// <summary>
    /// ParasiteLauncher.exe --selftest &lt;folder&gt;: opens the window off-screen with a fake client state (no game, no pipe),
    /// checks that the overpowered sections follow the mode (SINGLE-PLAYER / HOSTED / SERVER), that toggles and settings
    /// become pipe commands (favourite stars, the HUD style controls, Edit in game too), and saves PNGs of every page to the
    /// folder. Exit code 0 = all passed.
    /// </summary>
    public static class SelfTest
    {
        static readonly List<string> Results = new List<string>();
        static int failed;

        static void Check(bool ok, string what, string detail = null) { Results.Add((ok ? "PASS " : "FAIL ") + what + (detail == null ? "" : "  -  " + detail)); if (!ok) ++failed; }

        static void Pump(int ms = 0)
        {
            var end = DateTime.Now.AddMilliseconds(ms);
            do
            {
                var frame = new DispatcherFrame();
                Dispatcher.CurrentDispatcher.BeginInvoke(DispatcherPriority.ContextIdle, new Action(() => frame.Continue = false));
                Dispatcher.PushFrame(frame);
                if (ms > 0) System.Threading.Thread.Sleep(15);
            } while (DateTime.Now < end);
        }

        /// <summary>Clicks a button or switch as the user would: a switch flips first, then Click is raised.</summary>
        static void Click(object o)
        {
            if (o is System.Windows.Controls.Primitives.ToggleButton t) t.IsChecked = t.IsChecked != true;
            ((UIElement)o).RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent));
        }

        /// <summary>The last theme command sent, parsed (null if none).</summary>
        static object LastTheme()
        {
            var json = ClientLink.Sent.LastOrDefault(x => x.Contains("\"cmd\":\"theme\""));
            return json == null ? null : Json.Parse(json);
        }

        static int Chosen(System.Windows.Controls.WrapPanel choices) =>
            choices.Children.OfType<System.Windows.Controls.Button>().ToList().FindIndex(b => b.BorderBrush == Ui.B(Ui.RedHi));

        static bool Same(IEnumerable<string> a, params string[] b) => new HashSet<string>(a).SetEquals(b);

        static void Shot(FrameworkElement el, string file)
        {
            el.UpdateLayout();
            var rtb = new RenderTargetBitmap((int)el.ActualWidth, (int)el.ActualHeight, 96, 96, PixelFormats.Pbgra32);
            rtb.Render(el);
            var enc = new PngBitmapEncoder();
            enc.Frames.Add(BitmapFrame.Create(rtb));
            using (var f = File.Create(file)) enc.Save(f);
        }

        public static int Run(Application app, string outDir)
        {
            Directory.CreateDirectory(outDir);
            Paths.Init(Path.Combine(outDir, "data"));
            Settings.ReduceMotion = true;   // still frames
            Worker.Fake = new GameState { Installed = true, Version = "1.26.70.3", Pid = 4242, ClientLoaded = true, WindowReady = true, GraphicsReady = true };
            // A client with favourites but none starred yet: the launcher's old Home pins become favourites, once.
            Settings.PinsMoved = false;
            ClientLink.FakeState = Fake("SINGLE-PLAYER", favs: new string[0]);
            var w = new MainWindow { Left = -20000, Top = 0, ShowActivated = false, ShowInTaskbar = false, WindowStartupLocation = WindowStartupLocation.Manual };
            w.Show();
            Pump(300);
            try
            {
                var favSent = ClientLink.Sent.Where(x => x.Contains("\"favourite\"")).ToList();
                Check(Settings.PinsMoved && Settings.Pinned.All(id => favSent.Contains("{\"cmd\":\"favourite\",\"id\":\"" + id + "\",\"on\":true}")),
                      "the old Home pins become favourites", string.Join(" ", favSent));
                ClientLink.Sent.Clear();
                w.RefreshNow(); Pump(100);
                Check(!ClientLink.Sent.Any(x => x.Contains("\"favourite\"")), "... only once");
                var old = ClientState.From(Fake("SERVER", oldClient: true), true);
                Check(!old.HasFavourites && old.Modules.All(m => !m.Fav) && old.HudPreset == 0 && old.HudBlur && old.HudAnim && old.HudAccentEdge
                      && old.HudNumbers == 0 && old.HudGlow && Math.Abs(old.SoundVolume - 0.6) < 1e-9 && old.Splash,
                      "an older client reads as no favourites and the default HUD style"); 
                ClientLink.FakeState = Fake("SINGLE-PLAYER");

                // Home: quick toggles are the favourites
                w.Navigate("home"); Pump(300);
                var hp = (HomePage)w.PageFor("home");
                Check(Same(hp.QuickIds, FavIds), "Home's quick toggles are the favourites", string.Join(",", hp.QuickIds));
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "1-home.png"));
                ClientLink.FakeState = Fake("SINGLE-PLAYER", favs: new[] { "hud.fps", "hud.keystrokes", "hud.direction", "view.zoom", "view.hitboxes", "input.togglesprint", "move.fly", "vision.xray" });
                w.RefreshNow(); Pump(300);
                Check(hp.QuickIds.Count() == 6, "Home shows at most 6 quick toggles (and links to the rest)", hp.QuickIds.Count().ToString());
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "1b-home-many-favourites.png"));
                ClientLink.FakeState = Fake("SINGLE-PLAYER");

                // Features in single-player: everything
                w.Navigate("features"); Pump(400);
                var fp = (FeaturesPage)w.PageFor("features");
                Check(fp.CardIds.Contains("move.fly"), "single-player shows Fly");
                Check(fp.CardIds.Contains("combat.reach"), "single-player shows Reach (solo)");
                Check(fp.CardIds.Contains("hud.fps"), "single-player shows FPS (safe)");
                Check(fp.ChipNames.FirstOrDefault() == FeaturesPage.FavChip, "Favourites is the first chip", string.Join(",", fp.ChipNames));
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "2-features-singleplayer.png"));

                // Favourites: the star sends "favourite"; the Favourites chip shows only starred features; search still works
                var ks = fp.Card("hud.keystrokes");
                Check(ks != null && !ks.Starred && fp.Card("move.fly").Starred && fp.Card("hud.fps").Starred, "stars follow the client's favourites");
                ClientLink.Sent.Clear();
                ks.ClickStar();
                Check(ks.Starred && ClientLink.Sent.Contains("{\"cmd\":\"favourite\",\"id\":\"hud.keystrokes\",\"on\":true}"), "the star sends favourite on", string.Join(" ", ClientLink.Sent));
                ClientLink.Sent.Clear();
                fp.Card("hud.fps").ClickStar();
                Check(!fp.Card("hud.fps").Starred && ClientLink.Sent.Contains("{\"cmd\":\"favourite\",\"id\":\"hud.fps\",\"on\":false}"), "a gold star sends favourite off", string.Join(" ", ClientLink.Sent));
                var newFavs = new[] { "move.fly", "vision.xray", "view.zoom", "hud.keystrokes" };   // what the client now reports
                ClientLink.FakeState = Fake("SINGLE-PLAYER", favs: newFavs);
                fp.SelectChip(FeaturesPage.FavChip); w.RefreshNow(); Pump(300);
                Check(Same(fp.CardIds, newFavs), "the Favourites chip shows only starred features", string.Join(",", fp.CardIds));
                fp.Search("zoom"); w.RefreshNow(); Pump(200);
                Check(Same(fp.CardIds, "view.zoom"), "search works inside Favourites", string.Join(",", fp.CardIds));
                fp.Search("speed"); w.RefreshNow(); Pump(200);
                Check(!fp.CardIds.Any(), "search inside Favourites leaves out features that aren't starred");
                fp.Search(""); w.RefreshNow(); Pump(300);
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "2b-features-favourites.png"));
                fp.SelectChip("All"); ClientLink.FakeState = Fake("SINGLE-PLAYER"); w.RefreshNow(); Pump(300);

                // Toggle and setting become commands
                ClientLink.Sent.Clear();
                fp.Card("move.fly").SetOn(true);
                Check(ClientLink.Sent.Any(s => s.Contains("\"toggle\"") && s.Contains("move.fly") && s.Contains("true")), "toggling Fly sends a toggle command");
                ClientLink.Setting("move.fly", "speed", 20);
                Check(ClientLink.Sent.Any(s => s.Contains("\"setting\"") && s.Contains("speed")), "changing a setting sends a setting command");
                ClientLink.Sent.Clear();
                fp.Card("view.zoom").Captured(0x2D);   // Insert: the in-game menu
                fp.Card("view.zoom").Captured(0xA1);   // Right Shift: the launcher
                var keptOut = !ClientLink.Sent.Any(x => x.Contains("\"bind\""));
                fp.Card("view.zoom").Captured(0x47);   // G
                Check(keptOut && ClientLink.Sent.Contains("{\"cmd\":\"bind\",\"id\":\"view.zoom\",\"vk\":71}"),
                      "Insert and Right Shift can't be given to a feature; other keys can", string.Join(" ", ClientLink.Sent));

                // Hosted: solo features hidden, self ones stay
                ClientLink.FakeState = Fake("HOSTED");
                w.RefreshNow(); Pump(300);
                Check(fp.CardIds.Contains("move.fly"), "hosted keeps Fly (self)");
                Check(!fp.CardIds.Contains("combat.reach"), "hosted hides Reach (solo)");
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "3-features-hosted.png"));

                // Server: no overpowered feature at all
                ClientLink.FakeState = Fake("SERVER");
                w.RefreshNow(); Pump(300);
                Check(!fp.CardIds.Contains("move.fly") && !fp.CardIds.Contains("vision.xray") && !fp.CardIds.Contains("combat.reach"), "server shows no overpowered features");
                Check(fp.CardIds.Contains("hud.fps") && fp.CardIds.Contains("view.zoom"), "server keeps the safe features");
                Check(fp.CardIds.Contains("view.hitboxes"), "server lists an allowed server-rules feature");
                Check(fp.CardIds.Contains("view.freelook") && fp.Card("view.freelook").DescText.StartsWith("Paused: banned on The Hive"), "a banned server-rules feature shows as paused, with the server");
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "4-features-server.png"));
                fp.SelectChip(FeaturesPage.FavChip); w.RefreshNow(); Pump(300);
                Check(Same(fp.CardIds, "view.zoom", "hud.fps"), "on a server, Favourites leaves out overpowered favourites", string.Join(",", fp.CardIds));
                fp.SelectChip("Visuals"); w.RefreshNow(); Pump(300);
                Check(fp.CardIds.All(id => id.StartsWith("view.")), "the Visuals chip shows only visuals");
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "4b-features-server-visuals.png"));
                fp.SelectChip("Chat"); w.RefreshNow(); Pump(300);
                fp.Card("chat.autogg")?.Expand(); Pump(300);
                Check(fp.Card("chat.autogg") != null && fp.Card("chat.autogg").HasTextEditor, "text settings get a text box");
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "4c-features-chat.png"));
                fp.SelectChip("All"); w.RefreshNow(); Pump(200);
                w.Navigate("home"); Pump(300);
                Check(Same(((HomePage)w.PageFor("home")).QuickIds, "view.zoom", "hud.fps"), "on a server, quick toggles leave out overpowered favourites");
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "5-home-server.png"));

                // Settings, and the offline state
                // Tools: profiles, key binds (two features on F = a clash), waypoints, HUD layout
                ClientLink.FakeState = Fake("SINGLE-PLAYER");
                w.Navigate("tools"); Pump(400);
                var tp = (ToolsPage)w.PageFor("tools");
                Check(Profiles.Save("Selftest", ClientState.From(ClientLink.FakeState, true)), "a profile saves");
                w.RefreshNow(); Pump(200);
                Check(tp.ProfileRows >= 1, "the profile is listed");
                ClientLink.Sent.Clear();
                var fake = ClientLink.FakeState as Dictionary<string, object>;
                foreach (Dictionary<string, object> mm in (List<object>)fake["modules"]) if ((string)mm["id"] == "hud.fps") mm["enabled"] = false;
                var changes = Profiles.Apply("Selftest", ClientState.From(ClientLink.FakeState, true));
                Check(changes >= 1 && ClientLink.Sent.Any(x => x.Contains("hud.fps") && x.Contains("toggle")), "applying a profile sends the differences", $"{changes} change(s)");
                ClientLink.FakeState = Fake("SINGLE-PLAYER");
                w.RefreshNow(); Pump(300);
                Check(tp.BindRows >= 3 && tp.ClashCount >= 1, "key binds listed with a clash", $"{tp.BindRows} rows, {tp.ClashCount} clash(es)");
                Check(tp.WaypointRows == 2, "waypoints listed", tp.WaypointRows.ToString());
                // Waypoint edits belong to one world: saving says which, and leaving it drops what wasn't saved
                ClientLink.Sent.Clear();
                Click(tp.AddWaypointAt); Pump(100);
                Click(tp.SaveWaypointsButton);
                var wset = ClientLink.Sent.LastOrDefault(x => x.Contains("\"cmd\":\"waypoints.set\""));
                Check(tp.WaypointRows == 3 && wset != null && Json.Str(Json.Parse(wset), "key") == "world:abc",
                      "saving waypoints sends the list with the world it belongs to", wset);
                Click(tp.AddWaypointAt); Pump(100);
                ClientLink.Sent.Clear();
                var elsewhere = Fake("SINGLE-PLAYER");
                ((Dictionary<string, object>)elsewhere["waypoints"])["key"] = "world:other";
                ((Dictionary<string, object>)elsewhere["waypoints"])["list"] = new List<object>();
                ClientLink.FakeState = elsewhere;
                w.RefreshNow(); Pump(300);
                Check(tp.WaypointRows == 1 && tp.WaypointStatus.Contains("dropped") && !ClientLink.Sent.Any(x => x.Contains("waypoints.set")),
                      "unsaved waypoint edits are dropped when you go to another world", $"{tp.WaypointRows} row(s), \"{tp.WaypointStatus}\"");
                ClientLink.FakeState = Fake("SINGLE-PLAYER");
                w.RefreshNow(); Pump(300);
                Check(tp.WaypointRows == 2, "back in the first world, its waypoints show again", tp.WaypointRows.ToString());
                Check(tp.LayoutBoxes >= 3, "HUD layout shows the items on screen", tp.LayoutBoxes.ToString());
                ClientLink.Sent.Clear();
                tp.ResetItem("hud.fps");
                Check(ClientLink.Sent.Contains("{\"cmd\":\"hud.reset\",\"id\":\"hud.fps\"}"), "right-clicking an item in the HUD layout sends hud.reset", string.Join(" ", ClientLink.Sent));
                ClientLink.Sent.Clear();
                Click(tp.EditInGame);
                Check((tp.EditInGame.Content as string) == "EDIT IN GAME" && ClientLink.Sent.Contains("{\"cmd\":\"hudEdit\",\"on\":true}"), "Tools > Edit in game sends hudEdit", string.Join(" ", ClientLink.Sent));
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "5b-tools.png"));
                tp.ScrollTo("Waypoints"); Pump(250);
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "5c-tools-waypoints.png"));
                tp.ScrollTo("HUD layout"); Pump(250);
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "5d-tools-layout.png"));

                ClientLink.FakeState = Fake("SERVER");
                w.Navigate("settings"); Pump(400);
                var sp = (SettingsPage)w.PageFor("settings");
                Check(sp.RuleRows == 4, "Settings lists the four server rules");
                sp.ScrollTo("Server rules"); Pump(200);
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "6-settings-rules.png"));
                // Settings > HUD: the style controls show the client's theme, and each sends its field in the theme command
                ClientLink.Sent.Clear();
                ClientLink.FakeState = Fake("SINGLE-PLAYER", theme: Theme(2, blur: false, anim: true, edge: true, numbers: 1, glow: false, sound: 0.25, splash: false));
                sp.ScrollTo(null); w.RefreshNow(); Pump(300);
                Check(Chosen(sp.PresetChoices) == 2 && sp.BlurSwitch.IsChecked == false && sp.AnimSwitch.IsChecked == true && sp.EdgeSwitch.IsChecked == true,
                      "the HUD controls show the client's style (Classic, no blur)");
                Check(Chosen(sp.NumberChoices) == 1 && sp.GlowSwitch.IsChecked == false && sp.SplashSwitch.IsChecked == false
                      && Math.Abs(sp.SoundSlider.Value - 0.25) < 1e-9 && sp.SoundText == "25%",
                      "number style, glow, splash and sound show the client's values (Inline, off, off, 25%)", $"{Chosen(sp.NumberChoices)} {sp.SoundSlider.Value} {sp.SoundText}");
                Check(!ClientLink.Sent.Any(x => x.Contains("\"theme\"")), "showing the client's values sends nothing back");
                ClientLink.Sent.Clear();
                Click(sp.PresetChoices.Children[1]);
                var th = LastTheme();
                Check(Json.Num(th, "hudPreset", -1) == 1 && Json.Get(th, "hudBlur") is bool b0 && !b0 && Json.Bool(th, "hudAnim") && Json.Bool(th, "hudAccentEdge"),
                      "picking Minimal sends hudPreset 1 (and the other HUD fields)", ClientLink.Sent.LastOrDefault());
                Check(Json.Get(th, "hudBg") != null && Json.Get(th, "hudRounding") != null && Json.Get(th, "hudShadow") is bool && Json.Get(th, "scale") != null,
                      "the theme command keeps panel opacity, rounding, shadow and size");
                Check(Json.Get(th, "accent") == null, "the theme command leaves the game's accent colour alone", ClientLink.Sent.LastOrDefault());
                Click(sp.BlurSwitch);
                Check(Json.Bool(LastTheme(), "hudBlur"), "the blur switch sends hudBlur", ClientLink.Sent.LastOrDefault());
                Click(sp.AnimSwitch);
                Check(Json.Get(LastTheme(), "hudAnim") is bool a0 && !a0, "the animations switch sends hudAnim", ClientLink.Sent.LastOrDefault());
                Click(sp.EdgeSwitch);
                Check(Json.Get(LastTheme(), "hudAccentEdge") is bool e0 && !e0, "the accent edge switch sends hudAccentEdge", ClientLink.Sent.LastOrDefault());
                Click(sp.NumberChoices.Children[0]);
                Check(Json.Num(LastTheme(), "hudNumbers", -1) == 0, "picking Big sends hudNumbers 0", ClientLink.Sent.LastOrDefault());
                Click(sp.GlowSwitch);
                Check(Json.Bool(LastTheme(), "hudGlow"), "the glow switch sends hudGlow", ClientLink.Sent.LastOrDefault());
                Click(sp.SplashSwitch);
                Check(Json.Bool(LastTheme(), "splash"), "the splash switch sends splash", ClientLink.Sent.LastOrDefault());
                sp.SoundSlider.Value = 0;
                Check(Json.Num(LastTheme(), "soundVolume", -1) == 0 && sp.SoundText == "Off", "the sound slider sends soundVolume (0 = off)", ClientLink.Sent.LastOrDefault());
                sp.SoundSlider.Value = 0.8;
                Check(Math.Abs(Json.Num(LastTheme(), "soundVolume", -1) - 0.8) < 1e-9 && sp.SoundText == "80%", "... and 0.8 = 80%", ClientLink.Sent.LastOrDefault());
                Check(ClientLink.Sent.All(x => x.Contains("\"cmd\":\"theme\"")) && ClientLink.Sent.Count == 9, "one theme command per change", ClientLink.Sent.Count.ToString());
                Pump(1700);   // changes win over the polled state for 1.5 s; after that the page follows the client again
                ClientLink.FakeState = Fake("SINGLE-PLAYER");
                w.RefreshNow(); Pump(300);
                Check(Chosen(sp.PresetChoices) == 0 && sp.BlurSwitch.IsChecked == true && sp.AnimSwitch.IsChecked == true && sp.EdgeSwitch.IsChecked == true
                      && Chosen(sp.NumberChoices) == 0 && sp.GlowSwitch.IsChecked == true && sp.SplashSwitch.IsChecked == true && sp.SoundText == "60%",
                      "then the controls follow the client again");
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "6-settings.png"));
                ClientLink.FakeState = null;
                Worker.Fake = new GameState { Installed = true, Version = "1.26.70.3" };
                w.Navigate("features"); Pump(300);
                Check(fp.CardIds.Count() == 0, "no client: no feature cards");
                Shot((FrameworkElement)w.Content, Path.Combine(outDir, "7-features-offline.png"));
            }
            catch (Exception e) { Check(false, "exception: " + e); }
            File.WriteAllLines(Path.Combine(outDir, "selftest.txt"), Results.Concat(new[] { $"{Results.Count - failed} passed, {failed} failed" }));
            w.Close();
            return failed == 0 ? 0 : 1;
        }

        // ---- a fake client state like client\src\ipc\IpcServer.cpp sends ----
        static readonly string[] FavIds = { "move.fly", "vision.xray", "view.zoom", "hud.fps" };

        static Dictionary<string, object> Theme(int preset, bool blur, bool anim, bool edge, int numbers = 0, bool glow = true, double sound = 0.6, bool splash = true)
            => new Dictionary<string, object>
        {
            ["hudBg"] = 0.42, ["scale"] = 1.0, ["hudRounding"] = 6.0, ["hudShadow"] = true,
            ["hudPreset"] = (double)preset, ["hudBlur"] = blur, ["hudAnim"] = anim, ["hudAccentEdge"] = edge,
            ["hudNumbers"] = (double)numbers, ["hudGlow"] = glow, ["soundVolume"] = sound, ["splash"] = splash,
        };

        /// <param name="favs">starred features (default FavIds)</param>
        /// <param name="oldClient">a client from before favourites and HUD styles: no "fav", no new theme fields</param>
        static Dictionary<string, object> Fake(string mode, string[] favs = null, bool oldClient = false, Dictionary<string, object> theme = null)
        {
            bool sp = mode == "SINGLE-PLAYER", local = sp || mode == "HOSTED";
            var mods = new List<object>();
            var hudRects = new Dictionary<string, object[]>
            {
                ["hud.badge"] = new object[] { 0.006, 0.01, 0.09, 0.06 }, ["hud.fps"] = new object[] { 0.006, 0.085, 0.05, 0.03 },
                ["hud.keystrokes"] = new object[] { 0.006, 0.80, 0.07, 0.17 }, ["hud.direction"] = new object[] { 0.42, 0.01, 0.13, 0.05 },
            };
            void M(string id, string name, string cat, string scope, bool on, int key, string desc, params object[] settings)
            {
                bool restricted = scope == "rules", op = scope != "QoL" && !restricted, solo = scope == "solo";
                // Server rules: on the made-up server (play.example.net) Freelook is banned by "The Hive" rule only when the
                // server is the Hive - here the server is unlisted, so only the test's banned feature (view.freelook) pauses.
                bool banned = restricted && mode == "SERVER" && id == "view.freelook";
                var d = new Dictionary<string, object>
                {
                    ["id"] = id, ["name"] = name, ["desc"] = desc, ["cat"] = cat, ["scope"] = scope, ["op"] = op, ["solo"] = solo, ["restricted"] = restricted,
                    ["enabled"] = on, ["permitted"] = restricted ? !banned : !op || (solo ? sp : local), ["available"] = true, ["why"] = "", ["key"] = key,
                    ["alwaysOn"] = id == "hud.badge", ["action"] = false, ["hold"] = id == "view.zoom", ["settings"] = settings,
                };
                if (restricted) { d["paused"] = banned && on; d["bannedBy"] = banned ? "The Hive" : ""; d["pauseWhy"] = banned ? "banned on The Hive" : ""; }
                if (on && hudRects.TryGetValue(id, out var r)) d["hud"] = r;
                if (!oldClient) d["fav"] = (favs ?? FavIds).Contains(id);
                mods.Add(d);
            }
            object F(string id, string label, double v, double min, double max, string fmt) => new Dictionary<string, object> { ["id"] = id, ["label"] = label, ["help"] = "", ["kind"] = "float", ["value"] = v, ["min"] = min, ["max"] = max, ["format"] = fmt };
            object Bo(string id, string label, bool v) => new Dictionary<string, object> { ["id"] = id, ["label"] = label, ["help"] = "", ["kind"] = "bool", ["value"] = v };
            object Ch(string id, string label, int v, params string[] c) => new Dictionary<string, object> { ["id"] = id, ["label"] = label, ["help"] = "", ["kind"] = "choice", ["value"] = v, ["choices"] = c };
            object Tx(string id, string label, string v) => new Dictionary<string, object> { ["id"] = id, ["label"] = label, ["help"] = "", ["kind"] = "text", ["value"] = v, ["max"] = 100.0 };
            object Co(string id, string label) => new Dictionary<string, object> { ["id"] = id, ["label"] = label, ["help"] = "", ["kind"] = "color", ["value"] = new object[] { 1.0, 1.0, 1.0, 0.95 } };

            M("hud.badge", "Mode Badge", "HUD", "QoL", true, 0, "Shows the client name and the current mode. Always on.", Bo("name", "Show client name", true));
            M("hud.fps", "FPS", "HUD", "QoL", true, 0, "Frames per second the game is drawing.");
            M("hud.keystrokes", "Keystrokes", "HUD", "QoL", true, 0, "Shows W A S D, Space and mouse buttons as you press them.", F("size", "Key size", 38, 24, 64, "%.0f px"), Bo("mouse", "Show mouse buttons", true));
            M("hud.coords", "Coordinates", "HUD", "QoL", false, 0, "Your position and facing, in your own worlds only.");
            M("hud.direction", "Direction", "HUD", "QoL", true, 0, "A compass strip showing which way you face.");
            M("view.zoom", "Zoom", "Visuals", "QoL", true, 0x43, "Hold the key to zoom in, like a spyglass.", F("factor", "Zoom", 4, 1.5, 10, "%.1fx"));
            M("view.crosshair", "Custom Crosshair", "Visuals", "QoL", false, 0, "Draws your own crosshair.", Ch("style", "Style", 0, "Plus", "Plus + dot", "Dot", "Circle"), Co("color", "Colour"));
            M("view.hitboxes", "Hitboxes", "Visuals", "rules", true, 0, "Outlines the hitbox of players and mobs near you.");
            M("view.freelook", "Freelook", "Visuals", "rules", true, 0x56, "Hold to look around without turning.");
            M("view.motionblur", "Motion Blur", "Visuals", "QoL", false, 0, "Blends each frame with the last ones.", F("amount", "Strength", 0.5, 0.1, 0.9, "%.2f"));
            M("input.togglesprint", "Toggle Sprint", "Input", "QoL", true, 0, "You always sprint when walking forward.");
            M("input.sensitivity", "Sensitivity", "Input", "QoL", false, 0, "Multiplies your mouse sensitivity.", F("mult", "Multiplier", 0.5, 0.1, 4, "%.2fx"));
            M("misc.server", "Server Address", "Chat", "QoL", false, 0, "Shows the address of the server you're on.");
            M("chat.autogg", "Auto GG", "Chat", "QoL", false, 0, "Says gg when a game ends.", Tx("message", "Message", "gg"), Tx("triggers", "End-of-game words", "won the game|victory"));
            M("extras.discord", "Discord Status", "Extras", "QoL", true, 0, "Shows what you're doing on your Discord profile.");
            M("move.fly", "Fly", "Movement", "self", false, 0x46, "Creative-style flight in your own worlds.", F("speed", "Speed", 11, 3, 60, "%.0f blocks/s"));
            M("move.highjump", "High Jump", "Movement", "self", false, 0x46, "Jump much higher from the ground.");
            M("move.speed", "Speed", "Movement", "self", false, 0, "Move faster.", Ch("mode", "Method", 0, "Walk speed ability", "Push (may snap back)"), F("mult", "Walk speed multiplier", 2, 1.1, 6, "%.1fx"));
            M("vision.xray", "X-Ray", "Vision", "self", true, 0, "Outlines ores, chests and spawners around you, through walls.", F("radius", "Search radius", 16, 6, 32, "%.0f"));
            M("vision.fullbright", "Fullbright", "Vision", "self", false, 0, "Night Vision on your player, exactly like the potion effect.");
            M("vision.playeresp", "Player ESP", "Vision", "solo", false, 0, "Boxes and tracers for other players.");
            M("world.nuker", "Nuker", "World", "self", false, 0, "Breaks the blocks around you, a few per tick.", F("radius", "Radius", 3, 1, 5, "%.0f"));
            M("combat.reach", "Reach", "Combat", "solo", false, 0, "Hit and use things further away.", F("blocks", "Distance", 8, 6, 12, "%.1f blocks"));
            M("combat.killaura", "Kill Aura", "Combat", "solo", false, 0, "Hits the nearest hostile mob in range.");

            var gate = new List<object>
            {
                new Dictionary<string, object> { ["name"] = "In a world", ["value"] = "yes", ["detail"] = "last player tick 0.0 s ago" },
                new Dictionary<string, object> { ["name"] = "1. Your world's files open", ["value"] = local ? "yes" : "no", ["detail"] = local ? "mirror framework" : "no world open" },
                new Dictionary<string, object> { ["name"] = "2. In-game server running", ["value"] = local ? "yes" : "no", ["detail"] = "" },
                new Dictionary<string, object> { ["name"] = "3. Joined a server", ["value"] = "no", ["detail"] = "no joins this session" },
                new Dictionary<string, object> { ["name"] = "Other players", ["value"] = mode == "HOSTED" ? "1" : "0", ["detail"] = "" },
            };
            return new Dictionary<string, object>
            {
                ["client"] = "0.1.0", ["game"] = "1.26.70.3", ["mode"] = mode,
                ["modeReason"] = sp ? "your world, alone" : mode == "HOSTED" ? "your world, others present" : "no local world open",
                ["hudEdit"] = false,
                ["theme"] = theme ?? (oldClient ? new Dictionary<string, object> { ["hudBg"] = 0.42, ["scale"] = 1.0 } : Theme(0, true, true, true)),
                ["modules"] = mods, ["gate"] = gate,
                ["data"] = new List<object> { new Dictionary<string, object> { ["name"] = "Player::tickWorld", ["value"] = "yes", ["detail"] = "+0x3391C00" } },
                ["server"] = mode == "SERVER" ? "play.example.net (203.0.113.7)" : "",
                ["screen"] = new List<object> { 1920.0, 1001.0 },
                ["waypoints"] = new Dictionary<string, object>
                {
                    ["key"] = "world:abc",
                    ["list"] = new List<object>
                    {
                        new Dictionary<string, object> { ["name"] = "Base", ["pos"] = new List<object> { 120.0, 64.0, -40.0 }, ["colour"] = new List<object> { 0.31, 0.75, 0.42 } },
                        new Dictionary<string, object> { ["name"] = "Death", ["pos"] = new List<object> { 300.0, 12.0, 88.0 }, ["colour"] = new List<object> { 0.86, 0.17, 0.13 } },
                    },
                },
                ["rules"] = new List<object>
                {
                    new Dictionary<string, object> { ["match"] = "hive", ["name"] = "The Hive", ["features"] = new List<object> { "view.freelook", "view.snaplook" } },
                    new Dictionary<string, object> { ["match"] = "galaxite", ["name"] = "Galaxite", ["features"] = new List<object> { "view.freelook", "view.snaplook" } },
                    new Dictionary<string, object> { ["match"] = "venity", ["name"] = "Venity", ["features"] = new List<object> { "view.freelook", "view.snaplook" } },
                    new Dictionary<string, object> { ["match"] = "198.51.100.9", ["name"] = "Test server", ["features"] = new List<object> { "*" } },
                },
                ["log"] = new List<object> { "07:00:00.000 [INFO] Parasite Client 0.1.0 starting", "07:00:01.000 [INFO] Gate: mode SERVER -> SINGLE-PLAYER (your world, alone)" },
            };
        }
    }
}
