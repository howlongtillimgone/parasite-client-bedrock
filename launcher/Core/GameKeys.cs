using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace Parasite.Launcher.Core
{
    /// <summary>The game's own key bindings, read from Minecraft's options.txt (newest user folder), for clash checks.</summary>
    public static class GameKeys
    {
        static readonly Dictionary<string, string> Friendly = new Dictionary<string, string>
        {
            ["attack"] = "attack", ["use"] = "use", ["pickItem"] = "pick block", ["drop"] = "drop item", ["swapOffhand"] = "swap offhand",
            ["inventory"] = "inventory", ["togglePerspective"] = "change camera", ["jump"] = "jump", ["sneak"] = "sneak", ["sprint"] = "sprint",
            ["left"] = "move left", ["right"] = "move right", ["back"] = "move back", ["forward"] = "move forward", ["mobEffects"] = "effects",
            ["chat"] = "chat", ["command"] = "commands", ["copyCoordinates"] = "copy coordinates", ["copyFacingCoordinates"] = "copy facing coordinates",
            ["emote"] = "emotes", ["screenshot"] = "screenshot", ["socialDrawer"] = "social", ["interactwithtoast"] = "open notification",
            ["hotbar.1"] = "hotbar 1", ["hotbar.2"] = "hotbar 2", ["hotbar.3"] = "hotbar 3", ["hotbar.4"] = "hotbar 4", ["hotbar.5"] = "hotbar 5",
            ["hotbar.6"] = "hotbar 6", ["hotbar.7"] = "hotbar 7", ["hotbar.8"] = "hotbar 8", ["hotbar.9"] = "hotbar 9",
        };

        static DateTime readAt, stampAt;
        static Dictionary<int, List<string>> cache = new Dictionary<int, List<string>>();
        static string stamp = "";

        /// <summary>
        /// Changes when options.txt changes (you rebound a control in Minecraft's settings), so lists of clashes know to
        /// look again. Checked at most every 2 seconds; a change also makes the next <see cref="ByKey"/> read the file again.
        /// </summary>
        public static string Stamp()
        {
            if ((DateTime.Now - stampAt).TotalSeconds < 2) return stamp;
            stampAt = DateTime.Now;
            string now = "";
            try { var file = OptionsFile(); if (file != null) now = file + "@" + File.GetLastWriteTimeUtc(file).Ticks; }
            catch { }
            if (now != stamp) { stamp = now; readAt = DateTime.MinValue; }
            return stamp;
        }

        public static string OptionsFile()
        {
            try
            {
                var users = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Minecraft Bedrock", "Users");
                return Directory.GetDirectories(users)
                    .Select(d => Path.Combine(d, "games", "com.mojang", "minecraftpe", "options.txt"))
                    .Where(File.Exists).OrderByDescending(File.GetLastWriteTimeUtc).FirstOrDefault();
            }
            catch { return null; }
        }

        /// <summary>Virtual key -> the game actions bound to it (keyboard keys only).</summary>
        public static Dictionary<int, List<string>> ByKey()
        {
            if ((DateTime.Now - readAt).TotalSeconds < 10) return cache;
            readAt = DateTime.Now;
            var map = new Dictionary<int, List<string>>();
            var file = OptionsFile();
            if (file != null)
                try
                {
                    foreach (var line in File.ReadAllLines(file))
                    {
                        const string prefix = "keyboard_type_0_key.";
                        if (!line.StartsWith(prefix)) continue;
                        var c = line.IndexOf(':');
                        if (c < 0) continue;
                        var action = line.Substring(prefix.Length, c - prefix.Length);
                        if (action.StartsWith("commandmacro")) continue;
                        foreach (var part in line.Substring(c + 1).Split(','))
                            if (int.TryParse(part.Trim(), out var vk) && vk > 0 && vk < 256)
                            {
                                if (!map.TryGetValue(vk, out var l)) map[vk] = l = new List<string>();
                                l.Add(Friendly.TryGetValue(action, out var f) ? f : action);
                            }
                    }
                }
                catch { }
            cache = map;
            return map;
        }

        /// <summary>The game's actions on a key, including the generic and left/right forms of Shift, Ctrl and Alt.</summary>
        public static List<string> For(int vk)
        {
            var map = ByKey();
            var res = new List<string>();
            foreach (var k in Same(vk)) if (map.TryGetValue(k, out var l)) res.AddRange(l);
            return res.Distinct().ToList();
        }

        static IEnumerable<int> Same(int vk)
        {
            yield return vk;
            if (vk == 0xA0 || vk == 0xA1) yield return 0x10;
            if (vk == 0xA2 || vk == 0xA3) yield return 0x11;
            if (vk == 0xA4 || vk == 0xA5) yield return 0x12;
            if (vk == 0x10) { yield return 0xA0; yield return 0xA1; }
            if (vk == 0x11) { yield return 0xA2; yield return 0xA3; }
        }
    }
}
