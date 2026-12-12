using System;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace Parasite.Launcher.Core
{
    /// <summary>Loads the client DLL into the game with LoadLibraryW on a remote thread, and asks it to unload.</summary>
    public static class Injector
    {
        const uint PROCESS_ALL_NEEDED = 0x0002 | 0x0008 | 0x0010 | 0x0020 | 0x0400;   // create thread, vm op/read/write, query info
        const uint MEM_COMMIT_RESERVE = 0x3000, MEM_RELEASE = 0x8000, PAGE_READWRITE = 0x04, EVENT_MODIFY_STATE = 0x0002;

        [DllImport("kernel32", SetLastError = true)] static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
        [DllImport("kernel32", SetLastError = true)] static extern IntPtr VirtualAllocEx(IntPtr p, IntPtr addr, UIntPtr size, uint type, uint protect);
        [DllImport("kernel32", SetLastError = true)] static extern bool VirtualFreeEx(IntPtr p, IntPtr addr, UIntPtr size, uint type);
        [DllImport("kernel32", SetLastError = true)] static extern bool WriteProcessMemory(IntPtr p, IntPtr addr, byte[] buf, UIntPtr size, out UIntPtr written);
        [DllImport("kernel32", SetLastError = true)] static extern IntPtr CreateRemoteThread(IntPtr p, IntPtr attr, UIntPtr stack, IntPtr start, IntPtr param, uint flags, out uint tid);
        [DllImport("kernel32", SetLastError = true)] static extern uint WaitForSingleObject(IntPtr h, uint ms);
        [DllImport("kernel32", SetLastError = true)] static extern bool GetExitCodeThread(IntPtr h, out uint code);
        [DllImport("kernel32", SetLastError = true)] static extern bool CloseHandle(IntPtr h);
        [DllImport("kernel32", CharSet = CharSet.Ansi, SetLastError = true)] static extern IntPtr GetProcAddress(IntPtr mod, string name);
        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr GetModuleHandleW(string name);
        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr OpenEventW(uint access, bool inherit, string name);
        [DllImport("kernel32", SetLastError = true)] static extern bool SetEvent(IntPtr h);

        static string Err(string what) => what + " (" + new Win32Exception(Marshal.GetLastWin32Error()).Message + ")";

        /// <summary>Copies the DLL to data\runtime (so rebuilds never hit a locked file) and returns the copy's path, or null.</summary>
        public static string PrepareDll(out string error)
        {
            error = null;
            if (!File.Exists(Paths.ClientDll)) { error = "ParasiteClient.dll is missing next to the launcher - build the solution first"; return null; }
            foreach (var old in Directory.GetFiles(Paths.Runtime, "*.dll"))
                try { File.Delete(old); } catch { }   // fails quietly while a game still has it loaded
            var dst = Path.Combine(Paths.Runtime, "ParasiteClient-" + DateTime.Now.ToString("yyyyMMdd-HHmmss") + ".dll");
            try { File.Copy(Paths.ClientDll, dst, true); }
            catch (Exception e) { error = "could not copy the DLL: " + e.Message; return null; }
            // The client's in-game fonts (Oswald), so its HUD matches the launcher.
            try
            {
                var fontDst = Path.Combine(Paths.Data, "fonts", "Oswald-Bold.ttf");
                if (!File.Exists(fontDst))
                {
                    var res = System.Windows.Application.GetResourceStream(new Uri("pack://application:,,,/Fonts/Oswald-Bold.ttf"));
                    if (res != null) using (var f = File.Create(fontDst)) res.Stream.CopyTo(f);
                }
            }
            catch { }
            return dst;
        }

        /// <summary>Returns an error text, or null on success.</summary>
        public static string Inject(int pid, string dllPath)
        {
            var p = OpenProcess(PROCESS_ALL_NEEDED, false, pid);
            if (p == IntPtr.Zero) return Err("could not open the game process");
            try
            {
                var bytes = Encoding.Unicode.GetBytes(dllPath + "\0");
                var mem = VirtualAllocEx(p, IntPtr.Zero, (UIntPtr)bytes.Length, MEM_COMMIT_RESERVE, PAGE_READWRITE);
                if (mem == IntPtr.Zero) return Err("could not allocate memory in the game");
                try
                {
                    if (!WriteProcessMemory(p, mem, bytes, (UIntPtr)bytes.Length, out _)) return Err("could not write the DLL path");
                    var loadLibrary = GetProcAddress(GetModuleHandleW("kernel32.dll"), "LoadLibraryW");
                    var t = CreateRemoteThread(p, IntPtr.Zero, UIntPtr.Zero, loadLibrary, mem, 0, out _);
                    if (t == IntPtr.Zero) return Err("could not start the loader thread");
                    try
                    {
                        if (WaitForSingleObject(t, 20000) != 0) return "the game did not finish loading the DLL in time";
                        GetExitCodeThread(t, out var code);
                        return code == 0 ? "the game refused the DLL (already injected, or blocked by antivirus)" : null;
                    }
                    finally { CloseHandle(t); }
                }
                finally { VirtualFreeEx(p, mem, UIntPtr.Zero, MEM_RELEASE); }
            }
            finally { CloseHandle(p); }
        }

        /// <summary>Asks the client inside the game to remove itself (it listens on a named event).</summary>
        public static bool SignalUnload(int pid)
        {
            var e = OpenEventW(EVENT_MODIFY_STATE, false, "Local\\ParasiteClientUnload_" + pid);
            if (e == IntPtr.Zero) return false;
            SetEvent(e);
            CloseHandle(e);
            return true;
        }
    }
}
