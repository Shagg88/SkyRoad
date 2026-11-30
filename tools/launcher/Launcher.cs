// Crimson Skies launcher: a small settings window that writes settings.toml beside it and starts the game.
// Build (no Visual Studio needed): csc /target:winexe /out:CrimsonSkiesLauncher.exe /r:System.Windows.Forms.dll
//   /r:System.Drawing.dll /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll Launcher.cs
//   /resource:lang\fr.txt,lang.fr.txt (and so on for each file in lang\: the launcher's translations)
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Text;
using System.Runtime.InteropServices;
using System.Windows.Forms;

static class Launcher {
    static string Root = AppDomain.CurrentDomain.BaseDirectory;
    static string SettingsPath = Path.Combine(Root, "settings.toml");
    static string LauncherIni = Path.Combine(Root, "launcher.ini");
    static string VersionIni = Path.Combine(Root, "launcher_version.txt");
    static string LanguageIni = Path.Combine(Root, "launcher_language.txt");
    static string NoticeIni = Path.Combine(Root, "launcher_notice.txt");
    const string NoticeVersion = "1";   // raised when the notice's words change, so it is shown again

    // the notice at the start (Shagg 2026-11-15): a fan project, no game files, nothing to do with the game's owners.
    // Accept goes on (with "Don't show this again" to stop it coming back); Decline closes the launcher. False: declined
    static bool AcceptNotice() {
        try { if (File.Exists(NoticeIni) && File.ReadAllText(NoticeIni).Trim() == NoticeVersion) return true; } catch (Exception) { }
        var d = new Form { Text = "Crimson Skies", FormBorderStyle = FormBorderStyle.None, StartPosition = FormStartPosition.CenterScreen,
                           ShowInTaskbar = true, BackColor = Color.FromArgb(18, 14, 10), ForeColor = Cream, Font = UiFont(11, FontStyle.Regular),
                           KeyPreview = true, Tag = "msgbox" };
        const int pad = 22, w = 520;
        string text = T("This is a fan-made recompilation of Crimson Skies: High Road to Revenge. It is not made, endorsed or supported by Microsoft, FASA or anyone who owns the game.") + "\n\n" +
                      T("It comes with no game files: you play it with files from a copy of the game you own.") + "\n\n" +
                      T("Accept to use the launcher. Decline closes it.");
        var title = new Label { Text = T("Before you start"), Left = pad, Top = 16, Width = w - 2 * pad, Height = 28, Font = UiFont(13, FontStyle.Bold), ForeColor = Gold, BackColor = Color.Transparent };
        var line = new Panel { Left = pad, Top = 46, Width = 48, Height = 3, BackColor = Color.FromArgb(255, 236, 0) };
        int textH;
        using (var gr = d.CreateGraphics())
            textH = TextRenderer.MeasureText(gr, text, d.Font, new Size(w - 2 * pad, 2000), TextFormatFlags.WordBreak).Height + 6;
        var body = new Label { Text = text, Left = pad, Top = 60, Width = w - 2 * pad, Height = textH, BackColor = Color.Transparent, ForeColor = Cream };
        var again = new CheckBox { Text = T("Don't show this again"), Left = pad, Top = body.Bottom + 10, Width = w - 2 * pad, Height = 28, ForeColor = Cream, BackColor = Color.Transparent };
        int by = again.Bottom + 14, bw = 150, bh = 40;
        var ok = BigButton(T("Accept"), w - pad - bw, by, bw, bh, true); ok.DialogResult = DialogResult.OK;
        ok.Font = UiFont(13, FontStyle.Bold);   // the long words (Akzeptieren) fit
        var no = BigButton(T("Decline"), ok.Left - 12 - bw, by, bw, bh, false); no.DialogResult = DialogResult.Cancel;
        d.Controls.AddRange(new Control[] { title, line, body, again, no, ok });
        d.AcceptButton = ok; d.CancelButton = no;
        d.ClientSize = new Size(w, by + bh + pad);
        d.Paint += (s, e) => { using (var pen = new Pen(Gold, 2)) e.Graphics.DrawRectangle(pen, 1, 1, d.ClientSize.Width - 3, d.ClientSize.Height - 3); };
        d.Shown += (s, e) => ok.Focus();
        d.KeyDown += (s, e) => {   // left / right between the buttons, up / down to the tick box (keys and controller)
            if (e.KeyCode == Keys.Left) { no.Focus(); e.Handled = true; }
            else if (e.KeyCode == Keys.Right) { ok.Focus(); e.Handled = true; }
            else if (e.KeyCode == Keys.Up) { again.Focus(); e.Handled = true; }
            else if (e.KeyCode == Keys.Down) { ok.Focus(); e.Handled = true; }
        };
        // the controller: as in the launcher's boxes (A, B, D-pad), its own timer since the main window isn't up yet
        var pad0 = new Timer { Interval = 33 }; ushort was = 0xFFFF;
        pad0.Tick += (s, e) => {
            if (Form.ActiveForm != d) return;
            ushort now = PadButtons(), down = (ushort)(now & ~was); was = now;
            if ((down & 0x1000) != 0) { if (again.Focused) again.Checked = !again.Checked; else if (no.Focused) no.PerformClick(); else ok.PerformClick(); }
            else if ((down & 0x2000) != 0) no.PerformClick();
            else if ((down & 0x0004) != 0) no.Focus();
            else if ((down & 0x0008) != 0) ok.Focus();
            else if ((down & 0x0001) != 0) again.Focus();
            else if ((down & 0x0002) != 0) ok.Focus();
        };
        pad0.Start();
        bool yes;
        using (d) yes = d.ShowDialog() == DialogResult.OK;
        pad0.Stop(); pad0.Dispose();
        if (yes && again.Checked) try { File.WriteAllText(NoticeIni, NoticeVersion); } catch (Exception) { }
        return yes;
    }

    // ---- languages (Shagg 2026-11-15): the launcher in English, Japanese, French, German, Spanish, Italian,
    // Brazilian Portuguese, Russian and Polish. Each translation is lang\<code>.txt built into the exe: lines of
    // English, a tab, then the translation (\n for a new line). T gives the translation, or the English when there is none
    // (Shagg 2026-11-28) and Latin American Spanish, Simplified and Traditional Chinese, Korean, Turkish
    static readonly string[] LangCodes = { "en", "ja", "fr", "de", "es", "es-419", "it", "pt", "ru", "pl", "zh", "zh-TW", "ko", "tr" };
    static readonly string[] LangNames = { "English", "\u65e5\u672c\u8a9e", "Fran\u00e7ais", "Deutsch", "Espa\u00f1ol (Espa\u00f1a)", "Espa\u00f1ol (Latinoam\u00e9rica)", "Italiano",
                                           "Portugu\u00eas (Brasil)", "\u0420\u0443\u0441\u0441\u043a\u0438\u0439", "Polski", "\u7b80\u4f53\u4e2d\u6587", "\u7e41\u9ad4\u4e2d\u6587",
                                           "\ud55c\uad6d\uc5b4", "T\u00fcrk\u00e7e" };
    // Windows' own language as one of LangCodes: Spanish outside Spain is Latin American, Chinese in Taiwan, Hong Kong
    // and Macau (or written Traditional) is Traditional
    static string WindowsLanguage() {
        var c = CultureInfo.CurrentUICulture;
        string two = c.TwoLetterISOLanguageName, name = c.Name;
        if (two == "es") return name == "es" || name.StartsWith("es-ES") ? "es" : "es-419";   // es-ES_tradnl too
        if (two == "zh") return name.StartsWith("zh-TW") || name.StartsWith("zh-HK") || name.StartsWith("zh-MO") || name.StartsWith("zh-Hant") ? "zh-TW" : "zh";
        return Array.IndexOf(LangCodes, two) >= 0 ? two : "en";
    }
    static Dictionary<string, string> tr;
    static string langNow;
    // the language chosen in the launcher; "auto" (or none) follows Windows' own
    static string Language() {
        if (langNow != null) return langNow;
        string pick = "auto";
        try { if (File.Exists(LanguageIni)) pick = File.ReadAllText(LanguageIni).Trim(); } catch (Exception) { }
        string test = Environment.GetEnvironmentVariable("XBE_LAUNCHER_LANG");   // a build job's screenshots
        if (Array.IndexOf(LangCodes, test) >= 0) pick = test;
        if (Array.IndexOf(LangCodes, pick) < 0) pick = WindowsLanguage();
        return langNow = pick;
    }
    static string T(string en) {
        if (tr == null) {
            tr = new Dictionary<string, string>();
            if (Language() != "en") {
                try {
                    using (var st = typeof(Launcher).Assembly.GetManifestResourceStream("lang." + Language() + ".txt"))
                    if (st != null)
                        using (var rd = new StreamReader(st, System.Text.Encoding.UTF8)) {
                            string l;
                            while ((l = rd.ReadLine()) != null) {
                                int tab = l.IndexOf('\t');
                                if (tab <= 0 || l.StartsWith("#")) continue;
                                string k = l.Substring(0, tab).Replace("\\n", "\n"), v = l.Substring(tab + 1).Replace("\\n", "\n");
                                if (v.Length > 0) tr[k] = v;
                            }
                        }
                } catch (Exception) { }
            }
        }
        string t;
        return en != null && tr.TryGetValue(en, out t) ? t : en;
    }

    // ---- the AI upscaler's parts, fetched from their official GitHub releases the first time they are wanted ----
    // (Shagg 2026-11-06: nothing that can't go on GitHub; these are third-party programs under BSD-3 licences, so the
    // project doesn't carry them: the build fetches ncnn, the launcher fetches what a player's copy lacks)
    const string RealEsrganZip = "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip";
    const string NcnnZip = "https://github.com/Tencent/ncnn/releases/download/20261020/ncnn-20261020-windows-vs2022-shared.zip";
    // their SHA-256s: a download is used only when it is the published file
    const string RealEsrganSha = "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d";
    const string NcnnSha = "7f39107af5ee4c1e657b8fd01e8b3cad6c0ab7fdbb0713532f01937134285b3d";

    // true when everything is in place (or was fetched); false if a download failed (the game then plays without it)
    static bool EnsureUpscaler(string exeDir) {
        string r = Path.Combine(exeDir, "realesrgan"), m = Path.Combine(r, "models");
        bool haveEsrgan = File.Exists(Path.Combine(r, "realesrgan-ncnn-vulkan.exe")) && File.Exists(Path.Combine(m, "realesrgan-x4plus-anime.param")) &&
                          File.Exists(Path.Combine(m, "realesrgan-x4plus-anime.bin")) && File.Exists(Path.Combine(exeDir, "vcomp140.dll"));
        bool haveNcnn = File.Exists(Path.Combine(exeDir, "ncnn.dll"));
        if (haveEsrgan && haveNcnn) return true;
        var box = new Form { Text = "Crimson Skies", Width = 420, Height = 120, FormBorderStyle = FormBorderStyle.FixedDialog,
                             StartPosition = FormStartPosition.CenterScreen, ControlBox = false };
        var lbl = new Label { Left = 16, Top = 20, Width = 380, Height = 40, Text = T("Getting the AI upscaler from GitHub (once, about 60 MB)...") };
        box.Controls.Add(lbl);
        box.Show();
        Application.DoEvents();
        string tmp = Path.Combine(Path.GetTempPath(), "cs-upscaler-" + Guid.NewGuid().ToString("N"));   // a new folder each time (review 2026-11-28)
        Exception failed = null;
        var work = new System.Threading.Thread(() => { try {
            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            Directory.CreateDirectory(tmp);
            using (var wc = new WebClient()) {
                if (!haveEsrgan) {
                    string z = Path.Combine(tmp, "realesrgan.zip");
                    wc.DownloadFile(RealEsrganZip, z);
                    if (Sha256(z) != RealEsrganSha) throw new IOException(T("Real-ESRGAN's download isn't the published file (its checksum differs)"));
                    Directory.CreateDirectory(m);
                    using (var a = ZipFile.OpenRead(z))
                        foreach (var e in a.Entries) {
                            string n = e.FullName.Replace('/', '\\');
                            string to = null;
                            if (n.EndsWith("realesrgan-ncnn-vulkan.exe") || n.EndsWith("vcomp140.dll") || n.EndsWith("README_windows.md")) to = Path.Combine(r, e.Name);
                            else if (n.Contains("models\\realesrgan-x4plus-anime.")) to = Path.Combine(m, e.Name);
                            if (to != null) e.ExtractToFile(to, true);
                        }
                    File.Copy(Path.Combine(r, "vcomp140.dll"), Path.Combine(exeDir, "vcomp140.dll"), true);
                }
                if (!haveNcnn) {
                    try { lbl.BeginInvoke((Action)(() => lbl.Text = T("Getting ncnn (the AI's graphics-card engine) from GitHub..."))); } catch { }
                    string z = Path.Combine(tmp, "ncnn.zip");
                    wc.DownloadFile(NcnnZip, z);
                    if (Sha256(z) != NcnnSha) throw new IOException(T("ncnn's download isn't the published file (its checksum differs)"));
                    using (var a = ZipFile.OpenRead(z))
                        foreach (var e in a.Entries)
                            if (e.FullName.Replace('/', '\\').EndsWith("x64\\bin\\ncnn.dll")) e.ExtractToFile(Path.Combine(exeDir, "ncnn.dll"), true);
                    if (!File.Exists(Path.Combine(exeDir, "ncnn.dll"))) throw new IOException(T("ncnn's download has no ncnn.dll"));
                }
            }
        } catch (Exception ex) { failed = ex; } });
        work.IsBackground = true;
        var off = new List<Form>();   // no second Play click while it downloads
        foreach (Form o in Application.OpenForms) if (o != box && o.Enabled) { o.Enabled = false; off.Add(o); }
        try {
            work.Start();
            while (work.IsAlive) { Application.DoEvents(); System.Threading.Thread.Sleep(30); }   // the window keeps answering (review)
            if (failed != null) throw failed;
            return true;
        } catch (Exception ex) {
            MessageBox.Show(T("The AI upscaler could not be downloaded (") + ex.Message + T("). The game will start without it."));
            return false;
        } finally {
            foreach (var o in off) o.Enabled = true;
            box.Close();
            // the downloads stay in Windows' temp folder (nothing deleted; Windows clears it)
        }
    }

    // ---- tiny TOML keeper: changes only the keys we own, keeps every other line as it was ----
    static List<string> lines = new List<string>();

    // the settings file held by another program (OneDrive, an antivirus) for longer than the retries: the launcher
    // shows the defaults, says so, and never writes over the file, which still has the player's settings
    static bool SettingsHeld;

    static void LoadToml() {
        lines = new List<string>();
        for (int i = 0; ; i++) {
            if (!File.Exists(SettingsPath)) return;  // (review: gone while waiting is a fresh start, not held)
            try {
                // shared as the game shares it (review: ReadAllLines refused a file another program had open to write)
                using (var fs = new FileStream(SettingsPath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var r = new StreamReader(fs)) {
                    var got = new List<string>();
                    for (string l; (l = r.ReadLine()) != null;) got.Add(l);
                    lines = got;
                }
                return;
            }
            catch (FileNotFoundException) { return; }
            catch (DirectoryNotFoundException) { return; }
            catch (IOException) { if (i >= 20) break; System.Threading.Thread.Sleep(100); }
            catch (UnauthorizedAccessException) { break; }
        }
        SettingsHeld = true;
    }

    // the settings written beside the file and moved over it (never half a file), tried again for two seconds while
    // another program holds it; false when it couldn't be written
    static bool SaveToml() {
        if (SettingsHeld) return false;
        string tmp = SettingsPath + ".launcher.new";  // not the game's name for its own (review: two writers at once)
        for (int i = 0; ; i++) {
            try {
                File.WriteAllLines(tmp, lines.ToArray());
                if (File.Exists(SettingsPath)) File.Replace(tmp, SettingsPath, null);
                else File.Move(tmp, SettingsPath);
                return true;
            } catch (Exception e) {
                if ((e is IOException) && i < 20) { System.Threading.Thread.Sleep(100); continue; }
                // (review: a Replace that failed half way can leave only the new copy: it is put in place)
                try { if (!File.Exists(SettingsPath) && File.Exists(tmp)) File.Move(tmp, SettingsPath); } catch (Exception) { }
                return false;
            }
        }
    }

    // a small text file of the launcher's own, or def when it is missing or can't be read (review 2026-11-27: a locked
    // one stopped the launcher at start)
    static string ReadSmall(string path, string def) {
        try { return File.Exists(path) ? File.ReadAllText(path).Trim() : def; } catch (Exception) { return def; }
    }

    static string HeldNote() {
        return T("Your settings file is in use by another program (OneDrive or an antivirus?), so it was left as it is. Close that program, or wait a moment, and open the launcher again.");
    }

    static string Get(string section, string key, string def) {
        string cur = "";
        foreach (var raw in lines) {
            var l = raw.Trim();
            if (l.StartsWith("[")) { cur = l.Trim('[', ']').Trim(); continue; }
            if (cur != section) continue;
            int eq = l.IndexOf('=');
            if (eq > 0 && l.Substring(0, eq).Trim() == key) {
                var v = l.Substring(eq + 1).Trim();
                if (v.StartsWith("\"")) {
                    // a quoted value up to its closing quote, escapes undone (review 2026-11-27: a mod named "Planes #2"
                    // was cut at its " #", and a typed \ or " broke the file)
                    var sb = new StringBuilder();
                    for (int i = 1; i < v.Length; i++) {
                        char c = v[i];
                        if (c == '"') break;
                        if (c == '\\' && i + 1 < v.Length) {
                            char n = v[++i];
                            sb.Append(n == 'n' ? '\n' : n == 't' ? '\t' : n);
                            continue;
                        }
                        sb.Append(c);
                    }
                    return sb.ToString();
                }
                int hash = v.IndexOf(" #"); if (hash >= 0) v = v.Substring(0, hash).Trim();
                return v.Trim('"');
            }
        }
        return def;
    }

    // a typed value as a TOML string: \ and " escaped, control characters left out (review 2026-11-27: one typed quote
    // made the file unreadable, and the game wouldn't start until it was mended by hand)
    // (review 2026-11-28) the launcher's own unfinished copy moved to _old-files, as every replaced file is: nothing is
    // deleted (empty _old-files yourself to free the space)
    static bool MoveToOldFiles(string path) {
        try {
            string d = Path.Combine(Root, "_old-files");
            Directory.CreateDirectory(d);
            Directory.Move(path, Path.Combine(d, Path.GetFileName(path) + "-" + DateTime.Now.ToString("yyyyMMdd-HHmmss")));
            return true;
        } catch (Exception) { return false; }
    }

    static string TomlString(string value) {
        var sb = new StringBuilder("\"");
        foreach (char c in value ?? "") {
            if (c == '\\' || c == '"') sb.Append('\\');
            if (c < ' ' || c == '\x7f') continue;   // DEL too: TOML doesn't allow it as it is (review 2026-11-28)
            sb.Append(c);
        }
        return sb.Append('"').ToString();
    }

    static void Set(string section, string key, string value, bool quote) {
        string text = key + " = " + (quote ? TomlString(value) : value);
        string cur = ""; int secEnd = -1;
        for (int i = 0; i < lines.Count; i++) {
            var l = lines[i].Trim();
            if (l.StartsWith("[")) { cur = l.Trim('[', ']').Trim(); if (cur == section) secEnd = i + 1; continue; }
            if (cur != section) continue;
            secEnd = i + 1;
            int eq = l.IndexOf('=');
            if (eq > 0 && l.Substring(0, eq).Trim() == key) { lines[i] = text; return; }
        }
        if (secEnd < 0) {
            if (lines.Count > 0 && lines[lines.Count - 1].Trim() != "") lines.Add("");
            lines.Add("[" + section + "]");
            lines.Add(text);
        } else {
            lines.Insert(secEnd, text);
        }
    }

    // ---- the game's own pictures (Shagg 2026-11-14: "use the high resolution game art in the in game menu and the
    // launcher... pull the art from the users game files, so the art is never shipped online"; "not so red") ----
    // The game writes them larger and sharper into textures\menu_art beside its exe the first time its menu opens
    // (src/common/menu_art.cpp); until then they are read here from the game's own menu.bin: an 8-byte header, then
    // entries of u32 type, u32 name length (with its 0), the name, u32 size, the data; a texture (type 2): u16 width,
    // u16 height, u8 levels, two flag bytes, u8 format (1 DXT1, 5 DXT5), three bytes, then per level u32 size and its
    // blocks. Nothing of the game's is in this program or the release.
    static readonly Color Gold = Color.FromArgb(232, 168, 32), GoldLight = Color.FromArgb(252, 206, 70);
    static readonly Color Cream = Color.FromArgb(240, 230, 210), Ink = Color.FromArgb(28, 18, 6);
    static Bitmap ArtBackdrop, ArtLogo;  // null: none (the window draws its own)
    static bool ArtWide;                 // read from menu.bin: shown a third wider, as the game shows them (4:3)

    static Bitmap ReadPicture(string file) {
        try { using (var ms = new MemoryStream(File.ReadAllBytes(file))) using (var b = new Bitmap(ms)) return new Bitmap(b); }
        catch (Exception) { return null; }
    }

    // release: "jp" or "us", the version chosen; the game's pictures are used only when made from that release
    static void LoadArt(string[] exeDirs, string gameDir, string release) {
        foreach (string d in exeDirs) {
            string a = Path.Combine(d, @"textures\menu_art");
            string made = "";
            try { if (File.Exists(Path.Combine(a, "version.txt"))) made = File.ReadAllText(Path.Combine(a, "version.txt")).Trim(); } catch (Exception) { }
            if (!made.EndsWith(" " + release)) continue;
            if (File.Exists(Path.Combine(a, "backdrop.png")) && File.Exists(Path.Combine(a, "logo.png"))) {
                ArtBackdrop = ReadPicture(Path.Combine(a, "backdrop.png"));
                ArtLogo = ReadPicture(Path.Combine(a, "logo.png"));
                if (ArtBackdrop != null && ArtLogo != null) return;
                if (ArtBackdrop != null) ArtBackdrop.Dispose();
                if (ArtLogo != null) ArtLogo.Dispose();
                ArtBackdrop = ArtLogo = null;
            }
        }
        try {
            string bin = Path.Combine(gameDir, "menu.bin");
            if (!File.Exists(bin)) { ArtBackdrop = ArtLogo = null; return; }
            byte[] d = File.ReadAllBytes(bin);
            ArtBackdrop = MenuTexture(d, "UI_mp_summary_splash.tga", 480, false);
            ArtLogo = MenuTexture(d, "ui_mainmenu_logo.tga", 0, true);
            ArtWide = true;
        } catch (Exception) { ArtBackdrop = ArtLogo = null; }
    }

    // a texture's level 0 from menu.bin: keepH rows from the top (0: all); trim: cut to the texels that show
    static Bitmap MenuTexture(byte[] d, string want, int keepH, bool trim) {
        int o = 8;
        while (o + 8 <= d.Length) {
            int type = BitConverter.ToInt32(d, o), nl = BitConverter.ToInt32(d, o + 4);
            if (nl <= 0 || nl > 300 || o + 12 + nl > d.Length) break;
            string name = System.Text.Encoding.ASCII.GetString(d, o + 8, nl - 1);
            int size = BitConverter.ToInt32(d, o + 8 + nl), p = o + 12 + nl;
            if (size < 0 || p + size > d.Length) break;
            if (type == 2 && size >= 15 && string.Equals(name, want, StringComparison.OrdinalIgnoreCase)) {
                int w = BitConverter.ToUInt16(d, p), h = BitConverter.ToUInt16(d, p + 2), fmt = d[p + 7];
                int ls = BitConverter.ToInt32(d, p + 11);
                if ((fmt != 1 && fmt != 5) || w == 0 || h == 0 || w > 2048 || h > 2048 || ls < 0 || ls + 15 > size) return null;
                int[] px = DecodeDxt(d, p + 15, ls, w, h, fmt == 5);
                if (px == null) return null;
                int x0 = 0, y0 = 0, x1 = w, y1 = keepH > 0 && keepH < h ? keepH : h;
                if (trim) {
                    x0 = w; y0 = h; x1 = 0; y1 = 0;
                    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
                        if (((px[y * w + x] >> 24) & 255) > 8) { x0 = Math.Min(x0, x); y0 = Math.Min(y0, y); x1 = Math.Max(x1, x + 1); y1 = Math.Max(y1, y + 1); }
                    if (x0 >= x1) return null;
                    x0 = Math.Max(0, x0 - 2); y0 = Math.Max(0, y0 - 2); x1 = Math.Min(w, x1 + 2); y1 = Math.Min(h, y1 + 2);  // as the game's
                }
                var bmp = new Bitmap(x1 - x0, y1 - y0, PixelFormat.Format32bppArgb);
                var bd = bmp.LockBits(new Rectangle(0, 0, bmp.Width, bmp.Height), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                for (int y = y0; y < y1; y++) Marshal.Copy(px, y * w + x0, new IntPtr(bd.Scan0.ToInt64() + (long)(y - y0) * bd.Stride), x1 - x0);
                bmp.UnlockBits(bd);
                return bmp;
            }
            o = p + size;
        }
        return null;
    }

    // DXT1 / DXT5 blocks to 0xAARRGGBB
    static int[] DecodeDxt(byte[] d, int at, int len, int w, int h, bool dxt5) {
        int bw = (w + 3) / 4, bh = (h + 3) / 4, bs = dxt5 ? 16 : 8;
        if ((long)bw * bh * bs > len) return null;
        var px = new int[w * h];
        var col = new int[4, 3];
        var alpha = new int[8];
        for (int by = 0; by < bh; by++)
            for (int bx = 0; bx < bw; bx++) {
                int b = at + (by * bw + bx) * bs, cb = dxt5 ? b + 8 : b;
                int c0 = d[cb] | d[cb + 1] << 8, c1 = d[cb + 2] | d[cb + 3] << 8;
                for (int k = 0; k < 2; k++) {
                    int c = k == 0 ? c0 : c1;
                    col[k, 0] = (c >> 11 & 31) * 255 / 31; col[k, 1] = (c >> 5 & 63) * 255 / 63; col[k, 2] = (c & 31) * 255 / 31;
                }
                bool four = dxt5 || c0 > c1;
                for (int k = 0; k < 3; k++) {
                    col[2, k] = four ? (2 * col[0, k] + col[1, k]) / 3 : (col[0, k] + col[1, k]) / 2;
                    col[3, k] = four ? (col[0, k] + 2 * col[1, k]) / 3 : 0;
                }
                long abits = 0;
                if (dxt5) {
                    alpha[0] = d[b]; alpha[1] = d[b + 1];
                    if (alpha[0] > alpha[1]) { for (int i = 1; i < 7; i++) alpha[i + 1] = ((7 - i) * alpha[0] + i * alpha[1]) / 7; }
                    else { for (int i = 1; i < 5; i++) alpha[i + 1] = ((5 - i) * alpha[0] + i * alpha[1]) / 5; alpha[6] = 0; alpha[7] = 255; }
                    for (int i = 0; i < 6; i++) abits |= (long)d[b + 2 + i] << (8 * i);
                }
                uint bits = (uint)(d[cb + 4] | d[cb + 5] << 8 | d[cb + 6] << 16 | d[cb + 7] << 24);
                for (int i = 0; i < 16; i++) {
                    int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                    if (x >= w || y >= h) continue;
                    int ix = (int)(bits >> (2 * i) & 3);
                    int a = dxt5 ? alpha[(int)(abits >> (3 * i) & 7)] : (!four && ix == 3 ? 0 : 255);
                    px[y * w + x] = a << 24 | col[ix, 0] << 16 | col[ix, 1] << 8 | col[ix, 2];
                }
            }
        return px;
    }

    // the window's picture: the game's backdrop filling it, darker on the left, the logo at the top left, and the dark
    // boxes edged in gold that the settings sit in (panels: their rectangles)
    static Bitmap Backdrop(Size size, Rectangle[] panels, RectangleF logo) {
        var bmp = new Bitmap(size.Width, size.Height, PixelFormat.Format32bppPArgb);
        using (var g = Graphics.FromImage(bmp)) {
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.Clear(Color.FromArgb(26, 21, 16));
            if (ArtBackdrop != null) {
                float aw = ArtBackdrop.Width * (ArtWide ? 4f / 3f : 1f), ah = ArtBackdrop.Height;
                float k = Math.Max(size.Width / aw, size.Height / ah);
                float w = aw * k, h = ah * k;
                using (var ia = new ImageAttributes()) {
                    ia.SetWrapMode(WrapMode.TileFlipXY);  // no dark seam at the edges
                    g.DrawImage(ArtBackdrop, new Rectangle((int)((size.Width - w) / 2), (int)((size.Height - h) * 0.42f), (int)w, (int)h),
                                0, 0, ArtBackdrop.Width, ArtBackdrop.Height, GraphicsUnit.Pixel, ia);
                }
            }
            using (var lg = new LinearGradientBrush(new Rectangle(0, 0, size.Width, size.Height), Color.FromArgb(150, 6, 4, 2), Color.FromArgb(40, 6, 4, 2), 0f))
                g.FillRectangle(lg, 0, 0, size.Width, size.Height);
            foreach (var r in panels) {
                using (var path = Rounded(r, 18)) {
                    using (var fill = new SolidBrush(Color.FromArgb(160, 16, 12, 9))) g.FillPath(fill, path);
                    using (var pen = new Pen(Gold, 2f)) g.DrawPath(pen, path);
                }
                using (var inner = Rounded(Rectangle.Inflate(r, -5, -5), 14))
                using (var pen = new Pen(Color.FromArgb(46, Gold), 1f)) g.DrawPath(pen, inner);
            }
            if (ArtLogo != null) {
                g.DrawImage(ArtLogo, logo);
            }
        }
        return bmp;
    }

    static GraphicsPath Rounded(Rectangle r, int rad) {
        var p = new GraphicsPath();
        int d = rad * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
        p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    // a heading over a box: gold capitals
    static void Heading(Control parent, string text, int x, int y, int w) {
        parent.Controls.Add(new Label { Text = text.ToUpperInvariant(), Left = x, Top = y, Width = w, Height = 30, ForeColor = Gold,
                                        BackColor = Color.Transparent, Font = UiFont(12, FontStyle.Bold) });
    }

    // the big buttons: gold for the main one, else dark edged in gold
    // the launcher's own message boxes (Shagg 2026-11-15: "the same theme as the launcher"): dark, gold-edged, its
    // font and round buttons, in place of Windows' grey ones. Named as Windows' so every call uses it; the controller
    // works it as Windows' boxes (A Enter, B Escape, left / right between the buttons)
    static class MessageBox {
        public static DialogResult Show(string text) { return Show(null, text, "Crimson Skies", MessageBoxButtons.OK, MessageBoxIcon.None, MessageBoxDefaultButton.Button1); }
        public static DialogResult Show(string text, string caption) { return Show(null, text, caption, MessageBoxButtons.OK, MessageBoxIcon.None, MessageBoxDefaultButton.Button1); }
        public static DialogResult Show(IWin32Window owner, string text, string caption) { return Show(owner, text, caption, MessageBoxButtons.OK, MessageBoxIcon.None, MessageBoxDefaultButton.Button1); }
        public static DialogResult Show(IWin32Window owner, string text, string caption, MessageBoxButtons buttons, MessageBoxIcon icon) { return Show(owner, text, caption, buttons, icon, MessageBoxDefaultButton.Button1); }
        public static DialogResult Show(IWin32Window owner, string text, string caption, MessageBoxButtons buttons, MessageBoxIcon icon, MessageBoxDefaultButton def) {
            bool yesNo = buttons == MessageBoxButtons.YesNo;
            var d = new Form { Text = caption, FormBorderStyle = FormBorderStyle.None, MaximizeBox = false, MinimizeBox = false,
                               ShowInTaskbar = owner == null, StartPosition = owner == null ? FormStartPosition.CenterScreen : FormStartPosition.CenterParent,
                               BackColor = Color.FromArgb(18, 14, 10), ForeColor = Cream, Font = UiFont(11, FontStyle.Regular), KeyPreview = true, Tag = "msgbox" };
            const int pad = 22, w = 460;
            var title = new Label { Text = caption, Left = pad, Top = 16, Width = w - 2 * pad, Height = 28, Font = UiFont(13, FontStyle.Bold),
                                    ForeColor = icon == MessageBoxIcon.Warning ? GoldLight : Gold, BackColor = Color.Transparent };
            var line = new Panel { Left = pad, Top = 46, Width = 48, Height = 3, BackColor = Color.FromArgb(255, 236, 0) };
            int textH;
            using (var gr = d.CreateGraphics())
                textH = TextRenderer.MeasureText(gr, text, d.Font, new Size(w - 2 * pad, 2000), TextFormatFlags.WordBreak).Height + 6;
            textH = Math.Min(textH, 420);
            var body = new Label { Text = text, Left = pad, Top = 60, Width = w - 2 * pad, Height = textH, BackColor = Color.Transparent, ForeColor = Cream };
            int by = body.Bottom + 18, bw = 120, bh = 40;
            var ok = BigButton(T(yesNo ? "Yes" : "OK"), w - pad - bw, by, bw, bh, true);
            ok.DialogResult = yesNo ? DialogResult.Yes : DialogResult.OK;
            ok.Font = UiFont(13, FontStyle.Bold);
            d.Controls.Add(title); d.Controls.Add(line); d.Controls.Add(body); d.Controls.Add(ok);
            Button no = null;
            if (yesNo) {
                no = BigButton(T("No"), ok.Left - 12 - bw, by, bw, bh, false);
                no.DialogResult = DialogResult.No;
                d.Controls.Add(no);
                d.CancelButton = no;
            } else d.CancelButton = ok;
            d.AcceptButton = ok;
            d.ClientSize = new Size(w, by + bh + pad);
            // a gold frame round the box, as round the settings
            d.Paint += (s, e) => { using (var pen = new Pen(Gold, 2)) e.Graphics.DrawRectangle(pen, 1, 1, d.ClientSize.Width - 3, d.ClientSize.Height - 3); };
            var first = (no != null && def == MessageBoxDefaultButton.Button2) ? no : ok;
            d.Shown += (s, e) => first.Focus();
            d.KeyDown += (s, e) => {
                if (no == null || (e.KeyCode != Keys.Left && e.KeyCode != Keys.Right)) return;
                (e.KeyCode == Keys.Left ? no : ok).Focus(); e.Handled = true;
            };
            if (icon == MessageBoxIcon.Warning || icon == MessageBoxIcon.Error) System.Media.SystemSounds.Exclamation.Play();
            using (d) return owner != null ? d.ShowDialog(owner) : d.ShowDialog();
        }
    }

    static Button BigButton(string text, int x, int y, int w, int h, bool main) {
        return new RoundButton { Text = text, Left = x, Top = y, Width = w, Height = h, Main = main,
                                 Font = UiFont(main ? 17 : 11, FontStyle.Bold), ForeColor = main ? Ink : Cream };
    }

    // a button with round corners drawn over the window's picture: gold for the main one, else dark edged in gold;
    // lighter under the mouse, a light edge when chosen with the keyboard
    // a controller button has been pressed in the launcher: the chosen button shows its light edge from then on (Windows
    // shows it only after a key press, so with a controller the choice was there but couldn't be seen: Shagg 2026-11-27)
    static bool PadUsed;
    // the main window shown at once, its fade-in cut short: before a message box at start (review 2026-11-28)
    static Action RevealNow = () => { };
    // Button icons (Shagg 2026-11-28): Kenney's Input Prompts (CC0), in glyphs\<family>\ beside the launcher, each file
    // named for the Xbox button in the same place (glyphs\switch\a.png is the Switch's B, at the bottom). The family
    // is the game's own setting, [input] button_prompts ("Button pictures", also in the in-game menu); on automatic,
    // the controller's: a Sony pad shows PlayStation's, a Nintendo one Switch's, any other Xbox's
    static string IconsChoice = "auto";   // as the setting: auto, original, xbox, playstation, nintendo
    static string padFamily = "xbox";
    static DateTime padFamilyAt = DateTime.MinValue;
    // the family of the controllers plugged in now (looked at most every 2 s): a PlayStation or Nintendo game
    // controller among Windows' joysticks (winmm: game controllers only, USB or Bluetooth), by its maker's id, Sony
    // 054C, Nintendo 057E; else Xbox (review 2026-11-28: raw input missed Bluetooth pads and took any Sony device)
    static string PadFamily() {
        if (IconsChoice == "playstation") return "playstation";
        if (IconsChoice == "nintendo") return "switch";
        if (IconsChoice != "auto") return "xbox";
        if ((DateTime.UtcNow - padFamilyAt).TotalSeconds < 2) return padFamily;
        padFamilyAt = DateTime.UtcNow;
        string found = "xbox";
        foreach (var j in JoyPads()) {
            if (j.Maker == 0x054C) { found = "playstation"; break; }
            if (j.Maker == 0x057E) found = "switch";
        }
        padFamily = found;
        return found;
    }
    static readonly Dictionary<string, Image> glyphCache = new Dictionary<string, Image>();
    // the icon of a button ("a", "b", "x", "y", "lb", "rb", "lt", "rt", "ls", "rs", "start", "back") for the family; null if missing
    static Image Glyph(string family, string button) {
        string key = family + "/" + button;
        Image img;
        if (glyphCache.TryGetValue(key, out img)) return img;
        img = null;
        try {
            string f = Path.Combine(Root, "glyphs", family, button + ".png");
            if (File.Exists(f)) using (var s = new MemoryStream(File.ReadAllBytes(f))) using (var src = Image.FromStream(s)) img = new Bitmap(src);
        } catch (Exception) { }
        glyphCache[key] = img;
        return img;
    }
    // a button's name on that family's controllers (the game's setting stays the Xbox one: "A", "RB"...)
    static string PadButtonName(string family, string v) {
        if (IconsChoice == "original" && v == "RB") return T("Black");   // the original controller's names (review 2026-11-28)
        if (IconsChoice == "original" && v == "LB") return T("White");
        string[] xb = { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS" };
        string[] ps = { "Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "L3", "R3" };
        string[] sw = { "B", "A", "Y", "X", "L", "R", "ZL", "ZR", "L stick click", "R stick click" };
        int i = Array.IndexOf(xb, v);
        if (i < 0) return null;
        if (family == "playstation") return T(ps[i]);
        if (family == "switch") return i >= 8 ? T(sw[i]) : sw[i];
        return i >= 8 ? (i == 8 ? T("Left stick click") : T("Right stick click")) : v;
    }
    // a controller-button list drawn with each button's icon and its name on the controller in use
    static void PadIcons(ComboBox cb) {
        cb.DrawMode = DrawMode.OwnerDrawFixed;
        cb.ItemHeight = 22;
        cb.DrawItem += (s, e) => {
            if (e.Index < 0) return;
            var ch = (Choice)cb.Items[e.Index];
            bool sel = (e.State & DrawItemState.Selected) != 0 && (e.State & DrawItemState.ComboBoxEdit) == 0;
            using (var bg = new SolidBrush(sel ? Color.FromArgb(90, 64, 20) : Color.FromArgb(34, 27, 20))) e.Graphics.FillRectangle(bg, e.Bounds);
            string fam = PadFamily();
            string name = PadButtonName(fam, ch.Value) ?? ch.ToString();
            int x = e.Bounds.Left + 4;
            Image g = ch.Value == "none" ? null : Glyph(fam, ch.Value.ToLowerInvariant());
            if (g != null) {
                int h = e.Bounds.Height - 2;
                e.Graphics.InterpolationMode = InterpolationMode.HighQualityBicubic;
                e.Graphics.DrawImage(g, new Rectangle(x, e.Bounds.Top + 1, h, h));
                x += h + 6;
            }
            TextRenderer.DrawText(e.Graphics, name, cb.Font, new Rectangle(x, e.Bounds.Top, e.Bounds.Right - x, e.Bounds.Height), Cream,
                                  TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
        };
    }
    // a page of headed sections shown one at a time: a button for each along the top (the chosen one gold), the headings
    // themselves taken out. Each section's rows move up under the buttons
    static void DeviceSections(Panel p, string[] heads, ToolTip tt) {
        var head = new Label[heads.Length];
        for (int i = 0; i < heads.Length; i++)
            foreach (Control c in p.Controls) { var l = c as Label; if (l != null && l.ForeColor == GoldLight && l.Text == heads[i].ToUpperInvariant()) head[i] = l; }
        foreach (var h in head) if (h == null) return;   // a heading not found: left as it is
        var group = new List<Control>[heads.Length];
        for (int i = 0; i < heads.Length; i++) {
            int top = head[i].Top, next = int.MaxValue;
            foreach (var h in head) if (h.Top > top && h.Top < next) next = h.Top;
            group[i] = new List<Control>();
            foreach (Control c in p.Controls) if (Array.IndexOf(head, c) < 0 && c.Top > top && c.Top < next) group[i].Add(c);
        }
        for (int i = 0; i < heads.Length; i++)   // moved only once every group is found (a moved row could fall in another's range)
            foreach (Control c in group[i]) c.Top = c.Top - (head[i].Top + 32) + 62;
        foreach (var h in head) p.Controls.Remove(h);
        int gap = 8, bw = (p.Width - 2 * ColX - SystemInformation.VerticalScrollBarWidth - 2 * gap) / heads.Length;
        var btn = new Button[heads.Length];
        Action<int> pick = null;
        for (int i = 0; i < heads.Length; i++) {
            int n = i;
            btn[i] = BigButton(heads[i], ColX + i * (bw + gap), 12, bw, 38, false);
            btn[i].Font = UiFont(10, FontStyle.Bold);
            btn[i].Click += (s, e) => pick(n);
            p.Controls.Add(btn[i]);
        }
        pick = n => {
            Form fm = p.FindForm();
            Action change = () => {
                p.AutoScrollPosition = Point.Empty;   // the rows' places are counted from the top
                for (int i = 0; i < heads.Length; i++) {
                    foreach (Control c in group[i]) c.Visible = i == n;
                    var rb = btn[i] as RoundButton;
                    if (rb != null) { rb.Main = i == n; rb.ForeColor = i == n ? Ink : Cream; rb.Invalidate(); }
                }
            };
            if (fm != null) Frozen(fm, change); else change();
        };
        int first;   // XBE_LAUNCHER_DEVICE=n: opens on that one (a build job's screenshots)
        if (!int.TryParse(Environment.GetEnvironmentVariable("XBE_LAUNCHER_DEVICE") ?? "", out first) || first < 0 || first >= heads.Length) first = 0;
        pick(first);
    }
    // a section of one page (its heading's rows, up to the next heading) moved into another at atY, the rows there and
    // below moved down to make room; the first page closes the gap. The heading itself stays out (the other page has one)
    static void MoveSection(Panel from, string heading, Panel to, int atY) {
        string want = heading.ToUpperInvariant();
        Label head = null; int next = int.MaxValue;
        foreach (Control c in from.Controls) { var l = c as Label; if (l != null && l.ForeColor == GoldLight && l.Text == want) head = l; }
        if (head == null) return;
        foreach (Control c in from.Controls) { var l = c as Label; if (l != null && l != head && l.ForeColor == GoldLight && l.Top > head.Top && l.Top < next) next = l.Top; }
        int last = 0;
        var seg = new List<Control>();
        foreach (Control c in from.Controls) if (c != head && c.Top > head.Top && c.Top < next) { seg.Add(c); last = Math.Max(last, c.Bottom); }
        if (seg.Count == 0) return;
        int segTop = head.Top + 32, h = (next == int.MaxValue ? last + 4 : next) - segTop;
        foreach (Control c in to.Controls) if (c.Top >= atY) c.Top += h;
        foreach (Control c in seg) { from.Controls.Remove(c); c.Top = c.Top - segTop + atY; to.Controls.Add(c); }
        from.Controls.Remove(head);
        int gap = (next == int.MaxValue ? last + 4 : next) - head.Top;
        foreach (Control c in from.Controls) if (c.Top >= head.Top) c.Top -= gap;
    }
    // a change made with the window's drawing held, then drawn once, whole: a page's rows showed one by one over the
    // old page when the tabs changed (Shagg 2026-11-27 "very visually glitchy")
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, int msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] static extern bool RedrawWindow(IntPtr h, IntPtr rect, IntPtr rgn, uint flags);
    static void Frozen(Control w, Action change) {
        if (!w.IsHandleCreated || !w.Visible) { change(); return; }
        SendMessage(w.Handle, 0x000B, IntPtr.Zero, IntPtr.Zero);   // WM_SETREDRAW off
        try { change(); }
        finally {
            SendMessage(w.Handle, 0x000B, new IntPtr(1), IntPtr.Zero);
            // no erase first: the window draws off screen (Composite) and is put up whole (an erase made it flicker)
            RedrawWindow(w.Handle, IntPtr.Zero, IntPtr.Zero, 0x0001 | 0x0080 | 0x0100);   // invalidate, all children, now
        }
    }
    // the whole window, its rows and boxes too, drawn off screen and shown when done (WS_EX_COMPOSITED): no flicker on
    // a page change (Shagg 2026-11-27 "Changing tabs would make the launcher flicker"). Not under Wine, which draws it badly
    [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr h, int i);
    [DllImport("user32.dll")] static extern int SetWindowLong(IntPtr h, int i, int v);
    static void Composite(Form f) {
        if (OnWine()) return;
        try { SetWindowLong(f.Handle, -20, GetWindowLong(f.Handle, -20) | 0x02000000); } catch (Exception) { }
    }
    class RoundButton : Button {
        public bool Main;
        bool hover, down;
        public RoundButton() {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer |
                     ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
            FlatStyle = FlatStyle.Flat;
            FlatAppearance.BorderSize = 0;
            Cursor = Cursors.Hand;
        }
        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = false; down = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnPaint(PaintEventArgs e) {
            var g = e.Graphics;
            if (Parent != null) {  // the window's picture behind the corners
                var st = g.Save();
                g.TranslateTransform(-Left, -Top);
                using (var pe = new PaintEventArgs(g, new Rectangle(Left, Top, Width, Height))) InvokePaintBackground(Parent, pe);
                g.Restore(st);
            }
            g.SmoothingMode = SmoothingMode.AntiAlias;
            Color fill = Main ? (down ? Gold : hover ? GoldLight : Gold)
                              : (down ? Color.FromArgb(240, 26, 20, 14) : hover ? Color.FromArgb(240, 62, 48, 28) : Color.FromArgb(230, 34, 27, 20));
            var r = new Rectangle(1, 1, Width - 3, Height - 3);
            using (var path = Rounded(r, Math.Min(Height / 2 - 1, 16))) {
                using (var b = new SolidBrush(fill)) g.FillPath(b, path);
                using (var pen = new Pen(Focused && (ShowFocusCues || PadUsed) ? (Main ? Cream : GoldLight) : Main ? Color.FromArgb(180, 120, 20) : Gold, Focused && (ShowFocusCues || PadUsed) ? 3f : 1.5f)) g.DrawPath(pen, path);
            }
            TextRenderer.DrawText(g, Text, Font, ClientRectangle, ForeColor, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine);
        }
    }

    // the game files: a folder named for the version beside the launcher, else the project's own
    static string GameFolder(bool us) {
        string game = us ? Path.Combine(Root, "game-us") : Path.Combine(Root, "game-jp");
        if (!Directory.Exists(game)) game = us ? Path.Combine(Root, @"games\xbox-us\crimson-skies") : Path.Combine(Root, "assets");
        if (!Directory.Exists(game)) game = Root;
        // a closing \" would be read as a quote (review); a drive's root keeps its \ (D: alone is that drive's current
        // folder), with a . after it so it doesn't end the argument
        if (game.Length <= 3) return game.EndsWith("\\") ? game + "." : game;
        return game.TrimEnd('\\');
    }

    // ---- the window ----
    class Choice { public string Label, Value; public Choice(string l, string v) { Label = T(l); Value = v; } public override string ToString() { return Label; } }

    // the main window's columns (Main sets them; the rows go down from y)
    static int ColX = 16, LabW = 170, CtlW = 250, RowH = 32;
    static ComboBox Combo(Control parent, ref int y, string label, Choice[] items, string current, string tip, ToolTip tt) {
        var lab = new Label { Text = label, Left = ColX, Top = y + 3, Width = LabW, Height = RowH - 4, ForeColor = Cream, BackColor = Color.Transparent };
        var cb = new ComboBox { Left = ColX + LabW, Top = y, Width = CtlW, DropDownStyle = ComboBoxStyle.DropDownList,
                                BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream, FlatStyle = FlatStyle.Flat, DropDownWidth = 300 };
        cb.Items.AddRange(items);
        cb.SelectedIndex = 0;
        bool found = false;
        for (int i = 0; i < items.Length; i++) if (items[i].Value == current) { cb.SelectedIndex = i; found = true; }
        if (!found && !string.IsNullOrEmpty(current)) cb.SelectedIndex = cb.Items.Add(new Choice(current, current));   // set by hand: kept (review)
        tt.SetToolTip(lab, tip); tt.SetToolTip(cb, tip);
        parent.Controls.Add(lab); parent.Controls.Add(cb);
        y += RowH;
        return cb;
    }

    static string Val(ComboBox c) { return ((Choice)c.SelectedItem).Value; }

    static Choice[] C(params string[] lv) {
        var r = new Choice[lv.Length / 2];
        for (int i = 0; i < r.Length; i++) r[i] = new Choice(lv[i * 2], lv[i * 2 + 1]);
        return r;
    }

    static NumericUpDown Num(Control parent, ref int y, string label, int min, int max, decimal cur, int places, decimal step, string tip, ToolTip tt) {
        var lab = new Label { Text = label, Left = ColX, Top = y + 4, Width = LabW, Height = 28, ForeColor = Cream, BackColor = Color.Transparent };
        var n = new NumericUpDown { Left = ColX + LabW, Top = y, Width = 110, Minimum = min, Maximum = max, DecimalPlaces = places, Increment = step,
                                    BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream };
        n.Value = Math.Max(min, Math.Min(max, cur));
        tt.SetToolTip(lab, tip); tt.SetToolTip(n, tip);
        parent.Controls.Add(lab); parent.Controls.Add(n);
        y += 36;
        return n;
    }

    static decimal Dec(string v, decimal def) {
        decimal d;
        return decimal.TryParse(v, NumberStyles.Float, CultureInfo.InvariantCulture, out d) ? d : def;
    }

    static readonly HashSet<string> Defaults = new HashSet<string> { "window.background_input", "keyboard.enabled", "graphics.smooth_2d", "graphics.movie_subtitles", "keyboard.mouse_menus" };
    static string OnOff(string v) { return v == "true" ? "true" : "false"; }

    // the second page: settings the game has that the main window leaves out
    // ---- Report a problem (Athelas 1.1.3 / 1.8.4, COGBox 0.4.2): one zip with what a report needs, made here and
    // never sent anywhere. The Windows user name and PC name are taken out of every text file in it; a crash dump (a
    // memory snapshot, which can't be cleaned that way) goes in only if the player says yes. ----
    // where problem reports are filed, once the project is public; empty: the zip is shown in its folder only
    static readonly string ReportUrl = "https://github.com/Shagg88/SkyRoad/issues";

    [StructLayout(LayoutKind.Sequential)]
    class MemoryStatus {
        public uint Length = 64, Load; public ulong Total, Avail, TotalPage, AvailPage, TotalVirtual, AvailVirtual, AvailExtended;
    }
    [DllImport("kernel32.dll")] static extern bool GlobalMemoryStatusEx([In, Out] MemoryStatus m);

    // review 2026-11-14: names and paths in any form (the profile folder, its short 8.3 form, any C:\Users\<name>,
    // Wine / Proton / CrossOver's /home/<name> and /Users/<name>, a work OneDrive's company), the PC and domain name as
    // whole words (4 letters or more, so short or common names don't wreck the logs), and internet addresses (local
    // network ones, 10.x / 192.168.x / 172.16-31.x / 127.x, are kept: they help with system link problems)
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern uint GetShortPathNameW(string longPath, System.Text.StringBuilder shortPath, uint size);
    static List<KeyValuePair<System.Text.RegularExpressions.Regex, string>> scrubbers;
    static string Scrub(string text) {
        if (scrubbers == null) {
            var rx = new List<KeyValuePair<System.Text.RegularExpressions.Regex, string>>();
            Action<string, string> add = (pattern, with) => rx.Add(new KeyValuePair<System.Text.RegularExpressions.Regex, string>(
                new System.Text.RegularExpressions.Regex(pattern, System.Text.RegularExpressions.RegexOptions.IgnoreCase | System.Text.RegularExpressions.RegexOptions.CultureInvariant), with));
            var paths = new List<string>();
            try {
                string prof = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
                if (prof.Length > 3) {
                    paths.Add(prof);
                    var sb = new System.Text.StringBuilder(520);
                    if (GetShortPathNameW(prof, sb, 520) > 0 && sb.ToString() != prof) paths.Add(sb.ToString());
                }
            } catch (Exception) { }
            foreach (string p in paths) {
                add(System.Text.RegularExpressions.Regex.Escape(p), @"C:\Users\<user>");
                add(System.Text.RegularExpressions.Regex.Escape(p.Replace('\\', '/')), "C:/Users/<user>");
            }
            add(@"([a-z]:[\\/]+(?:users|documents and settings)[\\/]+)[^\\/:*?""<>|\r\n\t\[\](),;']+", "$1<user>");
            add(@"((?<![\w.~-])(?:[a-z]:)?[\\/]+(?:home|Users)[\\/]+)[^\\/:*?""<>|\r\n\t\[\](),;']+", "$1<user>");   // names with spaces too (review)
            add(@"(OneDrive - )[^\\/:*?""<>|\r\n]+", "$1<organisation>");
            var names = new List<string>();
            try {
                names.Add(Environment.UserName); names.Add(Environment.MachineName); names.Add(Environment.UserDomainName);
                foreach (string p in paths) names.Add(Path.GetFileName(p.TrimEnd('\\')));
            } catch (Exception) { }
            foreach (string n in names)
                if (!string.IsNullOrEmpty(n) && n.Length >= 4)
                    add(@"(?<![\p{L}\p{N}_])" + System.Text.RegularExpressions.Regex.Escape(n) + @"(?![\p{L}\p{N}_])", "<user>");
            // IPv4 outside the local ranges, and global IPv6 (2xxx: / 3xxx:)
            add(@"(?<![\d.])(?!(?:10|127)\.)(?!192\.168\.)(?!172\.(?:1[6-9]|2\d|3[01])\.)(?!0\.0\.0\.0)(?!169\.254\.)(?!255\.)(?!2(?:2[4-9]|3\d)\.)(?:25[0-5]|2[0-4]\d|1?\d?\d)(?:\.(?:25[0-5]|2[0-4]\d|1?\d?\d)){3}(?![\d.]*\d)", "<address>");
            add(@"(?<![0-9a-f:])[23][0-9a-f]{3}:[0-9a-f]{0,4}:[0-9a-f:]{2,}(?![0-9a-f:])", "<address>");
            scrubbers = rx;
        }
        foreach (var r in scrubbers) text = r.Key.Replace(text, r.Value);
        return text;
    }

    // a text file as the game or launcher wrote it: UTF-8 when it reads as UTF-8, else Windows' own code page (so
    // a name with accents in an older log still matches); only the last 4 MB of a long one
    static string ReadTextTail(string file) {
        using (var fs = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) {
            long start = Math.Max(0, fs.Length - (4L << 20));
            fs.Seek(start, SeekOrigin.Begin);
            var buf = new byte[fs.Length - start];
            int got = 0, n;
            while (got < buf.Length && (n = fs.Read(buf, got, buf.Length - got)) > 0) got += n;
            int from = 0;   // a start part way into a letter: its loose bytes skipped (review)
            while (start > 0 && from < 3 && from < got && (buf[from] & 0xC0) == 0x80) from++;
            string text;
            try { text = new System.Text.UTF8Encoding(false, true).GetString(buf, from, got - from); }
            catch (System.Text.DecoderFallbackException) { text = System.Text.Encoding.Default.GetString(buf, from, got - from); }
            if (text.Length > 0 && text[0] == '\uFEFF') text = text.Substring(1);
            return start > 0 ? "[... the start of this file left out: it was over 4 MB]\n" + text : text;
        }
    }

    // a file name not yet taken in a folder: name, name-2, name-3...
    static string Unused(string dir, string name, string ext) {
        string f = Path.Combine(dir, name + ext);
        for (int i = 2; File.Exists(f) || File.Exists(f + ".incomplete") || File.Exists(f + ".tmp"); i++) f = Path.Combine(dir, name + "-" + i + ext);
        return f;
    }

    static string PcDescription() {
        var o = new System.Text.StringBuilder();
        o.AppendLine("Crimson Skies problem report, " + DateTime.Now.ToString("yyyy-MM-dd HH:mm"));
        o.AppendLine("Windows: " + (WindowsName() ?? Environment.OSVersion.VersionString) + (Environment.Is64BitOperatingSystem ? ", 64-bit" : "") + (OnWine() ? ", under Wine / Proton / CrossOver" : ""));
        try {
            using (var k = Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"HARDWARE\DESCRIPTION\System\CentralProcessor\0"))
                if (k != null) o.AppendLine("Processor: " + ((k.GetValue("ProcessorNameString") as string) ?? "?").Trim() + ", " + Environment.ProcessorCount + " threads");
        } catch (Exception) { }
        try { var m = new MemoryStatus(); if (GlobalMemoryStatusEx(m)) o.AppendLine("Memory: " + ((m.Total >> 20) / 1024.0).ToString("0.#", CultureInfo.InvariantCulture) + " GB"); } catch (Exception) { }
        try {
            var dd = new DisplayDevice(); dd.cb = Marshal.SizeOf(dd);
            var seen = new List<string>();
            for (uint i = 0; EnumDisplayDevicesW(null, i, ref dd, 0); i++, dd.cb = Marshal.SizeOf(dd))
                if (!seen.Contains(dd.DeviceString)) { seen.Add(dd.DeviceString); o.AppendLine("Graphics: " + dd.DeviceString); }
        } catch (Exception) { }
        try { foreach (var sc in Screen.AllScreens) o.AppendLine("Screen: " + sc.Bounds.Width + "x" + sc.Bounds.Height + (sc.Primary ? " (main)" : "")); } catch (Exception) { }
        o.AppendLine("Launcher folder: " + Root);
        // settings that are new or still being tested: a report should say they were on
        var notes = new List<string>();
        if (Get("graphics", "renderer", "0") == "1") notes.Add("Vulkan");
        string upNote = Get("graphics", "upscaler", "0");
        if (upNote != "0" && upNote != "3") notes.Add("upscaler " + upNote);   // 3 (XeSS) reads as off
        string fgNote = Get("graphics", "frame_generation", "off");
        if (fgNote != "off" && fgNote != "0" && fgNote != "false") notes.Add("frame generation");   // the game writes "off" / "on" (review 2026-11-28)
        if (Get("graphics", "live_upscale", "false") == "true") notes.Add("live AI upscaling");
        string hu = Get("network", "host_upload", "0").Trim();
        if (hu.Length > 0 && hu != "0") notes.Add("host upload " + hu);
        if (Get("network", "us_compatible", "false") == "true") notes.Add("play with the US version");
        o.AppendLine("Settings worth knowing: " + (notes.Count > 0 ? string.Join(", ", notes.ToArray()) : "none"));
        return o.ToString();
    }

    static void ReportProblem(Form owner) {
        string tmp = null;
        try {
            var exeDirs = new[] { Root, Path.Combine(Root, @"out\build\release") };
            var logs = new List<FileInfo>();
            var dumps = new List<FileInfo>();
            foreach (string d in exeDirs) {
                if (Directory.Exists(Path.Combine(d, "logs"))) logs.AddRange(new DirectoryInfo(Path.Combine(d, "logs")).GetFiles("*.log"));
                if (Directory.Exists(Path.Combine(d, "CrashDumps"))) dumps.AddRange(new DirectoryInfo(Path.Combine(d, "CrashDumps")).GetFiles("*.dmp"));
            }
            logs.Sort((a, b) => b.LastWriteTimeUtc.CompareTo(a.LastWriteTimeUtc));
            dumps.Sort((a, b) => b.LastWriteTimeUtc.CompareTo(a.LastWriteTimeUtc));
            bool dump = false;
            if (dumps.Count > 0 && dumps[0].Length < 200L << 20)
                dump = MessageBox.Show(owner, T("Add the newest crash file (") + dumps[0].LastWriteTime.ToString("d MMM HH:mm") + T(")?\n\nIt helps find a crash, but it is a snapshot of the game's memory: your Windows user name, PC name, network addresses and anything else the game had in memory are in it, and can't be taken out the way they are from the logs. Only say yes if you're happy to share that."),
                                       T("Report a problem"), MessageBoxButtons.YesNo, MessageBoxIcon.Question, MessageBoxDefaultButton.Button2) == DialogResult.Yes;
            string dir = Path.Combine(Root, "Reports");
            Directory.CreateDirectory(dir);
            string zip = Unused(dir, "CrimsonSkies-report-" + DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss"), ".zip");
            tmp = zip + ".tmp";   // only named .zip once everything is in it (review)
            var skipped = new List<string>();
            using (var z = ZipFile.Open(tmp, ZipArchiveMode.Create)) {
                Action<string, string> Text = (name, text) => {
                    using (var w = new StreamWriter(z.CreateEntry(Scrub(name)).Open())) w.Write(Scrub(text));
                };
                Text("pc.txt", PcDescription());
                for (int i = 0; i < logs.Count && i < 3; i++) {
                    // the two log folders (beside the launcher, beside a build) can hold logs of one name (review)
                    string from = string.Equals(logs[i].Directory.Parent.FullName.TrimEnd('\\'), Root.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase) ? "" : "build-";
                    try { Text("logs/" + from + logs[i].Name, ReadTextTail(logs[i].FullName)); }
                    catch (IOException) { skipped.Add(logs[i].Name); }
                    catch (UnauthorizedAccessException) { skipped.Add(logs[i].Name); }
                }
                foreach (string f in new[] { SettingsPath, VersionIni, LauncherIni })
                    if (File.Exists(f)) {
                        try {
                            string t = ReadTextTail(f);
                            // friends' and this PC's addresses taken out of the settings (review)
                            t = System.Text.RegularExpressions.Regex.Replace(t, @"(?m)^(\s*(?:join_ip|interface_ip|online_join|[a-z_]*_ip|[a-z_]*address[a-z_]*)\s*=\s*).*$", "$1\"<removed>\"");
                            Text(Path.GetFileName(f), t);
                        } catch (IOException) { skipped.Add(Path.GetFileName(f)); }
                        catch (UnauthorizedAccessException) { skipped.Add(Path.GetFileName(f)); }
                    }
                if (skipped.Count > 0) Text("left-out.txt", T("These couldn't be read (another program had them open): ") + string.Join(", ", skipped.ToArray()));
                if (dump) z.CreateEntryFromFile(dumps[0].FullName, "CrashDumps/crash.dmp");
            }
            File.Move(tmp, zip);
            tmp = null;
            Process.Start("explorer.exe", "/select,\"" + zip + "\"");
            if (ReportUrl.Length > 0) Process.Start(ReportUrl);
            MessageBox.Show(owner, T("Your report is ready:\n") + Path.GetFileName(zip) + T("\n\nIt has the newest logs, your settings and a description of this PC, with your user name, PC name and internet addresses taken out. Nothing was sent: attach it where you report the problem, and say what happened."),
                            T("Report a problem"));
        } catch (Exception e) {
            if (tmp != null) try { if (File.Exists(tmp)) File.Move(tmp, tmp.Substring(0, tmp.Length - 4) + ".incomplete"); } catch (Exception) { }
            MessageBox.Show(owner, T("The report couldn't be made: ") + e.Message, T("Report a problem"));
        }
    }

    // ---- save backups (Athelas 1.7.0, COGBox 0.4.0): the game's saves (the hdd folder beside the game) zipped into
    // Backups; a restore first puts the saves there now aside (moved, never deleted) and zips them too ----
    static string GameExeDir() {
        foreach (string d in new[] { Root, Path.Combine(Root, @"out\build\release") })
            if (File.Exists(Path.Combine(d, "CrimsonSkies.exe")) || File.Exists(Path.Combine(d, "CrimsonSkiesUS.exe"))) return d;
        return Root;
    }

    // "Played\n3 h 12 min" from the game's play_time.txt (seconds); null before the first minute
    static string PlayTimeText() {
        try {
            string file = Path.Combine(GameExeDir(), "play_time.txt");
            long sec;
            if (!File.Exists(file) || !long.TryParse(File.ReadAllText(file).Trim(), out sec) || sec < 60) return null;
            long h = sec / 3600, m = sec / 60 % 60;
            return T("Played") + "\n" + (h > 0 ? h + T(" h ") : "") + m + T(" min");
        } catch (Exception) { return null; }
    }

    // the shader cache set aside in _old-files (Shagg's rule: nothing deleted); the game makes it again as it plays
    static void ClearShaders(Form owner) {
        if (GameRunning()) { MessageBox.Show(owner, T("Close the game first."), T("Clear shaders")); return; }
        string dir = Path.Combine(GameExeDir(), "shadercache");
        if (!Directory.Exists(dir) || Directory.GetFileSystemEntries(dir).Length == 0) { MessageBox.Show(owner, T("There are no saved shaders to clear."), T("Clear shaders")); return; }
        try {
            string to = Path.Combine(Root, "_old-files", "shadercache-" + DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss"));
            Directory.CreateDirectory(Path.GetDirectoryName(to));
            Directory.Move(dir, to);
            MessageBox.Show(owner, T("The saved shaders were moved to _old-files. The game makes them again as you play, so the first minutes may stutter a little."), T("Clear shaders"));
        } catch (Exception ex) { MessageBox.Show(owner, T("The shaders could not be moved: ") + ex.Message, T("Clear shaders")); }
    }

    // the graphics card's name and memory, from Windows' own record of its display drivers (no WMI, nothing sent)
    static void GpuInfo(out string name, out long bytes) {
        name = ""; bytes = 0;
        try {
            using (var cls = Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}")) {
                if (cls == null) return;
                foreach (string sub in cls.GetSubKeyNames()) {
                    if (sub.Length != 4) continue;
                    using (var k = cls.OpenSubKey(sub)) {
                        if (k == null) continue;
                        object mem = k.GetValue("HardwareInformation.qwMemorySize") ?? k.GetValue("HardwareInformation.MemorySize");
                        long b = 0;
                        if (mem is long) b = (long)mem;
                        else if (mem is int) b = (uint)(int)mem;
                        else if (mem is byte[] && ((byte[])mem).Length >= 4) b = ((byte[])mem).Length >= 8 ? BitConverter.ToInt64((byte[])mem, 0) : BitConverter.ToUInt32((byte[])mem, 0);
                        if (b > bytes) { bytes = b; name = (k.GetValue("DriverDesc") as string) ?? ""; }
                    }
                }
            }
        } catch (Exception) { }
    }

    static string PcSummary() {
        string name; long bytes;
        GpuInfo(out name, out bytes);
        var sc = Screen.PrimaryScreen.Bounds;
        return (name.Length > 0 ? name : T("Graphics card not found")) + (bytes > 0 ? ", " + (bytes >> 20) / 1024.0f + " GB" : "") + "\n" + sc.Width + "x" + sc.Height;
    }

    // 0 Original, 1 Balanced, 2 High, 3 Ultra: by the graphics card's memory, one step down on a 4K screen
    static int RecommendedPreset() {
        string name; long bytes;
        GpuInfo(out name, out bytes);
        long gb = bytes >> 30;
        int p = gb >= 10 ? 3 : gb >= 6 ? 2 : 1;
        if (Screen.PrimaryScreen.Bounds.Height >= 2000 && p > 1) p--;
        return p;
    }

    // a JSON string's value with its escapes (\n, \", \uXXXX), from the quote after "key":
    static string JsonText(string json, string key, int from, out int end) {
        end = -1;
        int k = json.IndexOf("\"" + key + "\"", from, StringComparison.Ordinal);
        if (k < 0) return null;
        int c = json.IndexOf(':', k);
        int i = c + 1;
        while (i < json.Length && char.IsWhiteSpace(json[i])) i++;
        if (i >= json.Length || json[i] != '"') { end = i; return null; }
        var sb = new StringBuilder();
        for (i++; i < json.Length; i++) {
            char ch = json[i];
            if (ch == '"') { end = i; return sb.ToString(); }
            if (ch != '\\' || i + 1 >= json.Length) { sb.Append(ch); continue; }
            char e = json[++i];
            if (e == 'n') sb.Append('\n'); else if (e == 'r') { } else if (e == 't') sb.Append('\t');
            else if (e == 'u' && i + 4 < json.Length) { sb.Append((char)Convert.ToInt32(json.Substring(i + 1, 4), 16)); i += 4; }
            else sb.Append(e);
        }
        return null;
    }

    // a WebClient that gives up after 8 s (What's new runs on the window's thread - review)
    class TimedWebClient : WebClient {
        protected override WebRequest GetWebRequest(Uri u) { var r = base.GetWebRequest(u); r.Timeout = 8000; return r; }
    }

    // What's new (Shagg 2026-11-26, as Athelas): every release's notes from this project's GitHub page
    static void WhatsNew(Form owner) {
        string text = null;
        if (UpdateRepo.Length > 0) {
            try {
                ServicePointManager.SecurityProtocol = (SecurityProtocolType)3072;
                using (var w = new TimedWebClient()) {
                    w.Headers.Add("User-Agent", "CrimsonSkies-Launcher");
                    w.Encoding = Encoding.UTF8;
                    string json = w.DownloadString("https://api.github.com/repos/" + UpdateRepo + "/releases?per_page=20");
                    var sb = new StringBuilder();
                    for (int at = 0; ; ) {
                        int end;
                        int k = json.IndexOf("\"tag_name\"", at, StringComparison.Ordinal);
                        if (k < 0) break;
                        string tag = JsonText(json, "tag_name", k, out end);
                        int next = json.IndexOf("\"tag_name\"", k + 1, StringComparison.Ordinal);
                        string body = null;
                        int b = json.IndexOf("\"body\"", k, StringComparison.Ordinal);
                        if (b >= 0 && (next < 0 || b < next)) body = JsonText(json, "body", b, out end);
                        if (tag != null) sb.Append("== " + tag + " ==\r\n" + (body ?? "").Replace("\r\n", "\n").Replace("\n", "\r\n") + "\r\n\r\n");
                        at = k + 1;
                    }
                    if (sb.Length > 0) text = sb.ToString();
                }
            } catch (Exception) { }
        }
        if (text == null) text = T("The release notes couldn't be fetched (no internet, or no release yet). They are on the project's GitHub page.");
        using (var d = new Form { Text = T("What's new"), Width = 720, Height = 560, StartPosition = FormStartPosition.CenterParent, BackColor = Color.FromArgb(34, 27, 20),
                                  FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false, MinimizeBox = false, Tag = "msgbox" }) {
            var box = new TextBox { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, Dock = DockStyle.Fill, Text = text,
                                    BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream, BorderStyle = BorderStyle.None, Font = UiFont(10, FontStyle.Regular) };
            var ok = new Button { Text = T("OK"), Dock = DockStyle.Bottom, Height = 36, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat, DialogResult = DialogResult.OK };
            d.Controls.Add(box); d.Controls.Add(ok); d.AcceptButton = ok; d.CancelButton = ok;
            d.Shown += (s, e) => { box.SelectionStart = 0; box.SelectionLength = 0; ok.Focus(); };
            d.ShowDialog(owner);
        }
    }

    // mods\<folder>\mod.ini, [Mod]: Name, Version, Author, Description, Requires, Enabled (as COGBox's)
    static Dictionary<string, string> ModInfo(string dir) {
        var d = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        try {
            string ini = Path.Combine(dir, "mod.ini");
            if (!File.Exists(ini)) return d;
            bool inMod = false;
            foreach (string raw in File.ReadAllLines(ini)) {
                string l = raw.Trim();
                if (l.StartsWith("[")) { inMod = l.Equals("[Mod]", StringComparison.OrdinalIgnoreCase); continue; }
                int eq = l.IndexOf('=');
                if (!inMod || eq <= 0 || l.StartsWith(";") || l.StartsWith("#")) continue;
                string v = l.Substring(eq + 1);
                int sc = v.IndexOf(';');
                if (sc >= 0) v = v.Substring(0, sc);
                d[l.Substring(0, eq).Trim()] = v.Trim();
            }
        } catch (Exception) { }
        return d;
    }

    // how the game ended, in plain words, or null when it ended normally: a crash report written since it started, or
    // the log's last "Exit (N)" not 0, or no exit line at all
    static string GameEndNote(string exeDir, DateTime started) {
        try {
            string dumps = Path.Combine(exeDir, "CrashDumps");
            if (Directory.Exists(dumps))
                foreach (var fi in new DirectoryInfo(dumps).GetFiles("*.dmp"))
                    if (fi.LastWriteTime >= started.AddSeconds(-2))
                        return T("The game closed unexpectedly (it crashed). A crash report was saved: \"Report a problem\" on the More page puts it with the logs in one zip to send.");
            string log = Path.Combine(exeDir, "logs", "crimsonskies.log");
            if (!File.Exists(log) || File.GetLastWriteTime(log) < started) return null;   // nothing to judge by
            string last = null;
            using (var fs = new FileStream(log, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            using (var r = new StreamReader(fs)) {
                string l;
                while ((l = r.ReadLine()) != null) if (l.Contains("Exit (")) last = l;
            }
            if (last == null) return T("The game closed without saying why (it may have been stopped from outside, or crashed without a report).");
            int a = last.IndexOf("Exit (") + 6, b = last.IndexOf(')', a);
            int code;
            if (b > a && int.TryParse(last.Substring(a, b - a), out code) && code != 0)
                return T("The game stopped with an error (code ") + code + T("). The log says more.");
        } catch (Exception) { }
        return null;
    }

    static bool GameRunning() {
        try { return Process.GetProcessesByName("CrimsonSkies").Length + Process.GetProcessesByName("CrimsonSkiesUS").Length > 0; }
        catch (Exception) { return false; }
    }

    // the saves zipped into Backups; the zip's path, or null (and the reason said) when there was nothing to zip.
    // The zip holds a marker, so Restore takes only a save backup (review)
    const string SavesMarker = "crimson-skies-save-backup.txt";
    static string BackUpSaves(Form owner, string label) {
        string hdd = Path.Combine(GameExeDir(), "hdd");
        if (!Directory.Exists(hdd) || Directory.GetFiles(hdd, "*", SearchOption.AllDirectories).Length == 0) {
            MessageBox.Show(owner, T("There are no saves yet: they appear once the game has saved."), T("Back up saves"));
            return null;
        }
        string dir = Path.Combine(Root, "Backups");
        Directory.CreateDirectory(dir);
        string zip = Unused(dir, "CrimsonSkies-saves-" + DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss") + label, ".zip");
        string tmp = zip + ".tmp";
        // each file copied in on its own, so a file another program holds stops the backup with its name instead of
        // leaving a zip that looks whole (Athelas 1.8.1); named .zip only once it is all in
        try {
            using (var z = ZipFile.Open(tmp, ZipArchiveMode.Create)) {
                using (var w = new StreamWriter(z.CreateEntry(SavesMarker).Open()))
                    w.Write(T("Crimson Skies saves (the hdd folder), backed up ") + DateTime.Now.ToString("yyyy-MM-dd HH:mm") + T(" by the launcher. Restore them with Restore saves."));
                foreach (string f in Directory.GetFiles(hdd, "*", SearchOption.AllDirectories))
                    z.CreateEntryFromFile(f, f.Substring(hdd.Length + 1).Replace('\\', '/'));
            }
            File.Move(tmp, zip);
        } catch (Exception) {
            try { if (File.Exists(tmp)) File.Move(tmp, zip + ".incomplete"); } catch (Exception) { }   // never left looking whole
            throw;
        }
        return zip;
    }

    static void BackUpSavesClick(Form owner) {
        if (GameRunning() && MessageBox.Show(owner, T("The game is running: a save it is writing right now could stop the backup. Back up anyway?"), T("Back up saves"),
                                             MessageBoxButtons.YesNo, MessageBoxIcon.Question, MessageBoxDefaultButton.Button2) != DialogResult.Yes) return;
        try {
            string zip = BackUpSaves(owner, "");
            if (zip == null) return;
            Process.Start("explorer.exe", "/select,\"" + zip + "\"");
        } catch (Exception e) { MessageBox.Show(owner, T("The backup couldn't be made: ") + e.Message, T("Back up saves")); }
    }

    // review: the backup is unpacked beside the saves first (hdd.restoring); only when that worked are the saves there
    // now moved aside and the restored ones moved into place, so a failure leaves the saves as they were
    static void RestoreSavesClick(Form owner) {
        if (GameRunning()) { MessageBox.Show(owner, T("Close the game first."), T("Restore saves")); return; }
        string chosen;
        using (var pick = new OpenFileDialog { Filter = T("Save backups (*.zip)|*.zip"), InitialDirectory = Path.Combine(Root, "Backups"), Title = T("Restore saves from a backup") }) {
            if (pick.ShowDialog(owner) != DialogResult.OK) return;
            chosen = pick.FileName;
        }
        string hdd = Path.Combine(GameExeDir(), "hdd");
        string stamp = DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss");
        string staging = hdd + ".restoring-" + stamp;
        string aside = hdd + "-before-restore-" + stamp;
        bool movedAside = false;
        try {
            using (var z = ZipFile.OpenRead(chosen)) {
                if (z.GetEntry(SavesMarker) == null) throw new IOException(T("this zip isn't a save backup made by the launcher"));
                long total = 0;
                foreach (var e in z.Entries) {
                    if (e.FullName.Contains("..") || Path.IsPathRooted(e.FullName) || e.FullName.Contains(":")) throw new IOException(T("this zip isn't a save backup"));
                    total += e.Length;
                }
                if (total > 4L << 30) throw new IOException(T("this zip is far bigger than a save backup"));
                Directory.CreateDirectory(staging);
                foreach (var e in z.Entries) {
                    if (e.FullName == SavesMarker || e.FullName.EndsWith("/")) continue;
                    string to = Path.Combine(staging, e.FullName.Replace('/', '\\'));
                    Directory.CreateDirectory(Path.GetDirectoryName(to));
                    e.ExtractToFile(to, true);
                }
            }
            if (Directory.Exists(hdd)) {
                // the saves there now: zipped, and moved aside (nothing is deleted)
                if (Directory.GetFiles(hdd, "*", SearchOption.AllDirectories).Length > 0) BackUpSaves(owner, "-before-restore");
                Directory.Move(hdd, aside);
                movedAside = true;
            }
            Directory.Move(staging, hdd);
            MessageBox.Show(owner, T("Saves restored from ") + Path.GetFileName(chosen) + T(".\n\nThe saves you had are kept beside them (hdd-before-restore-...) and in Backups."), T("Restore saves"));
        } catch (Exception e) {
            string where = T("your saves are where they were");
            if (movedAside && !Directory.Exists(hdd)) {
                try { Directory.Move(aside, hdd); } catch (Exception) { where = T("your saves are in ") + Path.GetFileName(aside) + T(" beside the game"); }
            }
            // the half-unpacked copy moved out of the way, kept (never deleted)
            if (Directory.Exists(staging)) {
                try { Directory.CreateDirectory(Path.Combine(Root, "_old-files")); Directory.Move(staging, Path.Combine(Root, @"_old-files\restore-failed-" + stamp)); } catch (Exception) { }
            }
            MessageBox.Show(owner, T("The saves couldn't be restored: ") + e.Message + T("\n\nNothing was lost: ") + where + ".", T("Restore saves"));
        }
    }

    // ---- the launcher with a controller (Athelas 1.1.3, COGBox): XInput, read only while a launcher window is in
    // front (it holds no controller, so a game started from here gets them all). D-pad / left stick move through the
    // launcher, to the nearest setting or button that way (Shagg 2026-11-15: they only move); A presses a button,
    // ticks a box, or opens a list (then up / down choose in it, A takes the choice and closes it, B closes it as it
    // was) or a number (up / down change it, A keeps it, B puts it back); B otherwise goes back (closes a dialog);
    // LB / RB change page, Start plays, Back saves. ----
    [StructLayout(LayoutKind.Sequential)]
    struct XInputState { public uint Packet; public ushort Buttons; public byte LT, RT; public short LX, LY, RX, RY; }
    [DllImport("xinput1_4.dll", EntryPoint = "XInputGetState")] static extern int XInputGetState14(int user, out XInputState s);
    [DllImport("xinput9_1_0.dll", EntryPoint = "XInputGetState")] static extern int XInputGetState91(int user, out XInputState s);
    static int xinputDll = 1;   // 1 xinput1_4 (Windows 8+), 2 xinput9_1_0 (Windows 7, some Wine setups), 0 none
    static int PadState(int u, out XInputState s) {
        s = new XInputState();
        for (;;) {
            try {
                if (xinputDll == 1) return XInputGetState14(u, out s);
                if (xinputDll == 2) return XInputGetState91(u, out s);
                return -1;
            } catch (DllNotFoundException) { xinputDll = xinputDll == 1 ? 2 : 0; }
            catch (EntryPointNotFoundException) { xinputDll = xinputDll == 1 ? 2 : 0; }
        }
    }
    // (review 2026-11-28) PlayStation and Nintendo pads on Windows aren't XInput: read through winmm (DirectInput's
    // joystick list), USB or Bluetooth. Their buttons in Xbox terms by place: the bottom face button is A. Microsoft's
    // own pads (and others) are left to XInput, so none is read twice.
    [StructLayout(LayoutKind.Sequential)]
    struct JoyInfoEx { public uint Size, Flags, X, Y, Z, R, U, V, Buttons, ButtonNumber, Pov, Reserved1, Reserved2; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct JoyCaps {
        public ushort Mid, Pid;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Name;
        public uint XMin, XMax, YMin, YMax, ZMin, ZMax, NumButtons, PeriodMin, PeriodMax, RMin, RMax, UMin, UMax, VMin, VMax, Caps, MaxAxes, NumAxes, MaxButtons;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string RegKey;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string OemVxD;
    }
    [DllImport("winmm.dll")] static extern uint joyGetNumDevs();
    [DllImport("winmm.dll")] static extern uint joyGetPosEx(uint id, ref JoyInfoEx info);
    [DllImport("winmm.dll", CharSet = CharSet.Unicode, EntryPoint = "joyGetDevCapsW")] static extern uint joyGetDevCaps(UIntPtr id, out JoyCaps caps, uint size);
    struct JoyPad { public ushort Maker; public bool Stick; public JoyInfoEx State; }
    static readonly int[] joyAbsentUntil = new int[16];
    static readonly ushort[] joyMaker = new ushort[16];
    static readonly bool[] joyStick = new bool[16];   // has the X and Y axes (a stick to read)
    static bool joyMissing;
    // the PlayStation and Nintendo pads connected now, with their state (an empty id asked again a second later)
    static List<JoyPad> JoyPads() {
        var r = new List<JoyPad>();
        if (joyMissing) return r;
        try {
            uint n = Math.Min(joyGetNumDevs(), 16u);
            for (uint id = 0; id < n; id++) {
                if (joyAbsentUntil[id] != 0 && Environment.TickCount - joyAbsentUntil[id] < 0) continue;
                var st = new JoyInfoEx { Size = (uint)Marshal.SizeOf(typeof(JoyInfoEx)), Flags = 0xFF };   // JOY_RETURNALL
                if (joyGetPosEx(id, ref st) != 0) {
                    joyAbsentUntil[id] = Environment.TickCount + 1000; if (joyAbsentUntil[id] == 0) joyAbsentUntil[id] = 1;
                    joyMaker[id] = 0;
                    continue;
                }
                joyAbsentUntil[id] = 0;
                if (joyMaker[id] == 0) {
                    JoyCaps caps;
                    if (joyGetDevCaps(new UIntPtr(id), out caps, (uint)Marshal.SizeOf(typeof(JoyCaps))) == 0) { joyMaker[id] = caps.Mid; joyStick[id] = caps.NumAxes >= 2; }
                }
                if (joyMaker[id] == 0x054C || joyMaker[id] == 0x057E) r.Add(new JoyPad { Maker = joyMaker[id], Stick = joyStick[id], State = st });
            }
        } catch (DllNotFoundException) { joyMissing = true; } catch (EntryPointNotFoundException) { joyMissing = true; }
        return r;
    }
    // a winmm pad's buttons as XInput's bits: Sony (DirectInput) 1 Square, 2 Cross, 3 Circle, 4 Triangle, 5 L1, 6 R1,
    // 9 Share, 10 Options; Nintendo 1 B (bottom), 2 A, 3 Y, 4 X, 5 L, 6 R, 9 -, 10 +. The hat as the D-pad, the left
    // stick too
    static ushort JoyButtons(JoyPad j) {
        uint b = j.State.Buttons;
        bool sony = j.Maker == 0x054C;
        int south = sony ? 1 : 0, east = sony ? 2 : 1, west = sony ? 0 : 2, north = 3;
        ushort x = 0;
        if ((b & (1u << south)) != 0) x |= 0x1000;   // A
        if ((b & (1u << east)) != 0) x |= 0x2000;    // B
        if ((b & (1u << west)) != 0) x |= 0x4000;    // X
        if ((b & (1u << north)) != 0) x |= 0x8000;   // Y
        if ((b & (1u << 4)) != 0) x |= 0x0100;       // LB
        if ((b & (1u << 5)) != 0) x |= 0x0200;       // RB
        if ((b & (1u << 8)) != 0) x |= 0x0020;       // Back
        if ((b & (1u << 9)) != 0) x |= 0x0010;       // Start
        uint pov = j.State.Pov;
        if (pov != 0xFFFF && pov <= 36000) {
            if (pov >= 31500 || pov <= 4500) x |= 0x0001;
            if (pov >= 4500 && pov <= 13500) x |= 0x0008;
            if (pov >= 13500 && pov <= 22500) x |= 0x0002;
            if (pov >= 22500 && pov <= 31500) x |= 0x0004;
        }
        if (j.Stick) {
            if (j.State.Y < 16000) x |= 0x0001;
            if (j.State.Y > 49500) x |= 0x0002;
            if (j.State.X < 16000) x |= 0x0004;
            if (j.State.X > 49500) x |= 0x0008;
        }
        return x;
    }
    static readonly int[] padAbsentUntil = new int[4];
    static ushort PadButtons() {
        ushort all = 0;
        for (int u = 0; u < 4; u++) {
            if (padAbsentUntil[u] != 0 && Environment.TickCount - padAbsentUntil[u] < 0) continue;   // empty slot: asked once a second (review)
            XInputState s;
            int r = PadState(u, out s);
            if (r != 0) { padAbsentUntil[u] = Environment.TickCount + 1000; if (padAbsentUntil[u] == 0) padAbsentUntil[u] = 1; continue; }
            padAbsentUntil[u] = 0;
            ushort b = s.Buttons;
            // the left stick as the D-pad
            if (s.LY > 16000) b |= 0x0001;
            if (s.LY < -16000) b |= 0x0002;
            if (s.LX < -16000) b |= 0x0004;
            if (s.LX > 16000) b |= 0x0008;
            all |= b;
        }
        // not under Wine / Proton: there the same pad is also XInput, in another button order (review 2026-11-28)
        if (!OnWine()) foreach (var j in JoyPads()) all |= JoyButtons(j);
        return all;
    }

    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out uint pid);
    static bool OurWindowInFront() {
        try {
            uint pid;
            GetWindowThreadProcessId(GetForegroundWindow(), out pid);
            return pid == (uint)Process.GetCurrentProcess().Id;
        } catch (Exception) { return false; }
    }

    // a timer on the window: presses become key presses on the window in front (focus moves as Tab would). One
    // action per tick, and none once the window has closed (review)
    // the nearest control a player works from c in direction d (0 up, 1 down, 2 left, 3 right) on window w: ahead of
    // it that way, the closest counting a sideways gap (none when they overlap) twice; null when there is none. A page
    // that scrolls (More) is moved through on its own first, and left at its ends; going into one, only what shows
    static Control NextInDirection(Control w, Control c, int d) {
        Func<Control, ScrollableControl> scroller = k => {
            for (Control p = k.Parent; p != null && p != w; p = p.Parent) { var sc = p as ScrollableControl; if (sc != null && sc.AutoScroll) return sc; }
            return null;
        };
        ScrollableControl home = scroller(c);
        Rectangle from = c.RectangleToScreen(c.ClientRectangle);
        if (home != null) {   // measured from what shows of it (left at the page's edge when scrolled out of sight)
            Rectangle view = home.RectangleToScreen(home.ClientRectangle);
            Rectangle seen = Rectangle.Intersect(from, view);
            from = seen.Width > 0 && seen.Height > 0 ? seen
                 : new Rectangle(from.X, Math.Min(Math.Max(from.Y, view.Top), view.Bottom - 1), from.Width, 1);
        }
        var cands = new List<Control>();
        var todo = new Stack<Control>();
        foreach (Control k in w.Controls) todo.Push(k);
        while (todo.Count > 0) {
            Control k = todo.Pop();
            if (!k.Visible || !k.Enabled) continue;
            foreach (Control kk in k.Controls) todo.Push(kk);
            // the kinds a player works (not CanSelect: Mono, as under Wine, can answer false for them all)
            if (k == c || !k.TabStop || !(k is ButtonBase || k is ComboBox || k is NumericUpDown || k is TextBoxBase || k is TrackBar || k is ListBox)) continue;
            if (k.Parent is NumericUpDown || k.Parent is ComboBox) continue;   // the parts of a number or list box
            cands.Add(k);
        }
        Func<bool, Control> pick = inside => {
            Control best = null; long bestScore = long.MaxValue;
            foreach (Control k in cands) {
                ScrollableControl ks = scroller(k);
                if (inside != (ks != null && ks == home)) continue;
                Rectangle r = k.RectangleToScreen(k.ClientRectangle);
                if (!inside && ks != null) {   // in another scrolling page: only what shows of it
                    Rectangle view = ks.RectangleToScreen(ks.ClientRectangle);
                    if (!view.IntersectsWith(r)) continue;
                }
                long along, gap;
                if (d <= 1) {
                    along = d == 0 ? from.Top - r.Bottom : r.Top - from.Bottom;
                    if (along < -4) continue;
                    gap = Math.Max(0, Math.Max(r.Left - from.Right, from.Left - r.Right));
                } else {
                    along = d == 2 ? from.Left - r.Right : r.Left - from.Right;
                    if (along < -4) continue;
                    gap = Math.Max(0, Math.Max(r.Top - from.Bottom, from.Top - r.Bottom));
                    if (gap > Math.Max(from.Height, r.Height)) continue;   // left and right stay on the row
                }
                // closest first; at a tie the one most in line, centre to centre
                long line = d <= 1 ? Math.Abs((r.Left + r.Right) - (from.Left + from.Right)) : Math.Abs((r.Top + r.Bottom) - (from.Top + from.Bottom));
                long score = (Math.Max(0, along) + 2 * gap) * 100000 + line;
                if (score < bestScore) { bestScore = score; best = k; }
            }
            return best;
        };
        return (home != null ? pick(true) : null) ?? pick(false);
    }

    static void ControllerNavigation(Form f, Action prevPage, Action nextPage, Action play, Action save, Action back) {
        var t = new Timer { Interval = 33 };
        ushort was = 0; int repeat = 0;
        // a list opened, or a number being changed, with A: its value before, put back by B
        ComboBox openList = null; int listWas = -1;
        NumericUpDown editing = null; decimal numWas = 0; Color numBack = Color.Empty;
        Action stopEditing = () => {
            if (editing != null && !editing.IsDisposed) editing.BackColor = numBack;
            editing = null;
        };
        Action firstOnPage = () => {
            Form fr = Form.ActiveForm;
            if (fr == f) f.SelectNextControl(null, true, true, true, true);
        };
        t.Tick += (s, e) => {
            if (f.IsDisposed) { t.Stop(); return; }
            Form front = Form.ActiveForm;
            bool box = (front == null && OurWindowInFront()) || (front != null && front != f && "msgbox".Equals(front.Tag));   // a message box or file picker of ours (review)
            if (front == null && !box) { was = 0; return; }   // another program in front: the controller isn't ours
            ushort now = PadButtons();
            ushort down = (ushort)(now & ~was);
            // held directions repeat after a moment, as a key does
            if ((now & 0x000F) != 0 && (now & 0x000F) == (was & 0x000F)) { if (++repeat > 12 && repeat % 4 == 0) down |= (ushort)(now & 0x000F); }
            else repeat = 0;
            was = now;
            if (down == 0) return;
            if (!PadUsed) { PadUsed = true; if (front != null && front.ActiveControl != null) front.ActiveControl.Invalidate(); }
            if (box) {
                // the system's own boxes: A is Enter, B is Escape, the D-pad the arrow keys and Tab
                try {
                if ((down & 0x1000) != 0) SendKeys.Send("{ENTER}");
                else if ((down & 0x2000) != 0) SendKeys.Send("{ESC}");
                else if ((down & 0x0004) != 0) SendKeys.Send("{LEFT}");
                else if ((down & 0x0008) != 0) SendKeys.Send("{RIGHT}");
                else if ((down & 0x0001) != 0) SendKeys.Send("+{TAB}");
                else if ((down & 0x0002) != 0) SendKeys.Send("{TAB}");
                } catch (Exception) { }
                return;
            }
            Control c = front.ActiveControl;
            while (c is ContainerControl && ((ContainerControl)c).ActiveControl != null) c = ((ContainerControl)c).ActiveControl;
            if (c != null && c.Parent is NumericUpDown) c = c.Parent;   // its text part
            var cb = c as ComboBox;
            var num = c as NumericUpDown;
            // a list closed some other way (the mouse, a click elsewhere), a number left: no longer being chosen in
            if (openList != null && (openList.IsDisposed || !openList.DroppedDown || openList != cb)) openList = null;
            if (editing != null && (editing.IsDisposed || editing != num)) stopEditing();

            if (openList != null) {
                // the open list: up and down choose, A takes the choice and closes it, B closes it as it was
                if ((down & 0x0001) != 0 && cb.SelectedIndex > 0) cb.SelectedIndex--;
                else if ((down & 0x0002) != 0 && cb.SelectedIndex < cb.Items.Count - 1) cb.SelectedIndex++;
                else if ((down & 0x1000) != 0) { cb.DroppedDown = false; openList = null; }
                else if ((down & 0x2000) != 0) {
                    if (listWas >= 0 && listWas < cb.Items.Count) cb.SelectedIndex = listWas;
                    cb.DroppedDown = false; openList = null;
                }
                return;
            }
            if (editing != null) {
                // the number being changed: up / right more, down / left less, A keeps it, B puts it back
                if ((down & 0x0009) != 0) num.Value = Math.Min(num.Maximum, num.Value + num.Increment);
                else if ((down & 0x0006) != 0) num.Value = Math.Max(num.Minimum, num.Value - num.Increment);
                else if ((down & 0x1000) != 0) stopEditing();
                else if ((down & 0x2000) != 0) { num.Value = Math.Min(num.Maximum, Math.Max(num.Minimum, numWas)); stopEditing(); }
                return;
            }
            int dir = (down & 0x0001) != 0 ? 0 : (down & 0x0002) != 0 ? 1 : (down & 0x0004) != 0 ? 2 : (down & 0x0008) != 0 ? 3 : -1;
            if (dir >= 0) {
                // the D-pad and stick only move (Shagg 2026-11-15)
                Control next = c == null ? null : NextInDirection(front, c, dir);
                if (next != null) next.Focus();
                else if (c == null) front.SelectNextControl(front, dir != 0 && dir != 2, true, true, true);
            }
            else if ((down & 0x1000) != 0) {   // A
                var b = c as Button;
                var chk = c as CheckBox;
                if (chk != null) chk.Checked = !chk.Checked;
                else if (b != null) b.PerformClick();
                else if (cb != null && cb.Items.Count > 0) { listWas = cb.SelectedIndex; cb.DroppedDown = true; openList = cb; }
                else if (num != null) { numWas = num.Value; numBack = num.BackColor; num.BackColor = Color.FromArgb(90, 60, 10); editing = num; }
            }
            else if ((down & 0x2000) != 0) { if (front != f) { if (front.ControlBox || "msgbox".Equals(front.Tag)) front.Close(); } else back(); }   // (a progress box, with no X, stays: review 2026-11-27)   // B: back out (of a dialog, or the Online page)
            else if (front == f) {
                if ((down & 0x0100) != 0) { prevPage(); firstOnPage(); }   // LB
                else if ((down & 0x0200) != 0) { nextPage(); firstOnPage(); }   // RB
                else if ((down & 0x0010) != 0) play();       // Start
                else if ((down & 0x0020) != 0) save();       // Back
            }
        };
        t.Start();
        f.FormClosed += (s, e) => { t.Stop(); stopEditing(); };
    }

    // ---- updates (Athelas 1.1 / 1.1.1 / 1.8.3 / 1.8.4, COGBox 0.2.2 / 0.5.0): the newest release's number asked of
    // GitHub at start (nothing about the player is sent, nothing is downloaded until Update is pressed). Update fetches
    // the zip and its .sha256 and checks it, unpacks it whole into _update\staging-<version>, and only then swaps the
    // files in by renaming: each step written to a journal (forced to disk) before it is done, the file replaced moved
    // to _old-files\update-<version> (nothing deleted). The player's own files (settings, saves, logs, textures,
    // reports, backups, the game files, downloaded tools) are never written. An update stopped half way (closed, power
    // cut, a locked file) is undone from its journal, straight away or at the next start; undoing is safe to repeat.
    // The release is a .7z (Shagg 2026-11-15: only .7z on GitHub): unpacked with 7-Zip's own small unpacker, 7zr.exe,
    // fetched from 7-Zip's GitHub release the first time and checked against its SHA-256 below (kept in _update).
    // Asks nothing until a release is out on Shagg88/SkyRoad. ----
    static readonly string UpdateRepo = "Shagg88/SkyRoad";
    const string SevenZrUrl = "https://github.com/ip7z/7zip/releases/download/26.06/7zr.exe";
    const string SevenZrSha = "e80db2dad715a6c5adabe292d31ed54e11f4e9b99ca349827b50573b175891bc";   // 7-Zip 26.06's 7zr.exe, 600,064 bytes
    static readonly string[] Keep = { "settings.toml", "launcher.ini", "launcher_version.txt", "logs", "textures", "out", "games", "assets",
                                      "game-jp", "game-us", "Reports", "Backups", "CrashDumps", "Screenshots", "shadercache", "realesrgan",
                                      "vcomp140.dll", "launcher_language.txt", "launcher_notice.txt", "play_time.txt", "mods", "subtitles", "_old-files", "_update", "work", "jobs" };
    // (a release must carry version.txt with its tag, or the update is offered again: make_release.ps1 writes it)
    static string Journal { get { return Path.Combine(Root, @"_update\journal.txt"); } }

    static string AppVersion() {
        try { string f = Path.Combine(Root, "version.txt"); return File.Exists(f) ? File.ReadAllText(f).Trim() : "dev"; }
        catch (Exception) { return "dev"; }
    }

    // "v1.2.10" against "1.2.9": the numbers first; with the same numbers a release without a suffix ("-beta") is newer
    static int CompareVersions(string a, string b) {
        a = a.TrimStart('v', 'V'); b = b.TrimStart('v', 'V');
        int da = a.IndexOf('-'), db = b.IndexOf('-');
        string na = da < 0 ? a : a.Substring(0, da), nb = db < 0 ? b : b.Substring(0, db);
        string[] x = na.Split('.'), y = nb.Split('.');
        for (int i = 0; i < Math.Max(x.Length, y.Length); i++) {
            int p = 0, q = 0;
            if (i < x.Length) int.TryParse(x[i], out p);
            if (i < y.Length) int.TryParse(y[i], out q);
            if (p != q) return p.CompareTo(q);
        }
        if (da < 0 && db < 0) return 0;
        if (da < 0) return 1;
        if (db < 0) return -1;
        return string.CompareOrdinal(a.Substring(da), b.Substring(db));
    }

    static string JsonString(string json, string key, int from) {
        int k = json.IndexOf("\"" + key + "\"", from, StringComparison.Ordinal);
        if (k < 0) return null;
        int q1 = json.IndexOf('"', json.IndexOf(':', k) + 1);
        int q2 = q1 < 0 ? -1 : json.IndexOf('"', q1 + 1);
        return q1 < 0 || q2 < 0 ? null : json.Substring(q1 + 1, q2 - q1 - 1);
    }

    // the newest release: its number, the archive's address (.7z, else .zip) and its .sha256's; null when none is newer
    // or GitHub doesn't answer
    static string[] NewerRelease() {
        if (UpdateRepo.Length == 0 || AppVersion() == "dev") return null;
        try {
            ServicePointManager.SecurityProtocol = (SecurityProtocolType)3072;  // TLS 1.2 (.NET 4's default is older)
            using (var w = new WebClient()) {
                w.Headers.Add("User-Agent", "CrimsonSkies-Launcher");
                string json = w.DownloadString("https://api.github.com/repos/" + UpdateRepo + "/releases/latest");
                string tag = JsonString(json, "tag_name", 0);
                if (tag == null || tag.Length > 40 || !System.Text.RegularExpressions.Regex.IsMatch(tag, "^[A-Za-z0-9][A-Za-z0-9._-]*[A-Za-z0-9]$")) return null;
                if (CompareVersions(tag, AppVersion()) <= 0) return null;
                var urls = new List<string>();
                for (int at = 0; ; ) {
                    int k = json.IndexOf("\"browser_download_url\"", at, StringComparison.Ordinal);
                    if (k < 0) break;
                    string u = JsonString(json, "browser_download_url", k);
                    if (u != null) urls.Add(u);
                    at = k + 1;
                }
                foreach (string ext in new[] { ".7z", ".zip" })   // the archive with its own .sha256 beside it
                    foreach (string u in urls)
                        if (u.EndsWith(ext, StringComparison.OrdinalIgnoreCase) && urls.Contains(u + ".sha256")) return new[] { tag, u, u + ".sha256" };
                return null;
            }
        } catch (Exception) { return null; }
    }

    static string Sha256(string file) {
        using (var s = System.Security.Cryptography.SHA256.Create())
        using (var f = File.OpenRead(file)) return BitConverter.ToString(s.ComputeHash(f)).Replace("-", "").ToLowerInvariant();
    }

    static bool Kept(string rel) {
        string first = rel.Split('\\')[0];
        if (string.Equals(rel, @"realesrgan\live_list.txt", StringComparison.OrdinalIgnoreCase)) return false;   // shipped, so updated (review)
        if (first.StartsWith("hdd", StringComparison.OrdinalIgnoreCase)) return true;   // hdd, hdd2, hdd-before-restore-..., hdd.restoring-...
        foreach (string k in Keep) if (string.Equals(first, k, StringComparison.OrdinalIgnoreCase)) return true;
        return false;
    }

    static void JournalLine(FileStream j, string line) {
        byte[] b = System.Text.Encoding.UTF8.GetBytes(line + "\n");
        j.Write(b, 0, b.Length);
        j.Flush(true);   // on the disk, not only in Windows' cache, before the step it describes (review)
    }

    // undo an update the journal says isn't done. Each step is undone only when it shows on disk, so this is safe to
    // run again after it stopped part way. True when something was put back (the launcher should then restart, as it
    // may itself have been the new version)
    // The journal is held shut while undoing: a launcher that is installing holds it open, so a second launcher
    // started meanwhile leaves it alone (review)
    static bool UndoUpdate() {
        string journal = Journal;
        if (!File.Exists(journal)) return false;
        string stamp = DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss");
        bool changed = false, done = false;
        FileStream held;
        try { held = new FileStream(journal, FileMode.Open, FileAccess.Read, FileShare.None); }
        catch (IOException) { return false; }   // another launcher is installing
        using (held) {
            string text;
            using (var r = new StreamReader(held, System.Text.Encoding.UTF8, false, 4096, true)) text = r.ReadToEnd();
            // a line cut off by a power cut (no newline after it) left out (review)
            string[] parts = text.Split('\n');
            var steps = new List<string>();
            for (int i = 0; i < parts.Length - 1; i++) steps.Add(parts[i].TrimEnd('\r'));
            done = steps.Count > 0 && steps[steps.Count - 1] == "done";
            if (!done) {
                string aside = Path.Combine(Root, @"_old-files\update-undone-" + stamp);
                for (int i = steps.Count - 1; i >= 0; i--) {
                    string[] p = steps[i].Split('|');
                    if (p.Length < 2) continue;
                    string target, backup = null;
                    try {
                        target = Path.Combine(Root, p[1]);
                        if (p.Length >= 3) backup = Path.Combine(Root, p[2]);
                    } catch (ArgumentException) { continue; }   // a damaged line
                    if (p[0] == "replaced" && backup != null) {
                        if (!File.Exists(backup)) continue;   // never moved, or already put back
                        if (File.Exists(target)) { string a = Path.Combine(aside, p[1]); Directory.CreateDirectory(Path.GetDirectoryName(a)); File.Move(target, a); }
                        File.Move(backup, target);
                        changed = true;
                    } else if (p[0] == "added" && File.Exists(target)) {
                        string a = Path.Combine(aside, p[1]); Directory.CreateDirectory(Path.GetDirectoryName(a)); File.Move(target, a);
                        changed = true;
                    }
                }
            }
        }
        try { File.Move(journal, Unused(Path.GetDirectoryName(journal), Path.GetFileName(journal) + "." + stamp, done ? ".done" : ".undone")); } catch (Exception) { }   // the next start tidies it (review)
        return changed;
    }

    // at start: an update stopped half way undone; true when the launcher should start again (it was put back)
    static bool UndoUnfinishedUpdate() {
        if (!File.Exists(Journal)) return false;
        try {
            if (!UndoUpdate()) return false;
            MessageBox.Show(T("The last update stopped before it finished, so it was undone: this is the version you had."), "Crimson Skies");
            Process.Start(Application.ExecutablePath);
            return true;
        } catch (Exception e) {
            MessageBox.Show(T("The last update stopped before it finished and couldn't all be undone yet (") + e.Message + T("). It will try again next time; the files it replaced are in _old-files."), "Crimson Skies");
            return false;
        }
    }

    // the release's files (their names in the archive, '/' between folders) and where each goes ("folder\file" under
    // Root); throws when it isn't a clean release
    static List<KeyValuePair<string, string>> ReleaseFiles(List<string> names) {
        var files = new List<string>();
        foreach (string n0 in names) { string n = n0.Replace('\\', '/'); if (!n.EndsWith("/") && n.Length > 0) files.Add(n); }
        Func<string, string> Name = n => n;   // zips made with backslashes too (review)
        if (files.Count == 0) throw new IOException(T("the download is empty"));
        // one folder holding everything (SkyRoad/...): its contents go here; otherwise names as they are (review)
        string top = null;
        int slash0 = Name(files[0]).IndexOf('/');
        if (slash0 > 0) {
            top = Name(files[0]).Substring(0, slash0 + 1);
            foreach (var en in files) if (!Name(en).StartsWith(top, StringComparison.Ordinal)) { top = null; break; }
        }
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var r = new List<KeyValuePair<string, string>>();
        foreach (var en in files) {
            string rel = (top != null ? Name(en).Substring(top.Length) : Name(en)).Replace('/', '\\');
            if (rel.Length == 0 || Path.IsPathRooted(rel) || rel.Contains(":")) throw new IOException(T("the download has a file outside the game folder"));
            foreach (string part in rel.Split('\\'))
                if (part.Length == 0 || part == "." || part == ".." || part.EndsWith(".") || part.EndsWith(" ") ||
                    part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 || part.IndexOfAny(new[] { '|', '<', '>', '"', '?', '*' }) >= 0 ||
                    System.Text.RegularExpressions.Regex.IsMatch(part, @"^(con|prn|aux|nul|com\d|lpt\d)(\..*)?$", System.Text.RegularExpressions.RegexOptions.IgnoreCase)) throw new IOException(T("the download has a file name Windows can't hold: ") + rel);
            if (!seen.Add(rel)) throw new IOException(T("the download has the same file twice: ") + rel);
            if (Kept(rel)) continue;
            r.Add(new KeyValuePair<string, string>(en, rel));
        }
        return r;
    }

    // 7-Zip's 7zr.exe, fetched once and checked (kept in _update); throws when it can't be had or isn't 7-Zip's
    static string SevenZr() {
        string dir = Path.Combine(Root, "_update");
        Directory.CreateDirectory(dir);
        string exe = Path.Combine(dir, "7zr-26.06.exe");
        if (File.Exists(exe) && Sha256(exe) == SevenZrSha) return exe;
        if (File.Exists(exe)) File.Move(exe, Unused(dir, "7zr-26.06.exe.unmatched", ""));   // not 7-Zip's: put aside, not run
        string part = Unused(dir, "7zr-26.06", ".exe.part");
        ServicePointManager.SecurityProtocol = (SecurityProtocolType)3072;  // TLS 1.2 (GitHub needs it; .NET 4's default is older)
        using (var w = new WebClient()) { w.Headers.Add("User-Agent", "CrimsonSkies-Launcher"); w.DownloadFile(SevenZrUrl, part); }
        if (Sha256(part) != SevenZrSha) throw new IOException(T("7-Zip's unpacker didn't download as published (its checksum differs)"));
        File.Move(part, exe);
        return exe;
    }

    // a .7z unpacked whole into dir by 7zr; throws when it fails
    static void Unpack7z(string archive, string dir) {
        string exe = SevenZr();
        Directory.CreateDirectory(dir);
        var si = new ProcessStartInfo(exe, "x -y -bso0 -bsp0 -o\"" + dir + "\" \"" + archive + "\"") {
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true, WorkingDirectory = dir };
        using (var p = Process.Start(si)) {
            string err = p.StandardError.ReadToEnd();
            p.WaitForExit();
            if (p.ExitCode != 0) throw new IOException(T("7-Zip couldn't unpack it (") + p.ExitCode + (err.Trim().Length > 0 ? ": " + err.Trim().Split('\n')[0].Trim() : "") + ")");
        }
    }

    // after the archive is checked: unpacked whole, then swapped in by renames (on a thread of its own)
    static void InstallUpdate(string tag, string archive) {
        string when = DateTime.Now.ToString("yyyyMMddHHmmss");
        string stage = Path.Combine(Root, @"_update\staging-" + tag + "-" + when);
        var moves = new List<string>();
        if (archive.EndsWith(".7z", StringComparison.OrdinalIgnoreCase)) {
            // unpacked by 7-Zip into a folder of its own, its names checked as a zip's are, then moved into the stage
            string raw = Path.Combine(Root, @"_update\unpacked-" + tag + "-" + when);
            Unpack7z(archive, raw);
            var names = new List<string>();
            foreach (string full in Directory.GetFiles(raw, "*", SearchOption.AllDirectories)) {
                if ((File.GetAttributes(full) & FileAttributes.ReparsePoint) != 0) throw new IOException(T("the download has a link in it"));
                names.Add(full.Substring(raw.Length + 1).Replace('\\', '/'));
            }
            foreach (string d in Directory.GetDirectories(raw, "*", SearchOption.AllDirectories))
                if ((File.GetAttributes(d) & FileAttributes.ReparsePoint) != 0) throw new IOException(T("the download has a link in it"));
            foreach (var kv in ReleaseFiles(names)) {
                string from = Path.Combine(raw, kv.Key.Replace('/', '\\')), to = Path.Combine(stage, kv.Value);
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                File.Move(from, to);
                // each file on the disk before the swap starts, not only in Windows' cache (review)
                using (var fs = new FileStream(to, FileMode.Open, FileAccess.ReadWrite)) fs.Flush(true);
                moves.Add(kv.Value);
            }
        } else {
            using (var z = ZipFile.OpenRead(archive)) {
                var byName = new Dictionary<string, ZipArchiveEntry>(StringComparer.Ordinal);
                var names = new List<string>();
                foreach (var en in z.Entries) { string n = en.FullName.Replace('\\', '/'); if (!byName.ContainsKey(n)) byName[n] = en; names.Add(n); }
                foreach (var kv in ReleaseFiles(names)) {
                    string to = Path.Combine(stage, kv.Value);
                    Directory.CreateDirectory(Path.GetDirectoryName(to));
                    // each file on the disk before the swap starts, not only in Windows' cache (review)
                    using (var src = byName[kv.Key].Open())
                    using (var dst = new FileStream(to, FileMode.CreateNew, FileAccess.Write)) { src.CopyTo(dst); dst.Flush(true); }
                    moves.Add(kv.Value);
                }
            }
        }
        string oldDir = @"_old-files\update-" + tag;
        bool own = false, finished = false;
        try {
            using (var j = new FileStream(Journal, FileMode.CreateNew, FileAccess.Write, FileShare.Read, 4096, FileOptions.WriteThrough)) {
                own = true;
                foreach (string rel in moves) {
                    string target = Path.Combine(Root, rel);
                    if (File.Exists(target)) {
                        string backupRel = Path.Combine(oldDir, rel);
                        string backup = Path.Combine(Root, backupRel);
                        Directory.CreateDirectory(Path.GetDirectoryName(backup));
                        if (File.Exists(backup)) File.Move(backup, backup + "." + DateTime.Now.Ticks);
                        JournalLine(j, "replaced|" + rel + "|" + backupRel);   // written before the step (review)
                        File.Move(target, backup);   // the running launcher can be moved too
                    } else {
                        JournalLine(j, "added|" + rel);
                        Directory.CreateDirectory(Path.GetDirectoryName(target));
                    }
                    File.Move(Path.Combine(stage, rel), target);
                }
                JournalLine(j, "done");
                finished = true;
            }
            try { File.Move(Journal, Unused(Path.GetDirectoryName(Journal), "journal.txt." + DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss"), ".done")); } catch (Exception) { }   // next start tidies it
        } catch (Exception) {
            if (finished) return;   // all in: a late error isn't a failed update (review)
            if (own && File.Exists(Journal)) {
                try { UndoUpdate(); }   // what was swapped in, put back now
                catch (Exception u) { throw new IOException(T("it stopped part way and couldn't all be put back yet (") + u.Message + T("); the launcher finishes putting it back the next time it starts")); }
            }
            throw;
        }
    }

    // download, check and put in place; the launcher then starts again
    static void RunUpdate(Form owner, string[] rel, Button button) {
        if (GameRunning()) { MessageBox.Show(owner, T("Close the game first."), T("Update")); return; }
        if (File.Exists(Journal)) { MessageBox.Show(owner, T("An earlier update isn't finished: start the launcher again and it will be undone first."), T("Update")); return; }
        // Play, Online and the rest off while files are swapped (review); back on if it fails
        var off = new List<Control>();
        // (review 2026-11-27) every part of the window, the pages and the Online panel too: Join there started the game
        // while its files were being swapped
        foreach (Control c in owner.Controls) if (c != button && c.Enabled && !(c is Label)) { c.Enabled = false; off.Add(c); }
        button.Enabled = false; button.Text = T("Downloading...");
        string dir = Path.Combine(Root, "_update");
        Directory.CreateDirectory(dir);
        string zip = Unused(dir, "update-" + rel[0], rel[1].EndsWith(".7z", StringComparison.OrdinalIgnoreCase) ? ".7z" : ".zip");
        ServicePointManager.SecurityProtocol = (SecurityProtocolType)3072;  // TLS 1.2, whatever asked GitHub before
        var w = new WebClient();
        w.Headers.Add("User-Agent", "CrimsonSkies-Launcher");
        w.DownloadProgressChanged += (s, e) => { button.Text = e.ProgressPercentage + "%"; };
        w.DownloadFileCompleted += (s, e) => {
            ((WebClient)s).Dispose();
            Exception err = e.Error;
            button.Text = T("Installing...");
            new System.Threading.Thread(() => {
                try {
                    if (err != null) throw err;
                    string want;
                    using (var w2 = new WebClient()) { w2.Headers.Add("User-Agent", "CrimsonSkies-Launcher"); want = w2.DownloadString(rel[2]).Trim().TrimStart('﻿').Split(' ', '\t', '\r', '\n')[0].ToLowerInvariant(); }
                    if (want.Length != 64 || Sha256(zip) != want) throw new IOException(T("the download isn't the published file (its checksum differs)"));
                    InstallUpdate(rel[0], zip);
                    owner.BeginInvoke((Action)(() => { Process.Start(Application.ExecutablePath); Application.Exit(); }));
                } catch (Exception ex) {
                    try {
                        owner.BeginInvoke((Action)(() => {
                            bool pending = File.Exists(Journal);
                            if (pending) {   // files still part swapped: the launcher starts again and puts them back first (review)
                                MessageBox.Show(owner, T("The update couldn't be installed: ") + ex.Message, T("Update"));
                                Process.Start(Application.ExecutablePath);
                                Application.Exit();
                                return;
                            }
                            foreach (Control c in off) c.Enabled = true;
                            button.Enabled = true; button.Text = T("Update");
                            MessageBox.Show(owner, T("The update couldn't be installed: ") + ex.Message + (pending ? "" : T("\n\nNothing changed: this is still the version you had.")), T("Update"));
                        }));
                    } catch (Exception) { }
                }
            }) { IsBackground = false }.Start();
        };
        w.DownloadFileAsync(new Uri(rel[1]), zip);
    }

    // the More page (was its own window): scrolls inside the box; returns what writes its settings (Save and Play do)
    static Action MorePanel(Panel f, Form owner, ToolTip tt) {
        int y = 12;
        int wide = f.Width - 2 * ColX - SystemInformation.VerticalScrollBarWidth;
        Action<string> Head = t => {
            f.Controls.Add(new Label { Text = t.ToUpperInvariant(), Left = ColX, Top = y, Width = wide, Height = 26, ForeColor = GoldLight,
                                       BackColor = Color.Transparent, Font = UiFont(11, FontStyle.Bold) });
            y += 32;
        };
        Func<string, string, string, string, CheckBox> Check = (sec, key, label, tip) => {
            var c = new CheckBox { Text = label, Left = ColX, Top = y, Width = wide, Height = 28, ForeColor = Cream, BackColor = Color.Transparent, Checked = Get(sec, key, Defaults.Contains(sec + "." + key) ? "true" : "false") == "true" };
            tt.SetToolTip(c, tip); f.Controls.Add(c); y += 32; return c;
        };
        Func<string, Choice[], string, string, ComboBox> Pick = (label, items, now, tip) => {   // (Shagg 2026-11-29)
            var lab = new Label { Text = label, Left = ColX, Top = y + 4, Width = LabW, Height = 28, ForeColor = Cream, BackColor = Color.Transparent };
            var cb = new ComboBox { Left = ColX + LabW, Top = y, Width = 250, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream };
            cb.Items.AddRange(items); cb.SelectedIndex = 0;
            for (int i = 0; i < items.Length; i++) if (items[i].Value == now) cb.SelectedIndex = i;
            tt.SetToolTip(cb, tip); f.Controls.Add(lab); f.Controls.Add(cb); y += 36; return cb;
        };
        Head(T("Controller"));
        var vib = Num(f, ref y, T("Vibration (%)"), 0, 100, Dec(Get("input", "vibration", "100"), 100), 0, 10, T("Controller rumble. 0 turns it off."), tt);
        var dz = Num(f, ref y, T("Stick deadzone (%)"), 0, 50, Dec(Get("input", "stick_deadzone", "0"), 0), 0, 1, T("How far a stick must move before it counts. 0 leaves it to the game; raise it if your plane drifts."), tt);
        var trig = Num(f, ref y, T("Trigger sensitivity (%)"), 0, 90, Dec(Get("input", "trigger_threshold", "0"), 0), 0, 5, T("How far a trigger must be pulled to count. 0 leaves it to the game."), tt);
        var dsTrig = Check("input", "adaptive_triggers", T("DualSense adaptive triggers"), T("A PlayStation 5 controller's triggers push back: the left one steadily, the right one vibrates as it is pulled."));
        var xbTrig = Check("input", "impulse_triggers", T("Xbox impulse triggers"), T("An Xbox One or Xbox Series controller's right trigger buzzes while it is pulled. Works where Windows lets games use the trigger motors; on other connections nothing happens."));
        // tilt steering (Shagg 2026-11-29): a pad with motion sensors steers by its tilt
        var tilt = Check("input", "tilt_steering", T("Tilt to steer"), T("Tilting a controller with motion sensors (DualSense, DualShock 4, Switch Pro, Joy-Con) steers like the left stick. However you hold it when this turns on is the centre; Back + left stick click centres it again. On a Steam Deck, set up its gyro in Steam Input instead. Experimental."));
        var trange = Num(f, ref y, T("Tilt range"), 10, 60, Dec(Get("input", "tilt_range", "30"), 30), 0, 5, T("How far you tilt, in degrees, for a full push of the stick. Smaller is more sensitive."), tt);
        var bg = Check("window", "background_input", T("Controller works in the background"), T("Controllers still play the game while another window is in front."));
        Head(T("Keyboard and mouse"));
        var kb = Check("keyboard", "enabled", T("Keyboard and mouse on"), T("Play with the keyboard and mouse as well as a controller."));
        var ms = Num(f, ref y, T("Mouse sensitivity (%)"), 10, 400, Dec(Get("keyboard", "mouse_sensitivity", "100"), 100), 0, 10, T("How far a mouse movement steers while the left trigger's key is held (the mouse steers only then). 100 is the default."), tt);
        var inv = Check("keyboard", "mouse_invert_y", T("Invert mouse up/down"), T("For mouse steering: moving the mouse forward points the nose down."));
        var mm = Check("keyboard", "mouse_menus", T("Mouse in the menus"), T("Wheel moves up and down, left click chooses, right click goes back."));
        Head(T("Picture"));
        var br = Num(f, ref y, T("Brightness"), 50, 200, Dec(Get("graphics", "brightness", "1.00"), 1) * 100, 0, 5, T("100 is the game's own picture. Higher lifts dark scenes."), tt);
        var lookItems = C("Original", "original", "Film", "film", "Vivid", "vivid", "Dark fantasy", "dark");
        var lookLab = new Label { Text = T("Colour look"), Left = ColX, Top = y + 4, Width = LabW, Height = 28, ForeColor = Cream, BackColor = Color.Transparent };
        var look = new ComboBox { Left = ColX + LabW, Top = y, Width = 160, DropDownStyle = ComboBoxStyle.DropDownList, BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream };
        look.Items.AddRange(lookItems); look.SelectedIndex = 0;
        for (int i = 0; i < lookItems.Length; i++) if (lookItems[i].Value == Get("graphics", "colour_look", "original")) look.SelectedIndex = i;
        tt.SetToolTip(look, T("Original: the game's colours. Film: richer contrast. Vivid: stronger colour. Dark fantasy: cooler and moodier. ] switches while playing."));
        f.Controls.Add(lookLab); f.Controls.Add(look); y += 36;
        var ls = Num(f, ref y, T("Look strength (%)"), 0, 100, Dec(Get("graphics", "look_strength", "100"), 100), 0, 10, T("How strongly the colour look is applied."), tt);
        var cblind = Pick(T("Colour-blind help"), C("Off", "0", "Red-weak (protanopia)", "1", "Green-weak (deuteranopia)", "2", "Blue-weak (tritanopia)", "3"), Get("graphics", "colour_blind", "0"), T("Shifts the colours your eyes mix up towards ones they tell apart, for red-weak (protanopia), green-weak (deuteranopia) or blue-weak (tritanopia) colour vision."));
        var sh = Num(f, ref y, T("Sharpening"), 0, 100, Dec(Get("graphics", "sharpening", "0"), 0), 0, 5, T("Crisper picture. 0 is off. [ toggles it while playing."), tt);
        var s2 = Check("graphics", "smooth_2d", T("Smooth menus and HUD"), T("Menu pictures, icons and text are upscaled smoothly instead of turning blocky."));
        var hdr = Check("graphics", "hdr", T("HDR (HDR screens with Windows HDR on)"), T("Fire, sky and lights shine brighter on an HDR screen."));
        Head(T("Sound"));
        var aout = Pick(T("Sound output"), C("Stereo", "0", "5.1 surround (experimental)", "1"), Get("audio", "output", "0"), T("Stereo, or 5.1 surround for surround speakers or a receiver: the game's sounds come from all around, as on the Xbox with Dolby Digital. Takes effect at the next start. Experimental."));
        Head(T("Cutscenes"));
        var subs = Check("graphics", "movie_subtitles", T("Movie subtitles (from .srt files)"), T("Subtitles for the film clips from .srt files in the subtitles folder."));
        var msh = Num(f, ref y, T("Sharper cutscenes"), 0, 100, Dec(Get("graphics", "movie_sharpening", "75"), 75), 0, 5, T("Sharpens the 640x480 movies before they are stretched. 0 is off."), tt);
        Head(T("System link"));
        var usc = Check("network", "us_compatible", T("Play with the US version (Japanese disc)"), T("System link with players on the US disc. Everyone on the Japanese disc must turn it on. Chicken Pox and Gun Heist are played as Dogfight / Team Dogfight; don't pick the Badlands, Caverns or Lost Plateau maps (the US disc doesn't have them)."));
        Head(T("Window and system"));
        var lu = Check("graphics", "live_upscale", T("Sharper HUD, menus and text (AI)"), T("Redraws the HUD, menus and text 4x sharper with Real-ESRGAN on your graphics card while you play. Each picture is done once, a moment after it first appears, and kept for next time."));
        var si = Check("display", "skip_intro", T("Skip intro films"), T("Starts at the title screen, without the Microsoft Game Studios and FASA logo films."));
        var pu = Check("window", "pause_unfocused", T("Pause when in the background"), T("The game stops while another window is in front, and carries on when you come back."));
        var mu = Check("window", "mute_unfocused", T("Mute when in the background"), T("No sound while another window is in front."));
        var ff = Num(f, ref y, T("Fast forward speed (hold F9)"), 2, 8, Dec(Get("system", "fast_forward_speed", "3"), 3), 0, 1, T("How many times faster the game runs while F9 is held."), tt);
        int half = (wide - 10) / 2;
        // the game's own cheats as switches, and damage (Shagg 2026-11-15, as Athelas): [gameplay], cheats.cpp
        Head(T("Gameplay"));
        var god = Check("gameplay", "invincible", T("Invincible"), T("Your plane takes no damage (the game's own cheat). Single player only."));
        var sg = Check("gameplay", "super_guns", T("Super guns"), T("Your guns do far more damage (the game's own cheat). Single player only."));
        var ap = Check("gameplay", "all_planes", T("All planes"), T("Every plane can be chosen (the game's own cheat). Single player only."));
        var uh = Check("gameplay", "ultra_hard", T("Ultra Hard difficulty"), T("Ultra Hard can be chosen for a new pilot (the game's own cheat)."));
        var dt = Num(f, ref y, T("Damage taken (%)"), 10, 400, Dec(Get("gameplay", "damage_taken", "100"), 100), 0, 10, T("How much damage your plane takes: 100 is the game's own, lower is easier. Single player only."), tt);
        var dumpTex = Check("textures", "dump", T("Save game textures"), T("For making texture packs: every picture the game uses is saved as a PNG in textures\\dump as you play."));
        var dd2 = Num(f, ref y, T("Damage to others (%)"), 10, 400, Dec(Get("gameplay", "damage_dealt", "100"), 100), 0, 10, T("How much damage the other planes take: 100 is the game's own, higher is easier. Single player only."), tt);
        // more of the game's own switches (Shagg 2026-11-29): cheats.cpp; the money and tokens ticks are the in-game menu's
        var slow = Pick(T("Slow motion"), C("Off", "100", "75%", "75", "50%", "50", "25%", "25"), Get("gameplay", "slow_motion", "100"), T("Single player missions run slower (the game's own slow motion). Experimental."));
        // mods (Shagg 2026-11-15, as COGBox and Athelas): folders in mods\ beside the game, ticked ones used in the
        // list's order (lower wins); [system] mods, read by the game at start (game_text.cpp)
        Head(T("Mods"));
        string modsDir = Path.Combine(GameExeDir(), "mods");
        var modList = new CheckedListBox { Left = ColX, Top = y, Width = wide, Height = 96, BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream,
                                           BorderStyle = BorderStyle.FixedSingle, CheckOnClick = true, IntegralHeight = false };
        tt.SetToolTip(modList, T("Ticked mods are used, in this order: one lower in the list wins over one above it. A mod is laid out like the game's files; the game's own files are never changed."));
        Action fillMods = () => {
            var on = new List<string>();
            foreach (string m in Get("system", "mods", "").Split(',')) if (m.Trim().Length > 0) on.Add(m.Trim());
            var all = new List<string>();
            try { if (Directory.Exists(modsDir)) foreach (string d in Directory.GetDirectories(modsDir)) all.Add(Path.GetFileName(d)); } catch (Exception) { }
            all.Sort(StringComparer.OrdinalIgnoreCase);
            modList.Items.Clear();
            Func<List<string>, string, bool> has = (l, m) => l.Exists(x => string.Equals(x, m, StringComparison.OrdinalIgnoreCase));
            foreach (string m in on) if (has(all, m)) modList.Items.Add(m, true);
            foreach (string m in all) if (!has(on, m)) modList.Items.Add(m, false);
        };
        fillMods();
        f.Controls.Add(modList);
        CurrentMods = () => {
            var now = new List<string>();
            for (int i = 0; i < modList.Items.Count; i++) if (modList.GetItemChecked(i)) now.Add(modList.Items[i].ToString());
            return string.Join(",", now.ToArray());
        };
        // a mod's own mod.ini: its name, version, author and description when pointed at (as COGBox's)
        int modTip = -1;
        modList.MouseMove += (s, e) => {
            int i = modList.IndexFromPoint(e.Location);
            if (i == modTip) return;
            modTip = i;
            if (i < 0) { tt.SetToolTip(modList, T("Ticked mods are used, in this order: one lower in the list wins over one above it. A mod is laid out like the game's files; the game's own files are never changed.")); return; }
            var mi = ModInfo(Path.Combine(modsDir, modList.Items[i].ToString()));
            string v;
            var sb = new StringBuilder(mi.TryGetValue("Name", out v) && v.Length > 0 ? v : modList.Items[i].ToString());
            if (mi.TryGetValue("Version", out v) && v.Length > 0) sb.Append(" " + v);
            if (mi.TryGetValue("Author", out v) && v.Length > 0) sb.Append(T(", by ") + v);
            if (mi.TryGetValue("Description", out v) && v.Length > 0) sb.Append("\n" + v);
            if (mi.TryGetValue("Requires", out v) && v.Length > 0) sb.Append("\n" + T("Needs: ") + v);
            tt.SetToolTip(modList, sb.ToString());
        };
        y += 102;
        int third = (wide - 20) / 3;
        var addMod = new Button { Text = T("Add a mod (.zip)..."), Left = ColX, Top = y, Width = third, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        var modUp = new Button { Text = T("Up"), Left = ColX + third + 10, Top = y, Width = (third - 10) / 2, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        var modDown = new Button { Text = T("Down"), Left = ColX + third + 10 + (third - 10) / 2 + 10, Top = y, Width = (third - 10) / 2, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        var modOpen = new Button { Text = T("Open mods folder"), Left = ColX + 2 * third + 20, Top = y, Width = third, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(addMod, T("Unpacks a mod's .zip into the mods folder and ticks it. Programs in it are never used."));
        Action<int> moveMod = d => {
            int i = modList.SelectedIndex, j = i + d;
            if (i < 0 || j < 0 || j >= modList.Items.Count) return;
            object it = modList.Items[i]; bool c = modList.GetItemChecked(i);
            modList.Items.RemoveAt(i); modList.Items.Insert(j, it); modList.SetItemChecked(j, c); modList.SelectedIndex = j;
        };
        modUp.Click += (s, e) => moveMod(-1);
        modDown.Click += (s, e) => moveMod(1);
        modOpen.Click += (s, e) => { try { Directory.CreateDirectory(modsDir); Process.Start("explorer.exe", "\"" + modsDir + "\""); } catch (Exception) { } };
        addMod.Click += (s, e) => {
            using (var dlg = new OpenFileDialog { Filter = T("Mod (*.zip)") + "|*.zip", Title = T("Add a mod (.zip)...") }) {
                if (dlg.ShowDialog(owner) != DialogResult.OK) return;
                try {
                    Directory.CreateDirectory(modsDir);
                    string name = Path.GetFileNameWithoutExtension(dlg.FileName).Replace(",", " ").Replace("..", ".").Trim('.', ' '), dest = null;
                    if (name.Length == 0) name = "mod";
                    dest = Path.Combine(modsDir, name);
                    for (int n = 2; Directory.Exists(dest); n++) dest = Path.Combine(modsDir, name + " (" + n + ")");
                    ZipFile.ExtractToDirectory(dlg.FileName, dest);
                    // a zip holding one folder with the mod in it: that folder's contents are the mod
                    string[] sub = Directory.GetDirectories(dest);
                    if (sub.Length == 1 && Directory.GetFiles(dest).Length == 0 && !sub[0].EndsWith(".zip", StringComparison.OrdinalIgnoreCase)) {
                        string inner = sub[0], tmp = dest + ".unpacking";
                        Directory.Move(inner, tmp);
                        Directory.Delete(dest);   // the folder this click just made, now empty
                        Directory.Move(tmp, dest);
                    }
                    modList.Items.Add(Path.GetFileName(dest), true);
                } catch (Exception ex) {
                    if (Directory.Exists(modsDir) && modList.Items.Count < Directory.GetDirectories(modsDir).Length) fillMods();   // a half-unpacked one shows, to be seen to
                    MessageBox.Show(owner, T("The mod could not be added: ") + ex.Message, T("Mods")); }
            }
        };
        f.Controls.Add(addMod); f.Controls.Add(modUp); f.Controls.Add(modDown); f.Controls.Add(modOpen);
        y += 42;
        Head(T("Help and saves"));
        var report = new Button { Text = T("Report a problem"), Left = ColX, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        var logsBtn = new Button { Text = T("Open logs"), Left = ColX + half + 10, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(report, T("Makes one zip with the newest logs, your settings and a description of this PC (your Windows user name taken out). Nothing is sent."));
        report.Click += (s, e) => ReportProblem(owner);
        logsBtn.Click += (s, e) => {
            foreach (string d in new[] { Path.Combine(Root, @"out\build\release\logs"), Path.Combine(Root, "logs") })
                if (Directory.Exists(d)) { Process.Start("explorer.exe", "\"" + d + "\""); return; }
            MessageBox.Show(owner, T("No logs yet: they appear after the game has run once."), T("Open logs"));
        };
        f.Controls.Add(report); f.Controls.Add(logsBtn);
        y += 42;
        var news = new Button { Text = T("What's new"), Left = ColX, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(news, T("Every release's notes, from this project's GitHub page."));
        news.Click += (s, e) => WhatsNew(owner);
        f.Controls.Add(news);
        y += 42;
        var backup = new Button { Text = T("Back up saves"), Left = ColX, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        var restore = new Button { Text = T("Restore saves..."), Left = ColX + half + 10, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(backup, T("Zips your saves into the Backups folder."));
        tt.SetToolTip(restore, T("Puts back saves from a backup. The saves you have now are zipped and kept first, so nothing is lost."));
        backup.Click += (s, e) => BackUpSavesClick(owner);
        restore.Click += (s, e) => RestoreSavesClick(owner);
        f.Controls.Add(backup); f.Controls.Add(restore);
        y += 42;
        var check = new Button { Text = T("Check this PC"), Left = ColX, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(check, T("Checks that the game and your game files are in place."));
        check.Click += (s, e) => ShowPcCheck(owner, false);
        f.Controls.Add(check);
        var shortcut = new Button { Text = T("Desktop shortcut"), Left = ColX + half + 10, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(shortcut, T("Puts a Crimson Skies shortcut to this launcher on your desktop."));
        shortcut.Click += (s, e) => MakeShortcut(owner);
        shortcut.Visible = !OnWine();   // under Wine / Proton a Windows shortcut doesn't reach the real desktop (review)
        f.Controls.Add(shortcut);
        y += 42;
        // (Shagg 2026-11-29) the game in the Steam library, for Steam and a Steam Deck's Game Mode
        var steamBtn = new Button { Text = T("Add to Steam"), Left = ColX, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(steamBtn, T("Adds Crimson Skies to your Steam library, so it starts from Steam (and a Steam Deck's Game Mode). Close Steam first."));
        steamBtn.Click += (s, e) => AddToSteam(owner);
        f.Controls.Add(steamBtn);
        y += 42;
        var shaders = new Button { Text = T("Clear shaders"), Left = ColX, Top = y, Width = half, Height = 32, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(shaders, T("If the picture looks wrong after a driver update: sets the saved shaders aside (in _old-files) so the game makes them again."));
        shaders.Click += (s, e) => ClearShaders(owner);
        f.Controls.Add(shaders);
        y += 42;
        // the credit NVIDIA's DLSS licence asks for (7.1b), and the others' (Shagg 2026-11-15)
        f.Controls.Add(new Label { Text = T("This product uses NVIDIA DLSS and AMD FSR. NVIDIA, NVIDIA RTX and DLSS are trademarks of NVIDIA Corporation. Button pictures by Kenney."),
                                   Left = ColX, Top = y, Width = f.Width - ColX * 2 - 20, Height = 40, ForeColor = Cream, BackColor = Color.Transparent, Font = UiFont(9, FontStyle.Regular) });
        y += 44;
        f.Controls.Add(new Label { Left = 0, Top = y, Width = 1, Height = 12, BackColor = Color.Transparent });   // room under the last row when scrolled
        // what each control showed when the page was made (or last saved): only what the player changed is written (review)
        var was = new Dictionary<Control, string>();
        Func<Control, string> Now = c => c is CheckBox ? ((CheckBox)c).Checked.ToString() : c is NumericUpDown ? ((NumericUpDown)c).Value.ToString(CultureInfo.InvariantCulture) : c is ComboBox ? (c as ComboBox).SelectedIndex.ToString() : c.Text;
        Func<Control, bool> Changed = c => { string v; return !was.TryGetValue(c, out v) || v != Now(c); };
        // (review 2026-11-28) the controls as made here: some move to the Controls page later (MoveSection), and a save
        // must renew theirs too, or one set back to its first value wasn't written
        var watched = new List<Control>();
        foreach (Control c in f.Controls) if (c is CheckBox || c is NumericUpDown || c is ComboBox) watched.Add(c);
        Action snap = () => { foreach (Control c in watched) was[c] = Now(c); };
        snap();
        return () => {
            if (Changed(vib)) Set("input", "vibration", ((int)vib.Value).ToString(), false);
            if (Changed(dz)) Set("input", "stick_deadzone", ((int)dz.Value).ToString(), false);
            if (Changed(trig)) Set("input", "trigger_threshold", ((int)trig.Value).ToString(), false);
            if (Changed(bg)) Set("window", "background_input", bg.Checked ? "true" : "false", false);
            if (Changed(kb)) Set("keyboard", "enabled", kb.Checked ? "true" : "false", false);
            if (Changed(ms)) Set("keyboard", "mouse_sensitivity", ((int)ms.Value).ToString(), false);
            if (Changed(inv)) Set("keyboard", "mouse_invert_y", inv.Checked ? "true" : "false", false);
            if (Changed(mm)) Set("keyboard", "mouse_menus", mm.Checked ? "true" : "false", false);
            if (Changed(br)) Set("graphics", "brightness", (br.Value / 100).ToString("0.00", CultureInfo.InvariantCulture), false);
            if (Changed(look)) Set("graphics", "colour_look", ((Choice)look.SelectedItem).Value, true);
            if (Changed(ls)) Set("graphics", "look_strength", ((int)ls.Value).ToString(), false);
            if (Changed(sh)) Set("graphics", "sharpening", ((int)sh.Value).ToString(), false);
            if (Changed(s2)) Set("graphics", "smooth_2d", s2.Checked ? "true" : "false", false);
            if (Changed(hdr)) Set("graphics", "hdr", hdr.Checked ? "true" : "false", false);
            if (Changed(subs)) Set("graphics", "movie_subtitles", subs.Checked ? "true" : "false", false);
            if (Changed(msh)) Set("graphics", "movie_sharpening", ((int)msh.Value).ToString(), false);
            if (Changed(usc)) Set("network", "us_compatible", usc.Checked ? "true" : "false", false);
            if (Changed(lu)) Set("graphics", "live_upscale", lu.Checked ? "true" : "false", false);
            if (Changed(si)) Set("display", "skip_intro", si.Checked ? "true" : "false", false);
            if (Changed(pu)) Set("window", "pause_unfocused", pu.Checked ? "true" : "false", false);
            if (Changed(mu)) Set("window", "mute_unfocused", mu.Checked ? "true" : "false", false);
            if (Changed(ff)) Set("system", "fast_forward_speed", ((int)ff.Value).ToString(), false);
            if (Changed(god)) Set("gameplay", "invincible", god.Checked ? "true" : "false", false);
            if (Changed(sg)) Set("gameplay", "super_guns", sg.Checked ? "true" : "false", false);
            if (Changed(ap)) Set("gameplay", "all_planes", ap.Checked ? "true" : "false", false);
            if (Changed(uh)) Set("gameplay", "ultra_hard", uh.Checked ? "true" : "false", false);
            if (Changed(dt)) Set("gameplay", "damage_taken", ((int)dt.Value).ToString(), false);
            if (Changed(dd2)) Set("gameplay", "damage_dealt", ((int)dd2.Value).ToString(), false);
            if (Changed(slow)) Set("gameplay", "slow_motion", ((Choice)slow.SelectedItem).Value, true);
            if (Changed(dsTrig)) Set("input", "adaptive_triggers", dsTrig.Checked ? "true" : "false", false);
            if (Changed(xbTrig)) Set("input", "impulse_triggers", xbTrig.Checked ? "true" : "false", false);
            if (Changed(tilt)) Set("input", "tilt_steering", tilt.Checked ? "true" : "false", false);
            if (Changed(trange)) Set("input", "tilt_range", ((int)trange.Value).ToString(), false);
            if (Changed(cblind)) Set("graphics", "colour_blind", ((Choice)cblind.SelectedItem).Value, true);
            if (Changed(aout)) Set("audio", "output", ((Choice)aout.SelectedItem).Value, true);
            if (Changed(dumpTex)) Set("textures", "dump", dumpTex.Checked ? "true" : "false", false);
            var used = new List<string>();
            for (int i = 0; i < modList.Items.Count; i++) if (modList.GetItemChecked(i)) used.Add(modList.Items[i].ToString());
            // a ticked mod whose folder is away for now (a moved drive) keeps its place at the end (review)
            var listed = new List<string>();
            foreach (object o in modList.Items) listed.Add(o.ToString());
            foreach (string m in Get("system", "mods", "").Split(','))
                if (m.Trim().Length > 0 && !listed.Exists(x => string.Equals(x, m.Trim(), StringComparison.OrdinalIgnoreCase))) used.Add(m.Trim());
            string mods = string.Join(",", used.ToArray());
            if (mods != Get("system", "mods", "")) Set("system", "mods", mods, true);
            snap();
        };
    }

    // ---- online play without a server (online plan steps 3 and 5, Shagg 2026-11-12: "no sign-up, no paying, people
    // just connect to each other"). The host's join code is its internet address with a check letter, in letters and
    // digits that can't be mistaken for each other; the friend types it in and the launcher puts the address in
    // [network] join_ip. The address is found with STUN: free public servers (Google, Cloudflare) that answer "what
    // address do you see me at?" with no account or key. [network] stun = false turns that off (type the address in).
    const string CodeAlphabet = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";  // 32 symbols: no 0/O, 1/I
    static string MakeCode(IPAddress ip) {
        byte[] b = ip.GetAddressBytes();
        if (b.Length != 4) return null;
        ulong v = 0;
        foreach (byte x in b) v = (v << 8) | x;
        v = (v << 8) | Check(b);  // 40 bits: 8 symbols
        var s = new char[8];
        for (int i = 7; i >= 0; i--) { s[i] = CodeAlphabet[(int)(v & 31)]; v >>= 5; }
        string tag = ModsTag();
        return new string(s, 0, 4) + "-" + new string(s, 4, 4) + (tag.Length > 0 ? "-" + tag : "");
    }
    // the mods in use as 4 more symbols on the host's code (Shagg 2026-11-26, as COGBox checks them in System Link):
    // 20 bits of a hash of the ticked mods' names; none without mods, so a code without mods stays as before
    // the mods ticked now on the More page (review 2026-11-27: the saved list, so a host's code was a tick behind)
    static Func<string> CurrentMods = () => Get("system", "mods", "");

    static string ModsTag() {
        var names = new List<string>();
        foreach (string m in CurrentMods().Split(',')) if (m.Trim().Length > 0) names.Add(m.Trim().ToLowerInvariant());
        if (names.Count == 0) return "";
        names.Sort(StringComparer.Ordinal);
        uint h = 2166136261;
        foreach (char c in string.Join(",", names.ToArray())) { h ^= c; h *= 16777619; }
        var t = new char[4];
        for (int i = 3; i >= 0; i--) { t[i] = CodeAlphabet[(int)(h & 31)]; h >>= 5; }
        return new string(t);
    }
    static string lastCodeMods = "";   // the mods tag of the code ReadCode read last ("" for none)
    static bool lastWasCode;   // ReadCode read a join code, not an address or name (review 2026-11-28)
    static byte Check(byte[] b) {  // catches a mistyped or swapped symbol
        int c = 0x5A;
        for (int i = 0; i < 4; i++) c = ((c * 31) + b[i] + i * 7) & 0xFF;
        return (byte)c;
    }
    // a join code, or an address or name as before; null when it is neither (or the check letter is wrong)
    static string ReadCode(string text) {
        string t = text.Trim().ToUpperInvariant().Replace("-", "").Replace(" ", "");
        lastCodeMods = "";
        lastWasCode = false;
        // a host with mods: their tag after the address (only when all 12 are code symbols: "192.168.0.10" is 12 long
        // too, and stays an address - review)
        bool allCode = true;
        foreach (char c in t) if (CodeAlphabet.IndexOf(c) < 0) { allCode = false; break; }
        if (t.Length == 12 && allCode) {
            lastCodeMods = t.Substring(8);
            t = t.Substring(0, 8);
        }
        if (t.Length == 8) {
            ulong v = 0; bool ok = true;
            foreach (char c in t) {
                int k = CodeAlphabet.IndexOf(c);
                if (k < 0) { ok = false; break; }
                v = (v << 5) | (uint)k;
            }
            if (ok) {
                var b = new byte[] { (byte)(v >> 32), (byte)(v >> 24), (byte)(v >> 16), (byte)(v >> 8) };
                if ((byte)v == Check(b)) { lastWasCode = true; return new IPAddress(b).ToString(); }
                return null;
            }
        }
        IPAddress a;
        if (IPAddress.TryParse(text.Trim(), out a)) return a.ToString();
        string name = text.Trim();
        return name.Length > 0 && name.Contains(".") && !name.Contains(" ") ? name : null;
    }
    // this PC's internet address as a STUN server sees it; null if none answers (or STUN is off)
    static readonly string[] StunServers = { "stun.l.google.com:19302", "stun.cloudflare.com:3478", "stun1.l.google.com:19302" };

    // one STUN question from this socket: the address and port the server saw it at; null for no answer
    static IPEndPoint StunAsk(System.Net.Sockets.UdpClient u, string server) {
        try {
            string[] hp = server.Split(':');
            IPAddress srv = null;
            foreach (var a in Dns.GetHostAddresses(hp[0])) if (a.AddressFamily == System.Net.Sockets.AddressFamily.InterNetwork) { srv = a; break; }
            if (srv == null) return null;
            u.Client.ReceiveTimeout = 1500;
            var req = new byte[20];
            req[1] = 1;  // binding request, no attributes
            req[4] = 0x21; req[5] = 0x12; req[6] = 0xA4; req[7] = 0x42;
            var id = new byte[12];
            using (var rng = new System.Security.Cryptography.RNGCryptoServiceProvider()) rng.GetBytes(id);   // unguessable (review 2026-11-28)
            Array.Copy(id, 0, req, 8, 12);
            u.Send(req, req.Length, new IPEndPoint(srv, int.Parse(hp[1])));
            for (int tries = 0; tries < 3; tries++) {  // a late answer to an earlier question may come first
                var from = new IPEndPoint(IPAddress.Any, 0);
                byte[] r = u.Receive(ref from);
                if (r.Length < 20 || r[0] != 1 || r[1] != 1) continue;
                bool mine = true;
                for (int i = 8; i < 20; i++) if (r[i] != req[i]) mine = false;
                if (!mine) continue;
                for (int p = 20; p + 4 <= r.Length;) {
                    int type = (r[p] << 8) | r[p + 1], len = (r[p + 2] << 8) | r[p + 3];
                    if (p + 4 + len > r.Length) break;
                    if ((type == 0x0020 || type == 0x0001) && len >= 8 && r[p + 5] == 1) {
                        bool x = type == 0x0020;
                        int port = ((r[p + 6] << 8) | r[p + 7]) ^ (x ? 0x2112 : 0);
                        var b = new byte[4];
                        for (int i = 0; i < 4; i++) b[i] = (byte)(r[p + 8 + i] ^ (x ? req[4 + i] : 0));
                        return new IPEndPoint(new IPAddress(b), port);
                    }
                    p += 4 + ((len + 3) & ~3);
                }
                return null;
            }
        } catch (Exception) { }
        return null;
    }

    // this PC's internet address as a STUN server sees it; null if none answers
    static IPAddress PublicAddress() {
        try {
            using (var u = new System.Net.Sockets.UdpClient(0, System.Net.Sockets.AddressFamily.InterNetwork))
                foreach (string s in StunServers) { var e = StunAsk(u, s); if (e != null) return e.Address; }
        } catch (Exception) { }
        return null;
    }

    // Test connection: ask two STUN servers from the game's own port (1000, free while the game is closed) and compare
    // what they saw. Same port, kept at 1000: friends get through with UPnP or a two-way code. Same port, changed: the
    // two-way code may work. A different port for each server ("symmetric NAT"): only UPnP, ports opened by hand or a VPN.
    static string TestConnection() {
        System.Net.Sockets.UdpClient u = null;
        int local = 1000;
        try { u = new System.Net.Sockets.UdpClient(local, System.Net.Sockets.AddressFamily.InterNetwork); }
        catch (Exception) { local = 0; try { u = new System.Net.Sockets.UdpClient(0, System.Net.Sockets.AddressFamily.InterNetwork); } catch (Exception) { return T("Couldn't open a network port on this PC."); } }
        using (u) {
            var seen = new List<IPEndPoint>();
            foreach (string s in StunServers) { var e = StunAsk(u, s); if (e != null) seen.Add(e); if (seen.Count == 2) break; }
            if (seen.Count == 0) return T("No answer from the free test servers: offline, or a VPN or firewall is in the way.");
            if (seen.Count == 1) return T("Only one test server answered (internet address ") + seen[0].Address + T("). Try again in a moment.");
            if (!seen[0].Address.Equals(seen[1].Address) || seen[0].Port != seen[1].Port)
                return T("Your router gives each connection a new port (a strict router). Others can join you only with 'Open ports on my router automatically' working, ports 1000-1003 and 1016-1019 (UDP) opened by hand, or a VPN such as Radmin VPN.");
            if (local == 1000 && seen[0].Port == 1000)
                return T("Good: your router keeps the game's ports. Friends can join with your code; if they can't see your game, swap codes both ways.");
            return T("OK: your router changes port numbers but keeps them steady. Swap codes both ways (Host: 'Friend's code'), and it should connect.");
        }
    }

    // a PowerShell command's output (Windows' own tools for its network settings); null when it fails or takes over 20 s
    static string PowerShell(string command) {
        try {
            var psi = new ProcessStartInfo("powershell.exe", "-NoProfile -NonInteractive -Command \"" + command.Replace("\"", "\\\"") + "\"");
            psi.UseShellExecute = false; psi.RedirectStandardOutput = true; psi.RedirectStandardError = true; psi.CreateNoWindow = true;
            using (var p = Process.Start(psi)) {
                var read = p.StandardOutput.ReadToEndAsync();
                p.StandardError.ReadToEndAsync();
                if (!p.WaitForExit(20000)) { try { p.Kill(); } catch (Exception) { } return null; }
                if (p.ExitCode != 0) return null;
                return read.Result;
            }
        } catch (Exception) { return null; }
    }

    // Windows' side of system link and online play: a VPN's network marked Public (Radmin VPN and Hamachi often are),
    // and firewall rules that block the game. Advice only: nothing is changed. Empty when all is well, or under Wine.
    static string WindowsNetworkCheck() {
        if (OnWine()) return "";
        var notes = new List<string>();
        // one PowerShell for both (review: two starts doubled the wait): the connected networks ("N|alias|name|category")
        // and the enabled inbound firewall rules for the game's own two programs, by file name ("R|action|profiles")
        string o = PowerShell("Get-NetConnectionProfile | ForEach-Object { 'N|' + $_.InterfaceAlias + '|' + $_.Name + '|' + $_.NetworkCategory }; " +
                              "Get-NetFirewallApplicationFilter | Where-Object { @('crimsonskies.exe','crimsonskiesus.exe') -contains ([IO.Path]::GetFileName([string]$_.Program)).ToLower() } | " +
                              "Get-NetFirewallRule | Where-Object { $_.Enabled -eq 'True' -and $_.Direction -eq 'Inbound' } | ForEach-Object { 'R|' + [string]$_.Action + '|' + [string]$_.Profile }");
        if (o == null) return "";  // PowerShell missing, slow or refused: no advice rather than wrong advice (review)
        var categories = new List<string>();
        bool block = false, allow = false;
        foreach (string line in o.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries)) {
            string[] p = line.Split('|');
            if (p[0] == "N" && p.Length >= 4) {
                string cat = p[3].Trim();
                categories.Add(cat == "DomainAuthenticated" ? "Domain" : cat);
                if (cat != "Public") continue;
                string both = (p[1] + " " + p[2]).ToLowerInvariant();
                string vpn = both.Contains("radmin") ? "Radmin VPN" : both.Contains("hamachi") ? "Hamachi" : both.Contains("zerotier") ? "ZeroTier" :
                             both.Contains("tailscale") ? "Tailscale" : both.Contains("meshnet") || both.Contains("nordlynx") ? "NordVPN Meshnet" : null;
                if (vpn != null)
                    notes.Add(vpn + T(" is a Public network in Windows, so its firewall hides your game from players on it. Make it Private: Windows Settings > Network & internet > ") + p[1].Trim() + T(" > Private network."));
            } else if (p[0] == "R" && p.Length >= 3) {
                // a rule counts only for the kinds of network this PC is on now (review: a Public-only Block rule
                // said "blocked" on a Private network)
                string prof = p[2];
                bool here = prof.Contains("Any");
                foreach (string c in categories) if (prof.Contains(c)) here = true;
                if (!here) continue;
                if (p[1].StartsWith("Block")) block = true;
                if (p[1].StartsWith("Allow")) allow = true;
            }
        }
        if (block)
            notes.Add(T("Windows Firewall blocks the game on this network (probably its first question was cancelled). Allow it: Windows Security > Firewall & network protection > Allow an app through firewall > Change settings, tick CrimsonSkies for Private and Public."));
        else if (!allow)
            notes.Add(T("Windows will ask about the firewall the first time you host: choose Allow, with both Private and Public ticked."));
        return string.Join("\n", notes.ToArray());
    }

    // the Online page: Host (shows the join code to give a friend) or Join (type the friend's code). Returns null when
    // closed, "" for Host, or the address to join.
    // the Online page (was its own window): shown in the box in place of the settings; Host and Join call done with the
    // friend's address ("" to host alone). Returns what finds this PC's address, run each time the page is shown
    static Action OnlinePanel(Panel f, ToolTip tt, Action<string> done) {
        Func<string, int, Label> Head = (t, top) => {
            var l = new Label { Text = t.ToUpperInvariant(), Left = 16, Top = top, Width = 500, Height = 24, ForeColor = GoldLight, BackColor = Color.Transparent, Font = UiFont(11, FontStyle.Bold) };
            f.Controls.Add(l); return l;
        };
        Func<string, int, int, Label> Info = (t, top, hgt) => {
            var l = new Label { Text = t, Left = 16, Top = top, Width = 500, Height = hgt, ForeColor = Cream, BackColor = Color.Transparent, Font = UiFont(10, FontStyle.Regular) };
            f.Controls.Add(l); return l;
        };
        Func<string, int, int, Button> Btn = (t, left, top) => {
            var b = new Button { Text = t, Left = left, Top = top, Width = 120, Height = 34, BackColor = Gold, ForeColor = Ink, FlatStyle = FlatStyle.Flat };
            f.Controls.Add(b); return b;
        };
        bool stunOn = Get("network", "stun", "true") == "true";
        Head(T("Host a game"), 12);
        Info(T("Your code: give it to your friend. Then press Host and pick System Link in the game's menu."), 38, 34);
        var code = new TextBox { Left = 16, Top = 76, Width = 200, ReadOnly = true, Font = new Font("Consolas", 16, FontStyle.Bold), BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream };
        f.Controls.Add(code);
        var copy = new Button { Text = T("Copy"), Left = 226, Top = 76, Width = 70, Height = 34, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        f.Controls.Add(copy);
        var host = Btn(T("Host"), 306, 76);
        var hostNote = Info("", 116, 34);
        var manual = new TextBox { Left = 16, Top = 152, Width = 200, Visible = false, BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream };
        tt.SetToolTip(manual, T("Your internet address (search 'what is my IP' in a browser), to turn into a code."));
        f.Controls.Add(manual);
        int asked = 0;
        Action<IPAddress> show = me => {
            if (me != null) { code.Text = MakeCode(me); hostNote.Text = T("Your friends need the game's ports reachable: 'Open ports on my router automatically' does that on most routers."); manual.Visible = false; }
            else { code.Text = ""; hostNote.Text = stunOn ? T("Couldn't find your internet address (offline, or a VPN?). Type it below to make a code:") : T("Automatic address finding is off. Type your internet address below to make a code:"); manual.Visible = true; }
        };
        // asked on a thread of its own (up to a few seconds), so the window keeps answering
        Action find = () => {
            int n = ++asked;
            if (!stunOn) { show(null); return; }
            hostNote.Text = T("Finding your internet address..."); code.Text = ""; manual.Visible = false;
            bool on = stunOn;
            new System.Threading.Thread(() => {
                IPAddress me = on ? PublicAddress() : null;
                try { if (!f.IsDisposed) f.BeginInvoke((Action)(() => { if (n == asked && !f.IsDisposed) show(me); })); } catch (InvalidOperationException) { }
            }) { IsBackground = true }.Start();
        };
        manual.TextChanged += (s, e) => {
            IPAddress a; string m = manual.Text.Trim();
            code.Text = m.Split('.').Length == 4 && IPAddress.TryParse(m, out a) ? (MakeCode(a) ?? "") : "";
        };
        copy.Click += (s, e) => {
            if (code.Text.Length == 0) return;
            try { Clipboard.SetDataObject(code.Text, true, 5, 100); } catch (Exception) { hostNote.Text = T("Couldn't copy (another program has the clipboard): select the code and press Ctrl+C."); }
        };
        var back = new TextBox { Left = 16, Top = 186, Width = 200, Font = new Font("Consolas", 12, FontStyle.Bold), CharacterCasing = CharacterCasing.Upper, BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream };
        var backLab = new Label { Text = T("Friend's code, if they can't find your game"), Left = 226, Top = 182, Width = 290, Height = 34, ForeColor = Cream, BackColor = Color.Transparent, Font = UiFont(10, FontStyle.Regular) };
        tt.SetToolTip(back, T("When a router doesn't open ports by itself, both players type in each other's code: the game then opens the way from both ends."));
        f.Controls.Add(back); f.Controls.Add(backLab);
        host.Click += (s, e) => {
            if (back.Text.Trim().Length == 0) { done(""); return; }
            string addr = ReadCode(back.Text);
            if (addr == null) { hostNote.ForeColor = Color.Goldenrod; hostNote.Text = T("Your friend's code doesn't look right: check each letter."); return; }
            done(addr);  // listed like a join: the game punches through to it (SDK patch 0028)
        };

        Head(T("Join a friend"), 236);
        Info(T("Type the code your friend gave you, press Join, then pick System Link in the game's menu and choose their game. Not there? Give them your code (above) to type in too."), 262, 52);
        var join = new TextBox { Left = 16, Top = 318, Width = 200, Font = new Font("Consolas", 16, FontStyle.Bold), CharacterCasing = CharacterCasing.Upper, BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream };
        f.Controls.Add(join);
        var go = Btn(T("Join"), 306, 318);
        var joinNote = Info("", 358, 34);
        go.Click += (s, e) => {
            string addr = ReadCode(join.Text);
            if (addr == null) { joinNote.ForeColor = Color.Goldenrod; joinNote.Text = T("That code doesn't look right: check each letter with your friend."); return; }
            if (lastWasCode && lastCodeMods != ModsTag() &&
                MessageBox.Show(f, T("Your friend's game uses different mods from yours (the mods ticked on the More page). Playing together may go wrong: both of you need the same mods.\n\nJoin anyway?"),
                                T("Different mods"), MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) != DialogResult.Yes) return;
            done(addr);
        };

        var stun = new CheckBox { Text = T("Find my internet address automatically (free public STUN, no account)"), Left = 16, Top = 406, Width = 500, Height = 26, ForeColor = Cream, BackColor = Color.Transparent, Font = UiFont(10, FontStyle.Regular), Checked = stunOn };
        tt.SetToolTip(stun, T("Asks a free public server (Google or Cloudflare) what address it sees this PC at. Nothing is signed up for or stored. Off: type your address in yourself."));
        stun.CheckedChanged += (s, e) => { stunOn = stun.Checked; Set("network", "stun", stunOn ? "true" : "false", false); find(); };  // saved with the rest at Play
        f.Controls.Add(stun);
        // (review 2026-11-28) the router setting the messages above name, here as well as in the in-game menu
        var upnpBox = new CheckBox { Text = T("Open ports on my router automatically"), Left = 16, Top = 434, Width = 500, Height = 26, ForeColor = Cream, BackColor = Color.Transparent, Font = UiFont(10, FontStyle.Regular), Checked = Get("network", "upnp", "true") == "true" };
        tt.SetToolTip(upnpBox, T("For a game started here (Host or Join) only: asks your router (UPnP) to let your friends' games reach yours, and closes it again when the game ends. Single player opens nothing."));
        upnpBox.CheckedChanged += (s, e) => Set("network", "upnp", upnpBox.Checked ? "true" : "false", false);
        f.Controls.Add(upnpBox);
        var test = new Button { Text = T("Test connection"), Left = 16, Top = 466, Width = 140, Height = 30, BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat };
        tt.SetToolTip(test, T("Asks two free public servers how your router passes the game's traffic, and checks Windows' network and firewall settings for the game (a few seconds; the game must be closed). Nothing is changed."));
        var testNote = Info("", 502, 24);  // grows to its text (Windows' network advice can be about 12 lines)
        f.Controls.Add(test);
        test.Click += (s, e) => {
            test.Enabled = false; testNote.ForeColor = Cream; testNote.Text = T("Testing...");
            new System.Threading.Thread(() => {
                string r = TestConnection();
                string w = WindowsNetworkCheck();
                if (w.Length > 0) r += "\n" + w;
                try { if (!f.IsDisposed) f.BeginInvoke((Action)(() => { if (!f.IsDisposed) { testNote.Text = r; testNote.Height = TextRenderer.MeasureText(r, testNote.Font, new Size(testNote.Width, 0), TextFormatFlags.WordBreak).Height + 8; test.Enabled = true; } })); } catch (InvalidOperationException) { }
            }) { IsBackground = true }.Start();
        };
        return () => { hostNote.ForeColor = Cream; joinNote.ForeColor = Cream; joinNote.Text = ""; testNote.Text = ""; testNote.Height = 24; find(); };
    }

    // ---- other platforms (platform check, 2026-11-12): Wine / Proton / CrossOver and graphics cards other than NVIDIA
    [DllImport("kernel32.dll", CharSet = CharSet.Ansi)] static extern IntPtr GetModuleHandleA(string name);
    [DllImport("kernel32.dll", CharSet = CharSet.Ansi)] static extern IntPtr GetProcAddress(IntPtr module, string name);
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct DisplayDevice {
        public int cb;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string DeviceName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string DeviceString;
        public int StateFlags;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string DeviceID;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string DeviceKey;
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool EnumDisplayDevicesW(string device, uint num, ref DisplayDevice dd, uint flags);

    // the AI upscaler's ncnn.dll needs Microsoft's Visual C++ runtime (msvcp140, vcruntime140, vcruntime140_1); asked
    // once a session when it is missing, with Microsoft's download (Shagg 2026-11-27). Proton and Wine bring their own
    static bool vcAsked;
    static void CheckVcRuntime(Form owner, string exeDir) {
        if (vcAsked || OnWine()) return;
        vcAsked = true;
        try {
            string win = Environment.GetFolderPath(Environment.SpecialFolder.Windows);
            // the 64-bit System32 also from a 32-bit launcher
            string sys = Environment.Is64BitProcess || !Environment.Is64BitOperatingSystem ? Environment.SystemDirectory : Path.Combine(win, "Sysnative");
            bool has = true;
            foreach (string d in new[] { "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll" })
                if (!File.Exists(Path.Combine(sys, d)) && !File.Exists(Path.Combine(exeDir, d))) has = false;   // (beside the game: review)
            if (has) return;
            if (MessageBox.Show(owner, T("The AI upscaler needs Microsoft's Visual C++ runtime, which isn't on this PC. Open Microsoft's download? The game starts without the AI upscaler until it is installed."),
                                T("Sharper HUD, menus and text (AI)"), MessageBoxButtons.YesNo, MessageBoxIcon.Information) == DialogResult.Yes)
                Process.Start("https://aka.ms/vs/17/release/vc_redist.x64.exe");
        } catch (Exception) { }
    }

    // a key as the settings file names it (sdk/runtime/core/keys.h kKeys); null for one the game can't take (Shagg
    // 2026-11-27: the launcher's Keyboard page)
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int vk);
    static string KeyName(Keys k) {
        if (k >= Keys.A && k <= Keys.Z) return k.ToString();
        if (k >= Keys.D0 && k <= Keys.D9) return ((char)('0' + (k - Keys.D0))).ToString();
        if (k >= Keys.NumPad0 && k <= Keys.NumPad9) return "Numpad" + (k - Keys.NumPad0);
        switch (k) {
            case Keys.F1: return "F1"; case Keys.F2: return "F2"; case Keys.F4: return "F4"; case Keys.F5: return "F5";
            case Keys.F6: return "F6"; case Keys.F11: return "F11"; case Keys.F12: return "F12";
            case Keys.Space: return "Space"; case Keys.Return: return "Enter"; case Keys.Escape: return "Esc"; case Keys.Tab: return "Tab";
            case Keys.Back: return "Backspace"; case Keys.Capital: return "CapsLock";
            case Keys.ShiftKey: case Keys.LShiftKey: case Keys.RShiftKey: return (GetAsyncKeyState(0xA1) & 0x8000) != 0 ? "RShift" : "LShift";
            case Keys.ControlKey: case Keys.LControlKey: case Keys.RControlKey: return (GetAsyncKeyState(0xA3) & 0x8000) != 0 ? "RCtrl" : "LCtrl";
            case Keys.Menu: case Keys.LMenu: case Keys.RMenu: return (GetAsyncKeyState(0xA5) & 0x8000) != 0 ? "RAlt" : "LAlt";
            case Keys.Up: return "Up"; case Keys.Down: return "Down"; case Keys.Left: return "Left"; case Keys.Right: return "Right";
            case Keys.Insert: return "Insert"; case Keys.Delete: return "Delete"; case Keys.Home: return "Home"; case Keys.End: return "End";
            case Keys.PageUp: return "PageUp"; case Keys.PageDown: return "PageDown";
            case Keys.Multiply: return "NumpadStar"; case Keys.Add: return "NumpadPlus"; case Keys.Subtract: return "NumpadMinus";
            case Keys.Decimal: return "NumpadDot"; case Keys.Divide: return "NumpadSlash";
            case Keys.OemMinus: return "Minus"; case Keys.Oemplus: return "Equals"; case Keys.Oemcomma: return "Comma";
            case Keys.OemPeriod: return "Period"; case Keys.OemQuestion: return "Slash"; case Keys.OemSemicolon: return "Semicolon";
            case Keys.OemQuotes: return "Apostrophe"; case Keys.Oemtilde: return "Grave";
        }
        return null;
    }

    // running under Wine (Proton on Linux / Steam Deck, CrossOver on a Mac): ntdll has wine_get_version
    static bool OnWine() {
        try { IntPtr nt = GetModuleHandleA("ntdll.dll"); return nt != IntPtr.Zero && GetProcAddress(nt, "wine_get_version") != IntPtr.Zero; }
        catch (Exception) { return false; }
    }
    // an NVIDIA graphics card in this PC (PCI vendor 10DE); when it can't be told, true, so nothing is hidden by mistake
    static bool HasNvidia() {
        try {
            bool any = false;
            for (uint i = 0; i < 16; i++) {
                var dd = new DisplayDevice(); dd.cb = Marshal.SizeOf(typeof(DisplayDevice));
                if (!EnumDisplayDevicesW(null, i, ref dd, 0)) break;
                if (string.IsNullOrEmpty(dd.DeviceID)) continue;
                any = true;
                if (dd.DeviceID.ToUpperInvariant().Contains("VEN_10DE")) return true;
            }
            return !any;
        } catch (Exception) { return true; }
    }
    // a shortcut to the launcher on the desktop (Windows' own WScript.Shell); an existing one is left as it is
    // ---- Add to Steam (Shagg 2026-11-29): this launcher as a non-Steam game in every Steam account's shortcuts.vdf on
    // this PC (or, under Wine / Proton, in the Linux Steam's). Steam rewrites that file as it closes, so it must be
    // closed. The file is read whole first and left as it was if anything in it is not understood; a copy of it is
    // kept beside it before the write.
    sealed class Vdf { public string Key; public byte Type; public string Str; public int Int; public ulong U64; public List<Vdf> Kids; }
    static List<Vdf> ReadVdf(BinaryReader r) {
        var list = new List<Vdf>();
        for (;;) {
            byte t = r.ReadByte();
            if (t == 8) return list;
            var n = new Vdf { Type = t, Key = CStr(r) };
            if (t == 0) n.Kids = ReadVdf(r);
            else if (t == 1) n.Str = CStr(r);
            else if (t == 2) n.Int = r.ReadInt32();
            else if (t == 7) n.U64 = r.ReadUInt64();
            else throw new InvalidDataException("type " + t);
            list.Add(n);
        }
    }
    static string CStr(BinaryReader r) {
        var b = new List<byte>();
        for (byte c; (c = r.ReadByte()) != 0;) b.Add(c);
        return Encoding.UTF8.GetString(b.ToArray());
    }
    static void WriteVdf(BinaryWriter w, List<Vdf> list) {
        foreach (Vdf n in list) {
            w.Write(n.Type); WCStr(w, n.Key);
            if (n.Type == 0) WriteVdf(w, n.Kids);
            else if (n.Type == 1) WCStr(w, n.Str);
            else if (n.Type == 2) w.Write(n.Int);
            else w.Write(n.U64);
        }
        w.Write((byte)8);
    }
    static void WCStr(BinaryWriter w, string s) { w.Write(Encoding.UTF8.GetBytes(s)); w.Write((byte)0); }
    static uint Crc32(byte[] data) {
        uint c = 0xFFFFFFFF;
        foreach (byte b in data) { c ^= b; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (uint)-(int)(c & 1)); }
        return ~c;
    }
    // the Steam folders' userdata, and the launcher as Steam will start it (a Linux path under Wine), or null
    static List<string> SteamUserdata(out string exe, out string dir) {
        var found = new List<string>();
        exe = Application.ExecutablePath; dir = Root.TrimEnd('\\');
        if (OnWine()) {
            // Wine maps the Linux root to Z: - the launcher must live there for Linux Steam to start it
            string home = Environment.GetEnvironmentVariable("HOME") ?? "";
            if (!exe.StartsWith(@"Z:\", StringComparison.OrdinalIgnoreCase) || !home.StartsWith("/")) return found;
            exe = exe.Substring(2).Replace('\\', '/'); dir = dir.Substring(2).Replace('\\', '/');
            foreach (string s in new[] { "/.steam/steam", "/.local/share/Steam", "/.var/app/com.valvesoftware.Steam/.local/share/Steam" }) {
                string u = @"Z:" + (home + s + "/userdata").Replace('/', '\\');
                if (Directory.Exists(u) && !found.Exists(x => string.Equals(x, u, StringComparison.OrdinalIgnoreCase))) found.Add(u);
            }
            return found;
        }
        string steam = null;
        try { using (var k = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam")) steam = k == null ? null : k.GetValue("SteamPath") as string; } catch (Exception) { }
        if (steam != null && Directory.Exists(Path.Combine(steam.Replace('/', '\\'), "userdata"))) found.Add(Path.Combine(steam.Replace('/', '\\'), "userdata"));
        return found;
    }
    static void AddToSteam(Form owner) {
        string title = T("Add to Steam");
        if (!OnWine() && Process.GetProcessesByName("steam").Length > 0) { MessageBox.Show(owner, T("Close Steam first: it rewrites its list of games as it closes, which would undo this."), title); return; }
        string exe, dir;
        var roots = SteamUserdata(out exe, out dir);
        var configs = new List<string>();
        foreach (string u in roots)
            foreach (string acct in Directory.GetDirectories(u)) {
                string id = Path.GetFileName(acct);
                ulong idn; if (id == "0" || !ulong.TryParse(id, out idn)) continue;
                string cfg = Path.Combine(acct, "config");
                if (Directory.Exists(cfg)) configs.Add(Path.Combine(cfg, "shortcuts.vdf"));
            }
        if (configs.Count == 0) { MessageBox.Show(owner, T("Steam wasn't found on this PC."), title); return; }
        if (OnWine()) {
            // the Linux Steam, from Wine: its processes in /proc (review)
            bool running = false;
            string[] procs = new string[0];
            try { procs = Directory.GetDirectories(@"Z:\proc"); } catch (Exception) { }
            foreach (string pd in procs) {
                int pid;
                if (!int.TryParse(Path.GetFileName(pd), out pid)) continue;
                try {   // a process that ends meanwhile is just passed over (review)
                    string n = File.ReadAllText(Path.Combine(pd, "comm")).Trim();
                    if (n == "steam" || n == "steamwebhelper") { running = true; break; }
                } catch (Exception) { }
            }
            if (running) { MessageBox.Show(owner, T("Close Steam first: it rewrites its list of games as it closes, which would undo this."), title); return; }
            if (MessageBox.Show(owner, T("Is Steam closed? It rewrites its list of games as it closes, which would undo this."), title, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
        }
        const string name = "Crimson Skies: High Road to Revenge";
        string qexe = "\"" + exe + "\"", qdir = "\"" + dir + "\"";
        int appid = unchecked((int)(Crc32(Encoding.UTF8.GetBytes(qexe + name)) | 0x80000000u));
        int added = 0, already = 0;
        // every account's list read first: one that can't be read leaves them all as they were (review)
        var tops = new List<List<Vdf>>();
        foreach (string path in configs) {
            if (File.Exists(path) && new FileInfo(path).Length > 0) {
                try { using (var r = new BinaryReader(File.OpenRead(path))) tops.Add(ReadVdf(r)); }
                catch (Exception ex) { MessageBox.Show(owner, T("Steam's list of games couldn't be read, so nothing was changed: ") + ex.Message, title); return; }
            } else tops.Add(new List<Vdf> { new Vdf { Type = 0, Key = "shortcuts", Kids = new List<Vdf>() } });
        }
        var ready = new List<string>();
        try {
            for (int ci = 0; ci < configs.Count; ci++) {
                string path = configs[ci];
                List<Vdf> top = tops[ci];
                Vdf list = top.Find(n => n.Type == 0 && string.Equals(n.Key, "shortcuts", StringComparison.OrdinalIgnoreCase));
                if (list == null) { list = new Vdf { Type = 0, Key = "shortcuts", Kids = new List<Vdf>() }; top.Add(list); }
                bool have = list.Kids.Exists(e => e.Kids != null && e.Kids.Exists(k => string.Equals(k.Key, "Exe", StringComparison.OrdinalIgnoreCase) &&
                                              k.Str != null && string.Equals(k.Str.Trim('"'), exe, StringComparison.OrdinalIgnoreCase)));
                if (have) { already++; continue; }
                int next = 0;
                foreach (Vdf e in list.Kids) { int i; if (int.TryParse(e.Key, out i)) next = Math.Max(next, i + 1); }
                Func<string, string, Vdf> S = (k, v) => new Vdf { Type = 1, Key = k, Str = v };
                Func<string, int, Vdf> I = (k, v) => new Vdf { Type = 2, Key = k, Int = v };
                list.Kids.Add(new Vdf { Type = 0, Key = next.ToString(), Kids = new List<Vdf> {
                    I("appid", appid), S("AppName", name), S("Exe", qexe), S("StartDir", qdir), S("icon", OnWine() ? "" : exe),
                    S("ShortcutPath", ""), S("LaunchOptions", ""), I("IsHidden", 0), I("AllowDesktopConfig", 1), I("AllowOverlay", 1),
                    I("OpenVR", 0), I("Devkit", 0), S("DevkitGameID", ""), I("DevkitOverrideAppID", 0), I("LastPlayTime", 0),
                    S("FlatpakAppID", ""), new Vdf { Type = 0, Key = "tags", Kids = new List<Vdf>() } } });
                // written beside it first; every account's is put in place only once all are written (review)
                using (var w = new BinaryWriter(File.Create(path + ".tmp"))) WriteVdf(w, top);
                ready.Add(path);
            }
            foreach (string path in ready) {
                if (File.Exists(path)) File.Copy(path, path + ".before-crimson-skies-" + DateTime.Now.ToString("yyyyMMdd-HHmmss"), true);
                if (File.Exists(path)) File.Replace(path + ".tmp", path, null); else File.Move(path + ".tmp", path);
                added++;
            }
        } catch (Exception ex) {
            foreach (string path in ready) try { if (File.Exists(path + ".tmp") && added == 0) File.Move(path + ".tmp", path + ".unused-" + DateTime.Now.ToString("yyyyMMdd-HHmmss")); } catch (Exception) { }
            MessageBox.Show(owner, T("Couldn't add to Steam: ") + ex.Message, title); return;
        }
        MessageBox.Show(owner, added == 0 && already > 0 ? T("Crimson Skies is in your Steam library already.") : T("Added to Steam. Start Steam to find it in your library.") + (OnWine() ? T(" In its Properties, under Compatibility, choose Proton.") : ""), title);
    }

    static void MakeShortcut(Form owner) {
        try {
            string lnk = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "Crimson Skies.lnk");
            if (File.Exists(lnk)) { MessageBox.Show(owner, T("There's already a Crimson Skies shortcut on your desktop."), T("Desktop shortcut")); return; }
            Type t = Type.GetTypeFromProgID("WScript.Shell");
            if (t == null) { MessageBox.Show(owner, T("This PC can't make shortcuts."), T("Desktop shortcut")); return; }
            object sh = Activator.CreateInstance(t);
            object link = t.InvokeMember("CreateShortcut", System.Reflection.BindingFlags.InvokeMethod, null, sh, new object[] { lnk });
            Type lt = link.GetType();
            lt.InvokeMember("TargetPath", System.Reflection.BindingFlags.SetProperty, null, link, new object[] { Application.ExecutablePath });
            lt.InvokeMember("WorkingDirectory", System.Reflection.BindingFlags.SetProperty, null, link, new object[] { Root });
            lt.InvokeMember("IconLocation", System.Reflection.BindingFlags.SetProperty, null, link, new object[] { Application.ExecutablePath + ",0" });
            lt.InvokeMember("Save", System.Reflection.BindingFlags.InvokeMethod, null, link, null);
            MessageBox.Show(owner, T("Done: Crimson Skies is on your desktop."), T("Desktop shortcut"));
        } catch (Exception e) {
            MessageBox.Show(owner, T("The shortcut couldn't be made: ") + e.Message, T("Desktop shortcut"));
        }
    }

    // ---- Check this PC (at every start, and the More page's button): only what stops the game is shown ----
    static Func<string> CurrentVersion = () => ReadSmall(VersionIni, "jp");

    // the graphics cards: name and PCI vendor, from Windows' list of display adapters (which has a laptop's NVIDIA card
    // even when it drives no screen - review), else EnumDisplayDevices; empty when they can't be told
    static List<KeyValuePair<string, string>> Adapters() {
        var r = new List<KeyValuePair<string, string>>();
        try {
            using (var cls = Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"))
                if (cls != null)
                    foreach (string sub in cls.GetSubKeyNames()) {
                        if (sub.Length != 4) continue;
                        using (var k = cls.OpenSubKey(sub)) {
                            if (k == null) continue;
                            string name = k.GetValue("DriverDesc") as string, id = (k.GetValue("MatchingDeviceId") as string) ?? "";
                            if (string.IsNullOrEmpty(name) || id.ToLowerInvariant().StartsWith("root\\")) continue;   // not the basic display driver's stand-ins
                            bool seen = false;
                            foreach (var a in r) if (a.Key == name) seen = true;
                            if (!seen) r.Add(new KeyValuePair<string, string>(name, id.ToUpperInvariant()));
                        }
                    }
        } catch (Exception) { }
        if (r.Count > 0) return r;
        try {
            for (uint i = 0; i < 16; i++) {
                var dd = new DisplayDevice(); dd.cb = Marshal.SizeOf(typeof(DisplayDevice));
                if (!EnumDisplayDevicesW(null, i, ref dd, 0)) break;
                bool seen = false;
                foreach (var a in r) if (a.Key == dd.DeviceString) seen = true;
                if (!string.IsNullOrEmpty(dd.DeviceString) && !seen) r.Add(new KeyValuePair<string, string>(dd.DeviceString, (dd.DeviceID ?? "").ToUpperInvariant()));
            }
        } catch (Exception) { }
        return r;
    }
    // DLSS needs an NVIDIA RTX card (GeForce RTX, Quadro RTX, RTX A / Ada): a GTX can't. Unknown names: true
    static bool HasRtx() {
        var ad = Adapters();
        if (ad.Count == 0) return true;
        bool nvidia = false;
        foreach (var a in ad) {
            bool nv = a.Value.Contains("VEN_10DE") || a.Key.ToUpperInvariant().Contains("NVIDIA");
            if (nv && a.Key.ToUpperInvariant().Contains("RTX")) return true;
            nvidia |= nv;
        }
        return false;   // no NVIDIA card, or one that isn't RTX (a GTX can't run DLSS)
    }

    // Windows 10 or later: the registry's CurrentMajorVersionNumber (only on 10 and 11); Environment.OSVersion says
    // 6.2 there without a manifest (review)
    static string WindowsName() {
        try {
            using (var k = Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"SOFTWARE\Microsoft\Windows NT\CurrentVersion")) {
                if (k != null && k.GetValue("CurrentMajorVersionNumber") is int) {
                    string build = (k.GetValue("CurrentBuildNumber") as string) ?? "";
                    int b; int.TryParse(build, out b);
                    return (b >= 22000 ? T("Windows 11") : T("Windows 10")) + (build.Length > 0 ? T(" (build ") + build + ")" : "");
                }
            }
        } catch (Exception) { }
        return null;   // older than 10, or not told
    }

    // the game files a version needs: the disc's files (default.xbe) or its image (.iso) in its folder
    static bool HasGameFiles(bool us) {
        try {
            string g = GameFolder(us);
            if (File.Exists(Path.Combine(g, "default.xbe"))) return true;
            return Directory.GetFiles(g, "*.iso").Length > 0;
        } catch (Exception) { return false; }
    }

    // ---- the game installed by dropping it on the launcher (Shagg 2026-11-26): the disc's folder, its .iso or its
    // default.xbe, dropped on the window or on the launcher's icon. Its default.xbe says which disc it is (title
    // 4D530021; region 2 the Japanese disc -> game-jp, region 1 or 4 the US or European disc -> game-us); the files are
    // copied (the original is left as it was), a game already there is moved to _old-files, not deleted ----
    const uint TitleId = 0x4D530021;

    // the first 4 KB of default.xbe read from a folder or an Xbox disc image; null when there is none
    static byte[] XbeHead(string path) {
        if (Directory.Exists(path)) {
            string x = Path.Combine(path, "default.xbe");
            if (!File.Exists(x)) return null;
            using (var s = File.OpenRead(x)) { var b = new byte[Math.Min(s.Length, 8192)]; s.Read(b, 0, b.Length); return b; }
        }
        using (var s = File.OpenRead(path)) {
            // an Xbox disc image: the plain one (xiso) or the whole disc (the game's part further on)
            foreach (long off in new long[] { 0, 0x18300000L }) {   // the two the game reads (kernel/disc.cpp - review)
                if (off + 0x10000 + 0x800 > s.Length) continue;
                var h = new byte[0x800];
                s.Position = off + 0x10000; s.Read(h, 0, h.Length);
                if (Encoding.ASCII.GetString(h, 0, 20) != "MICROSOFT*XBOX*MEDIA") continue;
                uint dirSector = BitConverter.ToUInt32(h, 20), dirSize = BitConverter.ToUInt32(h, 24);
                if (dirSize == 0 || dirSize > 4 * 1024 * 1024) return null;
                var d = new byte[dirSize];
                s.Position = off + (long)dirSector * 2048; s.Read(d, 0, d.Length);
                int p = 0;
                while (p + 14 <= d.Length) {
                    if (BitConverter.ToUInt16(d, p) == 0xFFFF) { p = (p / 2048 + 1) * 2048; continue; }
                    uint start = BitConverter.ToUInt32(d, p + 4), size = BitConverter.ToUInt32(d, p + 8);
                    int nl = d[p + 13];
                    if (p + 14 + nl > d.Length) break;
                    string name = Encoding.ASCII.GetString(d, p + 14, nl);
                    if (string.Equals(name, "default.xbe", StringComparison.OrdinalIgnoreCase)) {
                        var b = new byte[Math.Min(size, 8192u)];
                        s.Position = off + (long)start * 2048; s.Read(b, 0, b.Length);
                        return b;
                    }
                    p += (14 + nl + 3) & ~3;
                }
                return null;
            }
        }
        return null;
    }

    // "jp", "us", "eu" from the xbe's certificate; null when it isn't this game
    static string DiscOf(byte[] x) {
        if (x == null || x.Length < 0x180 || Encoding.ASCII.GetString(x, 0, 4) != "XBEH") return null;
        uint baseAddr = BitConverter.ToUInt32(x, 0x104), cert = BitConverter.ToUInt32(x, 0x118);
        long c = (long)cert - baseAddr;
        if (c < 0 || c + 0xB0 > x.Length) return null;
        if (BitConverter.ToUInt32(x, (int)c + 8) != TitleId) return null;
        uint region = BitConverter.ToUInt32(x, (int)c + 0xA0);
        if ((region & 2) != 0) return "jp";
        if ((region & 1) != 0) return "us";
        if ((region & 4) != 0) return "eu";
        return null;
    }

    static bool HasGameIn(string dir) {
        try { return File.Exists(Path.Combine(dir, "default.xbe")) || Directory.GetFiles(dir, "*.iso").Length > 0; } catch (Exception) { return false; }
    }

    // a path without its last \, but a drive's root keeps it (review: D: alone is that drive's current folder)
    static string NoTrail(string p) { return p.Length > 3 ? p.TrimEnd('\\') : p; }

    // true when a game was installed; setVersion picks "jp" or "us" in the window. The copy goes into a folder of its
    // own beside the game folder and takes its place only when complete: a failed or stopped copy changes nothing
    // (review 2026-11-26), and the incomplete copy, the launcher's own, is removed
    static bool InstallDropped(Form owner, string path, Action<string> setVersion) {
        string temp = null;
        try {
            path = NoTrail(Path.GetFullPath(path));
            if (File.Exists(path) && string.Equals(Path.GetFileName(path), "default.xbe", StringComparison.OrdinalIgnoreCase)) path = NoTrail(Path.GetDirectoryName(path));
            string ext = File.Exists(path) ? Path.GetExtension(path).ToLowerInvariant() : "";
            if (ext == ".zip" || ext == ".7z" || ext == ".rar") { MessageBox.Show(owner, T("Unpack it first, then drop the folder or the .iso."), "Crimson Skies"); return false; }
            byte[] head = null;
            try { head = XbeHead(path); } catch (Exception) { }
            string disc = DiscOf(head);
            if (disc == null) { MessageBox.Show(owner, T("That isn't Crimson Skies: no default.xbe with its title ID was found."), "Crimson Skies"); return false; }
            bool us = disc != "jp";
            string dest = NoTrail(Path.GetFullPath(Path.Combine(Root, us ? "game-us" : "game-jp")));
            string src = path;
            // already in its folder (the folder itself, or a file or folder inside it): nothing to copy (review: it was
            // moved aside as "the old game", then the copy had no source)
            if (string.Equals(src, dest, StringComparison.OrdinalIgnoreCase) || src.StartsWith(dest + "\\", StringComparison.OrdinalIgnoreCase)) {
                setVersion(us ? "us" : "jp");
                MessageBox.Show(owner, T("That game is already in its folder."), "Crimson Skies");
                return true;
            }
            // (review 2026-11-27) a folder that holds the game folder (the launcher's own, or above it) would copy the
            // saves, _old-files and the game folder into itself
            if (dest.StartsWith(src.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase)) {
                MessageBox.Show(owner, T("Drop the game's own folder or .iso, not a folder that holds the launcher."), "Crimson Skies");
                return false;
            }
            if (GameRunning()) { MessageBox.Show(owner, T("Close the game first."), "Crimson Skies"); return false; }
            bool isFile = File.Exists(src);
            var files = new List<string>();
            long total = 0;
            if (isFile) { files.Add(src); total = new FileInfo(src).Length; }
            else foreach (string fl in Directory.GetFiles(src, "*", SearchOption.AllDirectories)) { files.Add(fl); total += new FileInfo(fl).Length; }
            long free = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(Root))).AvailableFreeSpace;
            if (total + 200L * 1024 * 1024 > free) {
                MessageBox.Show(owner, T("Not enough free space here: the game needs ") + (total / 1073741824.0).ToString("0.0") + " GB.", "Crimson Skies");
                return false;
            }
            Directory.CreateDirectory(dest);
            bool replace = HasGameIn(dest);
            if (replace && MessageBox.Show(owner, T("There's already a game in ") + Path.GetFileName(dest) + T(". Replace it? The old files are moved to _old-files."), "Crimson Skies", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return false;
            // (review 2026-11-27, second) the game folder must be movable before gigabytes are copied: a file in it held
            // open (the game, a file window) is found now, not after the copy
            if (replace) {
                string probe = dest + ".check";
                try { Directory.Move(dest, probe); Directory.Move(probe, dest); }
                catch (Exception ex) {
                    // (review 2026-11-28) the first rename done and the second refused (an antivirus holding it a moment):
                    // put back, a few tries, so the game folder never stays renamed
                    for (int t = 0; t < 10 && Directory.Exists(probe) && !Directory.Exists(dest); t++) {
                        try { Directory.Move(probe, dest); } catch (Exception) { System.Threading.Thread.Sleep(300); }
                    }
                    if (Directory.Exists(probe) && !Directory.Exists(dest)) {
                        MessageBox.Show(owner, T("The game files could not be copied: ") + ex.Message + " " + T("The game folder is now named ") + Path.GetFileName(probe) +
                                        T(": rename it back to ") + Path.GetFileName(dest) + ".", "Crimson Skies");
                        return false;
                    }
                    MessageBox.Show(owner, T("The game files could not be copied: ") + ex.Message + " " + T("Nothing was changed."), "Crimson Skies"); return false;
                }
            }
            temp = dest + ".copying";
            if (Directory.Exists(temp) && !MoveToOldFiles(temp)) {   // a copy left by a launcher that was ended mid-copy
                MessageBox.Show(owner, T("An unfinished copy is in the way and couldn't be moved: ") + temp + ". " + T("Nothing was changed."), "Crimson Skies");
                return false;
            }
            Directory.CreateDirectory(temp);
            var box = new Form { Text = "Crimson Skies", Width = 420, Height = 150, FormBorderStyle = FormBorderStyle.FixedDialog,
                                 StartPosition = FormStartPosition.CenterScreen, ControlBox = false };
            var lbl = new Label { Left = 16, Top = 16, Width = 380, Height = 40, Text = T("Copying your game files...") };
            var stop = new Button { Text = T("Cancel"), Left = 300, Top = 66, Width = 96, Height = 30 };
            bool cancelled = false;
            stop.Click += (s, e) => { cancelled = true; stop.Enabled = false; };
            box.Controls.Add(lbl); box.Controls.Add(stop); box.Show(owner); Application.DoEvents();
            Exception failed = null; long done = 0;
            string tempDir = temp;
            var work = new System.Threading.Thread(() => {
                try {
                    var buf = new byte[4 * 1024 * 1024];
                    foreach (string fl in files) {
                        // an image is always kept as .iso: the game looks for that name (review)
                        string to = isFile ? Path.Combine(tempDir, Path.GetFileNameWithoutExtension(fl) + ".iso")
                                           : Path.Combine(tempDir, fl.Substring(src.Length).TrimStart('\\'));
                        Directory.CreateDirectory(Path.GetDirectoryName(to));
                        using (var i = File.OpenRead(fl)) using (var o = File.Create(to)) {
                            int n;
                            while ((n = i.Read(buf, 0, buf.Length)) > 0) {
                                if (cancelled) throw new OperationCanceledException();
                                o.Write(buf, 0, n); System.Threading.Interlocked.Add(ref done, n);
                            }
                        }
                    }
                } catch (Exception ex) { failed = ex; }
            });
            work.IsBackground = true;
            var off = new List<Form>();
            foreach (Form o in Application.OpenForms) if (o != box && o.Enabled) { o.Enabled = false; off.Add(o); }
            try {
                work.Start();
                while (work.IsAlive) {
                    long d = System.Threading.Interlocked.Read(ref done);
                    lbl.Text = T("Copying your game files...") + " " + (total > 0 ? d * 100 / total : 100) + "%";
                    Application.DoEvents(); System.Threading.Thread.Sleep(50);
                }
            } finally { foreach (var o in off) o.Enabled = true; box.Close(); }
            if (failed != null) {
                string kept = MoveToOldFiles(temp) ? " " + T("The unfinished copy is in _old-files (delete it there to free the space).") : "";
                MessageBox.Show(owner, (failed is OperationCanceledException ? T("Copying stopped. Nothing was changed.")
                                       : T("The game files could not be copied: ") + failed.Message + " " + T("Nothing was changed.")) + kept, "Crimson Skies");
                return false;
            }
            // complete: the whole game folder moved aside and the copy moved into its place, two renames on one drive
            // (review 2026-11-27: file by file, a failure half way left part of each); if the second fails the first is
            // undone, and the game folder is as it was
            string aside = Path.Combine(Root, @"_old-files\" + Path.GetFileName(dest) + "-" + DateTime.Now.ToString("yyyy-MM-dd_HH-mm-ss"));
            Directory.CreateDirectory(Path.GetDirectoryName(aside));
            Directory.Move(dest, aside);   // fails while a file in it is open: nothing changed yet
            try { Directory.Move(temp, dest); }
            catch (Exception ex) {
                try { Directory.Move(aside, dest); }
                catch (Exception) {
                    // neither in place (review 2026-11-27, second): both kept, and said where
                    MessageBox.Show(owner, T("The game files could not be copied: ") + ex.Message + "\n\n" + aside + "\n" + temp, "Crimson Skies");
                    temp = null;   // kept
                    return false;
                }
                throw;
            }
            temp = null;
            // the PUT_..._HERE note back in the game folder; an empty old folder (only that note) needs no keeping
            foreach (string e in Directory.GetFiles(aside, "PUT_*"))
                try { File.Move(e, Path.Combine(dest, Path.GetFileName(e))); } catch (Exception) { }
            try { if (!replace && Directory.GetFileSystemEntries(aside).Length == 0) Directory.Delete(aside); } catch (Exception) { }
            setVersion(us ? "us" : "jp");
            MessageBox.Show(owner, disc == "jp" ? T("The Japanese disc is installed.") : disc == "us" ? T("The US disc is installed.") : T("The European disc is installed (it plays as the US version)."), "Crimson Skies");
            return true;
        } catch (Exception ex) {
            if (temp != null && Directory.Exists(temp)) MoveToOldFiles(temp);
            MessageBox.Show(owner, T("The game files could not be copied: ") + ex.Message, "Crimson Skies");
            return false;
        }
    }

    // every control takes the drop, not only the window's bare background
    static void AcceptDrops(Control c, DragEventHandler enter, DragEventHandler drop) {
        c.AllowDrop = true; c.DragEnter += enter; c.DragDrop += drop;
        foreach (Control k in c.Controls) AcceptDrops(k, enter, drop);
    }

    // only what stops the game, each in one short line (Shagg 2026-11-14: "too complicated and wordy"); empty: all fine
    static List<string> PcProblems() {
        var r = new List<string>();
        bool us = CurrentVersion() == "us";
        string name = us ? "CrimsonSkiesUS.exe" : "CrimsonSkies.exe";
        if (!File.Exists(Path.Combine(Root, name)) && !File.Exists(Path.Combine(Root, @"out\build\release\" + name)))
            r.Add(name + T(" is missing. Unzip the whole release into one folder."));
        if (!HasGameFiles(us)) {
            if (HasGameFiles(!us)) r.Add(T("Your game files are the ") + (us ? T("Japanese") : T("US")) + T(" disc. Set Game version to match."));
            else r.Add(T("No game files. Drag your disc's folder or .iso onto this window."));
        }
        try {   // a probe file that removes itself
            using (new FileStream(Path.Combine(Root, ".write-check-" + Guid.NewGuid().ToString("N")), FileMode.CreateNew, FileAccess.Write, FileShare.None, 1, FileOptions.DeleteOnClose)) { }
        } catch (Exception) {
            r.Add(T("This folder can't save settings. Move it somewhere like C:\\Games."));
        }
        return r;
    }

    // the problems, if any; at the first start nothing is shown when all is fine. True when all is fine
    static bool ShowPcCheck(Form owner, bool firstRun) {
        var rows = PcProblems();
        if (rows.Count == 0) {
            if (!firstRun) MessageBox.Show(owner, T("Everything's ready."), T("Check this PC"));
            return true;
        }
        RevealNow();
        MessageBox.Show(owner, string.Join("\n\n", rows.ToArray()), T("Before you play"), MessageBoxButtons.OK, MessageBoxIcon.Warning);
        return false;
    }

    // Segoe UI where it is installed (Windows); Tahoma otherwise (Wine has a look-alike), so text keeps its size
    static string uiFace;
    static Font UiFont(float size, FontStyle style) {
        if (uiFace == null) {
            uiFace = "Tahoma";
            try { foreach (var ff in new System.Drawing.Text.InstalledFontCollection().Families) if (ff.Name == "Segoe UI") { uiFace = "Segoe UI"; break; } }
            catch (Exception) { }
        }
        return new Font(uiFace, size, style);
    }

    // started by RecompLauncher (RECOMPLAUNCHER=1): it installs and updates this folder and backs the saves up after
    // each session (recomplauncher.json, Shagg 2026-11-29)
    static readonly bool UnderRecompLauncher = Environment.GetEnvironmentVariable("RECOMPLAUNCHER") == "1";
    static bool restartAfter = false;   // open the launcher again once this window has closed

    [STAThread]
    static void Main(string[] args) {
        Application.EnableVisualStyles();
        // under RecompLauncher (Shagg 2026-11-29) it owns this folder's updates: our own unfinished one is left as it is
        if (!UnderRecompLauncher && UndoUnfinishedUpdate()) return;   // put back and started again
        LoadToml();
        if (!AcceptNotice()) return;   // declined: the launcher closes, nothing started
        string aspectNow = ReadSmall(LauncherIni, "16:9");
        if (aspectNow == "21:9") aspectNow = "16:9";  // review: 16:9 and 21:9 were one setting; the screen decides the shape

        // the window (Shagg 2026-11-14: the game's art, bigger text, less red; "I don't want it to be massive... use
        // tabs/pages similar to COGBox and Athelas"): the game's picture behind; on the left its logo and the big
        // buttons; on the right one box of settings, its pages named along the top (click, or Ctrl+Tab)
        string verNow0 = ReadSmall(VersionIni, "jp");
        LoadArt(new[] { Root, Path.Combine(Root, @"out\build\release") }, GameFolder(verNow0 == "us"), verNow0 == "us" ? "us" : "jp");
        var f = new Form { Text = "Crimson Skies: High Road to Revenge", FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false,
                           StartPosition = FormStartPosition.CenterScreen, BackColor = Color.FromArgb(18, 14, 10),
                           Font = UiFont(11, FontStyle.Regular), ForeColor = Cream, KeyPreview = true };
        // kept see-through until every part has drawn once: without it the boxes and buttons showed as plain white for
        // a second or two at start (Shagg 2026-11-27). Shown when Windows has nothing left to draw, or after 3 s at most
        f.Opacity = 0;
        f.HandleCreated += (s0, e0) => Composite(f);
        f.Shown += (s0, e0) => {
            EventHandler idle = null;
            var revealBy = new Timer { Interval = 3000 };
            bool revealed = false;
            Action reveal = () => {
                if (revealed) return; revealed = true; Application.Idle -= idle; revealBy.Stop(); revealBy.Dispose();
                if (!f.IsDisposed) { f.Opacity = 1; Composite(f); }   // (review 2026-11-28) Opacity rewrites the window's style: set again
            };
            RevealNow = reveal;
            idle = (s1, e1) => reveal();
            revealBy.Tick += (s1, e1) => reveal();
            f.Refresh();
            Application.Idle += idle;
            revealBy.Start();
        };
        var tt = new ToolTip();
        // one shape on every screen (Shagg 2026-11-27 "I don't want 2 different designs/shapes of the launcher"): a short
        // screen (a Steam Deck) makes the box shorter, its pages scrolling. XBE_LAUNCHER_SCREEN_H=800 acts as a screen
        // that tall (a build job's screenshots)
        int screenH = 2000;
        try { screenH = Screen.PrimaryScreen.WorkingArea.Height; } catch (Exception) { }
        int fakeH;
        if (int.TryParse(Environment.GetEnvironmentVariable("XBE_LAUNCHER_SCREEN_H") ?? "", out fakeH) && fakeH > 300) screenH = fakeH;
        const int colW = 560, boxW = colW;
        const int boxX = 24, logoTop = 12;
        // the logo centred at the top, at its own shape (the game shows it a third wider: ArtWide)
        int logoW = 330, logoH = ArtLogo == null ? 48 : (int)(logoW * ArtLogo.Height / (ArtLogo.Width * (ArtWide ? 4f / 3f : 1f)));
        var logoRect = new RectangleF(boxX + (boxW - logoW) / 2f, logoTop, logoW, logoH);
        if (ArtLogo == null)
            f.Controls.Add(new Label { Text = "CRIMSON SKIES", Left = boxX, Top = logoTop, Width = boxW, Height = logoH,
                                       Font = UiFont(22, FontStyle.Bold), ForeColor = Gold, BackColor = Color.Transparent,
                                       TextAlign = ContentAlignment.MiddleCenter });
        // the maker's mark (Shagg 2026-11-15, as COGBox and Athelas): the open corner right of the logo, the version
        // under it (version.txt, which a release carries; "dev build" without one)
        string appVer = AppVersion();
        int markX = (int)logoRect.Right + 8, markW = boxX + boxW - markX;
        f.Controls.Add(new Label { Text = "Made by Shagg", Left = markX, Top = logoTop + 4, Width = markW, Height = 22,
                                   Font = UiFont(10, FontStyle.Bold), ForeColor = GoldLight, BackColor = Color.Transparent,
                                   TextAlign = ContentAlignment.TopRight });
        f.Controls.Add(new Label { Text = appVer == "dev" ? T("dev build") : "v" + appVer.TrimStart('v', 'V'), Left = markX,
                                   Top = logoTop + 26, Width = markW, Height = 20, Font = UiFont(9, FontStyle.Regular),
                                   ForeColor = Cream, BackColor = Color.Transparent, TextAlign = ContentAlignment.TopRight });
        // play time (Shagg 2026-11-15, as COGBox and Athelas): the game counts it in play_time.txt beside its exe
        string played = PlayTimeText();
        if (played != null)
            f.Controls.Add(new Label { Text = played, Left = markX, Top = logoTop + 46, Width = markW, Height = 36, Font = UiFont(9, FontStyle.Regular),
                                       ForeColor = Cream, BackColor = Color.Transparent, TextAlign = ContentAlignment.TopRight });
        int tabTop = logoTop + logoH + 8, tabH = 40, boxTop = tabTop + tabH + 8;
        ColX = 20; LabW = 210; CtlW = colW - 40 - LabW; RowH = 40;
        string[] pageNames = { T("Display"), T("Graphics"), T("View"), T("System link"), T("Controls"), T("More") };
        const int kControlsPage = 4;   // scrolls, as More does
        var pages = new Panel[pageNames.Length];
        var py = new int[pageNames.Length];
        for (int i = 0; i < pages.Length; i++) {
            pages[i] = new Panel { Left = boxX + 6, Top = boxTop + 6, Width = boxW - 12, BackColor = Color.Transparent, Visible = i == 0 };
            py[i] = 16;
            f.Controls.Add(pages[i]);
        }
        Panel page = pages[0];
        int curPage = 0, y = 16;
        Action<int> to = n => { py[curPage] = y; curPage = n; page = pages[n]; y = py[n]; };
        string verNow = ReadSmall(VersionIni, "jp");
        to(0);
        var ver = Combo(page, ref y, T("Game version"), C("Japanese disc (v4)", "jp", "US / European disc (v1)", "us"), verNow,
                        T("Which copy of the game to play: the Japanese or the US / European disc. For system link everyone must pick the same one, unless the Japanese-disc players turn on 'Play with the US version' (the More page). The European disc is the same game as the US one."), tt);
        var langItems = new Choice[LangCodes.Length + 1];
        langItems[0] = new Choice(T("Automatic (as Windows)"), "auto");
        for (int i = 0; i < LangCodes.Length; i++) langItems[i + 1] = new Choice(LangNames[i], LangCodes[i]) { Label = LangNames[i] };
        string langPick = "auto";
        try { if (File.Exists(LanguageIni)) langPick = File.ReadAllText(LanguageIni).Trim(); } catch (Exception) { }
        var lang = Combo(page, ref y, T("Language"), langItems, langPick, T("The launcher's language. The game uses it too where it can: its menus, mission text and subtitles."), tt);
        string w = Get("display", "width", "0"), h = Get("display", "height", "0");
        var aspect = Combo(page, ref y, T("Aspect ratio"), C("4:3 (original)", "4:3", "Widescreen (fills your screen)", "16:9"),
                           aspectNow, T("4:3 keeps the original picture with bars at the sides. Widescreen fits your screen's shape (16:9, 21:9 or wider) and shows more of the world at the sides."), tt);
        var res = Combo(page, ref y, T("Resolution"), C(
            "Screen's own size", "0x0", "1280 x 720 (720p)", "1280x720", "1920 x 1080 (1080p)", "1920x1080",
            "2560 x 1440 (1440p)", "2560x1440", "3840 x 2160 (4K)", "3840x2160",
            "2560 x 1080 (21:9)", "2560x1080", "3440 x 1440 (21:9)", "3440x1440", "5120 x 2160 (21:9 4K)", "5120x2160",
            "1280 x 800 (Steam Deck)", "1280x800", "1920 x 1200 (16:10)", "1920x1200", "2560 x 1600 (16:10)", "2560x1600",
            "1024 x 768 (4:3)", "1024x768", "1600 x 1200 (4:3)", "1600x1200"),
            w + "x" + h, T("The size of the picture. 'Screen's own size' matches your monitor."), tt);
        var mode = Combo(page, ref y, T("Display mode"), C("Borderless (recommended)", "borderless", "Fullscreen", "fullscreen", "Windowed", "windowed"),
                         Get("display", "mode", "borderless"), T("Borderless fills the screen and Alt-Tabs instantly."), tt);
        to(1);
        var scale = Combo(page, ref y, T("Render scale"), C("50%", "50", "75%", "75", "100% (native)", "100", "125%", "125", "150%", "150",
                          "200% (supersampling)", "200", "300% (supersampling)", "300"),
                          Get("display", "render_percent", "100"), T("Above 100% draws the game bigger then shrinks it: a much cleaner picture, costs speed."), tt);
        var aa = Combo(page, ref y, T("Anti-aliasing (MSAA)"), C("Off", "0", "2x", "2", "4x", "4", "8x", "8"),
                       Get("graphics", "anti_aliasing", "0"), T("Smooths jagged edges."), tt);
        var smaa = Combo(page, ref y, T("SMAA edge smoothing"), C("On", "true", "Off", "false"),
                         Get("graphics", "smaa", "true"), T("Cheap extra edge smoothing, works with MSAA."), tt);
        var aniso = Combo(page, ref y, T("Anisotropic filtering"), C("Off", "0", "2x", "2", "4x", "4", "8x", "8", "16x", "16"),
                          Get("graphics", "anisotropic_filtering", "16"), T("Keeps the ground, sea and runways sharp at an angle."), tt);
        var tex = Combo(page, ref y, T("Texture detail"), C("Sharp (PC)", "sharp", "High", "high", "Original (console softness)", "original"),
                        Get("graphics", "console_textures", "false") == "true" ? "original" :
                        (Dec(Get("graphics", "lod_bias", "0"), 0) <= -0.25m ? "sharp" : "high"),   // the game writes -0.50 (review 2026-11-28)
                        T("Sharp uses the most detailed texture levels at a distance. Original matches the Xbox."), tt);
        string texWas = Val(tex);
        to(0);
        var vsync = Combo(page, ref y, T("V-Sync"), C("On", "true", "Off", "false"), Get("display", "vsync", "true"), T("Prevents tearing."), tt);
        bool wine = OnWine();
        to(1);
        var rend = Combo(page, ref y, T("Graphics API"), C("Direct3D 12", "0", "Vulkan", "1"), Get("graphics", "renderer", "0"),
                         wine ? T("Steam Deck / Linux / Mac: Direct3D 12 is the one tested there. Vulkan has every option but DLSS, FSR and frame generation.") : T("Direct3D 12 has every option. Vulkan has every option but DLSS, FSR and frame generation."), tt);
        to(2);
        var rate = Combo(page, ref y, T("Frame rate"), C("30 (original)", "30", "40 (Steam Deck)", "40", "45", "45", "60", "60", "90", "90", "120", "120", "144", "144", "180", "180", "No limit", "0"),
                         Get("graphics", "fps", "30"), T("Higher is smoother at the same game speed. V-Sync caps it at your screen's refresh rate."), tt);
        var fv = Combo(page, ref y, T("Field of view"), C("Original", "0", "+5", "5", "+10", "10", "+15", "15", "+20", "20", "+30", "30"),
                       Get("graphics", "fov", "0"), T("How wide the camera sees. Original is the console's view; more shows more around you."), tt);
        var dd = Combo(page, ref y, T("Draw distance"), C("100% (original)", "100", "150%", "150", "200%", "200", "300%", "300"),
                       Get("graphics", "draw_distance", "100"), T("How far ahead the world is drawn. More shows distant things sooner (less pop-in), at some cost in speed."), tt);
        // DLSS only where it can work: an NVIDIA card (not offered for AMD / Intel, nor on a Mac under CrossOver)
        bool mac = wine && Directory.Exists(@"Z:\System\Library\CoreServices");  // CrossOver: Wine shows the Mac's disk as Z:
        bool dlss = HasRtx() && !wine;   // (review 2026-11-28) the game doesn't use DLSS under Wine or Proton (upscale.cpp)
        string upNow = Get("graphics", "upscaler", "0");
        bool keptDlss = upNow == "2" && !dlss;
        to(1);
        // XeSS isn't offered (Shagg 2026-11-14: "Remove it"); an older file's choice of it is Off, as the game reads it
        if (upNow == "3") upNow = "0";
        var upList = new List<string> { T("Off"), "0", T("AMD FSR (any card)"), "1" };
        if (dlss) { upList.Add(T("NVIDIA DLSS (RTX cards)")); upList.Add("2"); }
        else if (keptDlss) { upList.Add(wine ? T("NVIDIA DLSS (not under Proton: FSR is used)") : T("NVIDIA DLSS (no RTX card found)")); upList.Add("2"); }
        var up = Combo(page, ref y, T("Upscaler"), C(upList.ToArray()), upNow,
                       T("Draws the game smaller and rebuilds a sharp picture: faster, and smooths edges. Replaces Render scale and MSAA while on.") +
                       (dlss ? "" : mac ? T(" DLSS doesn't run on a Mac.") : wine ? T(" DLSS isn't available under Proton or Wine: choose FSR.") : T(" DLSS needs an NVIDIA RTX card.")), tt);
        var upq = Combo(page, ref y, T("Upscaler quality"), C("Native (DLAA / FSR AA)", "0", "Quality", "1", "Balanced", "2", "Performance", "3", "Ultra performance", "4"),
                        Get("graphics", "upscaler_quality", "1"), T("Native: full size, only smoothing. Quality is the best balance."), tt);
        // the DLSS model (Shagg 2026-11-28): only where DLSS is offered
        ComboBox dmodel = null;
        if (dlss || keptDlss)
            dmodel = Combo(page, ref y, T("DLSS model"), C("Default (NVIDIA's choice)", "0", "K: best all-round (transformer)", "11", "J: like K, less ghosting, more flicker", "10", "M: sharper, close to K's speed", "13", "L: sharpest and steadiest, slowest", "12"),
                           Get("graphics", "dlss_model", "0"), T("Which DLSS model draws the picture. Default lets NVIDIA pick for each quality mode (it may change with driver updates). K is the best all-round; L and M are sharper and steadier but slower. Only with DLSS on; experimental."), tt);
        // (review 2026-11-28) frame generation: off, or on with 2, 3 or 4 frames for each drawn
        string fgOn = Get("graphics", "frame_generation", "off");
        var fgen = Combo(page, ref y, T("Frame generation (experimental)"), C("Off", "off", "2x", "2", "3x", "3", "4x", "4"),
                         fgOn == "on" || fgOn == "true" || fgOn == "1" ? Get("graphics", "frame_generation_frames", "2") : "off",
                         T("Shows made-up frames between the game's own, for smoother motion: FSR's on any card, DLSS's on an RTX 40 or 50 (3x and 4x on an RTX 50 only). Adds a little control delay. Direct3D 12 only; needs the Upscaler set to FSR or DLSS."), tt);
        to(0);
        var movie = Combo(page, ref y, T("Cutscene display"), C("Small zoom (recommended)", "zoom", "Fit", "fit", "Stretch", "stretch", "4:3 (original)", "4:3"),
                          Get("graphics", "movie_display", "zoom"), T("How the 640x480 movies fill a wide screen."), tt);
        var fps = Combo(page, ref y, T("Frame rate counter"), C("Off", "false", "On", "true"), Get("display", "show_fps", "false"), T("Shows FPS in the corner."), tt);
        // the HUD's gauges at the screen's edges on a wide screen, or kept in the middle 4:3 (Shagg 2026-11-26, as COGBox)
        var lowLat = Combo(page, ref y, T("Low latency"), C("Off", "false", "On", "true"), Get("graphics", "low_latency", "false"),
                           T("Less delay between your controls and the screen: NVIDIA Reflex on an NVIDIA card, AMD Anti-Lag 2 on an AMD one (with a recent driver). Direct3D 12 only."), tt);
        var hudEdges = Combo(page, ref y, T("HUD on wide screens"), C("At the edges", "true", "In the middle (4:3)", "false"), Get("graphics", "hud_at_edges", "true"),
                             T("With widescreen on: the gauge and the radar at the screen's edges, or kept where they are in the original 4:3 picture."), tt);
        // presets (Shagg 2026-11-15, as Athelas): Original, Balanced, High, Ultra set the picture settings in one press
        var presetLab = new Label { Text = T("Preset"), Left = ColX, Top = y + 10, Width = LabW, Height = RowH - 4, ForeColor = Cream, BackColor = Color.Transparent };
        page.Controls.Add(presetLab);
        string[] presetNames = { T("Original"), T("Balanced"), T("High"), T("Ultra"), T("For this PC") };
        string[] presetTips = { T("As on the Xbox: 4:3, 30 frames a second, the console's textures."), T("Settings that suit most PCs, at 60 frames a second."),
                                T("Sharper and smoother: 120 frames a second, 4x MSAA, sharp textures, more draw distance."),
                                T("For a strong graphics card: drawn at twice the size, no frame limit (V-Sync caps it), the most draw distance."),
                                T("Picks one of the others from your graphics card's memory and your screen.") };
        var presets = new Button[5];
        int pw = (CtlW - 4 * 6) / 5;
        for (int i = 0; i < 5; i++) {
            presets[i] = new Button { Text = presetNames[i], Left = ColX + LabW + i * (pw + 6), Top = y + 6, Width = pw, Height = 32,
                                      BackColor = Color.FromArgb(52, 40, 26), ForeColor = Cream, FlatStyle = FlatStyle.Flat, Font = UiFont(9, FontStyle.Regular) };
            // the name on one line: a smaller size where it doesn't fit ("Original", "Balanced" wrapped)
            presets[i].Padding = new Padding(0);
            for (float pfs = 9; pfs > 6.5f && TextRenderer.MeasureText(presetNames[i], presets[i].Font).Width > pw - 18; pfs -= 0.5f)
                presets[i].Font = UiFont(pfs, FontStyle.Regular);
            tt.SetToolTip(presets[i], presetTips[i]);
            page.Controls.Add(presets[i]);
        }
        y += 46;

        Func<string, string, string, TextBox> Text = (label, cur, tip) => {
            var lab = new Label { Text = label, Left = ColX, Top = y + 3, Width = LabW, Height = RowH - 4, ForeColor = Cream, BackColor = Color.Transparent };
            var tb = new TextBox { Left = ColX + LabW, Top = y, Width = CtlW, Text = cur, BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream, BorderStyle = BorderStyle.FixedSingle };
            tt.SetToolTip(lab, tip); tt.SetToolTip(tb, tip);
            page.Controls.Add(lab); page.Controls.Add(tb);
            y += RowH;
            return tb;
        };
        to(3);
        var players = Text(T("System link players"), Get("network", "join_ip", ""),
                           T("Other players' addresses for system link past your own network (Radmin VPN, NordVPN Meshnet, ZeroTier), comma separated. Empty: your local network only."));
        var adapter = Text(T("Network adapter address"), Get("network", "interface_ip", ""),
                           T("This PC's address on the VPN used for system link. Empty picks Radmin VPN or Hamachi if present, else your normal network."));
        var uploadChoices = new List<string> { T("Game's own (256 kbit/s)"), "0", T("512 kbit/s"), "512", T("1 Mbit/s"), "1000", T("2 Mbit/s"), "2000" };
        string uploadNow = Get("network", "host_upload", "0").Trim();
        if (uploadNow.Length == 0) uploadNow = "0";
        if (!uploadChoices.Contains(uploadNow) || uploadChoices.IndexOf(uploadNow) % 2 == 0) { uploadChoices.Add(uploadNow + T(" kbit/s (set by hand)")); uploadChoices.Add(uploadNow); }
        var upload = Combo(page, ref y, T("Host upload"), C(uploadChoices.ToArray()), uploadNow,
                           T("The game plans a match's traffic for 2003 home internet (256 kbit/s): with 15 or 16 players it sends to only 13 of them in full. 512 or more sends to them all. Only the host's setting counts; smaller matches don't change."), tt);
        // Controls (Shagg 2026-11-15): the game's own [controls] settings, the same ones its in-game menu changes, so a
        // change in either shows in the other. Each Xbox button and the controller button that presses it
        to(kControlsPage);
        // one Controls page (Shagg 2026-11-27 "That should all be under controls"): the controller, the flight stick, the
        // keyboard and mouse, each under its heading; More's controller and keyboard settings are moved in under theirs
        Action<string> head = t => {
            page.Controls.Add(new Label { Text = t.ToUpperInvariant(), Left = ColX, Top = y, Width = colW - 52, Height = 26, ForeColor = GoldLight,
                                          BackColor = Color.Transparent, Font = UiFont(11, FontStyle.Bold) });
            y += 32;
        };
        head(T("Controller"));
        var icons = Combo(page, ref y, T("Button pictures"), C("Automatic", "auto", "The game's own", "original", "Xbox", "xbox", "PlayStation", "playstation", "Nintendo", "nintendo"),
                          Get("input", "button_prompts", "auto"),
                          T("The buttons shown as on your controller, here and in the game (the in-game menu has the same setting). Automatic: as the controller plugged in, PlayStation's for a Sony one, Nintendo's for a Nintendo one, Xbox's for any other."), tt);
        string iconsTry = Environment.GetEnvironmentVariable("XBE_LAUNCHER_ICONS");   // a build job's screenshots
        if (!string.IsNullOrEmpty(iconsTry)) for (int i = 0; i < icons.Items.Count; i++) if (((Choice)icons.Items[i]).Value == iconsTry) icons.SelectedIndex = i;
        IconsChoice = Val(icons);
        string[] ctlKeys = { "a", "b", "x", "y", "black", "white", "left_trigger", "right_trigger" };
        string[] ctlNames = { T("Use / accept (A)"), T("Brake (B)"), T("Steal a plane (X)"), T("Turbo boost (Y)"), T("Camera lock (Black)"), T("Broadcast, online (White)"),
                              T("Fire secondary weapon (LT)"), T("Fire guns (RT)") };   // what each does (Shagg 2026-11-27)
        string[] ctlDefs = { "A", "B", "X", "Y", "RB", "LB", "LT", "RT" };
        var ctlSrc = C("A", "A", "B", "B", "X", "X", "Y", "Y", "LB", "LB", "RB", "RB", "LT", "LT", "RT", "RT",
                       "Left stick click", "LS", "Right stick click", "RS", "Nothing", "none");
        // the action alone: the button is shown, with its icon, in the list beside it
        for (int i = 0; i < ctlNames.Length; i++) ctlNames[i] = System.Text.RegularExpressions.Regex.Replace(ctlNames[i], @"\s*[(\uFF08][^()\uFF08\uFF09]*[)\uFF09]\s*$", "");
        var ctl = new ComboBox[ctlKeys.Length];
        for (int i = 0; i < ctlKeys.Length; i++)
            ctl[i] = Combo(page, ref y, ctlNames[i], ctlSrc, Get("controls", ctlKeys[i], ctlDefs[i]),
                           T("The button on your controller that does this. As on the Xbox by default (the Xbox's Black and White buttons are the bumpers). The in-game menu changes the same setting."), tt);
        foreach (var c in ctl) PadIcons(c);
        icons.SelectedIndexChanged += (s, e) => { IconsChoice = Val(icons); padFamilyAt = DateTime.MinValue; foreach (var c in ctl) c.Invalidate(); };
        // a flight stick or HOTAS: the game reads it (SDL) and names each axis in its log as it first moves
        int yControllerEnd = y;   // More's controller settings go in here
        head(T("Flight stick"));
        // axes 1 to 32, and any other number the game's menu set (up to 64), so Save never drops a choice (review)
        Func<string, string, string[]> Axes = (key, def) => {
            var l = new List<string> { T("None"), "0" };
            for (int i = 1; i <= 32; i++) { l.Add(T("Axis ") + i); l.Add(i.ToString()); }
            int cur;
            if (int.TryParse(Get("flight_stick", key, def), out cur) && cur > 32 && cur <= 64) { l.Add(T("Axis ") + cur); l.Add(cur.ToString()); }
            return l.ToArray();
        };
        string axisTip = T(" The game numbers the axes from 1 (a HOTAS's separate throttle carries on the count); its log names each one as you first move it.");
        var fsOn = Combo(page, ref y, T("Flight stick"), C("On", "true", "Off", "false"), Get("flight_stick", "enabled", "true"),
                         T("Play with a flight stick or HOTAS (Thrustmaster, Logitech, Saitek, VKB, Virpil...) as well as a controller. It is found when you plug it in."), tt);
        var fsPlayer = Combo(page, ref y, T("Plays as"), C("Player 1", "1", "Player 2", "2", "Player 3", "3", "Player 4", "4"), Get("flight_stick", "player", "1"),
                             T("Which player the stick flies for. With a controller on the same player, both work."), tt);
        var fsX = Combo(page, ref y, T("Steer left / right"), C(Axes("steer_x", "1")), Get("flight_stick", "steer_x", "1"), T("The stick's side to side axis (usually Axis 1).") + axisTip, tt);
        var fsY = Combo(page, ref y, T("Steer up / down"), C(Axes("steer_y", "2")), Get("flight_stick", "steer_y", "2"), T("The stick's forward and back axis (usually Axis 2).") + axisTip, tt);
        var fsRoll = Combo(page, ref y, T("Roll"), C(Axes("roll", "0")), Get("flight_stick", "roll", "0"), T("Rolls the plane, as the right stick does: a twist grip or rudder pedals.") + axisTip, tt);
        var fsThr = Combo(page, ref y, T("Throttle"), C(Axes("throttle", "0")), Get("flight_stick", "throttle", "0"), T("The throttle lever: fly with it in the middle; pushed far forward it boosts, pulled far back it brakes.") + axisTip, tt);
        var fsInv = Combo(page, ref y, T("Invert up / down"), C("Off", "false", "On", "true"), Get("flight_stick", "invert_y", "false"), T("Pushing the stick forward pulls the nose up instead of down."), tt);
        // Keyboard (Shagg 2026-11-27): which player the keyboard is, and each key: click a row, then press the key or
        // mouse button for it ([keyboard] in the settings file, as the game reads it; several keys stay as written)
        head(T("Keyboard and mouse"));
        int yKeyboardTop = y;     // and its keyboard settings here
        var kbPlayer = Combo(page, ref y, T("Keyboard player"), C("Player 1", "1", "Player 2", "2"), Get("keyboard", "player", "1"),
                             T("Which player the keyboard and mouse play as. Player 2 lets one person use the keyboard in split screen while another uses a controller."), tt);
        kbPlayer.Width = CtlW - 24;   // room for the scroll bar
        string[] keyKeys = { "move_up", "move_down", "move_left", "move_right", "walk", "a", "b", "x", "y", "black", "white", "left_trigger", "right_trigger",
                             "start", "back", "left_stick", "right_stick", "dpad_up", "dpad_down", "dpad_left", "dpad_right",
                             "right_up", "right_down", "right_left", "right_right" };
        // what each does in Crimson Skies (the game's manual, Shagg 2026-11-27: "descriptions of what those buttons do"), the
        // Xbox control after it
        string[] keyNames = { T("Steer: stick forward"), T("Steer: stick back"), T("Steer: left"), T("Steer: right"), T("Steer gently (hold)"),
                              T("Use / accept (A)"), T("Brake (B)"), T("Steal a plane (X)"), T("Turbo boost (Y)"), T("Camera lock (Black)"), T("Broadcast, online (White)"),
                              T("Fire secondary weapon (LT)"), T("Fire guns (RT)"),
                              T("Pause menu (Start)"), T("Back (Back)"), T("Left stick click"), T("Stunts: right stick click"), T("View / menus: up"), T("View / menus: down"), T("View / menus: left"), T("View / menus: right"),
                              T("Right stick up (stunts)"), T("Right stick down (stunts)"), T("Roll left"), T("Roll right") };
        string[] keyDefs = { "W", "S", "A", "D", "LAlt", "Mouse1, Enter", "LCtrl, Backspace", "Q", "Mouse2", "E", "Tab", "LShift", "Space, Mouse3",
                             "Esc", "Grave", "F5", "", "Up", "Down", "Left", "Right", "R", "F", "Z", "C" };   // as sdk/runtime/core/keys.h kDefaults
        var keyBtn = new Button[keyKeys.Length];
        var keyVal = new string[keyKeys.Length];
        string keyTip = T("Click, then press the key or mouse button for this (click again for the left mouse button). Click elsewhere to leave it as it was.");
        for (int i = 0; i < keyKeys.Length; i++) {
            keyVal[i] = Get("keyboard", keyKeys[i], keyDefs[i]);
            var lab = new Label { Text = keyNames[i], Left = ColX, Top = y + 3, Width = LabW, Height = RowH - 4, ForeColor = Cream, BackColor = Color.Transparent };
            var b = new Button { Left = ColX + LabW, Top = y, Width = CtlW - 24, Height = RowH - 8,   // (24: room for the scroll bar)
                                 FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(34, 27, 20), ForeColor = Cream, TextAlign = ContentAlignment.MiddleLeft, Text = keyVal[i].Length > 0 ? keyVal[i] : T("(none)"), Tag = i };
            b.FlatAppearance.BorderColor = Color.FromArgb(90, 74, 50);
            b.Paint += (s, e) => {   // drawn here, so it never shows Windows' grey or white button look
                var bb = (Button)s;
                e.Graphics.Clear(Color.FromArgb(34, 27, 20));
                using (var pen = new Pen(bb.Focused ? GoldLight : Color.FromArgb(90, 74, 50))) e.Graphics.DrawRectangle(pen, 0, 0, bb.Width - 1, bb.Height - 1);
                TextRenderer.DrawText(e.Graphics, bb.Text, bb.Font, new Rectangle(8, 0, bb.Width - 12, bb.Height), bb.ForeColor,
                                      TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis);
            };
            tt.SetToolTip(lab, keyTip); tt.SetToolTip(b, keyTip);
            page.Controls.Add(lab); page.Controls.Add(b);
            keyBtn[i] = b;
            y += RowH;
        }
        int waiting = -1;
        int mouseClicked = -1;
        Action<int, string> setKey = (i, name) => {
            if (name != null) keyVal[i] = name;
            keyBtn[i].Text = keyVal[i].Length > 0 ? keyVal[i] : T("(none)");
            keyBtn[i].ForeColor = Cream;
            waiting = -1;
            // (review 2026-11-28) a key already given to another action: said, so two actions don't share it unknowingly
            if (!string.IsNullOrEmpty(name))
                for (int j = 0; j < keyVal.Length; j++) {
                    if (j == i) continue;
                    foreach (string k in keyVal[j].Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries))
                        if (k.Trim().Equals(name, StringComparison.OrdinalIgnoreCase)) {
                            MessageBox.Show(f, name + T(" is also set for ") + keyNames[j] + T(". Both actions now use it; change one of them if that isn't wanted."), T("Keyboard and mouse"));
                            return;
                        }
                }
        };
        foreach (var b0 in keyBtn) {
            var b = b0;
            b.PreviewKeyDown += (s, e) => { if (waiting == (int)b.Tag) e.IsInputKey = true; };   // arrows, Tab, Enter reach KeyDown
            b.MouseDown += (s, e) => { if (e.Button == MouseButtons.Left) mouseClicked = (int)b.Tag; };
            b.MouseLeave += (s, e) => { if (mouseClicked == (int)b.Tag && (Control.MouseButtons & MouseButtons.Left) == 0) mouseClicked = -1; };
            b.MouseUp += (s, e) => { if (!b.ClientRectangle.Contains(e.Location)) mouseClicked = -1; };   // let go off the button: no click
            b.Click += (s, e) => {
                int i = (int)b.Tag;
                bool byMouse = mouseClicked == i;
                mouseClicked = -1;
                // clicked again with the mouse: the left mouse button. Pressed again from a controller (A) or the
                // keyboard: left as it was (review 2026-11-28: A twice gave the action the left mouse button)
                if (waiting == i) { setKey(i, byMouse ? "Mouse1" : null); return; }
                if (waiting >= 0) setKey(waiting, null);
                waiting = i;
                b.Text = T("Press a key or mouse button...");
                b.ForeColor = GoldLight;
            };
            b.Leave += (s, e) => { if (waiting == (int)b.Tag) setKey(waiting, null); };   // elsewhere: as it was
            b.KeyDown += (s, e) => {
                if (waiting != (int)b.Tag) return;
                string n = KeyName(e.KeyCode);
                if (n == null) return;   // a key the game can't use (its own hotkeys F3, F7, F8, F9, F10, Windows keys)
                e.Handled = e.SuppressKeyPress = true;
                setKey(waiting, n);
            };
            b.MouseDown += (s, e) => {
                if (waiting != (int)b.Tag || e.Button == MouseButtons.Left) return;   // the left button is the click itself
                string n = e.Button == MouseButtons.Right ? "Mouse2" : e.Button == MouseButtons.Middle ? "Mouse3" :
                           e.Button == MouseButtons.XButton1 ? "Mouse4" : e.Button == MouseButtons.XButton2 ? "Mouse5" : null;
                if (n != null) setKey(waiting, n);
            };
        }
        var keyReset = BigButton(T("Reset to defaults"), ColX + LabW, y + 4, Math.Min(CtlW, 220), 36, false);
        keyReset.Click += (s, e) => { for (int i = 0; i < keyKeys.Length; i++) { keyVal[i] = keyDefs[i]; setKey(i, null); } };
        page.Controls.Add(keyReset);
        y += 52;
        to(0);
        int most = 0;
        for (int i = 0; i < py.Length - 1; i++) if (i != kControlsPage) most = Math.Max(most, py[i]);   // More and Controls scroll, so they don't size the box
        most = Math.Max(most, py[1] + 32);  // the upscaler's note under the Graphics page
        int boxH = most + 20 + 6;
        // a short screen (a Steam Deck's 800 lines, a laptop at 768): the box no taller than fits, every page scrolling
        // (Shagg 2026-11-26: anticipate Proton's issues)
        bool shortScreen = false;
        try {
            int room = screenH - 40 - (boxTop + 14 + 52 + 20);
            if (room > 200 && boxH > room) { boxH = room; shortScreen = true; }
        } catch (Exception) { }
        foreach (var p in pages) p.Height = boxH - 8;
        // the pages' names along the top of the box: the chosen one gold over the game's yellow underline
        var tabs = new Label[pages.Length];
        var line = new Panel { Height = 4, BackColor = Color.FromArgb(255, 236, 0) };
        f.Controls.Add(line);
        // Online: in the box in place of the settings (its own scrolling page), its name where the tabs were; Settings
        // (the same button), LB / RB or Ctrl+Tab go back
        var onlinePanel = new Panel { Left = boxX + 6, Top = boxTop + 6, Width = boxW - 12, BackColor = Color.Transparent, Visible = false, AutoScroll = true };
        var onlineTitle = new Label { Text = T("ONLINE PLAY"), Left = boxX, Top = tabTop + 6, Width = boxW, Height = tabH - 6, TextAlign = ContentAlignment.MiddleCenter,
                                      Font = UiFont(12, FontStyle.Bold), ForeColor = GoldLight, BackColor = Color.Transparent, Visible = false };
        f.Controls.Add(onlinePanel); f.Controls.Add(onlineTitle);
        Action leaveOnline = null;
        Action<int> show = null;
        show = n => Frozen(f, () => {
            if (onlinePanel.Visible) {
                onlinePanel.Visible = false; onlineTitle.Visible = false; line.Visible = true;
                foreach (var t in tabs) t.Visible = true;
                if (leaveOnline != null) leaveOnline();
            }
            to(n);
            for (int i = 0; i < pages.Length; i++) { pages[i].Visible = i == n; tabs[i].ForeColor = i == n ? GoldLight : Cream; }
            line.Left = tabs[n].Left + 6; line.Width = tabs[n].Width - 12; line.Top = tabs[n].Bottom - 7;
            using (var lp = Rounded(new Rectangle(0, 0, line.Width, line.Height), 2)) line.Region = new Region(lp);
        });
        int tx = boxX;
        for (int i = 0; i < pages.Length; i++) {
            int n = i;
            var t = new Label { Text = pageNames[i].ToUpperInvariant(), AutoSize = true, Left = tx, Top = tabTop + 6, Height = tabH - 6,
                                Font = UiFont(12, FontStyle.Bold), ForeColor = Cream, BackColor = Color.Transparent, Cursor = Cursors.Hand,
                                Padding = new Padding(6, 4, 6, 8) };
            t.Click += (s2, e2) => show(n);
            f.Controls.Add(t);
            tabs[i] = t;
            tx = t.Right + 6;
        }
        // the tabs fit the window's width, smaller and closer as needed (eight since the Keyboard page: they ran off both
        // sides at the old smallest size)
        int tabRoom = f.ClientSize.Width - 16;
        for (float fs = 11.5f; tabs[pages.Length - 1].Right - tabs[0].Left > tabRoom && fs >= 7.5f; fs -= 0.5f) {   // review: fonts differ (Wine)
            int pad = fs < 10 ? 3 : 6, tgap = fs < 10 ? 2 : 6;
            int x2 = tabs[0].Left;
            foreach (var t in tabs) { t.Font = UiFont(fs, FontStyle.Bold); t.Padding = new Padding(pad, 4, pad, 8); t.Left = x2; x2 = t.Right + tgap; }
        }
        int tabsW = tabs[pages.Length - 1].Right - tabs[0].Left, shift = (f.ClientSize.Width - tabsW) / 2 - tabs[0].Left;
        foreach (var t in tabs) t.Left += shift;
        // again once shown: the window's real width (scaling can change it after this point; the tabs ran off its left)
        f.Shown += (s2, e2) => {
            int room = f.ClientSize.Width - 16;
            for (float fs = tabs[0].Font.Size; tabs[pages.Length - 1].Right - tabs[0].Left > room && fs >= 7.5f; fs -= 0.5f) {
                int x3 = tabs[0].Left;
                foreach (var t in tabs) { t.Font = UiFont(fs, FontStyle.Bold); t.Padding = new Padding(3, 4, 3, 8); t.Left = x3; x3 = t.Right + 2; }
            }
            int w2 = tabs[pages.Length - 1].Right - tabs[0].Left, s3 = (f.ClientSize.Width - w2) / 2 - tabs[0].Left;
            foreach (var t in tabs) t.Left += s3;
            show(curPage);   // the gold line under the tab moves with it
        };
        f.KeyDown += (s2, e2) => {
            if (e2.Control && e2.KeyCode == Keys.Tab && onlinePanel.Visible) { show(curPage); e2.Handled = true; return; }
            if (e2.Control && e2.KeyCode == Keys.Tab) { show((curPage + (e2.Shift ? pages.Length - 1 : 1)) % pages.Length); e2.Handled = true; }
        };
        var note = new Label { Left = ColX, Top = py[1] + 4, Width = colW - 52, Height = 28, ForeColor = GoldLight, BackColor = Color.Transparent, Font = UiFont(10, FontStyle.Regular) };
        pages[1].Controls.Add(note);
        EventHandler upd = (s, e) => {
            note.Text = Val(up) != "0" ? T("Upscaler on: Render scale and MSAA are not used.") : "";
        };
        up.SelectedIndexChanged += upd; upd(null, null);

        // the buttons in a row under the box: PLAY widest
        int by = boxTop + boxH + 14, bh = 52, gap = 10, ow = (boxW - 3 * gap) / 4;  // four the same size (Shagg 09:56)
        f.ClientSize = new Size(boxX + boxW + 24, by + bh + 20);
        var play = BigButton(T("PLAY"), boxX, by, ow, bh, true);
        var online = BigButton(T("Online"), boxX + (ow + gap), by, ow, bh, false);
        var save = BigButton(T("Save"), boxX + 2 * (ow + gap), by, ow, bh, false);
        var exit = BigButton(T("Exit"), boxX + boxW - ow, by, ow, bh, false);
        tt.SetToolTip(exit, T("Saves your settings and closes the launcher."));
        f.BackgroundImage = Backdrop(f.ClientSize, new[] { new Rectangle(boxX, boxTop, boxW, boxH) }, logoRect);
        f.BackgroundImageLayout = ImageLayout.None;
        foreach (var p in pages) p.Height = boxH - 12;
        pages[pages.Length - 1].AutoScroll = true;
        pages[kControlsPage].AutoScroll = true;
        if (shortScreen) foreach (var p in pages) p.AutoScroll = true;
        Action moreWrite = MorePanel(pages[pages.Length - 1], f, tt);
        // the later place first, so the earlier one is still where it was found
        MoveSection(pages[pages.Length - 1], T("Keyboard and mouse"), pages[kControlsPage], yKeyboardTop);
        MoveSection(pages[pages.Length - 1], T("Controller"), pages[kControlsPage], yControllerEnd);
        // one device at a time (Shagg 2026-11-27 "make the controls tab far less complicated", as Ryujinx, Dolphin and the
        // N64 recompilations do): three buttons at the top choose which device's settings show
        DeviceSections(pages[kControlsPage], new[] { T("Controller"), T("Keyboard and mouse"), T("Flight stick") }, tt);
        foreach (var p in pages) if (p.AutoScroll) {   // up and down only (a box's edge a pixel over showed a sideways bar)
            p.AutoScroll = false;
            p.HorizontalScroll.Maximum = 0; p.HorizontalScroll.Enabled = false; p.HorizontalScroll.Visible = false;
            p.AutoScroll = true;
        }
        onlinePanel.Height = boxH - 12;
        show(0);
        // XBE_LAUNCHER_PAGE=n opens on page n (a build job's screenshot of a page; players never set it)
        int startPage;
        if (int.TryParse(Environment.GetEnvironmentVariable("XBE_LAUNCHER_PAGE") ?? "", out startPage) && startPage > 0 && startPage < pages.Length) show(startPage);
        // XBE_LAUNCHER_SCROLL=n: that page scrolled n pixels down, once shown (the same jobs' screenshots)
        int startScroll;
        if (int.TryParse(Environment.GetEnvironmentVariable("XBE_LAUNCHER_SCROLL") ?? "", out startScroll) && startScroll > 0)
            f.Shown += (s2, e2) => { pages[curPage].AutoScrollPosition = new Point(0, startScroll); pages[curPage].Invalidate(true); };
        if (SettingsHeld) f.Shown += (s2, e2) => { RevealNow(); MessageBox.Show(f, HeldNote(), T("Settings in use")); };
        CurrentVersion = () => Val(ver);
        Action<string> setVer = v => { for (int i = 0; i < ver.Items.Count; i++) if (((Choice)ver.Items[i]).Value == v) ver.SelectedIndex = i; };
        f.Shown += (s2, e2) => {
            AcceptDrops(f, (s3, e3) => { e3.Effect = e3.Data.GetDataPresent(DataFormats.FileDrop) ? DragDropEffects.Copy : DragDropEffects.None; },
                        (s3, e3) => {
                            var dropped = e3.Data.GetData(DataFormats.FileDrop) as string[];
                            if (dropped != null && dropped.Length > 0) { string p0 = dropped[0]; f.BeginInvoke((Action)(() => InstallDropped(f, p0, setVer))); }
                        });
        };
        // dropped on the launcher's icon: the game installed first, then the usual check
        if (args != null && args.Length > 0 && (File.Exists(args[0]) || Directory.Exists(args[0]))) f.Shown += (s2, e2) => { RevealNow(); InstallDropped(f, args[0], setVer); };
        f.Shown += (s2, e2) => ShowPcCheck(f, true);
        f.Controls.Add(play); f.Controls.Add(online); f.Controls.Add(save); f.Controls.Add(exit);

        bool savedOk = true, closing = false, quietSave = false;
        {
            Action<ComboBox, string> pick = (cb, v) => { for (int i = 0; i < cb.Items.Count; i++) if (((Choice)cb.Items[i]).Value == v) cb.SelectedIndex = i; };
            // the screen, window and renderer stay as they are; the rest per preset
            presets[0].Click += (s, e) => {
                pick(aspect, "4:3"); pick(vsync, "true"); pick(movie, "4:3"); pick(scale, "100"); pick(aa, "0"); pick(smaa, "false");
                pick(aniso, "0"); pick(tex, "original"); pick(rate, "30"); pick(fv, "0"); pick(dd, "100"); pick(up, "0");
            };
            presets[1].Click += (s, e) => {
                pick(aspect, "16:9"); pick(vsync, "true"); pick(movie, "zoom"); pick(scale, "100"); pick(aa, "0"); pick(smaa, "true");
                pick(aniso, "16"); pick(tex, "high"); pick(rate, "60"); pick(fv, "0"); pick(dd, "100"); pick(up, "0"); pick(upq, "1");
            };
            presets[2].Click += (s, e) => {
                pick(aspect, "16:9"); pick(vsync, "true"); pick(movie, "zoom"); pick(scale, "100"); pick(aa, "4"); pick(smaa, "true");
                pick(aniso, "16"); pick(tex, "sharp"); pick(rate, "120"); pick(fv, "0"); pick(dd, "150"); pick(up, "0");
            };
            presets[4].Click += (s, e) => {
                int rec = RecommendedPreset();
                presets[rec].PerformClick();
                MessageBox.Show(f, T("Chosen for this PC: ") + presetNames[rec] + "\n\n" + PcSummary(), T("For this PC"));
            };
            presets[3].Click += (s, e) => {
                pick(aspect, "16:9"); pick(vsync, "true"); pick(movie, "zoom"); pick(scale, "200"); pick(aa, "4"); pick(smaa, "true");
                pick(aniso, "16"); pick(tex, "sharp"); pick(rate, "0"); pick(fv, "0"); pick(dd, "200"); pick(up, "0");
            };
        }
        Action write = () => {
            var r = Val(res).Split('x');
            Set("display", "width", r[0], false);
            Set("display", "height", r[1], false);
            Set("display", "mode", Val(mode), true);
            Set("display", "render_percent", Val(scale), true);
            Set("display", "vsync", Val(vsync), false);
            Set("display", "show_fps", Val(fps), false);
            Set("graphics", "hud_at_edges", Val(hudEdges), false);
            Set("graphics", "low_latency", Val(lowLat), false);
            Set("graphics", "widescreen", Val(aspect) == "4:3" ? "false" : "true", false);
            Set("graphics", "anti_aliasing", Val(aa), true);
            Set("graphics", "smaa", Val(smaa), false);
            Set("graphics", "anisotropic_filtering", Val(aniso), true);
            Set("graphics", "console_textures", Val(tex) == "original" ? "true" : "false", false);
            if (Val(tex) != texWas) Set("graphics", "lod_bias", Val(tex) == "sharp" ? "-0.5" : "0", false);   // else as the game left it
            Set("graphics", "renderer", Val(rend), true);
            Set("graphics", "fps", Val(rate), true);
            Set("graphics", "fov", Val(fv), true);
            Set("graphics", "draw_distance", Val(dd), true);
            Set("graphics", "upscaler", Val(up), true);
            Set("graphics", "upscaler_quality", Val(upq), true);
            if (dmodel != null) Set("graphics", "dlss_model", Val(dmodel), true);
            Set("graphics", "frame_generation", Val(fgen) == "off" ? "off" : "on", true);
            if (Val(fgen) != "off") Set("graphics", "frame_generation_frames", Val(fgen), true);
            Set("graphics", "movie_display", Val(movie), true);
            Set("network", "join_ip", players.Text.Trim(), true);
            Set("network", "interface_ip", adapter.Text.Trim(), true);
            Set("network", "host_upload", Val(upload), true);
            Set("flight_stick", "enabled", Val(fsOn), false);
            Set("flight_stick", "player", Val(fsPlayer), true);
            Set("flight_stick", "steer_x", Val(fsX), false);
            Set("flight_stick", "steer_y", Val(fsY), false);
            Set("flight_stick", "roll", Val(fsRoll), false);
            Set("flight_stick", "throttle", Val(fsThr), false);
            Set("flight_stick", "invert_y", Val(fsInv), false);
            for (int i = 0; i < ctl.Length; i++) Set("controls", ctlKeys[i], Val(ctl[i]), true);
            Set("input", "button_prompts", Val(icons), true);
            Set("keyboard", "player", Val(kbPlayer), false);
            for (int i = 0; i < keyKeys.Length; i++) Set("keyboard", keyKeys[i], keyVal[i], true);
            moreWrite();
            try { File.WriteAllText(VersionIni, Val(ver)); } catch (Exception) { }
            try { File.WriteAllText(LanguageIni, Val(lang)); } catch (Exception) { }
            // the game's own text and voices in the launcher's language where the Japanese disc has them (German, French,
            // Japanese: its menu_DE / _FR / _JA files and voice sets); else English, with our translations over it
            // (Shagg 2026-11-28) both discs have German, French, Korean and Traditional Chinese of their own (the
            // US disc too: its unicode_DE / _FR / _KO / _TW and DE / FR voices); Japanese on the Japanese disc only.
            // Chinese (either script) is the game's own Traditional Chinese text, Korean its own Korean
            string gl = Val(lang) == "auto" ? WindowsLanguage() : Val(lang);
            Set("system", "language", Val(ver) == "jp" && gl == "ja" ? "japanese" : gl == "de" ? "german" : gl == "fr" ? "french" :
                                      gl == "ko" ? "korean" : gl == "zh" || gl == "zh-TW" ? "chinese" : "english", true);
            // the languages the game lacks: its text translated for this project ([system] game_text, game_text.cpp)
            Set("system", "game_text", gl == "es" || gl == "it" || gl == "pt" || gl == "pl" || gl == "ru" || gl == "tr" ? gl :
                                       gl == "es-419" ? "es419" : "none", true);
            savedOk = SaveToml();
            if (!savedOk && !quietSave) MessageBox.Show(f, HeldNote(), T("Settings not saved"));
            try { File.WriteAllText(LauncherIni, Val(aspect)); } catch (Exception) { }
        };
        var saved = new Timer { Interval = 1500 };
        saved.Tick += (s, e) => { saved.Stop(); save.Text = T("Save"); };
        save.Click += (s, e) => { write(); save.Text = T("Saved"); saved.Stop(); saved.Start(); };
        Action start = null;
        bool startOnline = false;
        play.Click += (s, e) => start();
        // a newer release: an Update button in the top left corner, beside the logo (asked in the background once the
        // window is up; [launcher] check_updates)
        f.Shown += (s0, e0) => {
            if (Get("launcher", "check_updates", "true") != "true") return;
            if (UnderRecompLauncher) return;   // it installs and updates this folder itself
            new System.Threading.Thread(() => {
                string[] rel = NewerRelease();
                if (rel == null) return;
                try {
                    f.BeginInvoke((Action)(() => {
                        var updBtn = BigButton(T("Update"), 24, 12, 104, 40, true);
                        updBtn.Font = UiFont(11, FontStyle.Bold);
                        var tip = new ToolTip();
                        tip.SetToolTip(updBtn, T("Version ") + rel[0] + T(" is out (you have ") + AppVersion() + T("). Your settings and saves stay as they are."));
                        updBtn.Click += (s2, e2) => RunUpdate(f, rel, updBtn);
                        f.Controls.Add(updBtn);
                        updBtn.BringToFront();
                    }));
                } catch (Exception) { }
            }) { IsBackground = true }.Start();
        };
        ControllerNavigation(f, () => show((curPage + pages.Length - 1) % pages.Length), () => show((curPage + 1) % pages.Length),
                             () => { if (!onlinePanel.Visible) play.PerformClick(); }, () => save.PerformClick(),
                             () => { if (onlinePanel.Visible) show(curPage); });
        Action findAddress = OnlinePanel(onlinePanel, tt, r => {
            if (r.Length > 0) {     // join: the friend's address goes first in the system link players, the rest kept
                // review: only the last address added here is replaced, so old friends don't pile up (and get punched)
                string last = Get("network", "online_join", "");
                var list = new List<string> { r };
                foreach (string p in players.Text.Split(new[] { ',', ';', ' ' }, StringSplitOptions.RemoveEmptyEntries))
                    if (!list.Contains(p) && p != last) list.Add(p);
                players.Text = string.Join(", ", list);
                Set("network", "online_join", r, true);
            }
            startOnline = true;   // the game may open router ports and find its internet address (review 2026-11-28)
            start();
        });
        online.Click += (s, e) => {
            if (onlinePanel.Visible) { show(curPage); return; }   // back to the settings
            Frozen(f, () => {
            onlinePanel.Visible = true;
            onlinePanel.BringToFront();
            foreach (var p in pages) p.Visible = false;
            foreach (var t in tabs) t.Visible = false;
            line.Visible = false;
            onlineTitle.Visible = true;
            online.Text = T("Settings");
            });
            findAddress();
            onlinePanel.SelectNextControl(null, true, true, true, true);
        };
        leaveOnline = () => { online.Text = T("Online"); };
        // Exit, or the window's X: settings saved first; if they can't be, asked (review)
        exit.Click += (s, e) => f.Close();
        string langStart = Val(lang);
        lang.DropDownClosed += (s, e) => f.BeginInvoke((Action)(() => {
            if (Val(lang) == langStart) return;
            f.Close();   // saves, as Exit does
            if (closing) restartAfter = true;
        }));
        f.FormClosing += (s, e) => {
            if (closing || e.CloseReason != CloseReason.UserClosing) return;
            quietSave = true; write(); quietSave = false;
            if (!savedOk && MessageBox.Show(f, HeldNote() + T("\n\nClose without saving your changes?"), T("Settings not saved"), MessageBoxButtons.YesNo, MessageBoxIcon.Question, MessageBoxDefaultButton.Button2) != DialogResult.Yes) { e.Cancel = true; return; }
            closing = true;
        };
        // a scrolling page over the window's picture: redrawn whole after each scroll, so the picture behind its rows
        // lines up again (scrolling copies the old pixels)
        foreach (var sp in new[] { onlinePanel, pages[pages.Length - 1], pages[kControlsPage] }) {
            var p0 = sp;
            typeof(Panel).GetProperty("DoubleBuffered", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic).SetValue(p0, true, null);
            p0.Scroll += (s3, e3) => p0.Invalidate(true);
            p0.MouseWheel += (s3, e3) => p0.Invalidate(true);
            foreach (Control c in p0.Controls) {
                c.MouseWheel += (s3, e3) => {
                    if (c is NumericUpDown || c is ComboBox) {
                        var he = e3 as HandledMouseEventArgs;
                        if (he != null) he.Handled = true;
                        p0.AutoScrollPosition = new Point(0, Math.Max(0, -p0.AutoScrollPosition.Y - e3.Delta / 3));
                    }
                    p0.Invalidate(true);
                };
                c.Enter += (s3, e3) => { try { p0.BeginInvoke((Action)(() => p0.Invalidate(true))); } catch (InvalidOperationException) { } };
            }
            p0.Layout += (s3, e3) => p0.Invalidate(true);   // focus moving to a row out of sight scrolls it into view
        }
        start = () => {
            bool asOnline = startOnline;   // (review 2026-11-28) taken at once, so an early return can't leave it set
            startOnline = false;
            write();
            bool us = Val(ver) == "us";
            string name = us ? "CrimsonSkiesUS.exe" : "CrimsonSkies.exe";
            string exe = Path.Combine(Root, name);
            if (!File.Exists(exe)) exe = Path.Combine(Root, @"out\build\release\" + name);
            if (!File.Exists(exe)) { MessageBox.Show(name + T(" was not found next to the launcher.")); return; }
            string game = GameFolder(us);
            var psi = new ProcessStartInfo(exe, "--game \"" + game + "\" --config \"" + SettingsPath + "\"");
            psi.WorkingDirectory = Path.GetDirectoryName(exe);
            psi.UseShellExecute = false;
            // Proton / Wine: Microsoft's own shader compiler beside the game (d3dcompiler_47.dll, shipped) over Wine's
            // stand-in, which can't compile every shader the renderer makes (a black screen)
            if (OnWine() && File.Exists(Path.Combine(Path.GetDirectoryName(exe), "d3dcompiler_47.dll"))) {
                string ov = Environment.GetEnvironmentVariable("WINEDLLOVERRIDES") ?? "";
                if (!ov.ToLowerInvariant().Contains("d3dcompiler_47"))
                    psi.EnvironmentVariables["WINEDLLOVERRIDES"] = (ov.Length > 0 ? ov + ";" : "") + "d3dcompiler_47=n,b";
            }
            if (Get("graphics", "live_upscale", "false") == "true") {
                EnsureUpscaler(Path.GetDirectoryName(exe));
                CheckVcRuntime(f, Path.GetDirectoryName(exe));
            }
            psi.EnvironmentVariables["XBE_LAUNCHED"] = "1";   // the game starts only through the launcher (Shagg 2026-11-27)
            if (asOnline) psi.EnvironmentVariables["XBE_ONLINE"] = "1";   // Host or Join: an online game (upnp.cpp)
            DateTime started = DateTime.Now;
            try { Process.Start(psi); }
            catch (Exception ex) { MessageBox.Show(T("The game could not be started: ") + ex.Message); return; }
            // the launcher waits, hidden, and comes back only if the game ended badly, saying how (Shagg 2026-11-26, as
            // Athelas). The game starts itself again as it loads, so it is followed by name, not by this process
            f.Hide();
            string exeDir = Path.GetDirectoryName(exe);
            var watch = new System.Threading.Thread(() => {
                System.Threading.Thread.Sleep(5000);
                int gone = 0;
                while (gone < 3) {   // three seconds with no game: it has ended (not between its restart's two copies)
                    System.Threading.Thread.Sleep(1000);
                    gone = !GameRunning() ? gone + 1 : 0;   // either exe (the game may start the other as it loads - review)
                }
                string why = GameEndNote(exeDir, started);
                try {
                if (f.IsDisposed || !f.IsHandleCreated) return;
                f.BeginInvoke((Action)(() => {
                    if (why == null) { closing = true; f.Close(); return; }
                    f.Show(); f.Activate();
                    if (MessageBox.Show(f, why + T("\n\nOpen the log folder?"), T("The game closed"), MessageBoxButtons.YesNo, MessageBoxIcon.Warning) == DialogResult.Yes) {
                        string logs = Path.Combine(exeDir, "logs");
                        if (Directory.Exists(logs)) Process.Start("explorer.exe", "\"" + logs + "\"");
                    }
                    // the game may have changed settings in its own menu (a remap): this window still shows the old ones,
                    // and Exit or Play would write them back over the file (review 2026-11-27). The launcher opens again
                    // instead, reading the file as the game left it; nothing is written from this copy
                    closing = true;
                    restartAfter = true;
                    f.Close();
                }));
                } catch (Exception) { }   // the window already gone (Windows logging off): nothing to show
            });
            watch.IsBackground = true;
            watch.Start();
        };
        Application.Run(f);
        // the launcher opened again (a new language, or after the game closed badly): a fresh copy. Under RecompLauncher
        // this one waits for it, so RecompLauncher still sees the session as running and backs the saves up only when
        // the player is done (review 2026-11-29)
        if (restartAfter) {
            try {
                var again = Process.Start(Application.ExecutablePath);
                if (UnderRecompLauncher && again != null) again.WaitForExit();
            } catch (Exception) { }
        }
    }
}
