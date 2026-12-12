using System;
using System.Collections.Generic;
using System.Threading;

namespace Parasite.Launcher.Core
{
    /// <summary>Background loop: watches Minecraft, launches and injects, reloads and unloads the client.</summary>
    public static class Worker
    {
        static Thread thread;
        static volatile bool stop;
        static readonly object Gate = new object();
        static GameState state = new GameState();
        static string status = "Ready";

        static volatile bool launchPending, injectNow, unloadNow, reloadPending;
        static ulong launchAt;

        public static event Action Changed;
        public static GameState Fake;   // self-test
        public static GameState State { get { lock (Gate) return Fake ?? state; } }
        public static string Status { get { lock (Gate) return status; } }
        public static bool Busy => launchPending;

        static void SetStatus(string s) { lock (Gate) status = s; Changed?.Invoke(); }

        public static void Start() { stop = false; thread = new Thread(Loop) { IsBackground = true, Name = "Worker" }; thread.Start(); }
        public static void Stop() { stop = true; thread?.Join(2000); }

        // ---- requests from the UI ----
        public static void LaunchOrInject()
        {
            var st = State;
            if (st.Pid != 0) { injectNow = true; Log.Line("Injecting into the running game"); }
            else if (Game.Launch()) { launchAt = Now; launchPending = true; Log.Line("Starting Minecraft..."); SetStatus("Starting Minecraft..."); }
        }
        public static void Reload() { reloadPending = true; unloadNow = true; }
        public static void Unload() { unloadNow = true; }

        static ulong Now => Clock.Ms;

        static void Loop()
        {
            var attempted = new HashSet<int>();   // never retry automatically for the same game process
            int readyPid = 0;
            ulong readySince = 0;
            bool lastRunning = false;
            while (!stop)
            {
                var st = Game.Locate();
                lock (Gate) state = st;
                ClientLink.SetTarget(st.Pid != 0 && st.ClientLoaded ? st.Pid : 0);
                var now = Now;
                if (st.Pid != 0 && !lastRunning) Log.Line($"Minecraft is running (process {st.Pid})");
                if (st.Pid == 0 && lastRunning) { Log.Line("Minecraft closed"); SetStatus("Ready"); }
                lastRunning = st.Pid != 0;

                if (unloadNow && st.Pid != 0 && st.ClientLoaded)
                {
                    unloadNow = false;
                    var reload = reloadPending;
                    if (Injector.SignalUnload(st.Pid))
                    {
                        Log.Line(reload ? "Reloading the client..." : "Unloading the client...");
                        SetStatus(reload ? "Reloading..." : "Unloading...");
                        for (int i = 0; i < 100 && !stop; ++i) { Thread.Sleep(100); if (!Game.Locate().ClientLoaded) break; }
                        st = Game.Locate();
                        if (st.ClientLoaded) Log.Line("The client did not unload in time");
                        else
                        {
                            Log.Line("Client unloaded");
                            SetStatus("Client unloaded");
                            if (reload) { attempted.Remove(st.Pid); injectNow = true; }
                        }
                    }
                    else Log.Line("This client build can't be unloaded from the launcher - restart Minecraft instead");
                    reloadPending = false;
                    Changed?.Invoke();
                    continue;
                }
                unloadNow = false;

                bool want = launchPending || Settings.AutoInject || injectNow;
                if (st.Pid != 0 && st.ClientLoaded)
                {
                    if (launchPending || injectNow) SetStatus("Client is running in Minecraft");
                    launchPending = false; injectNow = false;
                }
                else if (st.Pid != 0 && want)
                {
                    bool manual = injectNow; injectNow = false;
                    bool ready = st.WindowReady && st.GraphicsReady;
                    if (st.Pid != readyPid) { readyPid = st.Pid; readySince = 0; }
                    if (ready && readySince == 0) readySince = now;
                    bool settled = ready && now - readySince > 4000;
                    if ((manual && st.WindowReady) || (settled && !attempted.Contains(st.Pid)))
                    {
                        attempted.Add(st.Pid);
                        SetStatus("Injecting...");
                        var dll = Injector.PrepareDll(out var err);
                        if (dll != null) err = Injector.Inject(st.Pid, dll);
                        if (err == null) { Log.Line("Client injected - in a world, Right Shift brings this window up and Insert opens the in-game menu"); SetStatus("Client is running in Minecraft"); }
                        else { Log.Line("Injection failed: " + err); SetStatus("Injection failed - see Activity"); }
                        launchPending = false;
                    }
                    else if (!ready || !settled) SetStatus("Waiting for Minecraft to finish starting...");
                }
                else if (launchPending && st.Pid == 0 && now - launchAt > 90000)
                {
                    launchPending = false;
                    Log.Line("Minecraft did not start within 90 seconds");
                    SetStatus("Minecraft did not start");
                }
                Changed?.Invoke();
                for (int i = 0; i < 5 && !stop; ++i) Thread.Sleep(100);
            }
        }
    }

    /// <summary>Milliseconds since Windows started (64-bit, never wraps).</summary>
    public static class Clock
    {
        [System.Runtime.InteropServices.DllImport("kernel32")] static extern ulong GetTickCount64();
        public static ulong Ms => GetTickCount64();
    }
}
