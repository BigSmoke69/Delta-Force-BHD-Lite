// Black Hawk Down launcher - window and controls, drawn with GDI+.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.Media;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;

#if LITE
[assembly: AssemblyTitle("Delta Force BHD Lite")]
[assembly: AssemblyProduct("Delta Force BHD Lite (fan project)")]
[assembly: AssemblyVersion("1.0.0.0")]
#else
[assembly: AssemblyTitle("Black Hawk Down Launcher")]
[assembly: AssemblyProduct("Black Hawk Down Launcher (fan project)")]
[assembly: AssemblyVersion("0.6.7.0")]
#endif

namespace Bhd
{
    static class Native
    {
        [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
        [DllImport("dwmapi.dll")] public static extern int DwmSetWindowAttribute(IntPtr h, int a, ref int v, int n);
        [DllImport("user32.dll", CharSet = CharSet.Ansi)] public static extern bool EnumDisplaySettingsA(string dev, int n, byte[] mode);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr h, int m, IntPtr w, string l);
    }

    static class T
    {
        public static float S = 1;
        public static readonly Color Bg = Color.FromArgb(23, 19, 15), Rail = Color.FromArgb(16, 13, 10), Surface = Color.FromArgb(35, 29, 23), Raised = Color.FromArgb(50, 42, 33), Line = Color.FromArgb(64, 54, 43),
            Text = Color.FromArgb(240, 231, 217), Muted = Color.FromArgb(176, 161, 138), Sand = Color.FromArgb(222, 184, 119), Ink = Color.FromArgb(28, 21, 11), Warn = Color.FromArgb(236, 142, 96);
        static readonly Dictionary<string, Font> fonts = new Dictionary<string, Font>();
        static readonly string display = Pick("Bahnschrift SemiBold Condensed", "Bahnschrift Condensed", "Bahnschrift", "Segoe UI Semibold", "Anton", "Fira Sans");
        static readonly string body = Pick("Segoe UI", "Open Sans", "Roboto");
        static readonly string semi = Pick("Segoe UI Semibold", "Segoe UI", "Open Sans", "Roboto");
        static string Pick(params string[] n)
        {
            foreach (string s in n) try { using (FontFamily f = new FontFamily(s)) if (f.Name.Equals(s, StringComparison.OrdinalIgnoreCase) && f.IsStyleAvailable(FontStyle.Regular)) return s; } catch { }
            return FontFamily.GenericSansSerif.Name;
        }
        static Font Get(string fam, float px)
        {
            string k = fam + px; Font f;
            if (!fonts.TryGetValue(k, out f)) fonts[k] = f = new Font(fam, px * S, FontStyle.Regular, GraphicsUnit.Pixel);
            return f;
        }
        public static Font Body(float px) { return Get(body, px); }
        public static Font Semi(float px) { return Get(semi, px); }
        public static Font Display(float px) { return Get(display, px); }
        public static float P(float v) { return v * S; }

        public static GraphicsPath Round(RectangleF r, float rad)
        {
            GraphicsPath p = new GraphicsPath(); float d = Math.Min(rad * 2, Math.Min(r.Width, r.Height));
            if (d < 1) { p.AddRectangle(r); return p; }
            p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.Right - d, r.Y, d, d, 270, 90); p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); p.AddArc(r.X, r.Bottom - d, d, d, 90, 90); p.CloseFigure();
            return p;
        }
        public static void Fill(Graphics g, RectangleF r, float rad, Color c) { using (GraphicsPath p = Round(r, rad)) using (SolidBrush b = new SolidBrush(c)) g.FillPath(b, p); }
        public static void Stroke(Graphics g, RectangleF r, float rad, Color c, float w) { using (GraphicsPath p = Round(r, rad)) using (Pen b = new Pen(c, w)) g.DrawPath(b, p); }
        static readonly StringFormat fmt = MakeFmt();
        static StringFormat MakeFmt() { StringFormat f = new StringFormat(StringFormat.GenericTypographic); f.FormatFlags |= StringFormatFlags.NoWrap | StringFormatFlags.MeasureTrailingSpaces; f.Trimming = StringTrimming.None; return f; }
        public static float Width(Graphics g, string s, Font f) { return g.MeasureString(s, f, 100000, fmt).Width; }
        // ax: 0 left, .5 centre, 1 right; always vertically centred in r and cut with an ellipsis if too long
        public static void Str(Graphics g, string s, Font f, Color c, RectangleF r, float ax)
        {
            if (string.IsNullOrEmpty(s)) return;
            float w = Width(g, s, f);
            if (w > r.Width + 1)
            {
                int lo = 0, hi = s.Length;
                while (lo < hi) { int m = (lo + hi + 1) / 2; if (Width(g, s.Substring(0, m) + "\u2026", f) <= r.Width) lo = m; else hi = m - 1; }
                s = s.Substring(0, lo).TrimEnd(' ') + "\u2026"; w = Width(g, s, f);
            }
            float h = f.GetHeight(g);
            using (SolidBrush b = new SolidBrush(c)) g.DrawString(s, f, b, new PointF(r.X + (r.Width - w) * ax, (float)Math.Round(r.Y + (r.Height - h) / 2)), fmt);
        }
        public static float Para(Graphics g, string s, Font f, Color c, float x, float y, float w)
        {
            string line = ""; float h = (float)Math.Round(f.GetHeight(g) * 1.15f);
            foreach (string word in s.Split(' '))
            {
                string n = line.Length == 0 ? word : line + " " + word;
                if (Width(g, n, f) > w && line.Length > 0) { Str(g, line, f, c, new RectangleF(x, y, w + 4, h), 0); y += h; line = word; } else line = n;
            }
            Str(g, line, f, c, new RectangleF(x, y, w + 4, h), 0);
            return y + h;
        }
    }

    // ---- small widget set ----
    abstract class W
    {
        public RectangleF R; public bool Show = true, On = true, Hover, Focus; public Main M;
        public virtual bool CanFocus { get { return true; } }
        public abstract void Draw(Graphics g);
        public virtual void Down(PointF p) { } public virtual void Drag(PointF p) { } public virtual void Up(PointF p) { } public virtual void Move(PointF p) { }
        public virtual bool Key(Keys k) { return false; }
        public virtual void Wheel(int d) { }
        protected void Ring(Graphics g, float rad) { if (Focus && M.KeyNav) { RectangleF r = R; r.Inflate(T.P(3), T.P(3)); T.Stroke(g, r, rad + T.P(3), T.Sand, T.P(2)); } }
    }

    class Btn : W
    {
        public string Text; public int Style; public Action Click; bool down; // 0 quiet, 1 primary, 2 text link
        public Btn(string t, int style, Action a) { Text = t; Style = style; Click = a; }
        public override bool CanFocus { get { return On; } }
        public override void Draw(Graphics g)
        {
            float rad = T.P(4); Ring(g, rad);
            if (Style == 2) { T.Str(g, Text, T.Body(14), On ? (Hover ? T.Text : T.Sand) : T.Muted, R, 0); return; }
            Color back = Style == 1 ? (On ? (Hover ? Color.FromArgb(238, 205, 148) : T.Sand) : T.Raised) : (Hover && On ? T.Line : T.Raised);
            T.Fill(g, R, rad, back);
            T.Str(g, Text, R.Height > T.P(50) ? T.Display(26) : T.Semi(14), Style == 1 && On ? T.Ink : On ? T.Text : T.Muted, RectangleF.Inflate(R, -T.P(10), 0), .5f);
        }
        public override void Down(PointF p) { down = On; }
        public override void Up(PointF p) { if (down && On && R.Contains(p)) Click(); down = false; }
        public override bool Key(Keys k) { if ((k == Keys.Enter || k == Keys.Space) && On) { Click(); return true; } return false; }
    }

    class Nav : W
    {
        public string Text; public int Page;
        public Nav(string t, int p) { Text = t; Page = p; }
        public override void Draw(Graphics g)
        {
            bool sel = M.Page == Page;
            if (sel) T.Fill(g, R, T.P(4), T.Raised); else if (Hover) T.Fill(g, R, T.P(4), T.Surface);
            Ring(g, T.P(4));
            T.Str(g, Text, T.Semi(15), sel ? T.Text : T.Muted, new RectangleF(R.X + T.P(14), R.Y, R.Width - T.P(20), R.Height), 0);
        }
        public override void Up(PointF p) { if (R.Contains(p)) M.Go(Page); }
        public override bool Key(Keys k) { if (k == Keys.Enter || k == Keys.Space) { M.Go(Page); return true; } return false; }
    }

    // A row of options where every choice is visible.
    class Seg : W
    {
        public string Label; public string[] Opt; public int[] Val; public Func<int> Get; public Action<int> Set; int hot = -1;
        public Seg(string l, string[] o, int[] v, Func<int> g, Action<int> s) { Label = l; Opt = o; Val = v; Get = g; Set = s; }
        RectangleF Box { get { float w = T.P(252); return new RectangleF(R.Right - w, R.Y + (R.Height - T.P(32)) / 2, w, T.P(32)); } }
        int Sel { get { return Math.Max(0, Array.IndexOf(Val, Get())); } }
        public override void Draw(Graphics g)
        {
            T.Str(g, Label, T.Body(14), T.Text, new RectangleF(R.X, R.Y, R.Width - T.P(262), R.Height), 0);
            RectangleF b = Box; T.Fill(g, b, T.P(4), T.Surface);
            float w = b.Width / Opt.Length; int s = Sel;
            for (int i = 0; i < Opt.Length; i++)
            {
                RectangleF r = new RectangleF(b.X + i * w, b.Y, w, b.Height);
                if (i == s) T.Fill(g, RectangleF.Inflate(r, -T.P(2), -T.P(2)), T.P(3), T.Sand); else if (Hover && hot == i) T.Fill(g, RectangleF.Inflate(r, -T.P(2), -T.P(2)), T.P(3), T.Raised);
                T.Str(g, Opt[i], i == s ? T.Semi(13) : T.Body(13), i == s ? T.Ink : T.Muted, r, .5f);
            }
            if (Focus && M.KeyNav) T.Stroke(g, RectangleF.Inflate(b, T.P(3), T.P(3)), T.P(7), T.Sand, T.P(2));
        }
        int At(PointF p) { RectangleF b = Box; return b.Contains(p) ? Math.Min(Opt.Length - 1, (int)((p.X - b.X) / (b.Width / Opt.Length))) : -1; }
        public override void Move(PointF p) { hot = At(p); }
        public override void Down(PointF p) { int i = At(p); if (i >= 0 && i != Sel) { Set(Val[i]); M.Dirty(); } }
        public override bool Key(Keys k)
        {
            int i = Sel + (k == Keys.Right ? 1 : k == Keys.Left ? -1 : 0);
            if (k != Keys.Left && k != Keys.Right) return false;
            if (i >= 0 && i < Opt.Length) { Set(Val[i]); M.Dirty(); } return true;
        }
    }

    class Slider : W
    {
        public string Label, OffText = ""; public int Min, Max, Mark; public Func<int> Get; public Action<int> Set; public Func<int, string> Fmt;
        public Slider(string l, int a, int b, int mark, Func<int> g, Action<int> s, Func<int, string> f) { Label = l; Min = a; Max = b; Mark = mark; Get = g; Set = s; Fmt = f; }
        float X0 { get { return R.X + T.P(8); } } float X1 { get { return R.Right - T.P(8); } }
        float Pos(int v) { return X0 + (X1 - X0) * (v - Min) / (Max - Min); }
        public override void Draw(Graphics g)
        {
            RectangleF top = new RectangleF(R.X, R.Y, R.Width, T.P(24));
            T.Str(g, Label, T.Body(14), On ? T.Text : T.Muted, top, 0); T.Str(g, On ? Fmt(Get()) : OffText, T.Semi(14), On ? T.Sand : T.Muted, top, 1);
            float y = R.Y + T.P(40), x = Pos(Get()), h = T.P(4);
            T.Fill(g, new RectangleF(X0, y - h / 2, X1 - X0, h), h / 2, T.Raised);
            if (!On) return;
            T.Fill(g, new RectangleF(X0, y - h / 2, Math.Max(h, x - X0), h), h / 2, T.Sand);
            using (SolidBrush b = new SolidBrush(T.Muted)) g.FillRectangle(b, Pos(Mark) - T.P(1), y + T.P(9), T.P(2), T.P(5));
            float r = T.P(Hover ? 9 : 8); using (SolidBrush b = new SolidBrush(T.Text)) g.FillEllipse(b, x - r, y - r, 2 * r, 2 * r);
            if (Focus && M.KeyNav) using (Pen p = new Pen(T.Sand, T.P(2))) g.DrawEllipse(p, x - r - T.P(4), y - r - T.P(4), 2 * r + T.P(8), 2 * r + T.P(8));
        }
        void At(PointF p) { if (!On) return; int v = (int)Math.Round(Min + (p.X - X0) / (X1 - X0) * (Max - Min)); v = Math.Max(Min, Math.Min(Max, v)); if (v != Get()) { Set(v); M.Dirty(); } }
        public override void Down(PointF p) { if (p.Y > R.Y + T.P(24)) At(p); } public override void Drag(PointF p) { At(p); }
        public override bool Key(Keys k) { int d = k == Keys.Right ? 1 : k == Keys.Left ? -1 : 0; if (d == 0 || !On) return false; int v = Get() + d; if (v >= Min && v <= Max) { Set(v); M.Dirty(); } return true; }
    }

    class Drop : W
    {
        public string Label; public Func<string> Text; public Action Open;
        public Drop(string l, Func<string> t, Action o) { Label = l; Text = t; Open = o; }
        public RectangleF Box { get { return new RectangleF(R.X, R.Y + T.P(28), R.Width, T.P(38)); } }
        public override void Draw(Graphics g)
        {
            T.Str(g, Label, T.Body(14), T.Text, new RectangleF(R.X, R.Y, R.Width, T.P(24)), 0);
            RectangleF b = Box; T.Fill(g, b, T.P(4), Hover ? T.Line : T.Raised);
            if (Focus && M.KeyNav) T.Stroke(g, RectangleF.Inflate(b, T.P(3), T.P(3)), T.P(7), T.Sand, T.P(2));
            T.Str(g, Text(), T.Semi(15), T.Text, new RectangleF(b.X + T.P(14), b.Y, b.Width - T.P(50), b.Height), 0);
            float x = b.Right - T.P(22), y = b.Y + b.Height / 2 - T.P(2), k = T.P(5);
            using (Pen p = new Pen(T.Sand, T.P(2))) g.DrawLines(p, new[] { new PointF(x - k, y), new PointF(x, y + k), new PointF(x + k, y) });
        }
        public override void Up(PointF p) { if (Box.Contains(p)) Open(); }
        public override bool Key(Keys k) { if (k == Keys.Enter || k == Keys.Space || k == Keys.Down) { Open(); return true; } return false; }
    }

    // One of the counts on the start page; opens that category.
    class Stat : W
    {
        public string Label; public Func<int> Get; public Action Click;
        public Stat(string l, Func<int> g, Action c) { Label = l; Get = g; Click = c; }
        public override void Draw(Graphics g)
        {
            Ring(g, T.P(2));
            T.Str(g, Get().ToString("#,0", System.Globalization.CultureInfo.InvariantCulture), T.Display(26), Hover ? T.Sand : T.Text, new RectangleF(R.X, R.Y, R.Width, T.P(32)), 0);
            T.Str(g, Label, T.Body(13), Hover ? T.Text : T.Muted, new RectangleF(R.X, R.Y + T.P(32), R.Width, T.P(20)), 0);
        }
        public override void Up(PointF p) { if (R.Contains(p)) Click(); }
        public override bool Key(Keys k) { if (k == Keys.Enter || k == Keys.Space) { Click(); return true; } return false; }
    }

    // Fast list for thousands of rows, with its own scrollbar.
    class ListBoxW : W
    {
        public int Count, Sel = -1; public float RowH = 30; public Action<Graphics, int, RectangleF, bool, bool> Row; public Action<int> Pick, Open; public string Empty = ""; public bool Bar = true;
        float top; int hot = -1; bool thumb; float grab;
        float H { get { return T.P(RowH); } } float MaxTop { get { return Math.Max(0, Count * H - R.Height); } }
        public void Reset() { top = 0; Sel = -1; }
        RectangleF Thumb { get { float h = Math.Max(T.P(36), R.Height * R.Height / Math.Max(1, Count * H)); return new RectangleF(R.Right - T.P(10), R.Y + (MaxTop <= 0 ? 0 : (R.Height - h) * top / MaxTop), T.P(6), h); } }
        public override void Draw(Graphics g)
        {
            top = Math.Max(0, Math.Min(top, MaxTop));
            Region old = g.Clip; g.SetClip(R, CombineMode.Intersect);
            for (int i = (int)(top / H); i < Count && i * H - top < R.Height; i++)
                Row(g, i, new RectangleF(R.X, R.Y + (float)Math.Round(i * H - top), R.Width - (MaxTop > 0 && Bar ? T.P(16) : 0), H), i == Sel, Hover && i == hot);
            g.Clip = old;
            if (Count == 0) T.Str(g, Empty, T.Body(14), T.Muted, new RectangleF(R.X, R.Y + T.P(30), R.Width, T.P(30)), .5f);
            if (MaxTop > 0 && Bar) T.Fill(g, Thumb, T.P(3), thumb ? T.Sand : T.Line);
            if (Focus && M.KeyNav) T.Stroke(g, RectangleF.Inflate(R, T.P(3), T.P(3)), T.P(4), T.Sand, T.P(2));
        }
        int At(PointF p) { int i = (int)((p.Y - R.Y + top) / H); return i >= 0 && i < Count ? i : -1; }
        void Choose(int i) { if (i < 0 || i >= Count) return; Sel = i; if (i * H < top) top = i * H; if ((i + 1) * H > top + R.Height) top = (i + 1) * H - R.Height; if (Pick != null) Pick(i); }
        public override void Move(PointF p) { hot = At(p); }
        public override void Down(PointF p) { if (Bar && MaxTop > 0 && p.X > R.Right - T.P(16)) { thumb = true; RectangleF t = Thumb; grab = t.Contains(new PointF(t.X + 1, p.Y)) ? p.Y - t.Y : t.Height / 2; Drag(p); } else Choose(At(p)); }
        public override void Drag(PointF p) { if (thumb) { float h = Thumb.Height; top = Math.Max(0, Math.Min(MaxTop, (p.Y - grab - R.Y) / Math.Max(1, R.Height - h) * MaxTop)); } }
        public override void Up(PointF p) { thumb = false; }
        public override void Wheel(int d) { top = Math.Max(0, Math.Min(MaxTop, top - d / 120f * H * 3)); }
        public override bool Key(Keys k)
        {
            int page = Math.Max(1, (int)(R.Height / H) - 1);
            switch (k)
            {
                case Keys.Down: Choose(Math.Min(Count - 1, Sel + 1)); return true; case Keys.Up: Choose(Math.Max(0, Sel - 1)); return true;
                case Keys.PageDown: Choose(Math.Min(Count - 1, Sel + page)); return true; case Keys.PageUp: Choose(Math.Max(0, Sel - page)); return true;
                case Keys.Home: Choose(0); return true; case Keys.End: Choose(Count - 1); return true;
                case Keys.Enter: case Keys.Space: if (Sel >= 0 && Open != null) Open(Sel); return true;
            }
            return false;
        }
    }

    // ---- patch notes: patchnotes.txt inside the launcher, or a newer "patch notes.txt" next to it ----
    class PatchNote
    {
        public int No; public string Name = "", Date = ""; public List<string> Files = new List<string>(); public List<string>[] Lines = { new List<string>(), new List<string>(), new List<string>(), new List<string>() };
        public static readonly string[] Heads = { "Added", "Changed", "Fixed", "Removed" };
        static List<PatchNote> Parse(string t)
        {
            List<PatchNote> l = new List<PatchNote>(); PatchNote u = null;
            foreach (string raw in t.Split('\n'))
            {
                string s = raw.Trim(); if (s.Length < 2) continue;
                if (s[0] == '#') { string[] p = s.Substring(1).Split('|'); u = new PatchNote(); int.TryParse(p[0].Trim(), out u.No); if (p.Length > 1) u.Name = p[1].Trim(); if (p.Length > 2) u.Date = p[2].Trim(); l.Add(u); continue; }
                if (u == null) continue;
                if (s.StartsWith("file ", StringComparison.Ordinal)) { u.Files.Add(s.Substring(5).Trim()); continue; }
                int k = "+*!-".IndexOf(s[0]); if (k >= 0) u.Lines[k].Add(s.Substring(1).Trim());
            }
            return l;
        }
        public static List<PatchNote> Load()
        {
            List<PatchNote> a = new List<PatchNote>();
            try { using (Stream st = Assembly.GetExecutingAssembly().GetManifestResourceStream("patchnotes.txt")) using (StreamReader rd = new StreamReader(st)) a = Parse(rd.ReadToEnd()); } catch { }
            try { string f = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "patch notes.txt"); if (File.Exists(f)) { List<PatchNote> b = Parse(File.ReadAllText(f)); if (b.Count > 0 && (a.Count == 0 || b[0].No > a[0].No)) a = b; } } catch { }
            return a;
        }
    }

    class NotesW : W
    {
        public PatchNote U; float top, full;
        public void Reset() { top = 0; }
        float MaxTop { get { return Math.Max(0, full - R.Height); } }
        public override void Draw(Graphics g)
        {
            if (U == null) return;
            top = Math.Min(top, MaxTop); Region old = g.Clip; g.SetClip(R, CombineMode.Intersect);
            float x = R.X, w = R.Width - T.P(20), y = R.Y - top;
            T.Str(g, U.Name, T.Display(30), T.Text, new RectangleF(x, y, w, T.P(40)), 0); y += T.P(42);
            T.Str(g, "Update " + U.No + ", " + U.Date, T.Body(14), T.Muted, new RectangleF(x, y, w, T.P(22)), 0); y += T.P(40);
            for (int k = 0; k < 4; k++)
            {
                if (U.Lines[k].Count == 0) continue;
                T.Str(g, PatchNote.Heads[k], T.Semi(16), T.Sand, new RectangleF(x, y, w, T.P(24)), 0); y += T.P(30);
                foreach (string s in U.Lines[k]) y = T.Para(g, s, T.Body(15), T.Text, x, y, w) + T.P(8);
                y += T.P(14);
            }
            if (U.Files.Count > 0)
            {
                T.Str(g, U.Files.Count == 1 ? "File" : "Files", T.Semi(16), T.Sand, new RectangleF(x, y, w, T.P(24)), 0); y += T.P(30);
                foreach (string s in U.Files) y = T.Para(g, s, T.Body(14), T.Muted, x, y, w) + T.P(4);
            }
            full = y + top - R.Y + T.P(8); g.Clip = old;
            if (MaxTop > 0) { float h = Math.Max(T.P(36), R.Height * R.Height / full); T.Fill(g, new RectangleF(R.Right - T.P(8), R.Y + (R.Height - h) * top / MaxTop, T.P(6), h), T.P(3), T.Line); }
            if (Focus && M.KeyNav) T.Stroke(g, RectangleF.Inflate(R, T.P(6), T.P(3)), T.P(4), T.Sand, T.P(2));
        }
        void By(float d) { top = Math.Max(0, Math.Min(MaxTop, top + d)); }
        public override void Wheel(int d) { By(-d / 120f * T.P(60)); }
        public override bool Key(Keys k) { if (k == Keys.Down) By(T.P(40)); else if (k == Keys.Up) By(-T.P(40)); else if (k == Keys.PageDown) By(R.Height * .8f); else if (k == Keys.PageUp) By(-R.Height * .8f); else return false; return true; }
    }

    class DarkMenu : ProfessionalColorTable
    {
        public override Color MenuItemSelected { get { return T.Line; } } public override Color MenuItemBorder { get { return T.Line; } } public override Color ToolStripDropDownBackground { get { return T.Raised; } }
        public override Color ImageMarginGradientBegin { get { return T.Raised; } } public override Color ImageMarginGradientMiddle { get { return T.Raised; } } public override Color ImageMarginGradientEnd { get { return T.Raised; } } public override Color MenuBorder { get { return T.Line; } }
    }

    class Main : Form
    {
        public int Page; public bool KeyNav;
        Game game; Settings set; bool dirty, touched, running; string msg = ""; bool msgBad; DateTime msgAt;
        Bitmap hero, heroScaled; readonly List<W>[] pages = { new List<W>(), new List<W>(), new List<W>(), new List<W>() }; readonly List<W> rail = new List<W>();
        W capture, focus; readonly TextBox search = new TextBox(), nameBox = new TextBox(); Btn rename; Player who; bool naming; readonly Timer tick = new Timer();
        Btn play, change, save, restore, max, exportOne, exportAll, png, listen; Drop res; Seg mode, fps, shade, green; Slider fov, gamma; ListBoxW cats, files, updates; NotesW notes; List<PatchNote> ups = PatchNote.Load(); Stat[] stats;
        List<GameFile> view = new List<GameFile>(); int cat = -1; Bitmap preview; string previewInfo = "", previewErr = ""; SoundPlayer player; BackgroundWorker exporter;

        public Main(string start)
        {
            Text = Edition.Title; BackColor = T.Bg; ForeColor = T.Text; AutoScaleMode = AutoScaleMode.None; KeyPreview = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            ClientSize = new Size((int)T.P(1120), (int)T.P(720)); MinimumSize = new Size((int)T.P(1040), (int)T.P(690)); StartPosition = FormStartPosition.CenterScreen;
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }
            Build();
            tick.Interval = 1500; tick.Tick += delegate { bool r = Steam.Running; if (r != running) { running = r; if (!r && game != null) who = Player.Load(game.Dir); if (r) Naming(false); if (!r && set != null && !dirty) { set = new Settings(game.Dir, Native0); dirty = Pending; } Refresh2(); } else if (msg.Length > 0 && (DateTime.Now - msgAt).TotalSeconds > 8) { msg = ""; Invalidate(); } }; tick.Start();
            Shown += delegate { ActiveControl = null; };
            string dir = start ?? Prefs.Get("game"), real = start == null ? Steam.Installed() : null;
            if (real != null && (!Game.IsGameDir(dir) || Steam.InLibrary(dir))) dir = real; // Play goes through Steam, so change the copy that Steam starts
            if (!Game.IsGameDir(dir)) dir = Steam.FindGame(AppDomain.CurrentDomain.BaseDirectory);
            if (dir != null) Open(dir);
            Refresh2();
        }

        protected override void OnHandleCreated(EventArgs e) { base.OnHandleCreated(e); try { int on = 1; Native.DwmSetWindowAttribute(Handle, 20, ref on, 4); } catch { } }

        static Size Native0 { get { return Screen.PrimaryScreen.Bounds.Size; } }
        string StepNote
        {
            get
            {
                int n = set == null || !set.Installed ? 0 : Mod.Step(game.Dir); if (n == 0) return null;
                return "The game didn't start properly last time, so the mod now leaves out " + (n == 1 ? "borderless and the frame limit." : n == 2 ? "borderless, the frame limit and the field of view." : "all its changes.");
            }
        }
        bool Pending { get { return !set.Installed && set.HasCfg && Prefs.Get("modoff") != "1"; } } // the mod still has to be put in place
        bool LiteIsOff { get { return Edition.Lite && set != null && !set.Installed; } }
        void Say(string s, bool bad) { msg = s; msgBad = bad; msgAt = DateTime.Now; Invalidate(); }
        public void Dirty() { dirty = touched = true; Refresh2(); }
        void Refresh2()
        {
            bool ok = game != null;
            play.On = !running; play.Text = !ok ? "Choose game folder" : running ? "Game is running" : "Play";
            change.Show = ok; rename.Show = ok && who != null; rename.On = !running; rename.Text = naming ? "Save name" : "Change name"; nameBox.Visible = naming && Page == 0; foreach (Stat s in stats) s.Show = ok;
            bool again = StepNote != null; save.On = (dirty || again || LiteIsOff) && !running; save.Text = LiteIsOff && !dirty ? "Switch Lite on" : dirty ? "Save changes" : again ? "Try it all again" : "Saved"; restore.Show = ok && set.CanUndo; if (ok) restore.Text = set.BackToFull ? "Switch back to the full version" : "Undo everything and remove the mod"; gamma.On = ok && set.Mode == 0;
            foreach (W w in pages[1]) if (!ok) w.Show = false; else if (w != restore) w.Show = true;
            search.Visible = Page == 2 && ok; foreach (W w in pages[2]) w.Show = ok;
            GameFile f = Cur; bool busy = exporter != null;
            exportOne.On = f != null && !busy; exportAll.On = view.Count > 0 && !busy; exportAll.Text = busy ? "Exporting\u2026" : "Export all " + view.Count.ToString("#,0", System.Globalization.CultureInfo.InvariantCulture);
            png.Show = ok && f != null && Media.IsImage(f) && preview != null; listen.Show = ok && f != null && f.Ext == "wav"; exportOne.Show = ok && f != null;
            Arrange(); Invalidate();
        }
        GameFile Cur { get { return files.Sel >= 0 && files.Sel < view.Count ? view[files.Sel] : null; } }

        void Open(string dir)
        {
            Cursor = Cursors.WaitCursor;
            try
            {
                string me = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\', '/');
                game = Game.Scan(dir, me); set = new Settings(dir, Native0); who = Player.Load(dir); Naming(false); dirty = Pending; touched = false; Prefs.Set("game", dir); running = Steam.Running;
                if (hero != null) hero.Dispose(); hero = null; heroScaled = null;
                GameFile h = (Edition.Lite ? Game.Archive(Mod.OwnMenus).Find("loadscrn.pcx") : null) ?? game.Find("loadscrn.pcx") ?? game.Find("mnurelod.pcx");
                if (h != null) try { hero = Media.Load(h); } catch { }
                cat = (int)Cat.Textures; cats.Reset(); cats.Sel = cat; Filter();
                if (game.Problems.Count > 0) Say("Couldn't read " + game.Problems[0], true);
            }
            catch (Exception e) { game = null; set = null; Say("Couldn't open that folder: " + e.Message, true); }
            Cursor = Cursors.Default; Refresh2();
        }

        void Browse()
        {
            using (OpenFileDialog d = new OpenFileDialog())
            {
                d.Title = "Choose dfbhd.exe in your game folder"; d.Filter = "Delta Force: Black Hawk Down|dfbhd.exe"; d.CheckFileExists = true;
                if (game != null) d.InitialDirectory = game.Dir;
                if (d.ShowDialog(this) == DialogResult.OK) Open(Path.GetDirectoryName(d.FileName));
            }
        }

        void Play()
        {
            if (game == null) { Browse(); return; }
            if ((dirty || LiteIsOff) && !SaveSet()) return; // Play in the Lite launcher always starts Lite
            string other = Mod.Other(game.Dir);
            if (other != null && Prefs.Get("keepother") != "1")
            {
                DialogResult r = MessageBox.Show(this, "There's another mod in your game folder: " + other + ".\n\nIt sets the resolution too, so it works against this one. That gives blurry letters and a stretched picture.\n\nSwitch it off? Nothing gets deleted. Its files move to the folder \"Other mods (off)\" in your game folder.", Edition.Title, MessageBoxButtons.YesNo, MessageBoxIcon.Question);
                if (r == DialogResult.No) Prefs.Set("keepother", "1");
                else try { Mod.OtherOff(game.Dir); } catch (Exception e) { Say(other + " couldn't be switched off: " + e.Message, true); return; }
            }
            try { Steam.Play(game.Dir, set.Mode == 2); Say("Starting the game\u2026", false); } catch (Exception e) { Say("The game didn't start: " + e.Message, true); }
        }
        void Naming(bool on)
        {
            if (on && (who == null || Steam.Running)) { Say("Close the game first. It writes your player file when it exits.", true); return; }
            naming = on; if (play == null) return;
            if (on) nameBox.Text = who.Name;
            Refresh2(); if (on) { nameBox.Focus(); nameBox.SelectAll(); } else if (ActiveControl == nameBox) ActiveControl = null;
        }
        void SaveName()
        {
            if (Steam.Running) { Say("Close the game first. It writes your player file when it exits.", true); return; }
            try { who.Rename(nameBox.Text); Naming(false); Say("You're now called " + who.Name + ".", false); } catch (Exception e) { Say("The name wasn't changed: " + e.Message, true); }
        }
        bool SaveSet()
        {
            if (Steam.Running) { Say("Close the game first. It overwrites its settings when it exits.", true); return false; }
            try { set.Save(); dirty = touched = false; Say("Settings saved.", false); Refresh2(); return true; }
            catch (Exception e) { Say("Settings weren't saved: " + e.Message, true); return false; }
        }

        void Build()
        {
            rail.Add(new Nav("Play", 0)); rail.Add(new Nav("Graphics", 1)); if (!Edition.Lite) { rail.Add(new Nav("Game files", 2)); rail.Add(new Nav("Patch notes", 3)); }
            List<W> p = pages[0];
            p.Add(play = new Btn("Play", 1, Play)); p.Add(change = new Btn("Change folder", 0, Browse)); p.Add(rename = new Btn("Change name", 0, delegate { if (naming) SaveName(); else Naming(true); }));
            Cat[] sc = { Cat.Textures, Cat.Models, Cat.Sounds, Cat.Animations, Cat.Missions, Cat.Terrain, Cat.Rules };
            stats = new Stat[Edition.Lite ? 0 : sc.Length];
            for (int i = 0; i < stats.Length; i++) { int c = (int)sc[i]; stats[i] = new Stat(Game.CatNames[c], delegate { return game.Counts[c]; }, delegate { cat = c; cats.Sel = c; search.Text = ""; Filter(); Go(2); }); p.Add(stats[i]); }

            p = pages[1]; string[] lnh = { "Low", "Normal", "High" };
            p.Add(res = new Drop("Resolution", delegate { return set.Width + " \u00d7 " + set.Height; }, ResMenu));
            p.Add(mode = new Seg("Window", new[] { "Fullscreen", "Borderless", "Windowed" }, new[] { 0, 1, 2 }, delegate { return set.Mode; }, delegate(int v) { set.Mode = v; if (v == 0) { set.Width = Native0.Width; set.Height = Native0.Height; } }));
            p.Add(fps = new Seg("Frame limit", new[] { "Off", "60", "120", "144", "165", "240" }, new[] { 0, 60, 120, 144, 165, 240 }, delegate { return set.Fps; }, delegate(int v) { set.Fps = v; }));
            p.Add(fov = new Slider("Field of view", 60, 120, 80, delegate { return set.Fov; }, delegate(int v) { set.Fov = v; }, delegate(int v) { return v == 80 ? "80 (original)" : v.ToString(); }));
            p.Add(gamma = new Slider("Brightness", 5, 15, 8, delegate { return set.Gamma; }, delegate(int v) { set.Gamma = v; }, delegate(int v) { return (v / 10) + "." + (v % 10) + (v == 8 ? " (original)" : ""); })); gamma.OffText = "Fullscreen only";
            shade = green = null; if (!Edition.Lite) {
            p.Add(shade = new Seg("New graphics", new[] { "Off", "Normal", "High", "Ultra" }, new[] { 0, 100, 150, 200 }, delegate { return set.Shaders; }, delegate(int v) { set.Shaders = v; }));
            p.Add(green = new Seg("New plants", new[] { "Off", "Normal", "Lots" }, new[] { 0, 1, 2 }, delegate { return set.Shaders == 0 ? 0 : set.Plants; }, delegate(int v) { set.Plants = v; if (v > 0 && set.Shaders == 0) set.Shaders = 100; }));
            // Low to High are the textures from 2003, Ultra+ our own. Those need the new graphics, so choosing them switches that on
            p.Add(new Seg("Textures", new[] { "Low", "Normal", "High", "Ultra+" }, new[] { 2, 1, 0, -1 }, delegate { return set.Textures == 0 && set.Sharp && set.Shaders > 0 ? -1 : set.Textures; }, delegate(int v) { set.Sharp = v < 0; set.Textures = Math.Max(v, 0); if (v < 0 && set.Shaders == 0) set.Shaders = 100; }));
            }
            else p.Add(new Seg("Textures", lnh, new[] { 2, 1, 0 }, delegate { return set.Textures; }, delegate(int v) { set.Textures = v; }));
            p.Add(new Seg("View distance", new[] { "2003", "Far", "Very far" }, new[] { 0, 1, 2 }, delegate { return set.Distance; }, delegate(int v) { set.Distance = v; }));
            p.Add(new Seg("Terrain", new[] { "Low", "Normal", "High", "Highest" }, new[] { 0, 1, 2, 3 }, delegate { return set.Terrain; }, delegate(int v) { set.Terrain = v; }));
            p.Add(new Seg("Objects", lnh, new[] { 0, 1, 2 }, delegate { return set.Objects; }, delegate(int v) { set.Objects = v; }));
            p.Add(new Seg("Water", lnh, new[] { 1, 2, 3 }, delegate { return set.Water; }, delegate(int v) { set.Water = v; }));
            p.Add(new Seg("Shadows", new[] { "Off", "Normal", "High" }, new[] { 0, 1, 3 }, delegate { return set.Shadows; }, delegate(int v) { set.Shadows = v; }));
            p.Add(new Seg("Particles", lnh, new[] { 0, 1, 2 }, delegate { return set.Particles; }, delegate(int v) { set.Particles = v; }));
            p.Add(new Seg("Foliage", new[] { "Off", "On" }, new[] { 0, 1 }, delegate { return set.Foliage ? 1 : 0; }, delegate(int v) { set.Foliage = v == 1; }));
            p.Add(new Seg("Rotor dust", new[] { "Off", "On" }, new[] { 0, 1 }, delegate { return set.RotorWash ? 1 : 0; }, delegate(int v) { set.RotorWash = v == 1; }));
            p.Add(max = new Btn("Set all to highest", 0, delegate { set.Textures = 0; set.Distance = 2; if (!Edition.Lite) { set.Sharp = true; set.Plants = 2; if (set.Shaders == 0) set.Shaders = 100; } set.Terrain = 3; set.Objects = 2; set.Water = 3; set.Shadows = 3; set.Particles = 2; set.Foliage = set.RotorWash = true; Dirty(); }));
            p.Add(save = new Btn("Save changes", 1, delegate { SaveSet(); }));
            p.Add(restore = new Btn("Undo everything and remove the mod", 2, delegate
            {
                if (Steam.Running) { Say("Close the game first. It overwrites its settings when it exits.", true); return; }
                try { bool full = set.BackToFull; set.Undo(); dirty = touched = false; Say(full ? "Lite is off. Your full version is back." : "The mod is removed and your earlier settings are back.", false); } catch (Exception e) { Say("Couldn't restore: " + e.Message, true); }
                Refresh2();
            }));

            p = pages[2];
            p.Add(cats = new ListBoxW()); cats.RowH = 34; cats.Bar = false; cats.Count = Game.CatNames.Length;
            cats.Row = delegate(Graphics g, int i, RectangleF r, bool sel, bool hot)
            {
                RectangleF b = new RectangleF(r.X, r.Y + T.P(1), r.Width, r.Height - T.P(2));
                if (sel) T.Fill(g, b, T.P(4), T.Raised); else if (hot) T.Fill(g, b, T.P(4), T.Surface);
                T.Str(g, Game.CatNames[i], sel ? T.Semi(14) : T.Body(14), sel ? T.Text : T.Muted, new RectangleF(b.X + T.P(12), b.Y, b.Width - T.P(66), b.Height), 0);
                T.Str(g, game.Counts[i].ToString("#,0", System.Globalization.CultureInfo.InvariantCulture), T.Body(13), T.Muted, new RectangleF(b.Right - T.P(58), b.Y, T.P(48), b.Height), 1);
            };
            cats.Pick = delegate(int i) { cat = i; Filter(); Refresh2(); };
            p.Add(files = new ListBoxW()); files.Empty = "Nothing matches.";
            files.Row = delegate(Graphics g, int i, RectangleF r, bool sel, bool hot)
            {
                GameFile f = view[i];
                if (sel) T.Fill(g, r, T.P(3), T.Raised); else if (hot) T.Fill(g, r, T.P(3), T.Surface);
                float c = T.P(118), z = T.P(76);
                T.Str(g, f.Name, T.Body(14), T.Text, new RectangleF(r.X + T.P(10), r.Y, r.Width - c - z - T.P(28), r.Height), 0);
                T.Str(g, f.Container, T.Body(13), T.Muted, new RectangleF(r.Right - c - z - T.P(8), r.Y, c, r.Height), 0);
                T.Str(g, SizeStr(f.Size), T.Body(13), T.Muted, new RectangleF(r.Right - z - T.P(8), r.Y, z, r.Height), 1);
            };
            files.Pick = delegate { LoadPreview(); }; files.Open = delegate(int i) { if (view[i].Ext == "wav") Listen(); };
            p.Add(listen = new Btn("Play sound", 1, Listen)); p.Add(png = new Btn("Save as PNG", 1, SavePng)); p.Add(exportOne = new Btn("Export file", 0, ExportOne)); p.Add(exportAll = new Btn("Export all", 0, ExportAll));
            p = pages[3];
            p.Add(updates = new ListBoxW()); updates.RowH = 58; updates.Count = ups.Count; updates.Empty = "No updates yet.";
            updates.Row = delegate(Graphics g, int i, RectangleF q, bool sel, bool hot)
            {
                RectangleF b = new RectangleF(q.X, q.Y + T.P(2), q.Width, q.Height - T.P(4));
                if (sel) T.Fill(g, b, T.P(4), T.Raised); else if (hot) T.Fill(g, b, T.P(4), T.Surface);
                T.Str(g, ups[i].Name, T.Semi(15), sel ? T.Text : T.Muted, new RectangleF(b.X + T.P(14), b.Y + T.P(6), b.Width - T.P(24), T.P(22)), 0);
                T.Str(g, "Update " + ups[i].No, T.Body(13), T.Muted, new RectangleF(b.X + T.P(14), b.Y + T.P(28), b.Width - T.P(24), T.P(20)), 0);
            };
            updates.Pick = delegate(int i) { notes.U = ups[i]; notes.Reset(); };
            p.Add(notes = new NotesW()); if (ups.Count > 0) { updates.Sel = 0; notes.U = ups[0]; }
            search.TabStop = false; search.BorderStyle = BorderStyle.None; search.BackColor = T.Surface; search.ForeColor = T.Text; search.Font = T.Body(15); search.Visible = false;
            search.HandleCreated += delegate { try { Native.SendMessageW(search.Handle, 0x1501, new IntPtr(1), "Search all files"); } catch { } };
            search.TextChanged += delegate { Filter(); Refresh2(); }; Controls.Add(search);
            nameBox.TabStop = false; nameBox.BorderStyle = BorderStyle.None; nameBox.BackColor = T.Raised; nameBox.ForeColor = T.Text; nameBox.Font = T.Semi(15); nameBox.MaxLength = 15; nameBox.Visible = false;
            nameBox.KeyPress += delegate(object o, KeyPressEventArgs k) { if (!char.IsControl(k.KeyChar) && !Player.Letter(k.KeyChar)) k.Handled = true; }; Controls.Add(nameBox);
            foreach (List<W> l in pages) foreach (W w in l) w.M = this; foreach (W w in rail) w.M = this;
        }

        static string SizeStr(long n) { System.Globalization.CultureInfo c = System.Globalization.CultureInfo.InvariantCulture; return n < 1024 ? n + " B" : n < 1048576 ? (n / 1024.0).ToString("0", c) + " KB" : (n / 1048576.0).ToString("0.0", c) + " MB"; }

        void ResMenu()
        {
            List<Size> l = new List<Size>(); Size native = Native0;
            try { byte[] d = new byte[156]; d[36] = 156; for (int i = 0; Native.EnumDisplaySettingsA(null, i, d); i++) { Size s = new Size(BitConverter.ToInt32(d, 108), BitConverter.ToInt32(d, 112)); if (s.Width >= 1024 && s.Height >= 720 && !l.Contains(s)) l.Add(s); } } catch { }
            if (!l.Contains(native)) l.Add(native);
            foreach (Size s in new[] { new Size(1280, 720), new Size(1920, 1080), new Size(2560, 1440), new Size(3840, 2160), new Size(set.Width, set.Height) }) if (!l.Contains(s)) l.Add(s);
            l.Sort(delegate(Size a, Size b) { return a.Width != b.Width ? b.Width - a.Width : b.Height - a.Height; });
            ContextMenuStrip menu = new ContextMenuStrip(); menu.Renderer = new ToolStripProfessionalRenderer(new DarkMenu()); menu.ShowImageMargin = false; menu.Font = T.Body(14); menu.BackColor = T.Raised; menu.MaximumSize = new Size(0, (int)T.P(420));
            foreach (Size s0 in l)
            {
                Size s = s0; string tag = s == new Size(1920, 1080) ? "Full HD" : s == new Size(2560, 1440) ? "2K" : s == new Size(3840, 2160) ? "4K" : ""; if (s == native) tag += (tag.Length > 0 ? ", " : "") + "your screen"; else if (Math.Abs((long)s.Width * native.Height - (long)s.Height * native.Width) * 100 > (long)s.Height * native.Width) tag += (tag.Length > 0 ? ", " : "") + "black bars";
                ToolStripMenuItem it = new ToolStripMenuItem(s.Width + " \u00d7 " + s.Height + (tag.Length > 0 ? "  (" + tag + ")" : "")); it.ForeColor = s.Width == set.Width && s.Height == set.Height ? T.Sand : T.Text; it.Padding = new Padding(0, (int)T.P(3), 0, (int)T.P(3));
                it.Click += delegate { set.Width = s.Width; set.Height = s.Height; if (set.Mode == 0 && s != native) set.Mode = 1; Dirty(); }; menu.Items.Add(it);
            }
            menu.Show(this, new Point((int)res.Box.X, (int)(res.Box.Bottom + T.P(4))));
        }

        // ---- files page ----
        void Filter()
        {
            string q = search.Text.Trim(); view = new List<GameFile>();
            if (game != null) foreach (GameFile f in game.Files) if (q.Length > 0 ? f.Name.IndexOf(q, StringComparison.OrdinalIgnoreCase) >= 0 : (int)f.Cat == cat) view.Add(f);
            files.Count = view.Count; files.Reset(); cats.Sel = q.Length > 0 ? -1 : cat; LoadPreview();
        }
        void LoadPreview()
        {
            StopSound(); if (preview != null) preview.Dispose(); preview = null; previewInfo = previewErr = ""; GameFile f = Cur;
            if (f != null && Media.IsImage(f)) try { preview = Media.Load(f); previewInfo = preview.Width + " \u00d7 " + preview.Height + " pixels"; } catch (Exception e) { previewErr = "No preview: " + e.Message; }
            else if (f != null && f.Ext == "wav") try { double s; Media.ToPcm(f.Read(), out s); previewInfo = s.ToString("0.0", System.Globalization.CultureInfo.InvariantCulture) + " seconds"; } catch (Exception e) { previewErr = "Can't play this: " + e.Message; }
            Refresh2();
        }
        void StopSound() { if (player != null) { try { player.Stop(); player.Dispose(); } catch { } player = null; } }
        void Listen() { StopSound(); try { double s; player = new SoundPlayer(new MemoryStream(Media.ToPcm(Cur.Read(), out s))); player.Play(); } catch (Exception e) { Say("Couldn't play this sound: " + e.Message, true); } }
        void SavePng()
        {
            GameFile f = Cur; using (SaveFileDialog d = new SaveFileDialog())
            {
                d.FileName = Path.GetFileNameWithoutExtension(Game.SafeName(f.Name)) + ".png"; d.Filter = "PNG picture|*.png";
                if (d.ShowDialog(this) == DialogResult.OK) try { preview.Save(d.FileName, System.Drawing.Imaging.ImageFormat.Png); Say("Saved " + Path.GetFileName(d.FileName) + ".", false); } catch (Exception e) { Say("Couldn't save: " + e.Message, true); }
            }
        }
        void ExportOne()
        {
            GameFile f = Cur; using (SaveFileDialog d = new SaveFileDialog())
            {
                d.FileName = Game.SafeName(f.Name); d.Filter = "All files|*.*";
                if (d.ShowDialog(this) == DialogResult.OK) try { if (Path.GetFullPath(d.FileName).Equals(Path.GetFullPath(f.Path), StringComparison.OrdinalIgnoreCase)) throw new IOException("that is the original file. Choose another folder."); File.WriteAllBytes(d.FileName, f.Read()); Say("Exported " + Path.GetFileName(d.FileName) + ".", false); } catch (Exception e) { Say("Couldn't export: " + e.Message, true); }
            }
        }
        void ExportAll()
        {
            using (FolderBrowserDialog d = new FolderBrowserDialog())
            {
                d.Description = "Choose where to put the exported files. Your game files stay as they are.";
                if (d.ShowDialog(this) != DialogResult.OK) return;
                string root = Path.GetFullPath(d.SelectedPath); GameFile[] l = view.ToArray();
                if (root.TrimEnd('\\', '/').Equals(Path.GetFullPath(game.Dir).TrimEnd('\\', '/'), StringComparison.OrdinalIgnoreCase)) { Say("Choose a folder outside the game folder, so nothing gets overwritten.", true); return; }
                exporter = new BackgroundWorker(); exporter.WorkerReportsProgress = true; string err = null; int done = 0;
                exporter.DoWork += delegate
                {
                    done = Game.Export(l, root, delegate(int i) { exporter.ReportProgress(0, i); }, out err);
                };
                exporter.ProgressChanged += delegate(object o, ProgressChangedEventArgs e) { Say("Exported " + e.UserState + " of " + l.Length + "\u2026", false); };
                exporter.RunWorkerCompleted += delegate { exporter = null; Say(err == null ? "Exported " + done + " files." : "Exported " + done + " of " + l.Length + ". Problem with " + err, err != null); Refresh2(); };
                exporter.RunWorkerAsync(); Refresh2();
            }
        }

        // ---- layout ----
        const float RailW = 188;
        RectangleF Body { get { float x = T.P(RailW); return new RectangleF(x, 0, ClientSize.Width - x, ClientSize.Height); } }
        RectangleF PrevBox { get { RectangleF b = Body; float w = T.P(230); return new RectangleF(b.Right - T.P(24) - w, T.P(84), w, w); } }
        float Below { get { return game != null && who != null ? T.P(134) : 0; } } // room for the player under the game files
        void Arrange()
        {
            if (ClientSize.Width < 100 || play == null) return;
            for (int i = 0; i < rail.Count; i++) rail[i].R = new RectangleF(T.P(14), T.P(116 + i * 44), T.P(RailW - 28), T.P(38));
            if (rail.Count > 3) rail[3].R = new RectangleF(T.P(14), ClientSize.Height - T.P(58), T.P(RailW - 28), T.P(38)); // bottom left
            RectangleF b = Body; float l = b.X + T.P(40), r = b.Right - T.P(40), bot = b.Bottom, up = bot - Below + (stats.Length == 0 ? T.P(98) : 0); // without the row of file counts everything moves down
            play.R = new RectangleF(l, up - T.P(268), T.P(game == null ? 270 : 210), T.P(60)); change.R = new RectangleF(r - T.P(130), up - T.P(170), T.P(130), T.P(36));
            rename.R = new RectangleF(r - T.P(130), bot - T.P(132), T.P(130), T.P(36)); nameBox.SetBounds((int)(l + T.P(10)), (int)(bot - T.P(110)), (int)T.P(210), nameBox.PreferredHeight);
            float sw = (r - l) / stats.Length; for (int i = 0; i < stats.Length; i++) stats[i].R = new RectangleF(l + i * sw, up - T.P(98), sw - T.P(8), T.P(54));
            updates.R = new RectangleF(b.X + T.P(24), T.P(84), T.P(270), bot - T.P(84 + 44)); notes.R = new RectangleF(b.X + T.P(334), T.P(84), r - b.X - T.P(334), bot - T.P(84 + 44));
            // graphics: display on the left, quality on the right
            float gap = T.P(48), cw = (r - l - gap) / 2, y = T.P(136), rx = l + cw + gap;
            res.R = new RectangleF(l, y, cw, T.P(68)); mode.R = new RectangleF(l, y + T.P(88), cw, T.P(40)); fps.R = new RectangleF(l, y + T.P(136), cw, T.P(40)); fov.R = new RectangleF(l, y + T.P(196), cw, T.P(56)); gamma.R = new RectangleF(l, y + T.P(272), cw, T.P(56)); if (shade != null) { shade.R = new RectangleF(l, y + T.P(344), cw, T.P(40)); green.R = new RectangleF(l, y + T.P(392), cw, T.P(40)); }
            int n = 0; foreach (W w in pages[1]) if (w is Seg && w != mode && w != fps && w != shade && w != green) w.R = new RectangleF(rx, y + T.P(48) * n++ - T.P(4), cw, T.P(40));
            max.R = new RectangleF(rx + cw - T.P(252), y + T.P(48) * n + T.P(4), T.P(252), T.P(36));
            save.R = new RectangleF(l, bot - T.P(76), T.P(160), T.P(40)); restore.R = new RectangleF(l + T.P(184), bot - T.P(76), T.P(310), T.P(40));
            // files
            float fl = b.X + T.P(24); RectangleF pv = PrevBox; float lx = fl + T.P(206), lw = pv.X - T.P(24) - lx;
            cats.R = new RectangleF(fl, T.P(84), T.P(190), Math.Min(T.P(34 * 16), bot - T.P(84 + 44))); files.R = new RectangleF(lx, T.P(84), lw, bot - T.P(84 + 52));
            search.SetBounds((int)(lx + T.P(12)), (int)(T.P(24) + (T.P(38) - search.PreferredHeight) / 2), (int)(lw - T.P(24)), search.PreferredHeight);
            exportAll.R = new RectangleF(pv.X, T.P(24), pv.Width, T.P(38)); float py = pv.Bottom + T.P(118);
            foreach (Btn x in new[] { listen, png, exportOne }) if (x.Show) { x.R = new RectangleF(pv.X, py, pv.Width, T.P(38)); py += T.P(46); }
        }
        protected override void OnResize(EventArgs e) { base.OnResize(e); Arrange(); }

        // ---- painting ----
        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics; g.SmoothingMode = SmoothingMode.AntiAlias; g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit; g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            RectangleF b = Body; float l = b.X + T.P(40), r = b.Right - T.P(40);
            if (Page == 0) Home(g, b, l, r); else if (Page == 1) GraphicsPage(g, l, r); else if (Page == 2) FilesPage(g); else T.Str(g, "Patch notes", T.Display(28), T.Text, new RectangleF(b.X + T.P(38), T.P(22), T.P(300), T.P(40)), 0);
            using (SolidBrush s = new SolidBrush(T.Rail)) g.FillRectangle(s, 0, 0, T.P(RailW), ClientSize.Height);
            T.Str(g, "Black Hawk", T.Display(25), T.Text, new RectangleF(T.P(28), T.P(28), T.P(156), T.P(30)), 0); T.Str(g, "Down", T.Display(25), T.Text, new RectangleF(T.P(28), T.P(56), T.P(156), T.P(30)), 0); if (Edition.Lite) T.Str(g, "Lite", T.Display(25), T.Sand, new RectangleF(T.P(34) + g.MeasureString("Down", T.Display(25), 999, StringFormat.GenericTypographic).Width, T.P(56), T.P(80), T.P(30)), 0);
            foreach (W w in rail) w.Draw(g);
            foreach (W w in pages[Page]) if (w.Show) w.Draw(g);
            if (msg.Length > 0 && Page != 0) { bool files2 = Page == 2; float x = files2 ? b.X + T.P(24) : l; T.Str(g, msg, T.Semi(14), msgBad ? T.Warn : T.Sand, new RectangleF(x, b.Bottom - T.P(34), b.Right - x - T.P(24), T.P(24)), 0); }
        }
        void Home(Graphics g, RectangleF b, float l, float r)
        {
            if (hero != null)
            {
                Size z = new Size((int)b.Width, (int)b.Height);
                if (heroScaled == null || heroScaled.Size != z)
                {
                    if (heroScaled != null) heroScaled.Dispose(); heroScaled = new Bitmap(z.Width, z.Height, System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
                    using (Graphics q = System.Drawing.Graphics.FromImage(heroScaled))
                    {
                        q.InterpolationMode = InterpolationMode.HighQualityBicubic; RectangleF s = new RectangleF(hero.Width * .03f, hero.Height * .04f, hero.Width * .94f, hero.Height * .92f); // trims the frame painted around the art
                        float k = Math.Max(z.Width / s.Width, z.Height / s.Height), w = z.Width / k, h = z.Height / k; RectangleF src = new RectangleF(s.X + (s.Width - w) / 2, s.Y, w, h);
                        using (System.Drawing.Imaging.ImageAttributes ia = new System.Drawing.Imaging.ImageAttributes())
                        {
                            // the loading screen art is dimmed for text; lift it back up
                            float m = 1.75f; ia.SetColorMatrix(new System.Drawing.Imaging.ColorMatrix(new[] { new[] { m, 0, 0, 0, 0 }, new[] { 0, m, 0, 0, 0 }, new[] { 0, 0, m, 0, 0 }, new[] { 0, 0, 0, 1f, 0 }, new[] { 0, 0, 0, 0, 1f } }));
                            q.DrawImage(hero, new Rectangle(0, 0, z.Width, z.Height), src.X, src.Y, src.Width, src.Height, GraphicsUnit.Pixel, ia);
                        }
                        RectangleF all = new RectangleF(0, 0, z.Width, z.Height);
                        using (LinearGradientBrush gr = new LinearGradientBrush(new RectangleF(0, -1, z.Width, z.Height + 2), T.Bg, T.Bg, 90f)) { ColorBlend cb = new ColorBlend(); cb.Positions = new[] { 0f, .3f, .66f, .8f, 1f }; cb.Colors = new[] { Color.FromArgb(0, T.Bg), Color.FromArgb(10, T.Bg), Color.FromArgb(215, T.Bg), Color.FromArgb(245, T.Bg), T.Bg }; gr.InterpolationColors = cb; q.FillRectangle(gr, all); }
                    }
                }
                g.DrawImage(heroScaled, new Rectangle((int)b.X, 0, heroScaled.Width, heroScaled.Height));
            }
            float bot = b.Bottom;
            if (game == null)
            {
                if (Edition.Lite) bot += T.P(98);
                T.Str(g, "Where is your game?", T.Display(44), T.Text, new RectangleF(l, bot - T.P(420), r - l, T.P(56)), 0);
                T.Para(g, "Choose the folder that holds dfbhd.exe. " + (Edition.Lite ? "Nothing changes in it until you save a setting or press Play." : "The launcher reads everything in it, including what is packed inside the archives, and doesn't change anything until you save a setting."), T.Body(15), T.Muted, l, bot - T.P(350), T.P(520));
            }
            else
            {
                float x = play.R.Right + T.P(28), w = r - x;
                T.Str(g, set.Width + " \u00d7 " + set.Height + new[] { ", fullscreen", ", borderless", ", windowed" }[set.Mode], T.Semi(16), T.Text, new RectangleF(x, play.R.Y + T.P(7), w, T.P(24)), 0);
                T.Str(g, "Field of view " + set.Fov + (set.Fps > 0 ? ", up to " + set.Fps + " frames per second" : ""), T.Body(14), T.Muted, new RectangleF(x, play.R.Y + T.P(31), w, T.P(22)), 0);
                T.Str(g, "Game folder", T.Body(13), T.Muted, new RectangleF(l, change.R.Y - T.P(4), T.P(300), T.P(20)), 0);
                T.Str(g, game.Dir, T.Semi(14), T.Text, new RectangleF(l, change.R.Y + T.P(16), change.R.X - l - T.P(24), T.P(22)), 0);
                using (Pen p = new Pen(T.Line, T.P(1))) { if (stats.Length > 0) g.DrawLine(p, l, bot - Below - T.P(116), r, bot - Below - T.P(116)); if (who != null) g.DrawLine(p, l, bot - T.P(150), r, bot - T.P(150)); }
                if (who != null)
                {
                    T.Str(g, "Player", T.Body(13), T.Muted, new RectangleF(l, bot - T.P(136), T.P(300), T.P(20)), 0);
                    if (naming) T.Fill(g, new RectangleF(l, nameBox.Top - T.P(6), T.P(230), nameBox.Height + T.P(12)), T.P(4), T.Raised); else T.Str(g, who.Name, T.Semi(16), T.Text, new RectangleF(l, bot - T.P(116), T.P(400), T.P(24)), 0);
                    string[] what = { "Missions completed", "Goals completed", "Vehicles destroyed", "Enemies killed", "Civilians lost", "Friendlies lost" }; int[] n = { who.Missions, who.Goals, who.Vehicles, who.Infantry, who.Civilians, who.Friendlies };
                    float sw = (r - l) / n.Length;
                    for (int i = 0; i < n.Length; i++)
                    {
                        T.Str(g, n[i].ToString("#,0", System.Globalization.CultureInfo.InvariantCulture), T.Display(26), T.Text, new RectangleF(l + i * sw, bot - T.P(78), sw - T.P(8), T.P(32)), 0);
                        T.Str(g, what[i], T.Body(13), T.Muted, new RectangleF(l + i * sw, bot - T.P(46), sw - T.P(4), T.P(20)), 0);
                    }
                }
            }
            string warn = game != null && !running ? StepNote : null;
            if (msg.Length > 0 || warn != null) T.Str(g, msg.Length > 0 ? msg : warn, T.Semi(14), msg.Length > 0 && !msgBad ? T.Sand : T.Warn, new RectangleF(l, play.R.Y - T.P(38), r - l, T.P(26)), 0);
        }
        void GraphicsPage(Graphics g, float l, float r)
        {
            T.Str(g, "Graphics", T.Display(34), T.Text, new RectangleF(l, T.P(28), T.P(400), T.P(44)), 0);
            if (game == null) { T.Str(g, "Choose your game folder on the Play page first.", T.Body(15), T.Muted, new RectangleF(l, T.P(90), r - l, T.P(24)), 0); return; }
            T.Str(g, "Display", T.Semi(16), T.Sand, new RectangleF(l, T.P(94), T.P(200), T.P(26)), 0); T.Str(g, "Quality", T.Semi(16), T.Sand, new RectangleF(l + (r - l + T.P(48)) / 2, T.P(94), T.P(200), T.P(26)), 0);
            string step = StepNote; string note = step != null && !running ? step + " Use the button below to try everything again." : !set.HasCfg ? "dfv.cfg is missing. Start the game once so it creates its settings." : running ? "Close the game to change settings. It overwrites them when it exits." : set.OldMod ? "The BHD_Asi mod is still in the scripts folder and changes the same things. Remove it to use this launcher's mod." : set.BackToFull ? "Lite is on. Your full version is still here: the button below, or its own launcher, switches it back on." : set.Shaders == 200 ? "Ultra draws the world twice as large and then shrinks it. It looks best and needs a fast video card." : set.Mode == 1 ? set.Width == Native0.Width && set.Height == Native0.Height ? "The game fills your screen, and your screen never has to switch modes." : "The game draws in " + set.Width + " \u00d7 " + set.Height + " and is fitted to your screen. Your screen's own size looks sharpest." : set.Fov > 100 ? "A field of view above 100 stretches the edges of the picture." : null;
            if (note != null) T.Para(g, note, T.Body(13), set.HasCfg && !running ? T.Muted : T.Warn, l, T.P(136 + (Edition.Lite ? 351 : 447)), (r - l - T.P(48)) / 2);
        }
        void FilesPage(Graphics g)
        {
            RectangleF b = Body; float fl = b.X + T.P(24);
            T.Str(g, "Game files", T.Display(28), T.Text, new RectangleF(fl + T.P(12), T.P(22), T.P(180), T.P(40)), 0);
            if (game == null) { T.Str(g, "Choose your game folder on the Play page first.", T.Body(15), T.Muted, new RectangleF(fl + T.P(12), T.P(90), T.P(500), T.P(24)), 0); return; }
            T.Fill(g, new RectangleF(files.R.X, T.P(24), files.R.Width, T.P(38)), T.P(4), T.Surface);
            RectangleF p = PrevBox; T.Fill(g, p, T.P(4), T.Surface); GameFile f = Cur;
            if (preview != null)
            {
                float k = Math.Min(p.Width / preview.Width, p.Height / preview.Height); if (k > 1) k = Math.Max(1, (float)Math.Floor(k)); float w = preview.Width * k, h = preview.Height * k; RectangleF d = new RectangleF(p.X + (p.Width - w) / 2, p.Y + (p.Height - h) / 2, w, h);
                using (HatchBrush hb = new HatchBrush(HatchStyle.LargeCheckerBoard, Color.FromArgb(70, 62, 52), Color.FromArgb(52, 45, 37))) g.FillRectangle(hb, d);
                g.InterpolationMode = k >= 1 ? InterpolationMode.NearestNeighbor : InterpolationMode.HighQualityBicubic; g.DrawImage(preview, d); g.InterpolationMode = InterpolationMode.Default;
            }
            else
            {
                RectangleF t = RectangleF.Inflate(p, -T.P(16), 0);
                if (f == null) T.Str(g, "Select a file", T.Body(14), T.Muted, t, .5f); else if (f.Ext == "wav" && previewErr.Length == 0) Wave(g, p); else T.Str(g, "." + f.Ext, T.Display(34), T.Muted, t, .5f);
            }
            if (f != null)
            {
                T.Str(g, f.Name, T.Semi(15), T.Text, new RectangleF(p.X, p.Bottom + T.P(12), p.Width, T.P(24)), 0);
                T.Str(g, f.What, T.Body(13), T.Text, new RectangleF(p.X, p.Bottom + T.P(37), p.Width, T.P(20)), 0);
                T.Str(g, SizeStr(f.Size) + (f.Packed ? " in " : ", ") + f.Container, T.Body(13), T.Muted, new RectangleF(p.X, p.Bottom + T.P(58), p.Width, T.P(20)), 0);
                T.Str(g, previewErr.Length > 0 ? previewErr : previewInfo, T.Body(13), previewErr.Length > 0 ? T.Warn : T.Muted, new RectangleF(p.X, p.Bottom + T.P(79), p.Width, T.P(20)), 0);
            }
        }
        GameFile waveOf; float[] wave;
        void Wave(Graphics g, RectangleF p)
        {
            if (waveOf != Cur)
            {
                waveOf = Cur; wave = new float[46];
                try { double s; byte[] b = Media.ToPcm(waveOf.Read(), out s); bool w16 = b[34] == 16; int n = (b.Length - 44) / (w16 ? 2 : 1); for (int i = 0; i < n; i++) { float v = w16 ? Math.Abs(BitConverter.ToInt16(b, 44 + i * 2) / 32768f) : Math.Abs(b[44 + i] - 128) / 128f; int k = (int)((long)i * wave.Length / n); if (v > wave[k]) wave[k] = v; } } catch { }
            }
            float dx = (p.Width - T.P(32)) / wave.Length; using (SolidBrush b = new SolidBrush(T.Sand)) for (int i = 0; i < wave.Length; i++) { float h = Math.Max(T.P(2), wave[i] * (p.Height - T.P(60))); g.FillRectangle(b, p.X + T.P(16) + i * dx, p.Y + (p.Height - h) / 2, Math.Max(1, dx - T.P(2)), h); }
        }

        // ---- input ----
        public void Go(int p) { if (p != Page && exporter == null) msg = ""; Page = p; if (p != 2) StopSound(); SetFocus(null); Refresh2(); ActiveControl = null; }
        List<W> Live { get { List<W> l = new List<W>(rail); foreach (W w in pages[Page]) if (w.Show) l.Add(w); return l; } }
        W Hit(PointF p) { List<W> l = Live; for (int i = l.Count - 1; i >= 0; i--) if (l[i].R.Contains(p)) return l[i]; return null; }
        void SetFocus(W w) { if (focus != null) focus.Focus = false; focus = w; if (w != null) w.Focus = true; }
        protected override void OnMouseDown(MouseEventArgs e) { base.OnMouseDown(e); KeyNav = false; if (search.Focused) ActiveControl = null; if (e.Button != MouseButtons.Left) return; capture = Hit(e.Location); SetFocus(capture); if (capture != null) capture.Down(e.Location); Invalidate(); }
        protected override void OnMouseUp(MouseEventArgs e) { base.OnMouseUp(e); W c = capture; capture = null; if (c != null) c.Up(e.Location); Invalidate(); }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e); if (capture != null) capture.Drag(e.Location);
            W h = Hit(e.Location); foreach (W w in Live) w.Hover = w == h; if (h != null) h.Move(e.Location);
            Cursor = h != null && h.On && !(h is ListBoxW) && !(h is NotesW) ? Cursors.Hand : Cursors.Default; Invalidate();
        }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); foreach (W w in Live) w.Hover = false; Invalidate(); }
        protected override void OnMouseWheel(MouseEventArgs e) { base.OnMouseWheel(e); W h = Hit(PointToClient(MousePosition)); if (h != null) { h.Wheel(e.Delta); Invalidate(); } }
        protected override bool ProcessCmdKey(ref Message m, Keys k)
        {
            if (k == (Keys.Control | Keys.F) && game != null && !Edition.Lite) { Go(2); search.Focus(); return true; }
            if (nameBox.Focused) { if (k == Keys.Enter) { SaveName(); return true; } if (k == Keys.Escape) { Naming(false); return true; } return base.ProcessCmdKey(ref m, k); }
            if (search.Focused) { if (k == Keys.Escape) { search.Text = ""; return true; } if (k == Keys.Down || k == Keys.Tab) { ActiveControl = null; KeyNav = true; SetFocus(files); files.Key(Keys.Down); Invalidate(); return true; } return base.ProcessCmdKey(ref m, k); }
            if (k == Keys.Tab || k == (Keys.Tab | Keys.Shift))
            {
                KeyNav = true; List<W> l = Live.FindAll(delegate(W w) { return w.CanFocus && w.On; }); if (l.Count == 0) return true;
                int i = l.IndexOf(focus) + (k == Keys.Tab ? 1 : -1); if (i < 0) i = l.Count - 1; SetFocus(l[i % l.Count]); Invalidate(); return true;
            }
            if (focus != null) { KeyNav = true; if (focus.Key(k)) { Invalidate(); return true; } }
            return base.ProcessCmdKey(ref m, k);
        }
        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (dirty && touched && !e.Cancel && e.CloseReason == CloseReason.UserClosing)
            {
                DialogResult r = MessageBox.Show(this, "Save your graphics changes before closing?", Edition.Title, MessageBoxButtons.YesNoCancel);
                if (r == DialogResult.Cancel || (r == DialogResult.Yes && !SaveSet())) e.Cancel = true;
            }
            if (!e.Cancel) StopSound(); base.OnFormClosing(e);
        }
    }

    static class Program
    {
        static bool shown;
        static void Report(Exception e)
        {
            if (shown) return; shown = true; // a drawing error would otherwise repeat on every repaint
            string f = Path.Combine(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), Edition.Folder), "error.txt");
            try { Directory.CreateDirectory(Path.GetDirectoryName(f)); File.WriteAllText(f, DateTime.Now + "\r\n" + e); } catch { }
            MessageBox.Show("The launcher ran into a problem: " + e.Message + "\n\nThe details are in " + f + "\nYour game files are not affected.", Edition.Title);
        }

        [STAThread]
        static void Main(string[] a)
        {
            try { Native.SetProcessDPIAware(); } catch { }
            using (Bitmap b = new Bitmap(1, 1)) using (Graphics g = Graphics.FromImage(b)) T.S = Math.Max(1f, g.DpiX / 96f);
            string forced = Environment.GetEnvironmentVariable("BHD_SCALE"); float fs; if (forced != null && float.TryParse(forced, out fs)) T.S = fs;
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException += delegate(object o, System.Threading.ThreadExceptionEventArgs e) { Report(e.Exception); };
            Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new Main(a.Length > 0 && Game.IsGameDir(a[0]) ? a[0] : null));
        }
    }
}
