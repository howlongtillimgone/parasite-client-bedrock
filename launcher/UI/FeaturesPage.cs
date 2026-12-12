using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using Parasite.Launcher.Core;

namespace Parasite.Launcher.UI
{
    /// <summary>
    /// Every feature, grouped, with category chips (Favourites first: the starred ones) and a search box. The overpowered groups only exist when the game says
    /// this is your own world: on a server they are not drawn at all (the client refuses them anyway); with friends in your
    /// world the solo-only ones are hidden. Server-rules features are always listed, paused where a server bans them.
    /// </summary>
    public class FeaturesPage : Page
    {
        public override string Key => "features";
        public override double BackdropStrength => 0.4;

        static readonly string[] Safe = { "HUD", "Visuals", "Input", "Chat", "Extras" };
        static readonly string[] Op = { "Movement", "Vision", "World", "Combat" };
        public const string FavChip = "Favourites";
        const string AllChip = "All", WorldsChip = "Your worlds";

        readonly TextBox search;
        readonly Border banner;
        readonly TextBlock bannerText;
        readonly StackPanel list = new StackPanel();
        readonly ScrollViewer scroll;
        readonly Dictionary<string, FeatureCard> cards = new Dictionary<string, FeatureCard>();
        string shape = "", query = "", chip = AllChip, chipShape = "";
        double colWidth = 420;
        readonly WrapPanel chips = new WrapPanel { Margin = new Thickness(0, 0, 14, 12) };
        readonly Dictionary<string, Button> chipButtons = new Dictionary<string, Button>();

        // self-test access
        public IEnumerable<string> CardIds => cards.Keys.ToList();
        public void SelectChip(string c) { chip = c; shape = ""; UpdateChips(); }
        public FeatureCard Card(string id) => cards.TryGetValue(id, out var c) ? c : null;
        public void Search(string text) => search.Text = text;
        public IReadOnlyList<string> ChipNames => chipNames;
        List<string> chipNames = new List<string>();

        public FeaturesPage()
        {
            RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            RowDefinitions.Add(new RowDefinition());
            Margin = new Thickness(40, 26, 26, 0);

            var head = new Grid { Margin = new Thickness(0, 0, 14, 16) };
            head.ColumnDefinitions.Add(new ColumnDefinition());
            head.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(300) });
            var titles = new StackPanel();
            titles.Children.Add(Ui.Eyebrow("Parasite Client"));
            titles.Children.Add(Ui.Heading("Features", 34));
            head.Children.Add(titles);
            search = new TextBox { Style = (Style)Ui.R("Field"), VerticalAlignment = VerticalAlignment.Bottom, ToolTip = "Search features" };
            var hint = Ui.T("Search features…", 13, Ui.Dim);
            hint.IsHitTestVisible = false;
            hint.Margin = new Thickness(12, 0, 0, 0);
            hint.VerticalAlignment = VerticalAlignment.Center;
            var sg = new Grid { VerticalAlignment = VerticalAlignment.Bottom };
            sg.Children.Add(search);
            sg.Children.Add(hint);
            search.TextChanged += (_, __) => { hint.Visibility = search.Text.Length == 0 ? Visibility.Visible : Visibility.Collapsed; query = search.Text.Trim(); shape = ""; };
            Grid.SetColumn(sg, 1);
            head.Children.Add(sg);
            Children.Add(head);

            bannerText = Ui.T("", 13, Ui.Text, wrap: true);
            banner = new Border { CornerRadius = new CornerRadius(Ui.RS), Padding = new Thickness(14, 10, 14, 10), Margin = new Thickness(0, 0, 14, 14), Child = bannerText, Visibility = Visibility.Collapsed };
            Grid.SetRow(chips, 1);
            Children.Add(chips);
            Grid.SetRow(banner, 2);
            Children.Add(banner);

            scroll = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Content = list, Padding = new Thickness(0, 0, 0, 30) };
            Grid.SetRow(scroll, 3);
            Children.Add(scroll);
            SizeChanged += (_, __) => Layout_();
        }

        void Layout_()
        {
            var w = Math.Max(400, scroll.ActualWidth - 16);
            colWidth = w > 900 ? Math.Floor(w / 2) - 14 : w - 14;
            foreach (var c in cards.Values) c.Width = colWidth;
        }

        void ShowBanner(string text, string colour)
        {
            if (text == null) { banner.Visibility = Visibility.Collapsed; return; }
            var c = (System.Windows.Media.Color)System.Windows.Media.ColorConverter.ConvertFromString(colour);
            banner.Background = new System.Windows.Media.SolidColorBrush(System.Windows.Media.Color.FromArgb(0x24, c.R, c.G, c.B));
            banner.BorderBrush = new System.Windows.Media.SolidColorBrush(System.Windows.Media.Color.FromArgb(0x80, c.R, c.G, c.B));
            banner.BorderThickness = new Thickness(1);
            bannerText.Text = text;
            banner.Visibility = Visibility.Visible;
        }

        bool Matches(ModuleInfo m) =>
            query.Length == 0 || m.Name.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0 || m.Desc.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0;

        static bool Listed(ModuleInfo m) => m.Permitted || m.Restricted;

        /// <summary>The Favourites chip shows only starred features; every other chip ignores the star.</summary>
        bool Kept(ModuleInfo m) => chip != FavChip || m.Fav;

        // Chips: Favourites, All, each safe category that has features, and "Your worlds" while overpowered features are allowed.
        void BuildChips(ClientState s)
        {
            var names = new List<string> { FavChip, AllChip };
            names.AddRange(Safe.Where(c => s.Modules.Any(m => m.Cat == c && Listed(m))));
            if (s.OpAllowed && s.Modules.Any(m => m.Op && m.Permitted)) names.Add(WorldsChip);
            int Count(string n) => n == FavChip ? s.Modules.Count(m => m.Fav && Listed(m) && (!m.Op || s.OpAllowed))
                : n == AllChip ? s.Modules.Count(m => Listed(m) && (!m.Op || s.OpAllowed)) : n == WorldsChip ? s.Modules.Count(m => m.Op && m.Permitted) : s.Modules.Count(m => m.Cat == n && Listed(m));
            var cs = string.Join("|", names.Select(n => n + Count(n)));
            if (cs == chipShape) return;
            chipShape = cs;
            chipNames = names;
            chips.Children.Clear();
            chipButtons.Clear();
            foreach (var n in names)
            {
                var count = Count(n);
                var label = n;
                object content = label + "  " + count;
                if (n == FavChip)
                {
                    var star = new StackPanel { Orientation = Orientation.Horizontal };
                    var g = Ui.Glyph("\uE735", 11, Ui.Gold);
                    g.Margin = new Thickness(0, 0, 7, 0);
                    star.Children.Add(g);
                    star.Children.Add(new TextBlock { Text = (label + "  " + count).ToUpperInvariant(), VerticalAlignment = VerticalAlignment.Center });
                    content = star;
                }
                var b = Ui.Btn("SmallButton", content, () => { chip = label; shape = ""; UpdateChips(); }, n == FavChip ? "Features you starred" : null);
                b.Margin = new Thickness(0, 0, 8, 6);
                chipButtons[n] = b;
                chips.Children.Add(b);
            }
            if (!names.Contains(chip)) chip = AllChip;
            UpdateChips();
        }

        void UpdateChips()
        {
            foreach (var kv in chipButtons)
            {
                var on = kv.Key == chip;
                kv.Value.Background = Ui.B(on ? Ui.Red : "#B3181214");
                kv.Value.BorderBrush = Ui.B(on ? Ui.RedHi : Ui.Line2);
                kv.Value.Foreground = Ui.B(on ? Ui.Text : Ui.Soft);
            }
        }

        public override void Refresh(ClientState s, GameState g)
        {
            if (!s.Live) ShowBanner("Start Minecraft and inject the client from Home - then every feature appears here.", Ui.RedHi);
            else if (s.Mode == "SERVER") ShowBanner("Server mode: only the safe features are shown. Overpowered features only exist in your own worlds."
                + (s.Modules.Any(m => m.Paused) ? " Some server-rules features are paused here." : ""), Ui.Blue);
            else if (s.Mode == "HOSTED") ShowBanner("Friends are in your world: solo-only features (reach, kill aura, player ESP) are hidden until you're alone.", Ui.Gold);
            else ShowBanner(null, null);
            if (s.Live) BuildChips(s); else { chips.Children.Clear(); chipButtons.Clear(); chipShape = ""; chipNames = new List<string>(); }

            var newShape = s.Shape() + "|" + query + "|" + chip;
            if (chip == FavChip) newShape += "|" + string.Join(",", s.Modules.Where(m => m.Fav).Select(m => m.Id));   // unstarring removes the card
            if (newShape != shape) { shape = newShape; Rebuild(s); }
            else foreach (var m in s.Modules) if (cards.TryGetValue(m.Id, out var c)) c.Update(m);
        }

        void Rebuild(ClientState s)
        {
            var scrollPos = scroll.VerticalOffset;
            list.Children.Clear();
            cards.Clear();
            if (!s.Live) return;
            void Section(string cat)
            {
                var mods = s.Modules.Where(m => m.Cat == cat && (Op.Contains(cat) ? m.Permitted : Listed(m)) && Matches(m) && Kept(m)).ToList();
                if (mods.Count == 0) return;
                var eyebrow = Ui.Eyebrow(cat);
                eyebrow.Margin = new Thickness(2, 10, 0, 10);
                list.Children.Add(eyebrow);
                var wrap = new WrapPanel();
                foreach (var m in mods)
                {
                    var c = new FeatureCard(m) { Width = colWidth };
                    cards[m.Id] = c;
                    wrap.Children.Add(c);
                }
                list.Children.Add(wrap);
            }
            foreach (var cat in Safe) if (chip == AllChip || chip == FavChip || chip == cat) Section(cat);
            if ((chip == AllChip || chip == FavChip || chip == WorldsChip) && s.OpAllowed && s.Modules.Any(m => m.Op && m.Permitted && Matches(m) && Kept(m)))
            {
                var h = new StackPanel { Margin = new Thickness(0, 18, 0, 4) };
                h.Children.Add(Ui.Heading("Your worlds", 22, Ui.Text));
                h.Children.Add(Ui.Detail("Overpowered features. They only run in worlds on your PC - the game checks this every time they act."));
                list.Children.Add(h);
                foreach (var cat in Op) Section(cat);
            }
            if (cards.Count == 0)
                list.Children.Add(Ui.Detail(chip == FavChip && query.Length == 0 ? "No favourites to show here yet. Click the star on any feature to add it."
                    : "Nothing matches \"" + query + "\"."));
            Layout_();
            scroll.ScrollToVerticalOffset(scrollPos);
        }
    }
}
