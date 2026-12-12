using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using Parasite.Launcher.Core;

namespace Parasite.Launcher.UI
{
    /// <summary>Home: the hero with the game's status and the big button, the mode with its checks, quick toggles, activity.</summary>
    public class HomePage : Page
    {
        public override string Key => "home";
        public override double BackdropStrength => 1;

        readonly StackPanel chips = new StackPanel { Margin = new Thickness(0, 22, 0, 0) };
        readonly Button main, reload, unload;
        readonly TextBlock status;
        readonly CheckBox autoInject;
        readonly StackPanel modeBox = new StackPanel(), quickBox = new StackPanel(), activity = new StackPanel();
        readonly WrapPanel profileBox = new WrapPanel();
        string profileShape = "";
        ClientState lastState = new ClientState();
        string quickShape = "";
        readonly Dictionary<string, FeatureCard> quick = new Dictionary<string, FeatureCard>();
        const int QuickMax = 6;   // more favourites: a link to the Features page's Favourites
        public IEnumerable<string> QuickIds => quick.Keys.ToList();   // self-test

        public HomePage()
        {
            Margin = new Thickness(56, 34, 40, 30);
            ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1.15, GridUnitType.Star) });
            ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(34) });
            ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star), MaxWidth = 520 });

            // ---- hero
            var hero = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            hero.Children.Add(Ui.Eyebrow("Minecraft Bedrock · Windows"));
            var name = new StackPanel { Margin = new Thickness(0, 6, 0, 0) };
            name.Children.Add(Ui.Heading("Parasite", 76, Ui.RedHi));
            var client = Ui.Heading("Client", 76, Ui.Text);
            client.Margin = new Thickness(0, -22, 0, 0);
            name.Children.Add(client);
            hero.Children.Add(name);
            var tag = Ui.Detail("Overpowered in your own worlds. Fair everywhere else.", Ui.Soft, 16);
            tag.Margin = new Thickness(2, 6, 0, 0);
            hero.Children.Add(tag);
            hero.Children.Add(chips);

            var buttons = new WrapPanel { Margin = new Thickness(0, 26, 0, 0) };
            main = Ui.Btn("PrimaryButton", "Launch Minecraft & inject", () => Worker.LaunchOrInject());
            main.MinWidth = 300;
            main.Margin = new Thickness(0, 0, 12, 10);
            reload = Ui.Btn("GhostButton", "Reload client", () => Worker.Reload(), "Swaps in the newest client build without restarting Minecraft.");
            reload.Margin = new Thickness(0, 0, 10, 10);
            unload = Ui.Btn("GhostButton", "Unload", () => Worker.Unload(), "Removes the client from the game.");
            unload.Margin = new Thickness(0, 0, 10, 10);
            buttons.Children.Add(main);
            buttons.Children.Add(reload);
            buttons.Children.Add(unload);
            hero.Children.Add(buttons);
            status = Ui.Detail("", Ui.Dim, 13);
            hero.Children.Add(status);
            autoInject = Ui.Switch(Settings.AutoInject, on => { Settings.AutoInject = on; Settings.Save(); }, "Inject automatically whenever Minecraft starts");
            autoInject.Margin = new Thickness(0, 16, 0, 0);
            autoInject.HorizontalAlignment = HorizontalAlignment.Left;
            hero.Children.Add(autoInject);
            var keys = Ui.Detail("In the game: Insert opens the in-game menu (Right Shift still brings up the launcher).", Ui.Dim);
            keys.Margin = new Thickness(0, 12, 0, 0);
            hero.Children.Add(keys);
            Children.Add(hero);

            // ---- right column (scrolls when it doesn't fit)
            var col = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
            col.Children.Add(Section("Mode", modeBox));
            col.Children.Add(Section("Quick toggles", quickBox));
            col.Children.Add(Section("Profiles", profileBox));
            col.Children.Add(Section("Activity", activity));
            var colScroll = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Content = col };
            Grid.SetColumn(colScroll, 2);
            Children.Add(colScroll);
        }

        static Border Section(string title, UIElement body)
        {
            var sp = new StackPanel();
            var e = Ui.Eyebrow(title);
            e.Margin = new Thickness(0, 0, 0, 10);
            sp.Children.Add(e);
            sp.Children.Add(body);
            var p = Ui.Panel_(sp, Ui.RM, 18);
            p.Margin = new Thickness(0, 0, 0, 14);
            return p;
        }

        static UIElement Chip(string glyph, string colour, string text, string detail = null)
        {
            var sp = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 0, 8) };
            var g = Ui.Glyph(glyph, 13, colour);
            g.Width = 22;
            sp.Children.Add(g);
            sp.Children.Add(Ui.T(text, 14, Ui.Text));
            if (detail != null) { var d = Ui.T("  " + detail, 13, colour); sp.Children.Add(d); }
            return sp;
        }

        public override void Refresh(ClientState s, GameState g)
        {
            // status chips
            chips.Children.Clear();
            if (!g.Installed) chips.Children.Add(Chip("", Ui.Warn, "Minecraft for Windows not found", "install it from the Xbox app"));
            else
            {
                bool tested = g.Version == Game.TestedVersion;
                chips.Children.Add(Chip(tested ? "" : "", tested ? Ui.Green : Ui.Gold, "Minecraft " + g.Version, tested ? "tested" : "not tested - some features may be greyed out"));
            }
            chips.Children.Add(Chip(g.Pid != 0 ? "" : "", g.Pid != 0 ? Ui.Green : Ui.Dim, g.Pid != 0 ? "Running" : "Not running"));
            chips.Children.Add(Chip(g.ClientLoaded ? "" : "", g.ClientLoaded ? Ui.Green : Ui.Dim,
                g.ClientLoaded ? (s.Live ? "Client loaded" : "Client loaded - connecting…") : "Client not loaded"));
            if (!System.IO.File.Exists(Paths.ClientDll)) chips.Children.Add(Chip("", Ui.Warn, "ParasiteClient.dll missing", "build the solution first"));

            // buttons
            main.Content = (g.Pid != 0 ? "Inject into Minecraft" : "Launch Minecraft & inject").ToUpperInvariant();
            main.IsEnabled = g.Installed && !g.ClientLoaded && !Worker.Busy && System.IO.File.Exists(Paths.ClientDll);
            main.Visibility = g.ClientLoaded ? Visibility.Collapsed : Visibility.Visible;
            reload.Visibility = unload.Visibility = g.ClientLoaded ? Visibility.Visible : Visibility.Collapsed;
            status.Text = Worker.Status;
            if (autoInject.IsChecked != Settings.AutoInject) autoInject.IsChecked = Settings.AutoInject;

            // mode
            modeBox.Children.Clear();
            if (!s.Live)
            {
                modeBox.Children.Add(Ui.Pill("NOT CONNECTED", Ui.Dim));
                var t = Ui.Detail("The mode appears once the client is in the game.", Ui.Dim);
                t.Margin = new Thickness(0, 10, 0, 0);
                modeBox.Children.Add(t);
            }
            else
            {
                var pill = Ui.Pill(Ui.ModeLabel(s.Mode), Ui.ModeColour(s.Mode), 13);
                pill.HorizontalAlignment = HorizontalAlignment.Left;
                modeBox.Children.Add(pill);
                var r = Ui.T(s.Reason, 13, Ui.Soft, wrap: true);
                r.Margin = new Thickness(0, 10, 0, 8);
                modeBox.Children.Add(r);
                foreach (var row in s.Gate.Where(x => x.Name.StartsWith("1.") || x.Name.StartsWith("2.") || x.Name.StartsWith("3.")))
                {
                    bool good = row.Name.StartsWith("3.") ? row.Value == "no" : row.Value == "yes";
                    bool unknown = row.Value == "unknown";
                    var line = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 3, 0, 0) };
                    var gl = Ui.Glyph(unknown ? "" : good ? "" : "", 12, unknown ? Ui.Dim : good ? Ui.Green : Ui.Blue);
                    gl.Width = 20;
                    line.Children.Add(gl);
                    var text = row.Name.StartsWith("1.") ? (good ? "Your world's files are open" : "No local world open")
                             : row.Name.StartsWith("2.") ? (good ? "In-game server is running" : "No in-game server")
                             : (good ? "No server joined" : unknown ? "Server joins unknown" : "Joined a server");
                    line.Children.Add(Ui.T(text, 12.5, Ui.Soft));
                    modeBox.Children.Add(line);
                }
            }

            // quick toggles (favourites the game allows right now)
            var favs = s.Live ? s.Modules.Where(m => m.Fav && m.Permitted).ToList() : new List<ModuleInfo>();
            var pinned = favs.Take(QuickMax).ToList();
            var qs = string.Join(",", pinned.Select(m => m.Id)) + "|" + favs.Count + (s.Live ? "" : "|off");
            if (qs != quickShape)
            {
                quickShape = qs;
                quickBox.Children.Clear();
                quick.Clear();
                if (pinned.Count == 0)
                    quickBox.Children.Add(Ui.Detail(s.Live ? "Star features on the Features page to keep them here." : "Your favourite features show up here once the client is in the game.", Ui.Dim));
                foreach (var m in pinned)
                {
                    var c = new FeatureCard(m, compact: true) { Margin = new Thickness(0, 0, 0, 8), Padding = new Thickness(14, 8, 12, 8) };
                    quick[m.Id] = c;
                    quickBox.Children.Add(c);
                }
                if (favs.Count > pinned.Count)
                {
                    var more = Ui.Btn("LinkButton", Ui.T((favs.Count - pinned.Count) + " more in Favourites", 12.5, Ui.Soft), () =>
                    {
                        (MainWindow.Current?.PageFor("features") as FeaturesPage)?.SelectChip(FeaturesPage.FavChip);
                        MainWindow.Current?.Navigate("features");
                    });
                    more.HorizontalAlignment = HorizontalAlignment.Left;
                    quickBox.Children.Add(more);
                }
            }
            else foreach (var m in pinned) if (quick.TryGetValue(m.Id, out var c)) c.Update(m);

            // profiles: one click to switch
            lastState = s;
            var names = Profiles.List();
            var ps = string.Join("|", names) + s.Live;
            if (ps != profileShape)
            {
                profileShape = ps;
                profileBox.Children.Clear();
                if (names.Count == 0) profileBox.Children.Add(Ui.Detail("Save one on the Tools page.", Ui.Dim));
                foreach (var n in names.Take(8))
                {
                    var name = n;
                    var b = Ui.Btn("SmallButton", name, () => Profiles.Apply(name, lastState));
                    b.IsEnabled = s.Live;
                    b.Margin = new Thickness(0, 0, 6, 6);
                    profileBox.Children.Add(b);
                }
            }

            // activity
            activity.Children.Clear();
            var lines = Log.Recent(5);
            if (lines.Count == 0) activity.Children.Add(Ui.Detail("Nothing yet.", Ui.Dim));
            foreach (var l in lines) activity.Children.Add(Ui.T(l, 12, Ui.Dim, Ui.Elite));
        }
    }
}
