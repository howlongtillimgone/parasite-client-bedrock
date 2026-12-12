using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using Parasite.Launcher.Core;

namespace Parasite.Launcher.UI
{
    /// <summary>
    /// Tools: profiles (named sets of features, settings, keys and HUD positions), every key bind in one table with clashes
    /// (also against the game's own keys), the waypoints of the world or server you're in, and a HUD layout editor.
    /// </summary>
    public class ToolsPage : Page
    {
        public override string Key => "tools";
        public override double BackdropStrength => 0.35;

        /// <summary>A key-bind row waiting for a key (MainWindow forwards key presses here).</summary>
        public static Action<int> CaptureTarget;

        readonly StackPanel body = new StackPanel { MaxWidth = 1040, HorizontalAlignment = HorizontalAlignment.Left };
        readonly ScrollViewer scroll;
        ClientState last = new ClientState();

        // self-test access
        public int ProfileRows => profileList.Children.Count;
        public int BindRows => bindList.Children.Count;
        public int ClashCount { get; private set; }
        public int WaypointRows => waypointList.Children.Count;
        public int LayoutBoxes => boxes.Count;
        public Button EditInGame { get; private set; }
        public Button AddWaypointAt { get; private set; }
        public Button SaveWaypointsButton { get; private set; }
        public string WaypointStatus => waypointStatus.Text;

        public ToolsPage()
        {
            Margin = new Thickness(40, 26, 26, 0);
            scroll = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Content = body, Padding = new Thickness(0, 0, 14, 30) };
            Children.Add(scroll);
            body.Children.Add(Ui.Eyebrow("Parasite Client"));
            body.Children.Add(Ui.Heading("Tools", 34));
            body.Children.Add(Section("Profiles", BuildProfiles()));
            body.Children.Add(Section("Key binds", BuildBinds()));
            body.Children.Add(Section("Waypoints", BuildWaypoints()));
            body.Children.Add(Section("HUD layout", BuildLayout()));
        }

        readonly Dictionary<string, FrameworkElement> sections = new Dictionary<string, FrameworkElement>();
        public void ScrollTo(string section)
        {
            if (section == null) { scroll.ScrollToTop(); return; }
            if (sections.TryGetValue(section, out var el)) { scroll.UpdateLayout(); var p = el.TranslatePoint(new Point(0, 0), body); scroll.ScrollToVerticalOffset(p.Y - 10); }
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

        static TextBox Field(string text, double width, string tip = null)
            => new TextBox { Style = (Style)Ui.R("Field"), Text = text, Width = width, ToolTip = tip, Margin = new Thickness(0, 0, 8, 0), VerticalAlignment = VerticalAlignment.Center };

        public override void Refresh(ClientState s, GameState g)
        {
            last = s;
            RefreshProfiles(s);
            RefreshBinds(s);
            RefreshWaypoints(s);
            RefreshLayout(s);
        }

        // ------------------------------------------------------------------ profiles
        readonly StackPanel profileList = new StackPanel();
        TextBox profileName;
        TextBlock profileStatus;
        string profileShape = "";

        UIElement BuildProfiles()
        {
            var sp = new StackPanel();
            sp.Children.Add(Ui.Detail("A profile keeps which features are on, their settings, keys and HUD positions - e.g. one for PvP, one for building. "
                + "Applying one only switches on overpowered features where the game allows them.", Ui.Soft));
            profileList.Margin = new Thickness(0, 12, 0, 8);
            sp.Children.Add(profileList);
            var row = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 6, 0, 0) };
            profileName = Field("", 260, "Name for the new profile");
            row.Children.Add(profileName);
            row.Children.Add(Ui.Btn("GhostButton", "Save current as profile", () =>
            {
                if (Profiles.Save(profileName.Text, last)) { profileStatus.Text = "Saved."; profileName.Text = ""; profileShape = ""; }
                else profileStatus.Text = last.Live ? "Give it a name first." : "Start the game and inject the client first.";
            }));
            sp.Children.Add(row);
            profileStatus = Ui.T("", 12.5, Ui.Dim);
            profileStatus.Margin = new Thickness(0, 6, 0, 0);
            sp.Children.Add(profileStatus);
            return sp;
        }

        void RefreshProfiles(ClientState s)
        {
            var names = Profiles.List();
            var shape = string.Join("|", names) + (s.Live ? "|live" : "");
            if (shape == profileShape) return;
            profileShape = shape;
            profileList.Children.Clear();
            if (names.Count == 0) { profileList.Children.Add(Ui.Detail("No profiles yet.", Ui.Dim)); return; }
            foreach (var n in names)
            {
                var name = n;
                var row = new Grid { Margin = new Thickness(0, 3, 0, 3) };
                row.ColumnDefinitions.Add(new ColumnDefinition());
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
                var t = Ui.T(name, 14, Ui.Text, Ui.Oswald);
                t.VerticalAlignment = VerticalAlignment.Center;
                row.Children.Add(t);
                var buttons = new StackPanel { Orientation = Orientation.Horizontal };
                var apply = Ui.Btn("SmallButton", "Apply", () => { var c = Profiles.Apply(name, last); profileStatus.Text = last.Live ? $"Applied \"{name}\" ({c} change(s))." : "Start the game and inject the client first."; });
                apply.IsEnabled = s.Live;
                var over = Ui.Btn("SmallButton", "Overwrite", () => { if (Profiles.Save(name, last)) profileStatus.Text = $"\"{name}\" updated."; });
                over.IsEnabled = s.Live;
                var del = Ui.Btn("SmallButton", "Delete", () => { Profiles.Delete(name); profileShape = ""; });
                foreach (var b in new[] { apply, over, del }) { b.Margin = new Thickness(6, 0, 0, 0); buttons.Children.Add(b); }
                Grid.SetColumn(buttons, 1);
                row.Children.Add(buttons);
                profileList.Children.Add(row);
            }
        }

        // ------------------------------------------------------------------ key binds
        readonly StackPanel bindList = new StackPanel();
        string bindShape = "";
        string capturing;

        UIElement BuildBinds()
        {
            var sp = new StackPanel();
            sp.Children.Add(Ui.Detail("Every key that does something in Parasite Client. Red: two features share a key. Gold: the game also uses that key "
                + "(from your Minecraft settings). Click a key to change it; Esc clears it. Insert opens the in-game menu (Right Shift still brings up the launcher). Neither can be given to a feature.", Ui.Soft));
            bindList.Margin = new Thickness(0, 12, 0, 0);
            sp.Children.Add(bindList);
            return sp;
        }

        void RefreshBinds(ClientState s)
        {
            var bound = s.Modules.Where(m => m.Key > 0).OrderBy(m => m.Key).ThenBy(m => m.Name).ToList();
            // GameKeys.Stamp changes when you rebind a control in Minecraft's settings, so the gold notes follow it.
            var shape = string.Join("|", bound.Select(m => m.Id + ":" + m.Key)) + "|" + capturing + "|" + s.Live + "|" + GameKeys.Stamp();
            if (shape == bindShape) return;
            bindShape = shape;
            bindList.Children.Clear();
            ClashCount = 0;
            if (!s.Live) { bindList.Children.Add(Ui.Detail("Start the game and inject the client to see its keys.", Ui.Dim)); return; }
            if (bound.Count == 0) { bindList.Children.Add(Ui.Detail("No keys bound yet. Bind them on the Features page or here.", Ui.Dim)); }
            foreach (var m in bound)
            {
                var mod = m;
                var row = new Grid { Margin = new Thickness(0, 3, 0, 3) };
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(230) });
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(130) });
                row.ColumnDefinitions.Add(new ColumnDefinition());
                var name = Ui.T(m.Name, 13, Ui.Text);
                name.VerticalAlignment = VerticalAlignment.Center;
                row.Children.Add(name);
                var keyBtn = Ui.Btn("SmallButton", capturing == m.Id ? "PRESS A KEY" : Keys.Name(m.Key).ToUpperInvariant(), () =>
                {
                    capturing = mod.Id;
                    bindShape = "";
                    CaptureTarget = vk =>
                    {
                        if (vk == 0xA1 || vk == 0x2D) return;   // Right Shift (launcher) and Insert (in-game menu) are kept
                        if (vk == 0x1B) vk = 0;
                        ClientLink.Bind(mod.Id, vk);
                        mod.Key = vk;
                        capturing = null;
                        CaptureTarget = null;
                        bindShape = "";
                    };
                });
                keyBtn.MinWidth = 110;
                keyBtn.HorizontalAlignment = HorizontalAlignment.Left;
                Grid.SetColumn(keyBtn, 1);
                row.Children.Add(keyBtn);
                var notes = new List<(string text, string colour)>();
                var others = bound.Where(o => o.Key == m.Key && o.Id != m.Id).Select(o => o.Name).ToList();
                if (others.Count > 0) { notes.Add(("also " + string.Join(", ", others), Ui.RedHi)); ++ClashCount; }
                var game = GameKeys.For(m.Key);
                if (game.Count > 0) { notes.Add(("also the game's " + string.Join(", ", game) + " key", Ui.Gold)); ++ClashCount; }
                if (m.Hold) notes.Add(("hold", Ui.Dim));
                if (m.Action) notes.Add(("press", Ui.Dim));
                var np = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
                foreach (var (text, colour) in notes) { var t = Ui.T(text, 12.5, colour); t.Margin = new Thickness(0, 0, 12, 0); np.Children.Add(t); }
                Grid.SetColumn(np, 2);
                row.Children.Add(np);
                bindList.Children.Add(row);
            }
        }

        // ------------------------------------------------------------------ waypoints
        readonly StackPanel waypointList = new StackPanel();
        TextBlock waypointWhere, waypointStatus;
        List<WaypointInfo> editing = new List<WaypointInfo>();
        string editingKey = "";   // the world or server the list being edited belongs to
        string waypointShape = "";
        bool waypointsDirty;

        UIElement BuildWaypoints()
        {
            var sp = new StackPanel();
            waypointWhere = Ui.T("", 13, Ui.Soft);
            sp.Children.Add(waypointWhere);
            waypointList.Margin = new Thickness(0, 10, 0, 8);
            sp.Children.Add(waypointList);
            var buttons = new WrapPanel();
            var add = Ui.Btn("GhostButton", "Add one here", () =>
            {
                // The game adds it where you stand (the Add Waypoint feature), so it's in the right place.
                ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "action", ["id"] = "view.addwaypoint" });
                waypointStatus.Text = "Added where you stand.";
            });
            add.Margin = new Thickness(0, 0, 10, 0);
            buttons.Children.Add(add);
            var addAt = Ui.Btn("GhostButton", "Add at coordinates", () =>
            {
                editing.Add(new WaypointInfo { Name = "Waypoint " + (editing.Count + 1), X = 0, Y = 64, Z = 0 });
                waypointsDirty = true;
                BuildWaypointRows();
            });
            addAt.Margin = new Thickness(0, 0, 10, 0);
            buttons.Children.Add(addAt);
            AddWaypointAt = addAt;
            SaveWaypointsButton = Ui.Btn("PrimaryButton", "Save changes", SaveWaypoints);
            buttons.Children.Add(SaveWaypointsButton);
            sp.Children.Add(buttons);
            waypointStatus = Ui.T("", 12.5, Ui.Dim);
            waypointStatus.Margin = new Thickness(0, 6, 0, 0);
            sp.Children.Add(waypointStatus);
            return sp;
        }

        void SaveWaypoints()
        {
            if (string.IsNullOrEmpty(editingKey)) { waypointStatus.Text = "Join a world or server first."; return; }
            var list = editing.Select(w => (object)new Dictionary<string, object>
            {
                ["name"] = w.Name, ["pos"] = new object[] { w.X, w.Y, w.Z }, ["colour"] = new object[] { w.R, w.G, w.B },
            }).ToList();
            // "key" = where this list belongs: the client ignores it if you've moved on to another world or server since.
            ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "waypoints.set", ["key"] = editingKey, ["list"] = list });
            waypointsDirty = false;
            waypointStatus.Text = "Saved.";
        }

        static string Place(string key)
        {
            if (string.IsNullOrEmpty(key)) return "";
            if (key.StartsWith("world:")) return "this world";
            if (key.StartsWith("server:")) return "server " + key.Substring(7);
            return key;
        }

        void RefreshWaypoints(ClientState s)
        {
            waypointWhere.Text = !s.Live ? "Start the game and inject the client to manage waypoints."
                : string.IsNullOrEmpty(s.WaypointKey) ? "Join a world (or a server where waypoints are allowed) to see its waypoints."
                : $"Waypoints in {Place(s.WaypointKey)}: they show when the Waypoints feature is on.";
            var shape = s.WaypointKey + "|" + string.Join("|", s.Waypoints.Select(w => $"{w.Name}{w.X}{w.Y}{w.Z}{w.R}"));
            var key = s.Live ? s.WaypointKey ?? "" : "";
            if (key != editingKey)
            {
                // You left the world or server these edits were for: they'd be saved into the wrong place, so drop them.
                if (waypointsDirty) waypointStatus.Text = string.IsNullOrEmpty(editingKey) ? "" : $"You left {(editingKey.StartsWith("world:") ? "that world" : Place(editingKey))} before saving, so those waypoint changes were dropped.";
                else waypointStatus.Text = "";
                waypointsDirty = false;
                editingKey = key;
            }
            if (shape == waypointShape || waypointsDirty) return;
            waypointShape = shape;
            editing = s.Waypoints.Select(w => new WaypointInfo { Name = w.Name, X = w.X, Y = w.Y, Z = w.Z, R = w.R, G = w.G, B = w.B }).ToList();
            BuildWaypointRows();
        }

        void BuildWaypointRows()
        {
            waypointList.Children.Clear();
            if (editing.Count == 0) { waypointList.Children.Add(Ui.Detail("No waypoints here yet.", Ui.Dim)); return; }
            foreach (var w in editing.ToList())
            {
                var wp = w;
                var row = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 3, 0, 3) };
                var dot = new Border { Width = 14, Height = 14, CornerRadius = new CornerRadius(7), Margin = new Thickness(0, 0, 10, 0), VerticalAlignment = VerticalAlignment.Center,
                                       Background = new SolidColorBrush(Color.FromRgb((byte)(wp.R * 255), (byte)(wp.G * 255), (byte)(wp.B * 255))) };
                row.Children.Add(dot);
                var name = Field(wp.Name, 200, "Name");
                name.TextChanged += (_, __) => { wp.Name = name.Text; waypointsDirty = true; };
                row.Children.Add(name);
                foreach (var (label, get, set) in new (string, Func<double>, Action<double>)[]
                {
                    ("X", () => wp.X, v => wp.X = v), ("Y", () => wp.Y, v => wp.Y = v), ("Z", () => wp.Z, v => wp.Z = v),
                })
                {
                    var f = Field(get().ToString("0", CultureInfo.InvariantCulture), 70, label);
                    var setter = set;
                    f.TextChanged += (_, __) => { if (double.TryParse(f.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out var v)) { setter(v); waypointsDirty = true; } };
                    row.Children.Add(f);
                }
                var colours = Ui.Swatches(Color.FromRgb((byte)(wp.R * 255), (byte)(wp.G * 255), (byte)(wp.B * 255)), c =>
                {
                    wp.R = c.R / 255.0; wp.G = c.G / 255.0; wp.B = c.B / 255.0;
                    dot.Background = new SolidColorBrush(Color.FromRgb(c.R, c.G, c.B));
                    waypointsDirty = true;
                });
                colours.VerticalAlignment = VerticalAlignment.Center;
                row.Children.Add(colours);
                var del = Ui.Btn("SmallButton", "Delete", () => { editing.Remove(wp); waypointsDirty = true; BuildWaypointRows(); });
                del.Margin = new Thickness(8, 0, 0, 0);
                row.Children.Add(del);
                waypointList.Children.Add(row);
            }
        }

        // ------------------------------------------------------------------ HUD layout editor
        readonly Canvas canvas = new Canvas { ClipToBounds = true };
        readonly Border screen = new Border();
        readonly Dictionary<string, Border> boxes = new Dictionary<string, Border>();
        readonly Dictionary<string, DateTime> moved = new Dictionary<string, DateTime>();
        string dragging;
        Point dragOffset;
        const double CanvasW = 760;

        /// <summary>How the in-game layout editor works, one line each (shown under "Edit in game").</summary>
        static readonly string[] EditorHelp =
        {
            "Drag an item to move it. It snaps to the screen edges, the centre lines and other items; hold Alt to place it freely.",
            "Drag an item's corner to resize it.",
            "Click an item to change its style.",
            "\"Add item\" switches on more HUD items.",
            "Ctrl+Z undoes. Esc or Right Shift finishes.",
            "The game's own hotbar, chat, scoreboard, boss bar and title can be moved there too.",
        };

        UIElement BuildLayout()
        {
            var sp = new StackPanel();
            var editRow = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 0, 14) };
            var edit = Ui.Btn("PrimaryButton", "Edit in game", () =>
            {
                ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "hudEdit", ["on"] = true });
                MainWindow.FocusGame();
            }, "Opens the layout editor over the game");
            edit.MinWidth = 200;
            EditInGame = edit;
            editRow.Children.Add(edit);
            sp.Children.Add(editRow);
            var help = new StackPanel { Margin = new Thickness(2, 0, 0, 14) };
            foreach (var line in EditorHelp)
            {
                var row = new Grid { Margin = new Thickness(0, 0, 0, 4) };
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(18) });
                row.ColumnDefinitions.Add(new ColumnDefinition());
                var dot = new Border { Width = 5, Height = 5, CornerRadius = new CornerRadius(2.5), Background = Ui.B(Ui.RedHi), VerticalAlignment = VerticalAlignment.Top, HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(2, 3, 0, 0) };
                row.Children.Add(dot);
                var text = Ui.Detail(line, Ui.Soft);
                Grid.SetColumn(text, 1);
                row.Children.Add(text);
                help.Children.Add(row);
            }
            sp.Children.Add(help);
            sp.Children.Add(Ui.Label("Or move them here"));
            var here = Ui.Detail("Drag an item to move it; it snaps to the edges and the middle. Right-click one to put it back where it started. Only items that are on and showing in the game appear here.", Ui.Dim);
            here.Margin = new Thickness(0, 4, 0, 0);
            sp.Children.Add(here);
            screen.Width = CanvasW;
            screen.Height = CanvasW * 9 / 16;
            screen.Margin = new Thickness(0, 12, 0, 10);
            screen.HorizontalAlignment = HorizontalAlignment.Left;
            screen.Background = new LinearGradientBrush(Color.FromRgb(0x24, 0x33, 0x2A), Color.FromRgb(0x12, 0x18, 0x15), 90);
            screen.BorderBrush = Ui.B(Ui.Line2);
            screen.BorderThickness = new Thickness(1);
            screen.CornerRadius = new CornerRadius(Ui.RS);
            screen.Child = canvas;
            canvas.MouseMove += (_, e) => DragMove(e);
            canvas.MouseLeftButtonUp += (_, e) => DragEnd();
            sp.Children.Add(screen);
            var buttons = new WrapPanel();
            buttons.Children.Add(Ui.Btn("GhostButton", "Reset all positions", () => ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "resetHud" })));
            sp.Children.Add(buttons);
            return sp;
        }

        void RefreshLayout(ClientState s)
        {
            screen.Height = CanvasW * (s.ScreenH / Math.Max(1, s.ScreenW));
            var items = s.Live ? s.Modules.Where(m => m.Hud != null && m.Enabled).ToList() : new List<ModuleInfo>();
            foreach (var id in boxes.Keys.ToList())
                if (!items.Any(m => m.Id == id)) { canvas.Children.Remove(boxes[id]); boxes.Remove(id); }
            foreach (var m in items)
            {
                if (!boxes.TryGetValue(m.Id, out var b))
                {
                    var id = m.Id;
                    b = new Border
                    {
                        Background = Ui.B("#CC110C0E"), BorderBrush = Ui.B(Ui.RedHi), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(4),
                        Cursor = Cursors.SizeAll, ToolTip = m.Name + " - drag to move, right-click to put it back where it started",
                        Child = new TextBlock { Text = m.Name, FontSize = 10.5, Foreground = Ui.B(Ui.Text), Margin = new Thickness(4, 1, 4, 1), TextTrimming = TextTrimming.CharacterEllipsis },
                    };
                    b.MouseLeftButtonDown += (_, e) =>
                    {
                        dragging = id;
                        dragOffset = e.GetPosition(b);
                        canvas.CaptureMouse();
                        e.Handled = true;
                    };
                    b.MouseRightButtonUp += (_, e) => { ResetItem(id); e.Handled = true; };
                    boxes[m.Id] = b;
                    canvas.Children.Add(b);
                }
                if (dragging == m.Id || (moved.TryGetValue(m.Id, out var t) && (DateTime.Now - t).TotalSeconds < 1.5)) continue;
                b.Width = Math.Max(26, m.Hud[2] * CanvasW);
                b.Height = Math.Max(14, m.Hud[3] * screen.Height);
                Canvas.SetLeft(b, m.Hud[0] * CanvasW);
                Canvas.SetTop(b, m.Hud[1] * screen.Height);
            }
        }

        void DragMove(MouseEventArgs e)
        {
            if (dragging == null || !boxes.TryGetValue(dragging, out var b)) return;
            var p = e.GetPosition(canvas);
            double x = p.X - dragOffset.X, y = p.Y - dragOffset.Y, w = b.ActualWidth, h = b.ActualHeight, W = CanvasW, H = screen.Height;
            const double snap = 8;
            if (Math.Abs(x) < snap) x = 0;
            if (Math.Abs(x + w - W) < snap) x = W - w;
            if (Math.Abs(x + w / 2 - W / 2) < snap) x = W / 2 - w / 2;
            if (Math.Abs(y) < snap) y = 0;
            if (Math.Abs(y + h - H) < snap) y = H - h;
            if (Math.Abs(y + h / 2 - H / 2) < snap) y = H / 2 - h / 2;
            x = Math.Max(0, Math.Min(W - w, x));
            y = Math.Max(0, Math.Min(H - h, y));
            Canvas.SetLeft(b, x);
            Canvas.SetTop(b, y);
        }

        /// <summary>Puts one HUD item back at its starting position (the client moves it; the box follows on the next refresh).</summary>
        public void ResetItem(string id)
        {
            moved.Remove(id);
            ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "hud.reset", ["id"] = id });
        }

        void DragEnd()
        {
            if (dragging == null) return;
            var id = dragging;
            dragging = null;
            canvas.ReleaseMouseCapture();
            if (!boxes.TryGetValue(id, out var b)) return;
            moved[id] = DateTime.Now;
            ClientLink.Send(new Dictionary<string, object>
            {
                ["cmd"] = "hud.set", ["id"] = id, ["x"] = Math.Round(Canvas.GetLeft(b) / CanvasW, 4), ["y"] = Math.Round(Canvas.GetTop(b) / screen.Height, 4),
            });
        }
    }
}
