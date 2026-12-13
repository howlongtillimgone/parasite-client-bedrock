using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using Parasite.Launcher.Core;

namespace Parasite.Launcher.UI
{
    /// <summary>Settings: the in-game HUD's look (style, panels, blur, animations) and layout, server rules, launcher options,
    /// diagnostics (gate checks, game data, client log), about.</summary>
    public class SettingsPage : Page
    {
        public override string Key => "settings";
        public override double BackdropStrength => 0.35;

        readonly StackPanel body = new StackPanel { MaxWidth = 980, HorizontalAlignment = HorizontalAlignment.Left };
        readonly Slider hudBg, hudScale, hudRound;
        readonly TextBlock hudBgVal, hudScaleVal, hudRoundVal;
        readonly CheckBox hudShadow, hudBlur, hudAnim, hudEdge, hudGlow, splash;
        readonly WrapPanel hudPreset, hudNumbers;
        readonly Slider sound;
        readonly TextBlock soundVal;
        int preset;                   // 0 = ParasiteGames, 1 = Minimal, 2 = Classic
        int numbers;                  // 0 = big numbers, 1 = inline
        bool applying;                // showing the client's values: nothing is sent back
        System.Windows.Media.Color hudBgColour = System.Windows.Media.Color.FromRgb(0x0B, 0x08, 0x09);
        readonly CheckBox reduceMotion, autoInject;
        readonly StackPanel gateRows = new StackPanel(), dataRows = new StackPanel(), clientLog = new StackPanel();
        readonly ScrollViewer logScroll;
        System.DateTime lookEdited;

        // server rules
        readonly StackPanel rulesList = new StackPanel();
        readonly TextBlock onServer;
        readonly TextBox ruleMatch, ruleName;
        int ruleWhat;                 // 0 = Freelook & Snap Look, 1 = every server-rules feature
        string rulesShape = "";
        public int RuleRows => rulesList.Children.Count;   // self-test
        public WrapPanel PresetChoices => hudPreset;        // self-test
        public CheckBox BlurSwitch => hudBlur;
        public CheckBox AnimSwitch => hudAnim;
        public CheckBox EdgeSwitch => hudEdge;
        public WrapPanel NumberChoices => hudNumbers;
        public CheckBox GlowSwitch => hudGlow;
        public CheckBox SplashSwitch => splash;
        public Slider SoundSlider => sound;
        public string SoundText => soundVal.Text;
        readonly Dictionary<string, FrameworkElement> sections = new Dictionary<string, FrameworkElement>();
        ScrollViewer pageScroll;
        /// <summary>Scrolls a section into view (null = top). Self-test.</summary>
        public void ScrollTo(string section)
        {
            if (section == null) { pageScroll.ScrollToTop(); return; }
            if (sections.TryGetValue(section, out var el)) { el.BringIntoView(); pageScroll.UpdateLayout(); var p = el.TranslatePoint(new Point(0, 0), body); pageScroll.ScrollToVerticalOffset(p.Y - 10); }
        }

        public SettingsPage()
        {
            Margin = new Thickness(40, 26, 26, 0);
            var scroll = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Content = body, Padding = new Thickness(0, 0, 14, 30) };
            pageScroll = scroll;
            Children.Add(scroll);

            body.Children.Add(Ui.Eyebrow("Parasite Client"));
            body.Children.Add(Ui.Heading("Settings", 34));

            // ---- HUD: how HUD items look in the game (sent to the client with the theme command)
            var look = new StackPanel();
            var styleRow = new Grid { Margin = new Thickness(0, 4, 0, 2) };
            styleRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(190) });
            styleRow.ColumnDefinitions.Add(new ColumnDefinition());
            var styleLabel = Ui.T("Style", 13, Ui.Soft);
            styleLabel.VerticalAlignment = VerticalAlignment.Center;
            styleRow.Children.Add(styleLabel);
            hudPreset = Ui.Choices(new[] { "ParasiteGames", "Minimal", "Classic" }, 0, i => { preset = i; SendLook(); });
            Grid.SetColumn(hudPreset, 1);
            styleRow.Children.Add(hudPreset);
            look.Children.Add(styleRow);
            look.Children.Add(Help("ParasiteGames: shaded panels with a red and gold edge. Minimal: flat, lighter panels. Classic: plain dark boxes."));
            var numbersRow = new Grid { Margin = new Thickness(0, 4, 0, 2) };
            numbersRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(190) });
            numbersRow.ColumnDefinitions.Add(new ColumnDefinition());
            var numbersLabel = Ui.T("Number style", 13, Ui.Soft);
            numbersLabel.VerticalAlignment = VerticalAlignment.Center;
            numbersRow.Children.Add(numbersLabel);
            hudNumbers = Ui.Choices(new[] { "Big", "Inline" }, 0, i => { numbers = i; SendLook(); });
            Grid.SetColumn(hudNumbers, 1);
            numbersRow.Children.Add(hudNumbers);
            look.Children.Add(numbersRow);
            look.Children.Add(Help("Big: a small label above a large value (FPS, CPS, combo, reach...). Inline: label and value on one line."));
            look.Children.Add(Row("Panel opacity", hudBg = Ui.Slider_(0, 1, 0.42, 0.05, v => { hudBgVal.Text = v.ToString("0.00"); SendLook(); }), hudBgVal = Val()));
            var bgRow = new Grid { Margin = new Thickness(0, 4, 0, 8) };
            bgRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(190) });
            bgRow.ColumnDefinitions.Add(new ColumnDefinition());
            var bgLabel = Ui.T("Panel colour", 13, Ui.Soft);
            bgLabel.VerticalAlignment = VerticalAlignment.Center;
            bgRow.Children.Add(bgLabel);
            var sw = Ui.Swatches(hudBgColour, c => { hudBgColour = c; SendLook(); });
            Grid.SetColumn(sw, 1);
            bgRow.Children.Add(sw);
            look.Children.Add(bgRow);
            look.Children.Add(Row("Corner rounding", hudRound = Ui.Slider_(0, 14, 6, 1, v => { hudRoundVal.Text = v.ToString("0") + " px"; SendLook(); }), hudRoundVal = Val()));
            look.Children.Add(Row("HUD size", hudScale = Ui.Slider_(0.75, 1.6, 1, 0.05, v => { hudScaleVal.Text = v.ToString("0.00") + "x"; SendLook(); }), hudScaleVal = Val()));
            look.Children.Add(Row("Sound effects", sound = Ui.Slider_(0, 1, 0.6, 0.05, v => { soundVal.Text = Percent(v); SendLook(); }), soundVal = Val()));
            soundVal.Text = Percent(0.6);
            look.Children.Add(Help("Clicks, whooshes and chimes in the game; quiet while the game isn't in front. All the way left is off."));
            var switches = new StackPanel { Margin = new Thickness(0, 6, 0, 0) };
            hudBlur = Ui.Switch(true, on => SendLook(), "Frosted blur behind HUD items (DirectX 11 only)");
            hudAnim = Ui.Switch(true, on => SendLook(), "Animations");
            hudGlow = Ui.Switch(true, on => SendLook(), "Glow and pulse");
            hudEdge = Ui.Switch(true, on => SendLook(), "Red/gold accent edge");
            hudShadow = Ui.Switch(true, on => SendLook(), "Text shadow on HUD items");
            splash = Ui.Switch(true, on => SendLook(), "Splash when the client loads");
            foreach (var c in new[] { hudBlur, hudAnim, hudGlow, hudEdge, hudShadow, splash })
            {
                c.HorizontalAlignment = HorizontalAlignment.Left;
                c.Margin = new Thickness(0, 0, 0, 8);
                switches.Children.Add(c);
            }
            hudAnim.ToolTip = "Fades, slides and counting numbers on HUD items";
            hudEdge.ToolTip = "A thin red-to-gold stripe on the left of each panel (ParasiteGames style)";
            look.Children.Add(switches);
            var layout = new WrapPanel { Margin = new Thickness(0, 6, 0, 0) };
            var edit = Ui.Btn("GhostButton", "Edit layout in game", () =>
            {
                ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "hudEdit", ["on"] = true });
                MainWindow.FocusGame();
            });
            edit.Margin = new Thickness(0, 0, 10, 8);
            layout.Children.Add(edit);
            var reset = Ui.Btn("GhostButton", "Reset HUD positions", () => ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "resetHud" }));
            reset.Margin = new Thickness(0, 0, 10, 8);
            layout.Children.Add(reset);
            look.Children.Add(layout);
            look.Children.Add(Ui.Detail("Move, resize and style HUD items in the game, then press Esc or Right Shift. Tools > HUD layout explains how. "
                + "The accent colour is picked in the in-game menu's Settings; changes here keep it.", Ui.Dim));
            body.Children.Add(Section("HUD", look));

            // ---- server rules
            var rules = new StackPanel();
            rules.Children.Add(Ui.Detail("Borderline features (tagged SERVER RULES: freelook, snap look, hitboxes, waypoints, TNT timer) work in your worlds and on servers - "
                + "except on servers listed here, whose rules ban them. They pause there and come back by themselves. On a server the client can't identify, they pause too.", Ui.Soft));
            onServer = Ui.T("", 13, Ui.Text);
            onServer.Margin = new Thickness(0, 10, 0, 8);
            rules.Children.Add(onServer);
            rules.Children.Add(rulesList);
            var add = new Grid { Margin = new Thickness(0, 12, 0, 0) };
            add.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1.2, GridUnitType.Star) });
            add.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(10) });
            add.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            ruleMatch = new TextBox { Style = (Style)Ui.R("Field"), ToolTip = "The server's address (e.g. 1.2.3.4) or part of its name (e.g. hive)" };
            ruleName = new TextBox { Style = (Style)Ui.R("Field"), ToolTip = "The name to show, e.g. The Hive" };
            add.Children.Add(Hinted(ruleMatch, "Address or part of the name, e.g. hive"));
            var nameBox = Hinted(ruleName, "Name to show, e.g. The Hive");
            Grid.SetColumn(nameBox, 2);
            add.Children.Add(nameBox);
            rules.Children.Add(add);
            var what = Ui.Choices(new[] { "Freelook & Snap Look", "Every server-rules feature" }, 0, i => ruleWhat = i);
            what.Margin = new Thickness(0, 10, 0, 0);
            rules.Children.Add(what);
            var ruleButtons = new WrapPanel { Margin = new Thickness(0, 10, 0, 0) };
            var addBtn = Ui.Btn("GhostButton", "Add server", AddRule);
            addBtn.Margin = new Thickness(0, 0, 10, 0);
            ruleButtons.Children.Add(addBtn);
            ruleButtons.Children.Add(Ui.Btn("SmallButton", "Restore the starting list", () => ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "rules.reset" })));
            rules.Children.Add(ruleButtons);
            body.Children.Add(Section("Server rules", rules));

            // ---- updates
            var up = new StackPanel();
            up.Children.Add(Ui.T("This is Parasite Client " + Updater.CurrentText + ".", 14, Ui.Text));
            updateStatus = Ui.Detail("", Ui.Soft);
            updateStatus.Margin = new Thickness(0, 6, 0, 10);
            up.Children.Add(updateStatus);
            var upButtons = new WrapPanel();
            CheckUpdatesButton = Ui.Btn("SmallButton", "Check for updates", () => Updater.CheckNow());
            CheckUpdatesButton.Margin = new Thickness(0, 0, 8, 8);
            upButtons.Children.Add(CheckUpdatesButton);
            var rel = Ui.Btn("SmallButton", "All releases", () => Process.Start(new ProcessStartInfo(Updater.ReleasesPage) { UseShellExecute = true }));
            rel.Margin = new Thickness(0, 0, 8, 8);
            upButtons.Children.Add(rel);
            up.Children.Add(upButtons);
            AutoUpdateSwitch = Ui.Switch(Settings.CheckUpdates, on => { Settings.CheckUpdates = on; Settings.Save(); }, "Check for updates automatically");
            AutoUpdateSwitch.HorizontalAlignment = HorizontalAlignment.Left;
            AutoUpdateSwitch.Margin = new Thickness(0, 4, 0, 8);
            up.Children.Add(AutoUpdateSwitch);
            up.Children.Add(Ui.Detail("The launcher looks for a new version when it starts and every 6 hours, by downloading one small file (latest.json) from "
                + "the project's GitHub releases. Nothing about you or your PC is sent. A new version is never installed until you click Update now on Home; "
                + "it's checked against its SHA-256 (and its signature, once releases are signed) first, and your settings are kept.", Ui.Dim));
            body.Children.Add(Section("Updates", up));

            // ---- launcher
            var la = new StackPanel();
            autoInject = Ui.Switch(Settings.AutoInject, on => { Settings.AutoInject = on; Settings.Save(); }, "Inject automatically whenever Minecraft starts");
            reduceMotion = Ui.Switch(Settings.ReduceMotion, on => { Settings.ReduceMotion = on; Settings.Save(); MainWindow.Current?.ApplyMotion(); }, "Reduce motion (still backdrop, no fades)");
            autoInject.Margin = reduceMotion.Margin = new Thickness(0, 0, 0, 10);
            autoInject.HorizontalAlignment = reduceMotion.HorizontalAlignment = HorizontalAlignment.Left;
            la.Children.Add(autoInject);
            la.Children.Add(reduceMotion);
            var folders = new WrapPanel();
            foreach (var (label, path) in new[] { ("Data folder", Paths.Data), ("Logs", Paths.Logs), ("Screenshots", Paths.Screenshots) })
            {
                var b = Ui.Btn("SmallButton", label, () => Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }));
                b.Margin = new Thickness(0, 4, 8, 0);
                folders.Children.Add(b);
            }
            la.Children.Add(folders);
            body.Children.Add(Section("Launcher", la));

            // ---- diagnostics
            var diag = new StackPanel();
            diag.Children.Add(Ui.Label("Mode gate"));
            diag.Children.Add(gateRows);
            var dl = Ui.Label("Game data");
            dl.Margin = new Thickness(0, 14, 0, 0);
            diag.Children.Add(dl);
            diag.Children.Add(dataRows);
            var cl = Ui.Label("Client log");
            cl.Margin = new Thickness(0, 14, 0, 6);
            diag.Children.Add(cl);
            logScroll = new ScrollViewer { Height = 230, Content = clientLog, VerticalScrollBarVisibility = ScrollBarVisibility.Auto };
            diag.Children.Add(new Border { Background = Ui.B("#E60B0809"), CornerRadius = new CornerRadius(Ui.RS), Padding = new Thickness(10), Child = logScroll, BorderBrush = Ui.B(Ui.Line), BorderThickness = new Thickness(1) });
            body.Children.Add(Section("Diagnostics", diag));

            // ---- about
            var about = new StackPanel();
            about.Children.Add(Ui.T("Parasite Client " + Updater.CurrentText + " - by ParasiteGames.", 13, Ui.Soft));
            about.Children.Add(Ui.Detail("Fonts: Oswald (SIL Open Font License), Special Elite (Apache 2.0). Client libraries: Dear ImGui (MIT), MinHook (BSD-2), libhat (MIT).", Ui.Dim));
            var community = Ui.Detail("Questions, help and new releases: the ParasiteGames Discord has a Parasite Client area.", Ui.Soft);
            community.Margin = new Thickness(0, 12, 0, 0);
            about.Children.Add(community);
            DiscordButton = Ui.Btn("SmallButton", "Join the Discord", () => Links.Open(Links.Discord), "Opens " + Links.Discord + " in your browser.");
            DiscordButton.HorizontalAlignment = HorizontalAlignment.Left;
            DiscordButton.Margin = new Thickness(0, 8, 0, 0);
            about.Children.Add(DiscordButton);
            body.Children.Add(Section("About", about));
        }

        TextBlock updateStatus;
        public Button CheckUpdatesButton { get; private set; }
        public Button DiscordButton { get; private set; }   // self-test
        public CheckBox AutoUpdateSwitch { get; private set; }
        public string UpdateStatusText => updateStatus?.Text ?? "";   // self-test

        void RefreshUpdates()
        {
            var phase = Updater.State;
            var r = Updater.Latest;
            var last = Updater.LastCheck;
            string text;
            switch (phase)
            {
                case Updater.Phase.FromSource: text = "Built from source: update with git pull and build.ps1."; break;
                case Updater.Phase.Available: text = $"Version {r?.Text} is out. Update from the banner on Home."; break;
                case Updater.Phase.Idle: text = Settings.CheckUpdates ? "Not checked yet." : "Automatic checks are off."; break;
                default: text = Updater.Message; break;
            }
            if (last != default && phase != Updater.Phase.Checking && phase != Updater.Phase.UpToDate) text += $" Last checked {last:HH:mm}.";
            updateStatus.Text = text;
            updateStatus.Foreground = Ui.B(phase == Updater.Phase.Failed ? Ui.Warn : phase == Updater.Phase.Available ? Ui.Gold : Ui.Soft);
            CheckUpdatesButton.IsEnabled = phase != Updater.Phase.FromSource && !Updater.Busy;
            AutoUpdateSwitch.IsEnabled = phase != Updater.Phase.FromSource;
            if (AutoUpdateSwitch.IsChecked != Settings.CheckUpdates) AutoUpdateSwitch.IsChecked = Settings.CheckUpdates;
        }

        static Grid Hinted(TextBox box, string hint)
        {
            var g = new Grid();
            var h = Ui.T(hint, 13, Ui.Dim);
            h.IsHitTestVisible = false;
            h.Margin = new Thickness(12, 0, 0, 0);
            h.VerticalAlignment = VerticalAlignment.Center;
            box.TextChanged += (_, __) => h.Visibility = box.Text.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
            g.Children.Add(box);
            g.Children.Add(h);
            return g;
        }

        // Names for server-rules features this client build may not have (yet).
        static string FeatureName(string id)
        {
            switch (id)
            {
                case "view.freelook": return "Freelook";
                case "view.snaplook": return "Snap Look";
                case "view.hitboxes": return "Hitboxes";
                case "view.waypoints": return "Waypoints";
                case "view.tnttimer": return "TNT Timer";
                default: return id;
            }
        }

        void AddRule()
        {
            var match = ruleMatch.Text.Trim();
            if (match.Length == 0) return;
            var features = ruleWhat == 0 ? new object[] { "view.freelook", "view.snaplook" } : new object[] { "*" };
            ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "rules.add", ["match"] = match, ["name"] = ruleName.Text.Trim(), ["features"] = features });
            ruleMatch.Text = ruleName.Text = "";
            rulesShape = "";
        }

        void BuildRules(ClientState s)
        {
            var shape = s.Live ? string.Join("|", s.Rules.Select(r => r.Match + "/" + r.Name + "/" + string.Join(",", r.Features))) : "offline";
            if (shape == rulesShape) return;
            rulesShape = shape;
            rulesList.Children.Clear();
            if (!s.Live) { rulesList.Children.Add(Ui.Detail("The list shows up once the client is in the game.", Ui.Dim)); return; }
            if (s.Rules.Count == 0) rulesList.Children.Add(Ui.Detail("No servers listed: borderline features run on every server the client can identify.", Ui.Gold));
            for (int i = 0; i < s.Rules.Count; ++i)
            {
                var r = s.Rules[i];
                int index = i;
                var row = new Grid { Margin = new Thickness(0, 3, 0, 3) };
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(200) });
                row.ColumnDefinitions.Add(new ColumnDefinition());
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
                var n = Ui.T(string.IsNullOrEmpty(r.Name) ? r.Match : r.Name, 13, Ui.Text, Ui.Oswald);
                n.VerticalAlignment = VerticalAlignment.Center;
                row.Children.Add(n);
                var names = r.Features.Contains("*") ? "every server-rules feature"
                    : string.Join(", ", r.Features.Select(f => s.Find(f)?.Name ?? FeatureName(f)));
                var d = Ui.T("matches \"" + r.Match + "\"  ·  " + names, 12, Ui.Dim);
                d.VerticalAlignment = VerticalAlignment.Center;
                Grid.SetColumn(d, 1);
                row.Children.Add(d);
                var rm = Ui.Btn("SmallButton", "Remove", () => { ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "rules.remove", ["index"] = index }); rulesShape = ""; });
                Grid.SetColumn(rm, 2);
                row.Children.Add(rm);
                rulesList.Children.Add(row);
            }
        }

        static TextBlock Val() { var t = Ui.T("", 12.5, Ui.Text, Ui.Oswald); t.Width = 70; t.TextAlignment = TextAlignment.Right; t.VerticalAlignment = VerticalAlignment.Center; return t; }

        static Grid Row(string label, FrameworkElement editor, TextBlock value)
        {
            var g = new Grid { Margin = new Thickness(0, 4, 0, 8) };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(190) });
            g.ColumnDefinitions.Add(new ColumnDefinition { MaxWidth = 420 });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var l = Ui.T(label, 13, Ui.Soft);
            l.VerticalAlignment = VerticalAlignment.Center;
            g.Children.Add(l);
            Grid.SetColumn(editor, 1);
            g.Children.Add(editor);
            Grid.SetColumn(value, 2);
            g.Children.Add(value);
            return g;
        }

        Border Section(string title, UIElement content)
        {
            var sp = new StackPanel();
            var e = Ui.Eyebrow(title);
            e.Margin = new Thickness(0, 0, 0, 12);
            sp.Children.Add(e);
            sp.Children.Add(content);
            var p = Ui.Panel_(sp, Ui.RM, 20);
            p.Margin = new Thickness(0, 18, 0, 0);
            sections[title] = p;
            return p;
        }

        static string Percent(double v) => v <= 0.001 ? "Off" : System.Math.Round(v * 100).ToString("0") + "%";

        /// <summary>A dim line of help under a row, lined up with the controls.</summary>
        static TextBlock Help(string text)
        {
            var t = Ui.Detail(text, Ui.Dim);
            t.Margin = new Thickness(190, 0, 0, 10);
            return t;
        }

        void SendLook()
        {
            if (applying) return;   // the page is only showing what the client says
            lookEdited = System.DateTime.Now;
            ClientLink.Send(new Dictionary<string, object>
            {
                ["cmd"] = "theme",   // no accent: the game's accent colour is picked in the in-game menu and stays as it is
                ["hudBg"] = System.Math.Round(hudBg.Value, 2), ["scale"] = System.Math.Round(hudScale.Value, 2),
                ["hudRounding"] = System.Math.Round(hudRound.Value), ["hudShadow"] = hudShadow.IsChecked == true,
                ["hudBgColour"] = new object[] { hudBgColour.R / 255.0, hudBgColour.G / 255.0, hudBgColour.B / 255.0 },
                ["hudPreset"] = preset, ["hudBlur"] = hudBlur.IsChecked == true, ["hudAnim"] = hudAnim.IsChecked == true,
                ["hudAccentEdge"] = hudEdge.IsChecked == true, ["hudNumbers"] = numbers, ["hudGlow"] = hudGlow.IsChecked == true,
                ["soundVolume"] = System.Math.Round(sound.Value, 2), ["splash"] = splash.IsChecked == true,
            });
        }

        static void Table(StackPanel into, List<Row> rows)
        {
            into.Children.Clear();
            if (rows.Count == 0) { into.Children.Add(Ui.Detail("Start Minecraft and inject the client to see this.", Ui.Dim)); return; }
            foreach (var r in rows)
            {
                var g = new Grid { Margin = new Thickness(0, 3, 0, 3) };
                g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(250) });
                g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(80) });
                g.ColumnDefinitions.Add(new ColumnDefinition());
                g.Children.Add(Ui.T(r.Name, 12.5, Ui.Soft));
                var colour = r.Value == "yes" ? Ui.Green : r.Value == "no" ? Ui.Warn : Ui.Text;
                if (r.Name == "3. Joined a server") colour = r.Value == "no" ? Ui.Green : r.Value == "yes" ? Ui.Warn : Ui.Text;
                var v = Ui.T(r.Value, 12.5, colour, Ui.Oswald);
                Grid.SetColumn(v, 1);
                g.Children.Add(v);
                var d = Ui.T(r.Detail, 12, Ui.Dim);
                d.ToolTip = r.Detail;
                Grid.SetColumn(d, 2);
                g.Children.Add(d);
                into.Children.Add(g);
            }
        }

        void ShowTheme(ClientState s)
        {
            hudBg.Value = s.HudBg; hudBgVal.Text = s.HudBg.ToString("0.00");
            hudScale.Value = s.Scale; hudScaleVal.Text = s.Scale.ToString("0.00") + "x";
            if (!hudRound.IsMouseCaptureWithin) { hudRound.Value = s.HudRounding; hudRoundVal.Text = s.HudRounding.ToString("0") + " px"; }
            if (!sound.IsMouseCaptureWithin) { sound.Value = s.SoundVolume; soundVal.Text = Percent(s.SoundVolume); }
            if (hudShadow.IsChecked != s.HudShadow) hudShadow.IsChecked = s.HudShadow;
            if (hudBlur.IsChecked != s.HudBlur) hudBlur.IsChecked = s.HudBlur;
            if (hudAnim.IsChecked != s.HudAnim) hudAnim.IsChecked = s.HudAnim;
            if (hudEdge.IsChecked != s.HudAccentEdge) hudEdge.IsChecked = s.HudAccentEdge;
            if (hudGlow.IsChecked != s.HudGlow) hudGlow.IsChecked = s.HudGlow;
            if (splash.IsChecked != s.Splash) splash.IsChecked = s.Splash;
            if (preset != s.HudPreset) { preset = s.HudPreset; Ui.Select(hudPreset, preset); }
            if (numbers != s.HudNumbers) { numbers = s.HudNumbers; Ui.Select(hudNumbers, numbers); }
        }

        public override void Refresh(ClientState s, GameState g)
        {
            if (s.Live && (System.DateTime.Now - lookEdited).TotalSeconds > 1.5 && !hudBg.IsMouseCaptureWithin && !hudScale.IsMouseCaptureWithin)
            {
                // Show the client's values without sending them back (the in-game menu can change them too).
                applying = true;
                try { ShowTheme(s); } finally { applying = false; }
            }
            if (autoInject.IsChecked != Settings.AutoInject) autoInject.IsChecked = Settings.AutoInject;
            RefreshUpdates();
            onServer.Text = !s.Live ? "" : string.IsNullOrEmpty(s.Server) ? "You're not on a server right now." : "You're on: " + s.Server;
            BuildRules(s);
            var rows = new List<Row> { new Row { Name = "Mode", Value = s.Live ? s.Mode : "-", Detail = s.Reason } };
            rows.AddRange(s.Gate);
            Table(gateRows, s.Live ? rows : new List<Row>());
            Table(dataRows, s.Data);
            bool atEnd = logScroll.VerticalOffset >= logScroll.ScrollableHeight - 4;
            clientLog.Children.Clear();
            foreach (var l in s.Log.Skip(System.Math.Max(0, s.Log.Count - 60)))
            {
                var c = l.Contains("[ERROR]") ? Ui.Warn : l.Contains("[WARN]") ? Ui.Gold : Ui.Dim;
                clientLog.Children.Add(Ui.T(l, 11.5, c));
            }
            if (atEnd) logScroll.ScrollToEnd();
        }
    }
}
