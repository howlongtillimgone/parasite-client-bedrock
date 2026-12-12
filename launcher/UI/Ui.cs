using System;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using System.Windows.Media.Animation;
using Parasite.Launcher.Core;

namespace Parasite.Launcher.UI
{
    /// <summary>The launcher's building blocks (the ParasiteGames Launcher 1.8 look), made in code so every page matches.</summary>
    public static class Ui
    {
        // Palette (ParasiteGames 1.8)
        public const string Ink = "#0B0809", Ink2 = "#110C0E", Panel = "#181214", Panel2 = "#201819", Line = "#2F2527", Line2 = "#45383A";
        public const string Text = "#F3EDE7", Soft = "#C4BAB4", Dim = "#9A8F89", Red = "#BA1C18", RedHi = "#DC2A22", Gold = "#D4A52C", Green = "#4FBF6A";
        public const string PanelSoft = "#EB181214", Blue = "#6FA8FF", Warn = "#FF8A80";
        public const double RS = 8, RM = 14, RL = 18;

        static readonly Dictionary<string, SolidColorBrush> Brushes = new Dictionary<string, SolidColorBrush>();

        public static SolidColorBrush B(string hex)
        {
            if (hex == null) hex = Red;
            if (Brushes.TryGetValue(hex, out var b)) return b;
            try { b = new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex)); }
            catch { b = new SolidColorBrush(Color.FromRgb(0xBA, 0x1C, 0x18)); }
            b.Freeze();
            return Brushes[hex] = b;
        }

        public static object R(string key) => Application.Current.FindResource(key);
        public static FontFamily Oswald => (FontFamily)R("Oswald");
        public static FontFamily Elite => (FontFamily)R("Elite");
        public static FontFamily Icons => (FontFamily)R("Icons");

        /// <summary>Motion is off with Settings > Reduce motion.</summary>
        public static bool Motion => !Settings.ReduceMotion;

        // ---- text ----
        public static TextBlock T(string text, double size = 13, string colour = Text, FontFamily font = null, bool bold = false, bool wrap = false)
        {
            var t = new TextBlock { Text = text ?? "", FontSize = size, Foreground = B(colour) };
            if (font != null) t.FontFamily = font;
            if (bold) t.FontWeight = FontWeights.Bold;
            if (wrap) t.TextWrapping = TextWrapping.Wrap; else t.TextTrimming = TextTrimming.CharacterEllipsis;
            return t;
        }
        public static TextBlock Heading(string text, double size, string colour = Text) => T(text?.ToUpperInvariant(), size, colour, Oswald, bold: true);
        public static TextBlock Eyebrow(string text, string colour = RedHi, double size = 12) => T(Spaced(text), size, colour, Oswald, bold: true);
        public static TextBlock Label(string text, string colour = Dim, double size = 11.5) => T(Spaced(text), size, colour, Oswald);
        public static TextBlock Detail(string text, string colour = Dim, double size = 12.5) => T(text, size, colour, Elite, wrap: true);
        public static string Spaced(string s) => string.Join(" ", (s ?? "").ToUpperInvariant().ToCharArray());
        public static TextBlock Glyph(string code, double size = 14, string colour = Text) =>
            new TextBlock { Text = code, FontFamily = Icons, FontSize = size, Foreground = B(colour), VerticalAlignment = VerticalAlignment.Center };

        // ---- controls ----
        public static Button Btn(string style, object content, Action click, string tip = null)
        {
            var b = new Button { Style = (Style)R(style), Content = content is string s ? (object)s.ToUpperInvariant() : content };
            if (tip != null) b.ToolTip = tip;
            if (click != null) b.Click += (_, __) => click();
            return b;
        }

        public static Border Panel_(UIElement child, double radius = RM, double pad = 18, string bg = PanelSoft)
        {
            return new Border
            {
                Background = B(bg), BorderBrush = B(Line), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(radius),
                Padding = new Thickness(pad), Child = child,
            };
        }

        public static CheckBox Switch(bool on, Action<bool> changed, string label = null)
        {
            var c = new CheckBox { Style = (Style)R("Switch"), IsChecked = on };
            if (label != null) c.Content = T(label, 13, Soft);
            c.Click += (_, __) => changed?.Invoke(c.IsChecked == true);
            return c;
        }

        public static Slider Slider_(double min, double max, double value, double step, Action<double> changed)
        {
            var s = new Slider { Style = (Style)R("RedSlider"), Minimum = min, Maximum = max, Value = value, MinWidth = 180 };
            if (step > 0) { s.SmallChange = step; s.LargeChange = step; s.TickFrequency = step; s.IsSnapToTickEnabled = true; }
            s.ValueChanged += (_, e) => changed?.Invoke(e.NewValue);
            return s;
        }

        /// <summary>A row of choice buttons (for settings with a few options).</summary>
        public static WrapPanel Choices(IList<string> options, int selected, Action<int> picked)
        {
            var w = new WrapPanel();
            for (int i = 0; i < options.Count; ++i)
            {
                int k = i;
                var b = Btn("SmallButton", options[i], null);
                b.Margin = new Thickness(0, 0, 6, 6);
                b.Tag = i == selected ? "on" : null;
                Mark(b, i == selected);
                b.Click += (_, __) =>
                {
                    foreach (var child in w.Children) if (child is Button o) Mark(o, false);
                    Mark(b, true);
                    picked?.Invoke(k);
                };
                w.Children.Add(b);
            }
            return w;
        }

        /// <summary>Shows a different option as chosen in a Choices row (from the game's state; nothing is sent).</summary>
        public static void Select(WrapPanel choices, int selected)
        {
            int i = 0;
            foreach (var child in choices.Children) if (child is Button o) Mark(o, i++ == selected);
        }

        static void Mark(Button b, bool on)
        {
            b.BorderBrush = on ? B(RedHi) : B(Line2);
            b.Background = on ? B("#40BA1C18") : B("#B3181214");
        }

        /// <summary>Colour swatches (keeps the alpha of the current colour).</summary>
        public static WrapPanel Swatches(Color current, Action<Color> picked)
        {
            string[] presets = { "#FFFFFF", "#DC2A22", "#D4A52C", "#4FBF6A", "#46D3E6", "#6FA8FF", "#B06CFF", "#FF7AD9", "#FF9A3C", "#9A8F89" };
            var w = new WrapPanel();
            Border chosen = null;
            foreach (var hex in presets)
            {
                var c = (Color)ColorConverter.ConvertFromString(hex);
                var dot = new Border { Width = 22, Height = 22, CornerRadius = new CornerRadius(11), Background = new SolidColorBrush(c), Margin = new Thickness(0, 0, 6, 4),
                                       BorderThickness = new Thickness(2), BorderBrush = B(Line2), Cursor = System.Windows.Input.Cursors.Hand };
                if (Math.Abs(c.R - current.R) < 8 && Math.Abs(c.G - current.G) < 8 && Math.Abs(c.B - current.B) < 8) { dot.BorderBrush = B(Text); chosen = dot; }
                dot.MouseLeftButtonUp += (_, __) =>
                {
                    if (chosen != null) chosen.BorderBrush = B(Line2);
                    dot.BorderBrush = B(Text); chosen = dot;
                    picked?.Invoke(Color.FromArgb(current.A, c.R, c.G, c.B));
                };
                w.Children.Add(dot);
            }
            return w;
        }

        // ---- motion ----
        public static void FadeIn(UIElement e, double ms = 220, double fromY = 8)
        {
            if (!Motion) { e.Opacity = 1; return; }
            e.Opacity = 0;
            var tt = new TranslateTransform(0, fromY);
            e.RenderTransform = tt;
            var ease = new CubicEase { EasingMode = EasingMode.EaseOut };
            e.BeginAnimation(UIElement.OpacityProperty, new DoubleAnimation(0, 1, TimeSpan.FromMilliseconds(ms)) { EasingFunction = ease });
            tt.BeginAnimation(TranslateTransform.YProperty, new DoubleAnimation(fromY, 0, TimeSpan.FromMilliseconds(ms)) { EasingFunction = ease });
        }

        /// <summary>Hover glow on a card's border.</summary>
        public static void Hover(Border b, string normal = Line, string hot = "#6A2A28")
        {
            b.MouseEnter += (_, __) => b.BorderBrush = B(hot);
            b.MouseLeave += (_, __) => b.BorderBrush = B(normal);
        }

        public static string ModeColour(string mode) => mode == "SINGLE-PLAYER" ? Green : mode == "HOSTED" ? Gold : Blue;
        public static string ModeLabel(string mode) => mode == "SINGLE-PLAYER" ? "SINGLE-PLAYER" : mode == "HOSTED" ? "HOSTED · SELF-ONLY" : "SERVER · SAFE ONLY";

        /// <summary>A rounded pill with a coloured dot, like the in-game mode badge.</summary>
        public static Border Pill(string text, string colour, double size = 12)
        {
            var c = (Color)ColorConverter.ConvertFromString(colour);
            var sp = new StackPanel { Orientation = Orientation.Horizontal };
            sp.Children.Add(new Border { Width = 8, Height = 8, CornerRadius = new CornerRadius(4), Background = new SolidColorBrush(c), Margin = new Thickness(0, 0, 8, 0), VerticalAlignment = VerticalAlignment.Center });
            sp.Children.Add(T(text, size, colour, Oswald, bold: true));
            return new Border
            {
                Background = new SolidColorBrush(Color.FromArgb(0x2E, c.R, c.G, c.B)), BorderBrush = new SolidColorBrush(Color.FromArgb(0xA6, c.R, c.G, c.B)),
                BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(999), Padding = new Thickness(12, 4, 14, 4), Child = sp,
                VerticalAlignment = VerticalAlignment.Center,
            };
        }

        public static Border Tag(string text, string colour) => new Border
        {
            BorderBrush = B(colour), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(999), Padding = new Thickness(8, 1, 8, 1),
            Margin = new Thickness(10, 0, 0, 0), VerticalAlignment = VerticalAlignment.Center, Child = T(Spaced(text), 9.5, colour, Oswald),
        };
    }
}
