using System;
using System.Collections.Generic;
using System.IO;

namespace Parasite.Launcher.Core
{
    /// <summary>Launcher activity: shown on the Home page and written to data\logs\launcher.log.</summary>
    public static class Log
    {
        static readonly object Gate = new object();
        static readonly List<string> Lines = new List<string>();
        public static event Action Changed;

        public static void Line(string msg)
        {
            var now = DateTime.Now;
            var line = now.ToString("HH:mm:ss") + "  " + msg;
            lock (Gate)
            {
                Lines.Add(line);
                if (Lines.Count > 200) Lines.RemoveAt(0);
                try { File.AppendAllText(Path.Combine(Paths.Logs, "launcher.log"), now.ToString("yyyy-MM-dd ") + line + Environment.NewLine); }
                catch (IOException) { }
            }
            Changed?.Invoke();
        }

        public static List<string> Recent(int n)
        {
            lock (Gate) return Lines.GetRange(Math.Max(0, Lines.Count - n), Math.Min(n, Lines.Count));
        }
    }
}
