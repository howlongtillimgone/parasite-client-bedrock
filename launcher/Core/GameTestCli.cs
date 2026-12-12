using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;

namespace Parasite.Launcher.Core
{
    /// <summary>
    /// ParasiteLauncher.exe --gametest [--no-reload] [--no-crash-watch]: reloads the newest client into the running game,
    /// asks it to run its in-game self-test (data\selftest\run.flag) and waits for data\selftest\report.txt. Exit code
    /// 0 = all passed, 1 = something failed, 2 = couldn't run or the game closed. Progress goes to the console (if started
    /// from one) and data\selftest\cli.log. While the test runs, a CrashCatcher saves a crash dump if the game crashes.
    /// </summary>
    public static class GameTestCli
    {
        [DllImport("kernel32")] static extern bool AttachConsole(int pid);
        static StreamWriter logFile;

        static void Say(string s)
        {
            var line = DateTime.Now.ToString("HH:mm:ss ") + s;
            try { Console.WriteLine(line); } catch { }
            try { logFile?.WriteLine(line); logFile?.Flush(); } catch { }
        }

        public static int Run(bool reload, bool watchCrashes = true)
        {
            AttachConsole(-1);
            Paths.Init();
            var dir = Path.Combine(Paths.Data, "selftest");
            Directory.CreateDirectory(dir);
            logFile = new StreamWriter(Path.Combine(dir, "cli.log"), false);
            try { return RunInner(reload, watchCrashes, dir); }
            finally { logFile.Dispose(); }
        }

        static int RunInner(bool reload, bool watchCrashes, string dir)
        {
            var st = Game.Locate();
            if (st.Pid == 0) { Say("Minecraft isn't running - start it and join a world first."); return 2; }
            Say($"Minecraft {st.Version} is running (process {st.Pid}); client {(st.ClientLoaded ? "loaded" : "not loaded")}.");

            if (st.ClientLoaded && reload)
            {
                Say("Unloading the running client...");
                if (!Injector.SignalUnload(st.Pid)) { Say("This client build can't be unloaded - restart Minecraft."); return 2; }
                if (!WaitFor(() => !Game.Locate().ClientLoaded, 10000)) { Say("The client didn't unload in time."); return 2; }
                // If a launcher with auto-inject is open it may put the client back by itself.
                if (WaitFor(() => Game.Locate().ClientLoaded, 6000)) Say("The open launcher injected the client again.");
                st = Game.Locate();
            }
            if (!st.ClientLoaded)
            {
                var dll = Injector.PrepareDll(out var err);
                if (dll != null) err = Injector.Inject(st.Pid, dll);
                if (err != null) { Say("Injection failed: " + err); return 2; }
                Say("Client injected.");
                Log.Line("Client injected for the self-test");
            }

            foreach (var f in new[] { "done.flag", "report.txt", "progress.txt" }) try { File.Delete(Path.Combine(dir, f)); } catch { }
            // Keep the three newest crash dumps (they can be large).
            try { foreach (var old in new DirectoryInfo(dir).GetFiles("crash-*.dmp").OrderByDescending(f => f.LastWriteTimeUtc).Skip(3)) old.Delete(); } catch { }

            Process game = null;
            try { game = Process.GetProcessById(st.Pid); } catch { }
            CrashCatcher catcher = null;
            if (watchCrashes)
            {
                catcher = new CrashCatcher(st.Pid, dir);
                Say(catcher.IsAttached ? "Watching the game for crashes while the test runs (a crash dump is saved if it crashes)." : "Not watching for crashes: " + catcher.Error);
            }
            try
            {
                File.WriteAllText(Path.Combine(dir, "run.flag"), DateTime.Now.ToString("o"));
                Say("Self-test requested. Click into Minecraft and stay in your world (not paused) - it waits up to 3 minutes, then runs for about a minute.");
                var done = Path.Combine(dir, "done.flag");
                bool Closed() { try { return (catcher != null && catcher.GameExited) || (game != null && game.HasExited); } catch { return false; } }
                if (!WaitFor(() => File.Exists(done) || Closed(), 330000) || !File.Exists(done))
                {
                    try { File.Delete(Path.Combine(dir, "run.flag")); } catch { }
                    if (Closed() || catcher?.Crashed == true) return GameClosed(dir, catcher);
                    Say("No report after 5 minutes - is the game window open (not minimised)? See data\\logs\\client.log.");
                    return 2;
                }
            }
            finally { catcher?.Dispose(); }
            Thread.Sleep(500);
            var report = File.ReadAllText(Path.Combine(dir, "report.txt"));
            Say("Report (" + Path.Combine(dir, "report.txt") + "):\n" + report);
            return report.Contains(" 0 failed") ? 0 : 1;
        }

        // The game closed (or crashed) before the test finished: say where it was and what was saved.
        static int GameClosed(string dir, CrashCatcher c)
        {
            Thread.Sleep(1500);   // let the dump finish
            if (c != null && c.Crashed)
            {
                var why = c.CrashCode == 0xC0000409 ? (c.FailFastCode == 10 ? " (Control Flow Guard: the game called a bad address)" : $" (fail-fast code {c.FailFastCode})") : "";
                Say($"Minecraft crashed during the test: exception 0x{c.CrashCode:X8} at 0x{c.CrashAddress:X}{why}.");
                if (c.DumpPath != null) Say("Crash dump: " + c.DumpPath + "  (read it with: python tools\\re\\crashstack.py \"" + c.DumpPath + "\")");
                else if (c.Error != null) Say("No crash dump: " + c.Error);
            }
            else Say("Minecraft closed during the test.");
            try { Say("Last step: " + File.ReadAllText(Path.Combine(dir, "progress.txt")).Trim()); } catch { Say("Last step: unknown (no progress.txt)."); }
            var report = Path.Combine(dir, "report.txt");
            if (File.Exists(report)) Say("Results up to then (" + report + "):\n" + File.ReadAllText(report));
            Say("The closed game's client log is data\\logs\\client.log (client.prev.log once the client is loaded again).");
            return 2;
        }

        static bool WaitFor(Func<bool> cond, int ms)
        {
            var end = Environment.TickCount + ms;
            while (Environment.TickCount < end) { if (cond()) return true; Thread.Sleep(250); }
            return cond();
        }
    }
}
