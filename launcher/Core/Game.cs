using System;
using System.Diagnostics;
using System.IO;
using System.Linq;

namespace Parasite.Launcher.Core
{
    /// <summary>What the launcher knows about Minecraft right now.</summary>
    public sealed class GameState
    {
        public bool Installed;
        public string ExePath = "";
        public string Version = "";
        public int Pid;                 // 0 = not running
        public bool ClientLoaded;       // a ParasiteClient*.dll is inside the game
        public bool WindowReady;
        public bool GraphicsReady;      // dxgi + d3d11/d3d12 loaded
    }

    /// <summary>Finds Minecraft for Windows (GDK), its version, and whether the client is loaded.</summary>
    public static class Game
    {
        public const string TestedVersion = "1.26.71.1";
        const string ExeName = "Minecraft.Windows.exe";

        public static GameState Locate()
        {
            var g = new GameState();
            Process p = null;
            try { p = Process.GetProcessesByName("Minecraft.Windows").FirstOrDefault(); } catch { }
            if (p != null)
            {
                g.Pid = p.Id;
                try { g.ExePath = p.MainModule?.FileName ?? ""; } catch { }
                try
                {
                    bool dxgi = false, d3d = false;
                    foreach (ProcessModule m in p.Modules)
                    {
                        var n = m.ModuleName.ToLowerInvariant();
                        if (n.StartsWith("parasiteclient")) g.ClientLoaded = true;
                        if (n == "dxgi.dll") dxgi = true;
                        if (n == "d3d12.dll" || n == "d3d11.dll") d3d = true;
                    }
                    g.GraphicsReady = dxgi && d3d;
                }
                catch { }
                try { g.WindowReady = p.MainWindowHandle != IntPtr.Zero; } catch { }
            }
            if (string.IsNullOrEmpty(g.ExePath)) g.ExePath = FindInstalled();
            g.Installed = !string.IsNullOrEmpty(g.ExePath);
            if (g.Installed)
            {
                try
                {
                    var v = FileVersionInfo.GetVersionInfo(g.ExePath);
                    g.Version = $"{v.FileMajorPart}.{v.FileMinorPart}.{v.FileBuildPart}.{v.FilePrivatePart}";
                }
                catch { g.Version = "unknown"; }
            }
            return g;
        }

        static string FindInstalled()
        {
            // GDK installs go to <drive>:\XboxGames\Minecraft for Windows\Content\.
            foreach (var d in DriveInfo.GetDrives())
            {
                try
                {
                    if (d.DriveType != DriveType.Fixed) continue;
                    var p = Path.Combine(d.RootDirectory.FullName, "XboxGames", "Minecraft for Windows", "Content", ExeName);
                    if (File.Exists(p)) return p;
                }
                catch { }
            }
            return "";
        }

        public static bool Launch()
        {
            try { Process.Start(new ProcessStartInfo("minecraft:") { UseShellExecute = true }); return true; }
            catch (Exception e) { Log.Line("Could not start Minecraft: " + e.Message); return false; }
        }
    }
}
