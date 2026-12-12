using System;
using System.Threading;
using System.Windows;
using Parasite.Launcher.Core;

namespace Parasite.Launcher
{
    /// <summary>
    /// Entry point. "--selftest &lt;folder&gt;" runs the off-screen self-test instead of the launcher.
    /// "--updated" means the installer started it after an update; "--update-feed &lt;url&gt;" reads updates from a test
    /// feed on this PC (http://127.0.0.1 or localhost only).
    /// </summary>
    public class App : Application
    {
        [STAThread]
        public static int Main(string[] args)
        {
            bool selftest = args.Length >= 2 && args[0] == "--selftest";
            bool gametest = args.Length >= 1 && args[0] == "--gametest";
            Mutex single = null;
            if (!selftest && !gametest)
            {
                single = new Mutex(false, "Local\\ParasiteClientLauncher", out bool fresh);
                if (!fresh) { BringOtherToFront(); return 0; }
            }

            var app = new App { ShutdownMode = ShutdownMode.OnMainWindowClose };
            app.Resources.MergedDictionaries.Add((ResourceDictionary)LoadComponent(new Uri("/ParasiteLauncher;component/Theme.xaml", UriKind.Relative)));

            if (selftest) return SelfTest.Run(app, args[1]);
            if (gametest) return GameTestCli.Run(Array.IndexOf(args, "--no-reload") < 0, Array.IndexOf(args, "--no-crash-watch") < 0);

            Paths.Init();
            Settings.Load();
            Log.Line("Launcher started" + (Paths.FromSource ? " (built from source)" : $" ({Updater.CurrentText})"));
            int feed = Array.IndexOf(args, "--update-feed");
            if (feed >= 0 && feed + 1 < args.Length) Updater.FeedOverride = args[feed + 1];
            if (Array.IndexOf(args, "--update-ignore-source") >= 0) Updater.IgnoreSource = Updater.FeedOverride != null;   // local update tests only
            if (Array.IndexOf(args, "--update-now") >= 0) Updater.AutoInstall = Updater.FeedOverride != null;              // local update tests only
            Worker.Start();
            ClientLink.Start();
            Updater.Start();
            var w = new MainWindow();
            int code = app.Run(w);
            Updater.Stop();
            Worker.Stop();
            ClientLink.Stop();
            GC.KeepAlive(single);
            return code;
        }

        static void BringOtherToFront()
        {
            foreach (var p in System.Diagnostics.Process.GetProcessesByName("ParasiteLauncher"))
            {
                if (p.Id == System.Diagnostics.Process.GetCurrentProcess().Id || p.MainWindowHandle == IntPtr.Zero) continue;
                NativeShow(p.MainWindowHandle);
            }
        }

        [System.Runtime.InteropServices.DllImport("user32")] static extern bool SetForegroundWindow(IntPtr h);
        [System.Runtime.InteropServices.DllImport("user32")] static extern bool ShowWindow(IntPtr h, int cmd);
        static void NativeShow(IntPtr h) { ShowWindow(h, 9); SetForegroundWindow(h); }
    }
}
