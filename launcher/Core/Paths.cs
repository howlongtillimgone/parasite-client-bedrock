using System;
using System.IO;

namespace Parasite.Launcher.Core
{
    /// <summary>Where things live: the launcher's folder, the client DLL next to it, and BedrockClient\data.</summary>
    public static class Paths
    {
        public static string ExeDir { get; } = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
        public static string Data { get; private set; }
        /// <summary>Running from a source checkout (bin\ under the solution): updates come from git, not the installer.</summary>
        public static bool FromSource { get; internal set; }
        public static string ClientDll => Path.Combine(ExeDir, "ParasiteClient.dll");
        public static string Logs => Path.Combine(Data, "logs");
        public static string Screenshots => Path.Combine(Data, "screenshots");
        public static string Runtime => Path.Combine(Data, "runtime");

        /// <summary>Finds the data folder (the solution root's "data", or "data" next to the exe) and creates its folders.</summary>
        public static void Init(string overrideData = null)
        {
            if (overrideData != null) Data = overrideData;
            else
            {
                var p = new DirectoryInfo(ExeDir);
                for (int i = 0; i < 5 && p != null && Data == null; ++i, p = p.Parent)
                    if (File.Exists(Path.Combine(p.FullName, "ParasiteClient.slnx"))) { Data = Path.Combine(p.FullName, "data"); FromSource = true; }
                if (Data == null) Data = Path.Combine(ExeDir, "data");
            }
            foreach (var d in new[] { Data, Logs, Screenshots, Runtime, Path.Combine(Data, "fonts") })
                Directory.CreateDirectory(d);
        }
    }
}
