using System;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Threading;

namespace Parasite.Launcher.Core
{
    /// <summary>
    /// One-click updates from the project's GitHub Releases.
    ///
    /// Every release has a small latest.json next to its installer. The launcher reads the newest one from
    /// releases/latest/download/latest.json (a plain download, not GitHub's rate-limited API) on start and every 6 hours,
    /// and offers the update on Home. Nothing about you or your PC is sent: it's one HTTPS request for that file.
    ///
    /// Update now downloads the installer, checks its size and SHA-256 against latest.json, checks its signature
    /// (when this launcher is signed, the installer must be signed by the same publisher; a broken signature is always
    /// refused), then runs it silently and closes. The installer puts the new version in this folder, keeps data\ and
    /// starts the launcher again. Copies built from source never offer updates: they update with git.
    /// </summary>
    public static class Updater
    {
        public const string Repo = "howlongtillimgone/parasite-client-bedrock";
        public const string Feed = "https://github.com/" + Repo + "/releases/latest/download/latest.json";
        public const string ReleasesPage = "https://github.com/" + Repo + "/releases";
        const long MaxInstaller = 200L * 1024 * 1024;
        static readonly TimeSpan Every = TimeSpan.FromHours(6);

        public enum Phase { Idle, FromSource, Checking, UpToDate, Available, Downloading, Installing, Failed }

        public class Release
        {
            public Version Version;
            public string Text = "", Tag = "", Url = "", Sha256 = "", TestedGame = "", Notes = "", Published = "";
            public long Size;
            public bool Signed;
        }

        static readonly object Gate = new object();
        static Phase phase = Phase.Idle;
        static string message = "";
        static double progress;
        static Release latest;
        static DateTime lastCheck;
        static Timer timer;
        static int busy;

        public static event Action Changed;

        // ---- self-test and local testing hooks ----
        /// <summary>--update-feed: a test feed on this PC (http://127.0.0.1 or localhost only).</summary>
        public static string FeedOverride;
        /// <summary>Self-test: the feed's text instead of a download.</summary>
        public static Func<string> FakeFeed;
        /// <summary>Self-test: called instead of starting the installer (and the launcher doesn't close).</summary>
        public static Action<string, string> FakeRun;
        /// <summary>Self-test: offer updates even though this is a build from source.</summary>
        public static bool IgnoreSource;
        /// <summary>Self-test: act as if this launcher were signed by this publisher.</summary>
        public static string PublisherOverride;
        /// <summary>--update-now (with a test feed only): press Update now as soon as an update is found, for end-to-end tests.</summary>
        public static bool AutoInstall;

        public static Version Current
        {
            get { var v = typeof(Updater).Assembly.GetName().Version; return new Version(v.Major, v.Minor, Math.Max(0, v.Build)); }
        }
        public static string CurrentText => Current.ToString(3);

        public static Phase State { get { lock (Gate) return phase; } }
        public static string Message { get { lock (Gate) return message; } }
        public static double Progress { get { lock (Gate) return progress; } }
        public static Release Latest { get { lock (Gate) return latest; } }
        public static DateTime LastCheck { get { lock (Gate) return lastCheck; } }
        /// <summary>"Not now" on Home: hides the banner until the launcher restarts (or a newer version appears).</summary>
        public static string DismissedVersion;
        public static bool Busy => Volatile.Read(ref busy) != 0;
        static bool Offline => Paths.FromSource && !IgnoreSource;

        static void Set(Phase p, string msg, double prog = 0)
        {
            lock (Gate) { phase = p; message = msg; progress = prog; }
            Changed?.Invoke();
        }

        /// <summary>Starts the timer: the first check 5 seconds after start, then every 6 hours (when switched on).</summary>
        public static void Start()
        {
            ReportFinishedUpdate();
            CleanUpDownloads();
            if (Offline) { Set(Phase.FromSource, "Built from source: update with git pull and build.ps1."); return; }
            timer = new Timer(_ => { if (Settings.CheckUpdates) CheckNow(); }, null, TimeSpan.FromSeconds(5), Every);
        }

        public static void Stop() => timer?.Dispose();

        /// <summary>
        /// The installer runs from a temp folder, so it's still there when the launcher closes: remove earlier downloads
        /// (anything still in use, like an installer that's running right now, is left for next time).
        /// </summary>
        static void CleanUpDownloads()
        {
            try
            {
                foreach (var d in Directory.GetDirectories(Path.GetTempPath(), "ParasiteClient-update-*"))
                    try { Directory.Delete(d, true); } catch { }
            }
            catch { }
        }

        /// <summary>After the installer started this launcher again: say whether the update worked.</summary>
        static void ReportFinishedUpdate()
        {
            var from = Settings.UpdatingFrom;
            if (string.IsNullOrEmpty(from)) return;
            Settings.UpdatingFrom = "";
            Settings.Save();
            if (from != CurrentText) Log.Line($"Updated from {from} to {CurrentText}");
            else Log.Line($"The update didn't install: still {CurrentText} (see logs\\update-install.log)");
        }

        /// <summary>Checks the feed on a background thread.</summary>
        public static void CheckNow() => ThreadPool.QueueUserWorkItem(_ => Check());

        /// <summary>Checks the feed now, on this thread. Returns the phase it ends in.</summary>
        public static Phase Check()
        {
            if (Offline) { Set(Phase.FromSource, "Built from source: update with git pull and build.ps1."); return Phase.FromSource; }
            if (Interlocked.CompareExchange(ref busy, 1, 0) != 0) return State;
            try
            {
                Set(Phase.Checking, "Checking for updates...");
                var text = FakeFeed != null ? FakeFeed() : DownloadText(FeedUrl());
                var r = Parse(text, out var why);
                lock (Gate) lastCheck = DateTime.Now;
                if (r == null) { Set(Phase.Failed, "Couldn't read the update information: " + why); return Phase.Failed; }
                lock (Gate) latest = r;
                if (r.Version > Current)
                {
                    Set(Phase.Available, $"Parasite Client {r.Text} is out.");
                    Log.Line($"Update available: {r.Text}");
                    if (AutoInstall && !string.IsNullOrEmpty(FeedOverride)) InstallNow();
                    return Phase.Available;
                }
                Set(Phase.UpToDate, $"You have the newest version (checked {DateTime.Now:HH:mm}).");
                return Phase.UpToDate;
            }
            catch (Exception e)
            {
                lock (Gate) lastCheck = DateTime.Now;
                Set(Phase.Failed, "Couldn't check for updates: " + Short(e));
                return Phase.Failed;
            }
            finally { Volatile.Write(ref busy, 0); }
        }

        /// <summary>Downloads, checks and runs the installer on a background thread.</summary>
        public static void InstallNow() => ThreadPool.QueueUserWorkItem(_ => Install());

        /// <summary>Downloads, checks and runs the installer on this thread. Returns null when the installer started, or why not.</summary>
        public static string Install()
        {
            var r = Latest;
            if (r == null || r.Version <= Current) return "There's no newer version to install.";
            if (Offline) return "Built from source: update with git pull and build.ps1.";
            if (Interlocked.CompareExchange(ref busy, 1, 0) != 0) return "An update is already running.";
            string dir = null;
            try
            {
                Log.Line($"Downloading Parasite Client {r.Text}");
                Set(Phase.Downloading, $"Downloading {r.Text}...", 0);
                dir = Path.Combine(Path.GetTempPath(), "ParasiteClient-update-" + Guid.NewGuid().ToString("N").Substring(0, 8));
                Directory.CreateDirectory(dir);
                var file = Path.Combine(dir, "ParasiteClient-Setup.exe");
                Download(r.Url, file, r.Size);
                var bad = Verify(file, r);
                if (bad != null) throw new InvalidDataException(bad);

                var log = Path.Combine(Paths.Logs, "update-install.log");
                var args = $"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /RELAUNCH /DIR=\"{Paths.ExeDir}\" /LOG=\"{log}\"";
                Settings.UpdatingFrom = CurrentText;
                Settings.Save();
                Set(Phase.Installing, $"Installing {r.Text}: the launcher will close and open again.", 1);
                Log.Line($"Installing Parasite Client {r.Text}");
                if (FakeRun != null) { FakeRun(file, args); return null; }
                Process.Start(new ProcessStartInfo(file, args) { UseShellExecute = false, WorkingDirectory = dir });
                // The installer waits for this launcher to close, then replaces it and starts the new one.
                System.Windows.Application.Current?.Dispatcher.BeginInvoke(new Action(() => System.Windows.Application.Current.Shutdown()));
                return null;
            }
            catch (Exception e)
            {
                Settings.UpdatingFrom = "";
                Settings.Save();
                var why = e is InvalidDataException ? e.Message : Short(e);
                Log.Line("Update failed: " + why);
                Set(Phase.Failed, "The update didn't install: " + why);
                if (dir != null) try { Directory.Delete(dir, true); } catch { }
                return why;
            }
            finally { Volatile.Write(ref busy, 0); }
        }

        // ---- the feed ----

        static string FeedUrl()
        {
            if (string.IsNullOrEmpty(FeedOverride)) return Feed;
            if (!IsLoopbackHttp(FeedOverride)) throw new InvalidOperationException("--update-feed only takes an address on this PC");
            return FeedOverride;
        }

        static bool IsLoopbackHttp(string url) =>
            Uri.TryCreate(url, UriKind.Absolute, out var u) && (u.Scheme == "http" || u.Scheme == "https") && u.IsLoopback;

        /// <summary>An installer link must be HTTPS on GitHub (or, with a test feed, on this PC).</summary>
        public static bool AllowedUrl(string url)
        {
            if (!Uri.TryCreate(url, UriKind.Absolute, out var u)) return false;
            if (!string.IsNullOrEmpty(FeedOverride)) return IsLoopbackHttp(url);
            return u.Scheme == "https" && (u.Host == "github.com" || u.Host.EndsWith(".githubusercontent.com", StringComparison.OrdinalIgnoreCase));
        }

        /// <summary>Reads latest.json. Returns null (and why) if anything needed is missing or looks wrong.</summary>
        public static Release Parse(string text, out string why)
        {
            why = null;
            object o;
            try { o = Json.Parse(text); } catch { why = "not valid JSON"; return null; }
            var inst = Json.Get(o, "installer");
            var r = new Release
            {
                Text = Json.Str(o, "version"), Tag = Json.Str(o, "tag"), Url = Json.Str(inst, "url"), Sha256 = Json.Str(inst, "sha256").ToLowerInvariant(),
                Size = (long)Json.Num(inst, "size", -1), TestedGame = Json.Str(o, "testedGame"), Notes = Json.Str(o, "notes"),
                Published = Json.Str(o, "published"), Signed = Json.Bool(o, "signed"),
            };
            if (!Version.TryParse(r.Text, out var v) || v.Revision > 0) { why = "no version number"; return null; }
            r.Version = new Version(v.Major, v.Minor, Math.Max(0, v.Build));
            if (!AllowedUrl(r.Url)) { why = "the installer link isn't a GitHub download"; return null; }
            if (r.Sha256.Length != 64) { why = "no SHA-256 for the installer"; return null; }
            if (r.Size <= 0 || r.Size > MaxInstaller) { why = "the installer's size is missing or too big"; return null; }
            if (!AllowedUrl(r.Notes) && !(Uri.TryCreate(r.Notes, UriKind.Absolute, out var n) && n.Scheme == "https")) r.Notes = ReleasesPage;
            return r;
        }

        // ---- checking the file ----

        /// <summary>Null if the downloaded installer is the one latest.json describes (size, SHA-256, signature), else why not.</summary>
        public static string Verify(string file, Release r)
        {
            var info = new FileInfo(file);
            if (!info.Exists) return "the download is missing";
            if (info.Length != r.Size) return $"the download is the wrong size ({info.Length:N0} bytes, expected {r.Size:N0})";
            string hash;
            using (var sha = SHA256.Create())
            using (var f = File.OpenRead(file))
                hash = BitConverter.ToString(sha.ComputeHash(f)).Replace("-", "").ToLowerInvariant();
            if (hash != r.Sha256) return "the download doesn't match its SHA-256, so it wasn't installed";

            var mine = PublisherOverride ?? Authenticode.Publisher(Process.GetCurrentProcess().MainModule.FileName, out _);
            var theirs = Authenticode.Publisher(file, out var state);
            if (state == Authenticode.Result.Broken) return "the installer's signature is broken, so it wasn't installed";
            if (mine != null && theirs != mine)
                return theirs == null ? "the installer isn't signed, but this launcher is, so it wasn't installed"
                                      : "the installer is signed by someone else, so it wasn't installed";
            if (r.Signed && theirs == null) return "the release says it's signed, but the installer isn't, so it wasn't installed";
            return null;
        }

        // ---- HTTP ----

        static HttpWebRequest Request(string url)
        {
            ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12 | (SecurityProtocolType)12288;   // TLS 1.2 and 1.3
            var q = (HttpWebRequest)WebRequest.Create(url);
            q.UserAgent = "ParasiteClientLauncher/" + CurrentText;
            q.Timeout = 30000;
            q.ReadWriteTimeout = 30000;
            q.AllowAutoRedirect = true;   // GitHub sends release files from its download servers
            return q;
        }

        static string DownloadText(string url)
        {
            using (var resp = (HttpWebResponse)Request(url).GetResponse())
            {
                if (!AllowedUrl(resp.ResponseUri.ToString()) && !IsLoopbackHttp(resp.ResponseUri.ToString())) throw new WebException("redirected away from GitHub");
                using (var s = new StreamReader(resp.GetResponseStream()))
                {
                    var buf = new char[64 * 1024];
                    int n = s.ReadBlock(buf, 0, buf.Length);
                    return new string(buf, 0, n);
                }
            }
        }

        static void Download(string url, string file, long size)
        {
            using (var resp = (HttpWebResponse)Request(url).GetResponse())
            {
                if (!AllowedUrl(resp.ResponseUri.ToString())) throw new WebException("redirected away from GitHub");
                using (var src = resp.GetResponseStream())
                using (var dst = File.Create(file))
                {
                    var buf = new byte[81920];
                    long got = 0;
                    var lastShown = DateTime.MinValue;
                    int n;
                    while ((n = src.Read(buf, 0, buf.Length)) > 0)
                    {
                        got += n;
                        if (got > MaxInstaller || got > size + 1024 * 1024) throw new InvalidDataException("the download is bigger than it should be");
                        dst.Write(buf, 0, n);
                        if ((DateTime.Now - lastShown).TotalMilliseconds > 150)
                        {
                            lastShown = DateTime.Now;
                            Set(Phase.Downloading, $"Downloading {Latest?.Text}... {got / 1048576.0:0.0} of {size / 1048576.0:0.0} MB", size > 0 ? Math.Min(1, (double)got / size) : 0);
                        }
                    }
                }
            }
        }

        static string Short(Exception e)
        {
            if (e is WebException w && w.Response is HttpWebResponse h) return $"the server said {(int)h.StatusCode} {h.StatusDescription}";
            return e.Message.TrimEnd('.');
        }
    }

    /// <summary>Authenticode checks with WinVerifyTrust: is a file signed, is the signature intact, and by whom.</summary>
    public static class Authenticode
    {
        public enum Result { Unsigned, Valid, Broken }

        /// <summary>The signer's name (certificate subject) if the file has a valid signature, else null. <paramref name="state"/> says which.</summary>
        public static string Publisher(string file, out Result state)
        {
            state = Check(file);
            if (state != Result.Valid) return null;
            try { return new X509Certificate2(X509Certificate.CreateFromSignedFile(file)).GetNameInfo(X509NameType.SimpleName, false) + " | " + Org(file); }
            catch { state = Result.Broken; return null; }
        }

        static string Org(string file)
        {
            var subject = new X509Certificate2(X509Certificate.CreateFromSignedFile(file)).Subject;
            foreach (var part in subject.Split(','))
            {
                var p = part.Trim();
                if (p.StartsWith("O=")) return p.Substring(2).Trim('"');
            }
            return "";
        }

        const uint TRUST_E_NOSIGNATURE = 0x800B0100, TRUST_E_SUBJECT_FORM_UNKNOWN = 0x800B0003, TRUST_E_PROVIDER_UNKNOWN = 0x800B0001;
        static readonly Guid ActionVerify = new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE");   // WINTRUST_ACTION_GENERIC_VERIFY_V2

        public static Result Check(string file)
        {
            var fileInfo = new WINTRUST_FILE_INFO { cbStruct = (uint)Marshal.SizeOf(typeof(WINTRUST_FILE_INFO)), pcwszFilePath = file };
            var pFile = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(WINTRUST_FILE_INFO)));
            try
            {
                Marshal.StructureToPtr(fileInfo, pFile, false);
                var data = new WINTRUST_DATA
                {
                    cbStruct = (uint)Marshal.SizeOf(typeof(WINTRUST_DATA)),
                    dwUIChoice = 2,              // WTD_UI_NONE
                    fdwRevocationChecks = 0,     // WTD_REVOKE_NONE
                    dwUnionChoice = 1,           // WTD_CHOICE_FILE
                    pFile = pFile,
                    dwStateAction = 1,           // WTD_STATEACTION_VERIFY
                    dwProvFlags = 0x1000,        // WTD_CACHE_ONLY_URL_RETRIEVAL: no network
                };
                var action = ActionVerify;
                uint hr = WinVerifyTrust(IntPtr.Zero, ref action, ref data);
                data.dwStateAction = 2;          // WTD_STATEACTION_CLOSE
                WinVerifyTrust(IntPtr.Zero, ref action, ref data);
                if (hr == 0) return Result.Valid;
                if (hr == TRUST_E_NOSIGNATURE || hr == TRUST_E_SUBJECT_FORM_UNKNOWN || hr == TRUST_E_PROVIDER_UNKNOWN) return Result.Unsigned;
                return Result.Broken;
            }
            finally { Marshal.FreeHGlobal(pFile); }
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct WINTRUST_FILE_INFO
        {
            public uint cbStruct;
            [MarshalAs(UnmanagedType.LPWStr)] public string pcwszFilePath;
            public IntPtr hFile;
            public IntPtr pgKnownSubject;
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct WINTRUST_DATA
        {
            public uint cbStruct;
            public IntPtr pPolicyCallbackData;
            public IntPtr pSIPClientData;
            public uint dwUIChoice;
            public uint fdwRevocationChecks;
            public uint dwUnionChoice;
            public IntPtr pFile;
            public uint dwStateAction;
            public IntPtr hWVTStateData;
            public IntPtr pwszURLReference;
            public uint dwProvFlags;
            public uint dwUIContext;
            public IntPtr pSignatureSettings;
        }

        [DllImport("wintrust.dll", CharSet = CharSet.Unicode)]
        static extern uint WinVerifyTrust(IntPtr hwnd, [In] ref Guid action, [In, Out] ref WINTRUST_DATA data);
    }
}
