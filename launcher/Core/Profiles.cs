using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace Parasite.Launcher.Core
{
    /// <summary>
    /// Named sets of which features are on, their settings, keys and HUD positions (data\profiles\*.json).
    /// Applying sends the same commands as the Features page, so the game still decides: overpowered features in a
    /// profile only switch on where they're allowed.
    /// </summary>
    public static class Profiles
    {
        static string Dir { get { var d = Path.Combine(Paths.Data, "profiles"); Directory.CreateDirectory(d); return d; } }

        static string SafeName(string name) => new string(name.Where(c => char.IsLetterOrDigit(c) || c == ' ' || c == '-' || c == '_').ToArray()).Trim();

        public static List<string> List()
        {
            try { return Directory.GetFiles(Dir, "*.json").Select(Path.GetFileNameWithoutExtension).OrderBy(n => n).ToList(); }
            catch { return new List<string>(); }
        }

        public static bool Save(string name, ClientState s)
        {
            name = SafeName(name);
            if (name.Length == 0 || !s.Live) return false;
            var mods = new Dictionary<string, object>();
            foreach (var m in s.Modules)
            {
                var settings = new Dictionary<string, object>();
                foreach (var st in m.Settings) settings[st.Id] = st.Value;
                var e = new Dictionary<string, object> { ["enabled"] = m.Enabled, ["key"] = m.Key, ["settings"] = settings };
                if (m.Hud != null) e["hud"] = new object[] { m.Hud[0], m.Hud[1] };
                mods[m.Id] = e;
            }
            var root = new Dictionary<string, object> { ["name"] = name, ["saved"] = DateTime.Now.ToString("yyyy-MM-dd HH:mm"), ["modules"] = mods };
            File.WriteAllText(Path.Combine(Dir, name + ".json"), Json.Write(root));
            Log.Line("Profile saved: " + name);
            return true;
        }

        public static void Delete(string name)
        {
            try { File.Delete(Path.Combine(Dir, SafeName(name) + ".json")); Log.Line("Profile deleted: " + name); } catch { }
        }

        /// <summary>Sends what differs from the current state. Returns how many changes were sent.</summary>
        public static int Apply(string name, ClientState s)
        {
            if (!s.Live) return 0;
            object root;
            try { root = Json.Parse(File.ReadAllText(Path.Combine(Dir, SafeName(name) + ".json"))); } catch { return 0; }
            int n = 0;
            var mods = Json.Get(root, "modules") as Dictionary<string, object>;
            if (mods == null) return 0;
            foreach (var kv in mods)
            {
                var m = s.Find(kv.Key);
                if (m == null) continue;
                var p = kv.Value;
                foreach (var st in m.Settings)
                {
                    var want = Json.Get(Json.Get(p, "settings"), st.Id);
                    if (want != null && Json.Write(want) != Json.Write(st.Value)) { ClientLink.Setting(m.Id, st.Id, want); ++n; }
                }
                var key = (int)Json.Num(p, "key", m.Key);
                if (key != m.Key) { ClientLink.Bind(m.Id, key); ++n; }
                var hud = Json.Arr(p, "hud").Select(x => Json.ToNum(x)).ToArray();
                if (hud.Length == 2 && (m.Hud == null || Math.Abs(m.Hud[0] - hud[0]) > 0.002 || Math.Abs(m.Hud[1] - hud[1]) > 0.002))
                { ClientLink.Send(new Dictionary<string, object> { ["cmd"] = "hud.set", ["id"] = m.Id, ["x"] = hud[0], ["y"] = hud[1] }); ++n; }
                var on = Json.Bool(p, "enabled");
                if (!m.AlwaysOn && on != m.Enabled && (!on || m.Permitted || m.Restricted)) { ClientLink.Toggle(m.Id, on); ++n; }
            }
            Log.Line($"Profile applied: {name} ({n} change(s))");
            return n;
        }
    }
}
