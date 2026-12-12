using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace Parasite.Launcher.Core
{
    /// <summary>The launcher's own settings (data\launcher.json). Feature settings live in the client (config.json).</summary>
    public static class Settings
    {
        public static bool AutoInject;
        public static bool ReduceMotion;
        public static string LastTab = "home";
        /// <summary>Home's quick toggles before favourites existed (launcher-only). Turned into the client's favourites once.</summary>
        public static List<string> Pinned = new List<string> { "move.fly", "vision.fullbright", "vision.xray", "view.zoom", "hud.keystrokes" };
        public static bool PinsMoved;

        static string File_ => Path.Combine(Paths.Data, "launcher.json");

        public static void Load()
        {
            try
            {
                if (!File.Exists(File_)) return;
                var o = Json.Parse(File.ReadAllText(File_));
                AutoInject = Json.Bool(o, "autoInject");
                ReduceMotion = Json.Bool(o, "reduceMotion");
                LastTab = Json.Str(o, "lastTab", "home");
                var pins = Json.Arr(o, "pinned").OfType<string>().ToList();
                if (Json.Get(o, "pinned") != null) Pinned = pins;
                PinsMoved = Json.Bool(o, "pinsMoved");
            }
            catch (Exception e) { Log.Line("Settings unreadable: " + e.Message); }
        }

        public static void Save()
        {
            var o = new Dictionary<string, object>
            {
                ["autoInject"] = AutoInject,
                ["reduceMotion"] = ReduceMotion,
                ["lastTab"] = LastTab,
                ["pinned"] = Pinned.ToArray(),
                ["pinsMoved"] = PinsMoved,
            };
            try { File.WriteAllText(File_, Json.Write(o)); } catch (IOException) { }
        }

        /// <summary>
        /// Once, the first time a client with favourites is connected: if it has no favourites yet, the features pinned in
        /// older launchers become favourites, so Home's quick toggles stay the same.
        /// </summary>
        public static void MovePinsToFavourites(ClientState s)
        {
            if (PinsMoved || !s.Live || !s.HasFavourites) return;
            if (!s.Modules.Any(m => m.Fav))
                foreach (var id in Pinned) if (s.Find(id) != null) ClientLink.Favourite(id, true);
            PinsMoved = true;
            Save();
        }
    }
}
