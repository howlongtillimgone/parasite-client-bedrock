using System.Collections;
using System.Collections.Generic;
using System.Web.Script.Serialization;

namespace Parasite.Launcher.Core
{
    /// <summary>JSON in and out (the client's state and the commands sent to it). Objects come back as
    /// Dictionary&lt;string, object&gt;, arrays as object[]/ArrayList, numbers as int/decimal/double.</summary>
    public static class Json
    {
        static readonly JavaScriptSerializer S = new JavaScriptSerializer { MaxJsonLength = int.MaxValue, RecursionLimit = 64 };

        public static object Parse(string text)
        {
            try { return S.DeserializeObject(text); } catch { return null; }
        }

        public static string Write(object o) => S.Serialize(o);

        // ---- safe readers ----
        public static Dictionary<string, object> Obj(object o) => o as Dictionary<string, object>;
        public static object Get(object o, string key) => Obj(o) != null && Obj(o).TryGetValue(key, out var v) ? v : null;
        public static string Str(object o, string key, string def = "") => Get(o, key) as string ?? def;
        public static bool Bool(object o, string key) => Get(o, key) is bool b && b;
        public static double Num(object o, string key, double def = 0) => ToNum(Get(o, key), def);
        public static double ToNum(object v, double def = 0)
        {
            switch (v)
            {
                case int i: return i;
                case long l: return l;
                case decimal m: return (double)m;
                case double d: return d;
                case float f: return f;
                default: return def;
            }
        }
        public static List<object> Arr(object o, string key) => List(Get(o, key));
        public static List<object> List(object v)
        {
            var list = new List<object>();
            if (v is IEnumerable e && !(v is string)) foreach (var x in e) list.Add(x);
            return list;
        }
    }
}
