using System.Collections.Generic;
using System.Linq;

namespace Parasite.Launcher.Core
{
    public sealed class SettingInfo
    {
        public string Id, Label, Help, Kind, Format;
        public object Value;
        public double Min, Max;
        public List<string> Choices = new List<string>();
    }

    public sealed class ModuleInfo
    {
        public string Id, Name, Desc, Cat, Why, PauseWhy, BannedBy;
        public bool Op, Solo, Restricted, Paused, Enabled, Permitted, Available, AlwaysOn, Action, Hold;
        public bool Fav;       // starred: listed under Favourites and on Home's quick toggles
        public int Key;
        public List<SettingInfo> Settings = new List<SettingInfo>();
        public double[] Hud;   // x, y, w, h as fractions of the screen, when the item is showing
    }

    public sealed class WaypointInfo { public string Name; public double X, Y, Z; public double R = 0.86, G = 0.17, B = 0.13; }

    public sealed class Row { public string Name, Value, Detail; }

    /// <summary>One server rule: borderline features banned on a server (match = address or part of its name).</summary>
    public sealed class RuleInfo { public string Match, Name; public List<string> Features = new List<string>(); }

    /// <summary>The client's state as sent over the pipe (see client\src\ipc\IpcServer.cpp buildState), typed.</summary>
    public sealed class ClientState
    {
        public bool Live;
        public string Mode = "", Reason = "", ClientVersion = "", GameVersion = "", DataDir = "";
        public bool HudEdit;
        public double HudBg = 0.42, Scale = 1, HudRounding = 6;
        public bool HudShadow = true;
        public double[] HudBgColour = { 0.043, 0.031, 0.035 };
        public int HudPreset;                                       // 0 = ParasiteGames, 1 = Minimal, 2 = Classic
        public bool HudBlur = true, HudAnim = true, HudAccentEdge = true;
        public int HudNumbers;                                      // 0 = big numbers (small label above a large value), 1 = inline
        public bool HudGlow = true, Splash = true;
        public double SoundVolume = 0.6;                            // the client's sound effects, 0 = off
        public bool HasFavourites;                                  // the client sends "fav" (older builds don't)
        public List<ModuleInfo> Modules = new List<ModuleInfo>();
        public List<Row> Gate = new List<Row>(), Data = new List<Row>();
        public List<string> Log = new List<string>();
        public string Server = "";
        public List<RuleInfo> Rules = new List<RuleInfo>();
        public string WaypointKey = "";
        public List<WaypointInfo> Waypoints = new List<WaypointInfo>();
        public double ScreenW = 1920, ScreenH = 1080;

        public bool OpAllowed => Mode == "SINGLE-PLAYER" || Mode == "HOSTED";
        public ModuleInfo Find(string id) => Modules.FirstOrDefault(m => m.Id == id);

        public static ClientState From(object o, bool connected)
        {
            var s = new ClientState { Live = connected && o != null };
            if (!s.Live) return s;
            s.Mode = Json.Str(o, "mode");
            s.Reason = Json.Str(o, "modeReason");
            s.ClientVersion = Json.Str(o, "client");
            s.GameVersion = Json.Str(o, "game");
            s.DataDir = Json.Str(o, "dataDir");
            s.HudEdit = Json.Bool(o, "hudEdit");
            var th = Json.Get(o, "theme");
            s.HudBg = Json.Num(th, "hudBg", 0.42);
            s.Scale = Json.Num(th, "scale", 1);
            s.HudRounding = Json.Num(th, "hudRounding", 6);
            s.HudShadow = !(Json.Get(th, "hudShadow") is bool hs) || hs;
            var bgc = Json.Arr(th, "hudBgColour").Select(x => Json.ToNum(x)).ToArray();
            if (bgc.Length == 3) s.HudBgColour = bgc;
            // HUD style (missing in older client builds: the defaults below)
            s.HudPreset = System.Math.Max(0, System.Math.Min(2, (int)Json.Num(th, "hudPreset", 0)));
            s.HudBlur = !(Json.Get(th, "hudBlur") is bool hb) || hb;
            s.HudAnim = !(Json.Get(th, "hudAnim") is bool ha) || ha;
            s.HudAccentEdge = !(Json.Get(th, "hudAccentEdge") is bool he) || he;
            s.HudNumbers = System.Math.Max(0, System.Math.Min(1, (int)Json.Num(th, "hudNumbers", 0)));
            s.HudGlow = !(Json.Get(th, "hudGlow") is bool hg) || hg;
            s.SoundVolume = System.Math.Max(0, System.Math.Min(1, Json.Num(th, "soundVolume", 0.6)));
            s.Splash = !(Json.Get(th, "splash") is bool sp) || sp;
            foreach (var m in Json.Arr(o, "modules"))
            {
                var mi = new ModuleInfo
                {
                    Id = Json.Str(m, "id"), Name = Json.Str(m, "name"), Desc = Json.Str(m, "desc"), Cat = CategoryName(Json.Str(m, "cat")), Why = Json.Str(m, "why"),
                    PauseWhy = Json.Str(m, "pauseWhy"), BannedBy = Json.Str(m, "bannedBy"),
                    Op = Json.Bool(m, "op"), Solo = Json.Bool(m, "solo"), Restricted = Json.Bool(m, "restricted"), Paused = Json.Bool(m, "paused"), Enabled = Json.Bool(m, "enabled"), Permitted = Json.Bool(m, "permitted"),
                    Available = Json.Bool(m, "available"), AlwaysOn = Json.Bool(m, "alwaysOn"), Action = Json.Bool(m, "action"), Hold = Json.Bool(m, "hold"),
                    Key = (int)Json.Num(m, "key"), Fav = Json.Bool(m, "fav"),
                };
                if (Json.Get(m, "fav") is bool) s.HasFavourites = true;
                foreach (var st in Json.Arr(m, "settings"))
                {
                    var si = new SettingInfo
                    {
                        Id = Json.Str(st, "id"), Label = Json.Str(st, "label"), Help = Json.Str(st, "help"), Kind = Json.Str(st, "kind"),
                        Format = Json.Str(st, "format"), Value = Json.Get(st, "value"), Min = Json.Num(st, "min"), Max = Json.Num(st, "max", 1),
                    };
                    si.Choices = Json.Arr(st, "choices").Select(x => x as string ?? "").ToList();
                    mi.Settings.Add(si);
                }
                var hud = Json.Arr(m, "hud").Select(x => Json.ToNum(x)).ToArray();
                if (hud.Length == 4) mi.Hud = hud;
                s.Modules.Add(mi);
            }
            foreach (var r in Json.Arr(o, "gate")) s.Gate.Add(new Row { Name = Json.Str(r, "name"), Value = Json.Str(r, "value"), Detail = Json.Str(r, "detail") });
            foreach (var r in Json.Arr(o, "data")) s.Data.Add(new Row { Name = Json.Str(r, "name"), Value = Json.Str(r, "value"), Detail = Json.Str(r, "detail") });
            s.Log = Json.Arr(o, "log").Select(x => x as string ?? "").ToList();
            s.Server = Json.Str(o, "server");
            var wp = Json.Get(o, "waypoints");
            s.WaypointKey = Json.Str(wp, "key");
            foreach (var w in Json.Arr(wp, "list"))
            {
                var pos = Json.Arr(w, "pos").Select(x => Json.ToNum(x)).ToArray();
                var col = Json.Arr(w, "colour").Select(x => Json.ToNum(x)).ToArray();
                if (pos.Length != 3) continue;
                var wi = new WaypointInfo { Name = Json.Str(w, "name"), X = pos[0], Y = pos[1], Z = pos[2] };
                if (col.Length >= 3) { wi.R = col[0]; wi.G = col[1]; wi.B = col[2]; }
                s.Waypoints.Add(wi);
            }
            var scr = Json.Arr(o, "screen").Select(x => Json.ToNum(x)).ToArray();
            if (scr.Length == 2 && scr[0] > 0 && scr[1] > 0) { s.ScreenW = scr[0]; s.ScreenH = scr[1]; }
            foreach (var r in Json.Arr(o, "rules"))
                s.Rules.Add(new RuleInfo { Match = Json.Str(r, "match"), Name = Json.Str(r, "name"), Features = Json.Arr(r, "features").Select(x => x as string ?? "").ToList() });
            return s;
        }

        /// <summary>Category names, including the ones older client builds send.</summary>
        static string CategoryName(string c) => c == "View" ? "Visuals" : c == "Chat & Misc" ? "Chat" : c;

        /// <summary>A rough fingerprint of what's shown (to rebuild lists only when it changes).</summary>
        public string Shape() => Live ? Mode + "|" + string.Join(",", Modules.Where(m => m.Permitted || m.Restricted).Select(m => m.Id)) : "offline";
    }
}
