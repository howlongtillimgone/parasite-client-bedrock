using System;
using System.Diagnostics;

namespace Parasite.Launcher.Core
{
    /// <summary>Web pages the launcher opens in your browser.</summary>
    public static class Links
    {
        /// <summary>The ParasiteGames Discord (a permanent invite): help and chat, and every new release is posted there.</summary>
        public const string Discord = "https://discord.gg/7FPT94V4gB";

        /// <summary>Self-test: record the link instead of opening the browser.</summary>
        internal static bool FakeOpen;
        public static string LastOpened { get; internal set; }

        /// <summary>Opens an https link in the default browser. Anything else is refused.</summary>
        public static void Open(string url)
        {
            if (!Uri.TryCreate(url, UriKind.Absolute, out var u) || u.Scheme != Uri.UriSchemeHttps) { Log.Line("Didn't open a link that isn't https: " + url); return; }
            LastOpened = url;
            if (FakeOpen) return;
            try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); }
            catch (Exception e) { Log.Line("Couldn't open your browser: " + e.Message); }
        }
    }
}
