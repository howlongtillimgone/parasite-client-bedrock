using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using Microsoft.Win32.SafeHandles;

namespace Parasite.Launcher.Core
{
    /// <summary>
    /// Used only by --gametest: watches Minecraft as a debugger while the in-game self-test runs, so that if the game
    /// crashes the launcher saves a minidump (data\selftest\crash-*.dmp; read it with tools\re\crashstack.py). Windows'
    /// own crash report keeps no dump, and a fail-fast crash can't be caught inside the game.
    /// It changes nothing in the game: every exception goes straight back to the game's own handlers, it detaches when
    /// the test ends, and the game keeps running if the launcher is closed.
    /// </summary>
    public sealed class CrashCatcher : IDisposable
    {
        const uint ExceptionEvent = 1, CreateProcessEvent = 3, ExitProcessEvent = 5, LoadDllEvent = 6;
        const uint DbgContinue = 0x00010002, DbgNotHandled = 0x80010001;
        const uint StatusBreakpoint = 0x80000003, StatusFailFast = 0xC0000409, StatusFailFastException = 0xC0000602;

        readonly int pid;
        readonly string dir;
        readonly Thread thread;
        readonly ManualResetEventSlim attached = new ManualResetEventSlim(false);
        volatile bool stop;
        IntPtr hProcess = IntPtr.Zero;

        public string Error { get; private set; }          // couldn't attach (the test runs without it)
        public bool IsAttached { get; private set; }
        public bool GameExited { get; private set; }
        public bool Crashed { get; private set; }
        public uint CrashCode { get; private set; }
        public ulong CrashAddress { get; private set; }
        public ulong FailFastCode { get; private set; }     // the fail-fast reason (10 = Control Flow Guard: a call to a bad address)
        public string DumpPath { get; private set; }

        public CrashCatcher(int pid, string dir)
        {
            this.pid = pid;
            this.dir = dir;
            thread = new Thread(Loop) { IsBackground = true, Name = "CrashCatcher" };
            thread.Start();
            attached.Wait(5000);
        }

        public void Dispose()
        {
            stop = true;
            thread.Join(5000);
        }

        void Loop()
        {
            // The thread that attaches must be the one that waits for and answers the debug events.
            if (!DebugActiveProcess(pid)) { Error = "couldn't watch the game for crashes (error " + Marshal.GetLastWin32Error() + ")"; attached.Set(); return; }
            DebugSetProcessKillOnExit(false);
            IsAttached = true;
            attached.Set();
            var ev = Marshal.AllocHGlobal(256);
            bool initialBreak = false;
            try
            {
                while (true)
                {
                    if (stop) { DebugActiveProcessStop(pid); break; }
                    if (!WaitForDebugEvent(ev, 100)) continue;
                    uint code = (uint)Marshal.ReadInt32(ev, 0);
                    int tid = Marshal.ReadInt32(ev, 8);
                    uint answer = DbgContinue;
                    switch (code)
                    {
                        case CreateProcessEvent:
                            CloseIfSet(Marshal.ReadIntPtr(ev, 16));      // hFile
                            hProcess = Marshal.ReadIntPtr(ev, 24);       // closed by the system when we detach
                            break;
                        case LoadDllEvent:
                            CloseIfSet(Marshal.ReadIntPtr(ev, 16));
                            break;
                        case ExceptionEvent:
                        {
                            uint exc = (uint)Marshal.ReadInt32(ev, 16);
                            bool firstChance = Marshal.ReadInt32(ev, 168) != 0;
                            if (exc == StatusBreakpoint && !initialBreak) { initialBreak = true; break; }   // the attach break-in
                            answer = DbgNotHandled;                     // the game's own handlers decide, as without us
                            if (!Crashed && (exc == StatusFailFast || exc == StatusFailFastException || !firstChance))
                            {
                                Crashed = true;
                                CrashCode = exc;
                                CrashAddress = (ulong)Marshal.ReadInt64(ev, 32);
                                if (Marshal.ReadInt32(ev, 40) > 0) FailFastCode = (ulong)Marshal.ReadInt64(ev, 48);
                                WriteDump(ev, tid);
                            }
                            break;
                        }
                        case ExitProcessEvent:
                            GameExited = true;
                            break;
                    }
                    ContinueDebugEvent(pid, tid, answer);
                    if (code == ExitProcessEvent) break;
                }
            }
            catch (Exception e) { Error = "crash watcher stopped: " + e.Message; try { DebugActiveProcessStop(pid); } catch { } }
            finally { Marshal.FreeHGlobal(ev); }
        }

        static void CloseIfSet(IntPtr h) { if (h != IntPtr.Zero) CloseHandle(h); }

        void WriteDump(IntPtr ev, int tid)
        {
            IntPtr thread = IntPtr.Zero, ctxMem = IntPtr.Zero, record = IntPtr.Zero, pointers = IntPtr.Zero;
            try
            {
                Directory.CreateDirectory(dir);
                var path = Path.Combine(dir, "crash-" + DateTime.Now.ToString("yyyyMMdd-HHmmss") + ".dmp");
                // EXCEPTION_POINTERS in our own memory (ClientPointers = false): the record from the event, the thread's context.
                record = Marshal.AllocHGlobal(152);
                var rec = new byte[152];
                Marshal.Copy(ev + 16, rec, 0, 152);
                Marshal.Copy(rec, 0, record, 152);
                ctxMem = Marshal.AllocHGlobal(1232 + 16);
                var ctx = new IntPtr((ctxMem.ToInt64() + 15) & ~15L);   // CONTEXT must be 16-byte aligned
                for (int i = 0; i < 1232; i += 8) Marshal.WriteInt64(ctx, i, 0);
                Marshal.WriteInt32(ctx, 0x30, 0x10001F);                // ContextFlags = CONTEXT_ALL (x64)
                thread = OpenThread(0x0008 | 0x0040, false, tid);       // GET_CONTEXT | QUERY_INFORMATION
                bool haveCtx = thread != IntPtr.Zero && GetThreadContext(thread, ctx);
                pointers = Marshal.AllocHGlobal(16);
                Marshal.WriteIntPtr(pointers, 0, record);
                Marshal.WriteIntPtr(pointers, 8, haveCtx ? ctx : IntPtr.Zero);
                var info = new MinidumpExceptionInformation { ThreadId = (uint)tid, ExceptionPointers = pointers, ClientPointers = 0 };
                using (var fs = new FileStream(path, FileMode.Create, FileAccess.ReadWrite))
                {
                    // Stacks plus the memory they point at, thread and memory-region info, unloaded modules: enough to
                    // see who called what, without the game's whole memory.
                    const uint type = 0x40 | 0x20 | 0x1000 | 0x800;
                    var proc = hProcess != IntPtr.Zero ? hProcess : OpenProcess(0x0400 | 0x0010 | 0x0040, false, pid);
                    if (!MiniDumpWriteDump(proc, pid, fs.SafeFileHandle, type, ref info, IntPtr.Zero, IntPtr.Zero))
                        Error = "the crash dump couldn't be written (error " + Marshal.GetLastWin32Error() + ")";
                    else DumpPath = path;
                }
            }
            catch (Exception e) { Error = "the crash dump couldn't be written: " + e.Message; }
            finally
            {
                if (thread != IntPtr.Zero) CloseHandle(thread);
                if (ctxMem != IntPtr.Zero) Marshal.FreeHGlobal(ctxMem);
                if (record != IntPtr.Zero) Marshal.FreeHGlobal(record);
                if (pointers != IntPtr.Zero) Marshal.FreeHGlobal(pointers);
            }
        }

        [StructLayout(LayoutKind.Sequential, Pack = 4)]
        struct MinidumpExceptionInformation { public uint ThreadId; public IntPtr ExceptionPointers; public int ClientPointers; }

        [DllImport("kernel32", SetLastError = true)] static extern bool DebugActiveProcess(int pid);
        [DllImport("kernel32", SetLastError = true)] static extern bool DebugActiveProcessStop(int pid);
        [DllImport("kernel32")] static extern bool DebugSetProcessKillOnExit(bool kill);
        [DllImport("kernel32", SetLastError = true)] static extern bool WaitForDebugEvent(IntPtr ev, int ms);
        [DllImport("kernel32", SetLastError = true)] static extern bool ContinueDebugEvent(int pid, int tid, uint status);
        [DllImport("kernel32", SetLastError = true)] static extern IntPtr OpenThread(int access, bool inherit, int tid);
        [DllImport("kernel32", SetLastError = true)] static extern IntPtr OpenProcess(int access, bool inherit, int pid);
        [DllImport("kernel32", SetLastError = true)] static extern bool GetThreadContext(IntPtr thread, IntPtr ctx);
        [DllImport("kernel32")] static extern bool CloseHandle(IntPtr h);
        [DllImport("dbghelp", SetLastError = true)]
        static extern bool MiniDumpWriteDump(IntPtr process, int pid, SafeFileHandle file, uint type, ref MinidumpExceptionInformation exc, IntPtr user, IntPtr callback);
    }
}
