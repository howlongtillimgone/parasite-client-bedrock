using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shell;
using System.Windows.Threading;
using Parasite.Launcher.Core;
using Parasite.Launcher.UI;
using Page = Parasite.Launcher.UI.Page;

namespace Parasite.Launcher
{
    /// <summary>The launcher window (ParasiteGames Launcher layout): a 64-px top bar with the emblem, tabs, the mode pill and the
    /// window buttons; the backdrop behind; pages refreshed four times a second from the client's state.</summary>
    public class MainWindow : Window
    {
        public static MainWindow Current;
        public const string WindowTitle = "Parasite Client";   // the client finds this window by its title and process

        readonly Backdrop backdrop = new Backdrop();
        readonly Grid pageHost = new Grid();
        readonly Dictionary<string, Page> pages = new Dictionary<string, Page>();
        readonly Dictionary<string, Button> tabs = new Dictionary<string, Button>();
        readonly ContentControl pillHost = new ContentControl { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 14, 0) };
        readonly Border frame;
        Page current;
        string pillText = "";
        readonly DispatcherTimer timer;

        public MainWindow()
        {
            Current = this;
            Title = WindowTitle;
            Width = 1220; Height = 780; MinWidth = 1020; MinHeight = 680;
            WindowStartupLocation = WindowStartupLocation.CenterScreen;
            WindowStyle = WindowStyle.None;
            ResizeMode = ResizeMode.CanResize;
            Background = Ui.B(Ui.Ink);
            Foreground = Ui.B(Ui.Text);
            FontFamily = new FontFamily("Segoe UI");
            UseLayoutRounding = true;
            SnapsToDevicePixels = true;
            TextOptions.SetTextFormattingMode(this, TextFormattingMode.Display);
            try { Icon = BitmapFrame.Create(new Uri("pack://application:,,,/Assets/app.ico")); } catch { }
            WindowChrome.SetWindowChrome(this, new WindowChrome { CaptionHeight = 64, ResizeBorderThickness = new Thickness(6), GlassFrameThickness = new Thickness(0), CornerRadius = new CornerRadius(0), UseAeroCaptionButtons = false });

            var root = new Grid { ClipToBounds = true };
            root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(64) });
            root.RowDefinitions.Add(new RowDefinition());
            Grid.SetRowSpan(backdrop, 2);
            root.Children.Add(backdrop);
            Grid.SetRow(pageHost, 1);
            root.Children.Add(pageHost);
            root.Children.Add(TopBar());
            frame = new Border { BorderBrush = Ui.B(Ui.Line), BorderThickness = new Thickness(1), Child = root };
            Content = frame;

            foreach (var p in new Page[] { new HomePage(), new FeaturesPage(), new ToolsPage(), new SettingsPage() }) pages[p.Key] = p;

            StateChanged += (_, __) => frame.Margin = WindowState == WindowState.Maximized ? new Thickness(7) : new Thickness(0);
            PreviewKeyDown += OnPreviewKeyDown;
            Loaded += (_, __) => { ApplyMotion(); Navigate(pages.ContainsKey(Settings.LastTab) ? Settings.LastTab : "home"); };
            timer = new DispatcherTimer(DispatcherPriority.Background) { Interval = TimeSpan.FromMilliseconds(250) };
            timer.Tick += (_, __) => RefreshNow();
            timer.Start();
        }

        public Page PageFor(string key) => pages.TryGetValue(key, out var p) ? p : null;

        FrameworkElement TopBar()
        {
            var bar = new Grid { Background = Ui.B("#CC0B0809") };
            bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            bar.ColumnDefinitions.Add(new ColumnDefinition());
            bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var line = new Border { Height = 1, VerticalAlignment = VerticalAlignment.Bottom, Background = Ui.B(Ui.Line) };
            Grid.SetColumnSpan(line, 5);
            bar.Children.Add(line);

            var brand = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(18, 0, 26, 0), VerticalAlignment = VerticalAlignment.Center };
            brand.Children.Add(new Image { Source = new BitmapImage(new Uri("pack://application:,,,/Assets/emblem.png")), Width = 38, Height = 38, Margin = new Thickness(0, 0, 12, 0) });
            var word = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            word.Children.Add(Ui.Heading("Parasite", 21, Ui.RedHi));
            var c = Ui.Heading("Client", 21, Ui.Text);
            c.Margin = new Thickness(7, 0, 0, 0);
            word.Children.Add(c);
            brand.Children.Add(word);
            bar.Children.Add(brand);

            var nav = new StackPanel { Orientation = Orientation.Horizontal };
            foreach (var (key, label) in new[] { ("home", "Home"), ("features", "Features"), ("tools", "Tools"), ("settings", "Settings") })
            {
                var b = Ui.Btn("NavButton", label, () => Navigate(key));
                b.Height = 64;
                WindowChrome.SetIsHitTestVisibleInChrome(b, true);
                tabs[key] = b;
                nav.Children.Add(b);
            }
            Grid.SetColumn(nav, 1);
            bar.Children.Add(nav);

            WindowChrome.SetIsHitTestVisibleInChrome(pillHost, true);
            Grid.SetColumn(pillHost, 3);
            bar.Children.Add(pillHost);

            var caps = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 10, 0), VerticalAlignment = VerticalAlignment.Center };
            Button Cap(string glyph, Action a, string tag = null)
            {
                var b = Ui.Btn("CaptionButton", Ui.Glyph(glyph, 10, Ui.Soft), a);
                b.Tag = tag;
                WindowChrome.SetIsHitTestVisibleInChrome(b, true);
                return b;
            }
            caps.Children.Add(Cap("", () => WindowState = WindowState.Minimized));
            caps.Children.Add(Cap("", () => WindowState = WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized));
            caps.Children.Add(Cap("", Close, "close"));
            Grid.SetColumn(caps, 4);
            bar.Children.Add(caps);
            return bar;
        }

        public void Navigate(string key)
        {
            if (!pages.TryGetValue(key, out var p)) return;
            FeatureCard.Capturing?.EndCapture();
            foreach (var t in tabs) t.Value.Tag = t.Key == key ? "active" : null;
            pageHost.Children.Clear();
            pageHost.Children.Add(p);
            current = p;
            backdrop.SetStrength(p.BackdropStrength);
            Settings.LastTab = key;
            Settings.Save();
            RefreshNow();
            Ui.FadeIn(p);
        }

        public void RefreshNow()
        {
            var s = ClientState.From(ClientLink.State, ClientLink.Connected);
            var g = Worker.State;
            Settings.MovePinsToFavourites(s);
            var text = s.Live ? Ui.ModeLabel(s.Mode) : g.ClientLoaded ? "CONNECTING" : "";
            if (text != pillText)
            {
                pillText = text;
                pillHost.Content = text.Length == 0 ? null : Ui.Pill(text, s.Live ? Ui.ModeColour(s.Mode) : Ui.Dim);
                if (s.Live) pillHost.ToolTip = s.Reason;
            }
            current?.Refresh(s, g);
        }

        public void ApplyMotion() => backdrop.SetMotion(Ui.Motion);

        void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            var card = FeatureCard.Capturing;
            var tools = ToolsPage.CaptureTarget;
            if (card == null && tools == null) return;
            var key = e.Key == Key.System ? e.SystemKey : e.Key;
            int vk = KeyInterop.VirtualKeyFromKey(key);
            if (vk == 0x10) vk = Keyboard.IsKeyDown(Key.RightShift) ? 0xA1 : 0xA0;
            if (vk == 0x11) vk = Keyboard.IsKeyDown(Key.RightCtrl) ? 0xA3 : 0xA2;
            if (vk > 0) { if (card != null) card.Captured(vk); else tools(vk); }
            e.Handled = true;
        }

        protected override void OnClosed(EventArgs e)
        {
            timer.Stop();
            base.OnClosed(e);
        }

        // ---- the game window ----
        [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowW(string cls, string title);
        [DllImport("user32")] static extern bool SetForegroundWindow(IntPtr h);
        [DllImport("user32")] static extern bool ShowWindow(IntPtr h, int cmd);
        [DllImport("user32")] static extern bool IsIconic(IntPtr h);

        /// <summary>Brings Minecraft to the front (for HUD editing).</summary>
        public static void FocusGame()
        {
            if (ClientLink.FakeState != null) return;   // self-test: never touch a real game
            var h = FindWindowW("Bedrock", null);
            if (h == IntPtr.Zero) return;
            if (IsIconic(h)) ShowWindow(h, 9);
            SetForegroundWindow(h);
        }
    }
}
