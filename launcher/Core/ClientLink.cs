using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Pipes;
using System.Text;
using System.Threading;

namespace Parasite.Launcher.Core
{
    /// <summary>
    /// Talks to the client inside the game over its local pipe (common\Ipc.hpp): polls the state four times a second and
    /// sends menu changes. The client decides everything: a request it doesn't allow (an overpowered feature on a server)
    /// is simply refused there.
    /// </summary>
    public static class ClientLink
    {
        static Thread thread;
        static volatile bool stop;
        static volatile int pid;
        static readonly object Gate = new object();
        static object state;                                      // parsed JSON (Dictionary) or null
        static readonly Queue<string> Queue = new Queue<string>();
        static readonly Dictionary<string, string> Pending = new Dictionary<string, string>();   // settings: latest wins

        /// <summary>Raised (on the link's thread) after each state refresh.</summary>
        public static event Action Changed;
        static volatile bool connected;
        public static bool Connected { get => FakeState != null || connected; private set => connected = value; }

        /// <summary>For the self-test: a fixed state instead of a game, and a record of what would be sent.</summary>
        public static object FakeState;
        public static readonly List<string> Sent = new List<string>();

        public static object State { get { lock (Gate) return FakeState ?? state; } }

        public static void Start() { stop = false; thread = new Thread(Loop) { IsBackground = true, Name = "ClientLink" }; thread.Start(); }
        public static void Stop() { stop = true; thread?.Join(1500); }
        public static void SetTarget(int p) { pid = p; }

        public static void Toggle(string id, bool on) => Push(new Dictionary<string, object> { ["cmd"] = "toggle", ["id"] = id, ["on"] = on });
        public static void Bind(string id, int vk) => Push(new Dictionary<string, object> { ["cmd"] = "bind", ["id"] = id, ["vk"] = vk });
        public static void Favourite(string id, bool on) => Push(new Dictionary<string, object> { ["cmd"] = "favourite", ["id"] = id, ["on"] = on });
        public static void Send(Dictionary<string, object> cmd) => Push(cmd);

        public static void Setting(string id, string key, object value)
        {
            var json = Json.Write(new Dictionary<string, object> { ["cmd"] = "setting", ["id"] = id, ["key"] = key, ["value"] = value });
            lock (Gate) { Pending[id + "\n" + key] = json; if (FakeState != null) Sent.Add(json); }
        }

        static void Push(Dictionary<string, object> cmd)
        {
            var json = Json.Write(cmd);
            lock (Gate) { Queue.Enqueue(json); if (FakeState != null) Sent.Add(json); }
        }

        static string Transact(NamedPipeClientStream pipe, string request)
        {
            var bytes = Encoding.UTF8.GetBytes(request);
            pipe.Write(bytes, 0, bytes.Length);
            pipe.Flush();
            var ms = new MemoryStream();
            var buf = new byte[64 * 1024];
            do
            {
                int n = pipe.Read(buf, 0, buf.Length);
                if (n <= 0) throw new IOException("pipe closed");
                ms.Write(buf, 0, n);
            } while (!pipe.IsMessageComplete);
            return Encoding.UTF8.GetString(ms.ToArray());
        }

        static void Loop()
        {
            NamedPipeClientStream pipe = null;
            int pipePid = 0;
            ulong lastPoll = 0;
            while (!stop)
            {
                if (FakeState != null) { Connected = true; Thread.Sleep(100); continue; }
                int p = pid;
                if (pipe != null && p != pipePid) { pipe.Dispose(); pipe = null; }
                if (p != 0 && pipe == null)
                {
                    try
                    {
                        var c = new NamedPipeClientStream(".", "ParasiteClient_" + p, PipeDirection.InOut);
                        c.Connect(300);
                        c.ReadMode = PipeTransmissionMode.Message;
                        pipe = c; pipePid = p;
                    }
                    catch { pipe = null; }
                }
                if (pipe == null)
                {
                    if (Connected) { Connected = false; lock (Gate) state = null; Changed?.Invoke(); }
                    Thread.Sleep(300);
                    continue;
                }
                try
                {
                    var outgoing = new List<string>();
                    lock (Gate)
                    {
                        while (Queue.Count > 0) outgoing.Add(Queue.Dequeue());
                        outgoing.AddRange(Pending.Values);
                        Pending.Clear();
                    }
                    foreach (var c in outgoing) Transact(pipe, c);
                    var now = Clock.Ms;
                    if (now - lastPoll >= 250 || outgoing.Count > 0)
                    {
                        lastPoll = now;
                        var parsed = Json.Parse(Transact(pipe, "{\"cmd\":\"state\"}"));
                        if (parsed != null) lock (Gate) state = parsed;
                        Connected = true;
                        Changed?.Invoke();
                    }
                }
                catch
                {
                    pipe.Dispose(); pipe = null;
                    Connected = false;
                    lock (Gate) state = null;
                    Changed?.Invoke();
                    Thread.Sleep(300);
                    continue;
                }
                Thread.Sleep(40);
            }
            pipe?.Dispose();
        }
    }
}
