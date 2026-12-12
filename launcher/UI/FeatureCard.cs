using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using Parasite.Launcher.Core;

namespace Parasite.Launcher.UI
{
    /// <summary>
    /// One feature: name, "self"/"solo only" tag, description, favourite star, key button and switch; expands into its settings.
    /// Values the user just changed win over the polled state for a moment, so nothing jumps back while the game catches up.
    /// </summary>
    public class FeatureCard : Border
    {
        public static FeatureCard Capturing;   // the card waiting for a key press (MainWindow forwards keys)

        public readonly string Id;
        public string DescText => desc.Text;   // self-test
        public bool HasTextEditor => settingsBox.Children.OfType<Grid>().Any(g => g.Children.OfType<TextBox>().Any());
        public void Expand() { expanded = true; settingsBox.Visibility = Visibility.Visible; UpdateMore(); }
        public bool Starred => starred;
        /// <summary>Clicks the star as the user would (self-test).</summary>
        public void ClickStar() => starBtn.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent));
        ModuleInfo m;
        readonly CheckBox sw;
        readonly Button keyBtn, starBtn, moreBtn;
        readonly TextBlock name, desc;
        readonly StackPanel settingsBox = new StackPanel { Margin = new Thickness(0, 12, 0, 0), Visibility = Visibility.Collapsed };
        readonly Dictionary<string, Action<SettingInfo>> setters = new Dictionary<string, Action<SettingInfo>>();
        readonly Dictionary<string, DateTime> edited = new Dictionary<string, DateTime>();
        bool expanded, starred;
        bool? starShown;

        bool Recent(string k) => edited.TryGetValue(k, out var t) && (DateTime.Now - t).TotalSeconds < 1.5;
        void Touch(string k) => edited[k] = DateTime.Now;

        public FeatureCard(ModuleInfo info, bool compact = false)
        {
            Id = info.Id;
            m = info;
            Background = Ui.B(Ui.PanelSoft);
            BorderBrush = Ui.B(Ui.Line);
            BorderThickness = new Thickness(1);
            CornerRadius = new CornerRadius(Ui.RM);
            Padding = new Thickness(18, 14, 16, 14);
            Margin = new Thickness(0, 0, 14, 14);
            Ui.Hover(this);

            var root = new StackPanel();
            var head = new Grid();
            head.ColumnDefinitions.Add(new ColumnDefinition());
            head.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

            var title = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            name = Ui.T(info.Name.ToUpperInvariant(), 16, Ui.Text, Ui.Oswald, bold: true);
            title.Children.Add(name);
            if (info.Op) title.Children.Add(Ui.Tag(info.Solo ? "solo only" : "self", info.Solo ? "#E8875A" : "#8FC79A"));
            if (info.Restricted)
            {
                var t = Ui.Tag("server rules", Ui.Blue);
                t.ToolTip = "Works in your worlds, and on servers whose rules allow it. Switched off (paused) on servers that ban it - see Settings > Server rules.";
                title.Children.Add(t);
            }
            head.Children.Add(title);

            var right = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            // Favourites live in the client (they show in the game too); the star changes at once and the state catches up.
            starred = info.Fav;
            starBtn = Ui.Btn("LinkButton", null, () =>
            {
                starred = !starred;
                Touch("fav");
                ClientLink.Favourite(Id, starred);
                UpdateStar();
            });
            moreBtn = Ui.Btn("LinkButton", Ui.Glyph("", 12, Ui.Soft), () => { expanded = !expanded; settingsBox.Visibility = expanded ? Visibility.Visible : Visibility.Collapsed; UpdateMore(); }, "Settings");
            keyBtn = Ui.Btn("SmallButton", "Bind", () => StartCapture());
            keyBtn.MinWidth = 96;
            keyBtn.Margin = new Thickness(6, 0, 12, 0);
            sw = Ui.Switch(info.Enabled, on => { Touch("enabled"); ClientLink.Toggle(Id, on); });
            right.Children.Add(starBtn);
            if (info.Settings.Count > 0 && !compact) right.Children.Add(moreBtn);
            if (!compact && (!info.AlwaysOn || info.Action)) right.Children.Add(keyBtn);
            if (!info.AlwaysOn) right.Children.Add(sw);
            else if (!info.Action)
            {
                var always = Ui.T("ALWAYS ON", 11, Ui.Dim, Ui.Oswald);
                always.VerticalAlignment = VerticalAlignment.Center;
                always.Margin = new Thickness(8, 0, 4, 0);
                right.Children.Add(always);
            }
            Grid.SetColumn(right, 1);
            head.Children.Add(right);
            root.Children.Add(head);

            desc = Ui.T(info.Desc, 12.5, Ui.Soft, wrap: true);
            desc.Margin = new Thickness(0, 6, 0, 0);
            if (!compact) root.Children.Add(desc);
            if (!compact) { BuildSettings(info); root.Children.Add(settingsBox); }
            Child = root;
            UpdateStar();
            Update(info);
        }

        /// <summary>Switches the feature on or off as if its switch was clicked (self-test).</summary>
        public void SetOn(bool on) { sw.IsChecked = on; Touch("enabled"); ClientLink.Toggle(Id, on); }

        void UpdateStar()
        {
            if (starShown == starred) return;
            starShown = starred;
            starBtn.Content = Ui.Glyph(starred ? "\uE735" : "\uE734", 14, starred ? Ui.Gold : Ui.Dim);
            starBtn.ToolTip = starred ? "Remove from favourites" : "Add to favourites (the Favourites list and Home's quick toggles)";
        }

        void UpdateMore() => moreBtn.Content = Ui.Glyph(expanded ? "" : "", 12, Ui.Soft);

        void StartCapture()
        {
            if (Capturing != null && Capturing != this) Capturing.EndCapture();
            Capturing = this;
            keyBtn.Content = "PRESS A KEY";
            keyBtn.BorderBrush = Ui.B(Ui.RedHi);
        }

        public void EndCapture()
        {
            if (Capturing == this) Capturing = null;
            keyBtn.BorderBrush = Ui.B(Ui.Line2);
            keyBtn.Content = Keys.Name(m.Key).ToUpperInvariant();
        }

        /// <summary>A key pressed while capturing: Esc clears; Right Shift (brings up the launcher) and Insert (the in-game menu) are ignored.</summary>
        public void Captured(int vk)
        {
            if (vk == 0xA1 || vk == 0x2D) return;
            if (vk == 0x1B) vk = 0;
            m.Key = vk;
            Touch("key");
            ClientLink.Bind(Id, vk);
            EndCapture();
        }

        public void Update(ModuleInfo info)
        {
            m = info;
            IsEnabled = info.Available;
            Opacity = info.Available ? 1 : 0.62;
            if (!Recent("enabled")) sw.IsChecked = info.Enabled;
            if (!Recent("fav")) { starred = info.Fav; UpdateStar(); }
            if (!Recent("key") && Capturing != this) keyBtn.Content = Keys.Name(info.Key).ToUpperInvariant();
            desc.Text = !info.Available ? "Unavailable: " + info.Why : info.Paused ? "Paused: " + info.PauseWhy : info.Desc;
            desc.Foreground = Ui.B(!info.Available ? Ui.Dim : info.Paused ? Ui.Gold : Ui.Soft);
            foreach (var s in info.Settings)
                if (setters.TryGetValue(s.Id, out var set) && !Recent("s:" + s.Id)) set(s);
        }

        // ---- settings editors ----
        void BuildSettings(ModuleInfo info)
        {
            foreach (var s in info.Settings)
            {
                var row = new Grid { Margin = new Thickness(0, 6, 0, 6) };
                row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(190) });
                row.ColumnDefinitions.Add(new ColumnDefinition());
                var label = Ui.T(s.Label, 12.5, Ui.Soft);
                label.VerticalAlignment = VerticalAlignment.Center;
                if (!string.IsNullOrEmpty(s.Help)) label.ToolTip = s.Help;
                row.Children.Add(label);
                FrameworkElement editor = null;
                string key = "s:" + s.Id;
                switch (s.Kind)
                {
                    case "bool":
                    {
                        var c = Ui.Switch(s.Value is bool b && b, on => { Touch(key); ClientLink.Setting(Id, s.Id, on); });
                        c.HorizontalAlignment = HorizontalAlignment.Left;
                        setters[s.Id] = x => c.IsChecked = x.Value is bool v && v;
                        editor = c;
                        break;
                    }
                    case "float":
                    case "int":
                    {
                        bool isInt = s.Kind == "int";
                        var val = Ui.T("", 12.5, Ui.Text, Ui.Oswald);
                        val.Width = 90;
                        val.TextAlignment = TextAlignment.Right;
                        val.VerticalAlignment = VerticalAlignment.Center;
                        Func<double, string> fmt = v => isInt ? ((int)Math.Round(v)).ToString() : Format(s.Format, v);
                        var sl = Ui.Slider_(s.Min, s.Max, Json.ToNum(s.Value), isInt ? 1 : Step(s.Min, s.Max), v =>
                        {
                            Touch(key);
                            val.Text = fmt(v);
                            ClientLink.Setting(Id, s.Id, isInt ? (object)(int)Math.Round(v) : Math.Round(v, 3));
                        });
                        val.Text = fmt(Json.ToNum(s.Value));
                        var g = new Grid();
                        g.ColumnDefinitions.Add(new ColumnDefinition());
                        g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
                        g.Children.Add(sl);
                        Grid.SetColumn(val, 1);
                        g.Children.Add(val);
                        setters[s.Id] = x => { if (!sl.IsMouseCaptureWithin) { sl.Value = Json.ToNum(x.Value); val.Text = fmt(Json.ToNum(x.Value)); } };
                        editor = g;
                        break;
                    }
                    case "choice":
                    {
                        var w = Ui.Choices(s.Choices, (int)Json.ToNum(s.Value), i => { Touch(key); ClientLink.Setting(Id, s.Id, i); });
                        editor = w;
                        break;
                    }
                    case "text":
                    {
                        var box = new TextBox { Style = (Style)Ui.R("Field"), Text = s.Value as string ?? "", MaxLength = s.Max > 0 ? (int)s.Max : 256 };
                        if (!string.IsNullOrEmpty(s.Help)) box.ToolTip = s.Help;
                        // Sent when you stop typing for a moment, press Enter, or leave the box.
                        var timer = new System.Windows.Threading.DispatcherTimer { Interval = TimeSpan.FromMilliseconds(600) };
                        Action send = () => { timer.Stop(); Touch(key); ClientLink.Setting(Id, s.Id, box.Text); };
                        timer.Tick += (_, __) => send();
                        box.TextChanged += (_, __) => { Touch(key); timer.Stop(); timer.Start(); };
                        box.KeyDown += (_, e) => { if (e.Key == System.Windows.Input.Key.Enter) send(); };
                        box.LostKeyboardFocus += (_, __) => { if (timer.IsEnabled) send(); };
                        setters[s.Id] = si => { if (!box.IsKeyboardFocusWithin) box.Text = si.Value as string ?? ""; };
                        editor = box;
                        break;
                    }
                    case "color":
                    {
                        var c = ToColor(s.Value);
                        var w = Ui.Swatches(c, picked =>
                        {
                            Touch(key);
                            ClientLink.Setting(Id, s.Id, new object[] { picked.R / 255.0, picked.G / 255.0, picked.B / 255.0, picked.A / 255.0 });
                        });
                        editor = w;
                        break;
                    }
                }
                if (editor == null) continue;
                Grid.SetColumn(editor, 1);
                row.Children.Add(editor);
                settingsBox.Children.Add(row);
            }
        }

        static double Step(double min, double max) => (max - min) > 20 ? 1 : (max - min) > 5 ? 0.5 : 0.05;

        static string Format(string printf, double v)
        {
            // The client's printf formats ("%.0f blocks/s", "%.1fx"): enough of them to show the value nicely.
            if (string.IsNullOrEmpty(printf)) return v.ToString("0.0", CultureInfo.InvariantCulture);
            int i = printf.IndexOf('%');
            int f = printf.IndexOf('f', i + 1);
            if (i < 0 || f < 0) return v.ToString("0.0", CultureInfo.InvariantCulture);
            int dec = 1;
            var spec = printf.Substring(i + 1, f - i - 1);
            if (spec.StartsWith(".") && int.TryParse(spec.Substring(1), out var d)) dec = d;
            var num = v.ToString("F" + dec, CultureInfo.InvariantCulture);
            return (printf.Substring(0, i) + num + printf.Substring(f + 1)).Replace("%%", "%");
        }

        static Color ToColor(object v)
        {
            var a = Json.List(v).Select(x => Json.ToNum(x, 1)).ToList();
            if (a.Count < 4) return Colors.White;
            byte B(double x) => (byte)Math.Max(0, Math.Min(255, Math.Round(x * 255)));
            return Color.FromArgb(B(a[3]), B(a[0]), B(a[1]), B(a[2]));
        }
    }
}
