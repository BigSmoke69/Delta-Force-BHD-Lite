// Black Hawk Down launcher - game data and settings. C# 5 so the compiler built into Windows can build it.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace Bhd
{
    // The same source makes two launchers. Lite (compiled with -define:LITE) has the sharp menus and the settings, but no new graphics, pictures, plants or weapons.
    public static class Edition
    {
#if LITE
        public static readonly bool Lite = true; public const string Title = "Delta Force BHD Lite", Folder = "BHD Lite";
#else
        public static readonly bool Lite = false; public const string Title = "Black Hawk Down Launcher", Folder = "BHD Launcher";
#endif
    }

    public enum Cat { Textures, Models, Animations, Sounds, Music, Videos, Missions, Terrain, Effects, Rules, Text, Saves, Programs, Documents, Archives, Other }

    public class GameFile
    {
        public string Name, Container, Path; // Path is the file on disk (the archive itself for packed files)
        public long Offset, Size;
        public bool Packed;
        public Cat Cat;
        public string Ext;

        public string What
        {
            get
            {
                switch (Ext)
                {
                    case "dds": case "tga": return "Texture"; case "mdt": return "Normal map, for surface detail"; case "pcx": return Container == "med.pff" ? "Mission editor thumbnail" : Cat == Cat.Saves ? "Saved game thumbnail" : "Picture";
                    case "3di": return "3D model"; case "bad": return "Animation"; case "adm": return "Animation settings"; case "wav": return "Sound"; case "lwf": return "Sound list"; case "dbf": return "Dialogue list";
                    case "sbf": return "Music"; case "bik": return "Video"; case "bms": case "mis": return "Mission"; case "wac": return "Mission script"; case "ain": return "AI navigation";
                    case "trn": return "Terrain settings"; case "cpt": return "Terrain mesh"; case "til": return "Terrain tiles"; case "env": return "Sky, light and fog"; case "ptl": case "ptu": case "ptg": return "Particle effect";
                    case "def": return "Game rules, such as weapon stats"; case "aip": return "AI settings"; case "bin": return "Text"; case "mnu": return "Menu layout"; case "fnt": return "Font"; case "bmx": return "Saved game";
                    case "pff": return "Archive with game files"; case "exe": return "Program"; case "dll": return Name.Equals("d3d8.dll", StringComparison.OrdinalIgnoreCase) ? "Our mod" : "Program part"; default: return "";
                }
            }
        }

        public byte[] Read()
        {
            using (FileStream f = new FileStream(Path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
            {
                f.Position = Offset;
                byte[] b = new byte[Size];
                int n = 0;
                while (n < b.Length) { int k = f.Read(b, n, b.Length - n); if (k <= 0) throw new EndOfStreamException(); n += k; }
                return b;
            }
        }
    }

    public class Game
    {
        public const string Exe = "dfbhd.exe";
        public string Dir;
        public List<GameFile> Files = new List<GameFile>();
        public List<string> Problems = new List<string>();
        public int[] Counts = new int[Enum.GetValues(typeof(Cat)).Length];

        public static readonly string[] CatNames = { "Textures", "Models", "Animations", "Sounds", "Music", "Videos", "Missions", "Terrain", "Effects", "Game rules", "Text and menus", "Settings and saves", "Programs", "Documents", "Archives", "Other" };

        public static bool IsGameDir(string d)
        {
            try { return !string.IsNullOrEmpty(d) && File.Exists(System.IO.Path.Combine(d, Exe)); } catch { return false; }
        }

        static Cat CatOf(string ext)
        {
            switch (ext)
            {
                case "dds": case "tga": case "pcx": case "mdt": case "png": case "bmp": case "jpg": return Cat.Textures;
                case "3di": return Cat.Models;
                case "bad": case "adm": return Cat.Animations;
                case "wav": case "lwf": case "dbf": return Cat.Sounds;
                case "sbf": return Cat.Music;
                case "bik": return Cat.Videos;
                case "bms": case "mis": case "wac": case "ain": case "end": return Cat.Missions;
                case "trn": case "cpt": case "til": case "env": case "grm": return Cat.Terrain;
                case "ptl": case "ptg": case "ptu": return Cat.Effects;
                case "def": case "aip": case "ldo": case "csv": return Cat.Rules;
                case "mnu": case "fnt": case "bin": case "key": case "kda": return Cat.Text;
                case "cfg": case "ini": case "sav": case "bmx": return Cat.Saves;
                case "exe": case "dll": case "asi": case "pdb": return Cat.Programs;
                case "pdf": case "txt": case "htm": case "html": return Cat.Documents;
                case "pff": return Cat.Archives;
                default: return Cat.Other;
            }
        }

        static string ExtOf(string name)
        {
            int i = name.LastIndexOf('.');
            return i < 0 ? "" : name.Substring(i + 1).ToLowerInvariant();
        }

        public static Game Scan(string dir, string launcherDir)
        {
            Game g = new Game();
            g.Dir = dir;
            g.Walk(dir, "", launcherDir);
            foreach (GameFile f in g.Files.ToArray())
                if (f.Ext == "pff") g.ReadPff(f);
            foreach (GameFile f in g.Files) g.Counts[(int)f.Cat]++;
            g.Files.Sort(delegate(GameFile a, GameFile b)
            {
                int c = string.Compare(a.Name, b.Name, StringComparison.OrdinalIgnoreCase);
                return c != 0 ? c : string.Compare(a.Container, b.Container, StringComparison.OrdinalIgnoreCase);
            });
            return g;
        }

        void Walk(string dir, string rel, string launcherDir)
        {
            string[] files, dirs;
            try { files = Directory.GetFiles(dir); dirs = Directory.GetDirectories(dir); }
            catch (Exception e) { Problems.Add(rel + ": " + e.Message); return; }
            HashSet<string> names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string p in files) names.Add(System.IO.Path.GetFileName(p));
            foreach (string p in files)
            {
                GameFile f = new GameFile();
                f.Name = System.IO.Path.GetFileName(p);
                f.Container = rel.Length == 0 ? "Game folder" : rel;
                f.Path = p;
                try { f.Size = new FileInfo(p).Length; } catch { }
                f.Ext = ExtOf(f.Name);
                f.Cat = CatOf(f.Ext);
                // savegames are stored as name.bmx with a name.pcx thumbnail
                if (f.Ext == "pcx" && names.Contains(System.IO.Path.GetFileNameWithoutExtension(f.Name) + ".bmx")) f.Cat = Cat.Saves;
                Files.Add(f);
            }
            foreach (string d in dirs)
            {
                string n = System.IO.Path.GetFileName(d);
                if (n.Equals("DFBHD DECOMPILE", StringComparison.OrdinalIgnoreCase)) continue;
                if (launcherDir != null && System.IO.Path.GetFullPath(d).TrimEnd('\\', '/').Equals(launcherDir, StringComparison.OrdinalIgnoreCase)) continue;
                try { if ((File.GetAttributes(d) & FileAttributes.ReparsePoint) != 0) continue; } catch { continue; }
                Walk(d, rel.Length == 0 ? n : rel + "\\" + n, launcherDir);
            }
        }

        // PFF3/PFF4: 20 byte header (size, magic, count, record size, table offset), then 36 byte records.
        void ReadPff(GameFile a)
        {
            try
            {
                using (FileStream f = new FileStream(a.Path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                using (BinaryReader r = new BinaryReader(f))
                {
                    r.ReadUInt32();
                    uint magic = r.ReadUInt32();
                    uint count = r.ReadUInt32(), rec = r.ReadUInt32(), table = r.ReadUInt32();
                    bool ok = magic == 0x33464650 || magic == 0x34460001;
                    if (!ok || rec < 32 || rec > 256 || count > 200000 || (long)table + (long)count * rec > f.Length) throw new InvalidDataException("not a readable archive");
                    f.Position = table;
                    byte[] t = r.ReadBytes((int)(count * rec));
                    for (int i = 0; i < count; i++)
                    {
                        int o = (int)(i * rec);
                        GameFile x = new GameFile();
                        x.Offset = BitConverter.ToUInt32(t, o + 4);
                        x.Size = BitConverter.ToUInt32(t, o + 8);
                        int n = 0;
                        while (n < 16 && t[o + 16 + n] != 0) n++;
                        x.Name = Encoding.GetEncoding(28591).GetString(t, o + 16, n);
                        if (n == 0 || x.Offset + x.Size > f.Length) continue;
                        x.Path = a.Path;
                        x.Container = a.Name;
                        x.Packed = true;
                        x.Ext = ExtOf(x.Name);
                        x.Cat = CatOf(x.Ext);
                        Files.Add(x);
                    }
                }
            }
            catch (Exception e) { Problems.Add(a.Name + ": " + e.Message); }
        }

        public static Game Archive(string path) { Game g = new Game(); GameFile f = new GameFile(); f.Name = System.IO.Path.GetFileName(path); f.Path = path; f.Ext = "pff"; if (File.Exists(path)) g.ReadPff(f); return g; }

        public GameFile Find(string name)
        {
            foreach (GameFile f in Files) if (f.Packed && f.Name.Equals(name, StringComparison.OrdinalIgnoreCase)) return f;
            return null;
        }

        // Copies files out, one subfolder per archive. Never writes to the game folder's own files.
        public static int Export(GameFile[] l, string root, Action<int> progress, out string err)
        {
            int done = 0; err = null;
            for (int i = 0; i < l.Length; i++)
            {
                try
                {
                    string sub = System.IO.Path.Combine(root, SafeName(l[i].Container));
                    Directory.CreateDirectory(sub);
                    string to = System.IO.Path.Combine(sub, SafeName(l[i].Name));
                    if (System.IO.Path.GetFullPath(to).Equals(System.IO.Path.GetFullPath(l[i].Path), StringComparison.OrdinalIgnoreCase)) throw new IOException("that is the original file");
                    File.WriteAllBytes(to, l[i].Read());
                    done++;
                }
                catch (Exception e) { err = l[i].Name + ": " + e.Message; if (e is IOException && done == 0) return 0; }
                if (progress != null && i % 25 == 0) progress(i);
            }
            return done;
        }

        public static string SafeName(string n)
        {
            StringBuilder s = new StringBuilder();
            foreach (char c in n) s.Append(c < 32 || "\\/:*?\"<>|".IndexOf(c) >= 0 ? '_' : c);
            string r = s.ToString().TrimEnd('.', ' ');
            return r.Length == 0 ? "_" : r;
        }
    }

    public static class Media
    {
        public static bool IsImage(GameFile f) { return f.Ext == "dds" || f.Ext == "tga" || f.Ext == "pcx" || f.Ext == "mdt" || f.Ext == "png"; }

        public static Bitmap Load(GameFile f)
        {
            byte[] b = f.Read();
            if (f.Ext == "png") using (MemoryStream m = new MemoryStream(b)) using (Image i = Image.FromStream(m)) return new Bitmap(i);
            if (f.Ext == "dds") return Dds(b);
            if (f.Ext == "pcx") return Pcx(b);
            return Tga(b);
        }

        static Bitmap Make(int w, int h, byte[] bgra)
        {
            Bitmap bmp = new Bitmap(w, h, PixelFormat.Format32bppArgb);
            BitmapData d = bmp.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            for (int y = 0; y < h; y++) Marshal.Copy(bgra, y * w * 4, new IntPtr(d.Scan0.ToInt64() + (long)y * d.Stride), w * 4);
            bmp.UnlockBits(d);
            return bmp;
        }

        static void CheckSize(int w, int h) { if (w < 1 || h < 1 || w > 8192 || h > 8192) throw new InvalidDataException("unexpected picture size"); }

        static Bitmap Pcx(byte[] b)
        {
            int w = BitConverter.ToUInt16(b, 8) - BitConverter.ToUInt16(b, 4) + 1, h = BitConverter.ToUInt16(b, 10) - BitConverter.ToUInt16(b, 6) + 1;
            int planes = b[65], bpl = BitConverter.ToUInt16(b, 66);
            CheckSize(w, h);
            if (b[3] != 8 || (planes != 1 && planes != 3)) throw new InvalidDataException("unsupported PCX");
            byte[] line = new byte[planes * bpl], o = new byte[w * h * 4];
            int p = 128, run = 0; byte v = 0; int pal = b.Length - 768;
            for (int y = 0; y < h; y++)
            {
                for (int i = 0; i < line.Length; i++)
                {
                    if (run == 0)
                    {
                        if (p >= b.Length) { v = 0; run = 1; }
                        else { v = b[p++]; run = 1; if ((v & 0xC0) == 0xC0 && p < b.Length) { run = v & 0x3F; v = b[p++]; if (run == 0) { i--; continue; } } }
                    }
                    line[i] = v; run--;
                }
                for (int x = 0; x < w; x++)
                {
                    int q = (y * w + x) * 4;
                    if (planes == 3) { o[q + 2] = line[x]; o[q + 1] = line[bpl + x]; o[q] = line[2 * bpl + x]; }
                    else { int c = pal + line[x] * 3; o[q + 2] = b[c]; o[q + 1] = b[c + 1]; o[q] = b[c + 2]; }
                    o[q + 3] = 255;
                }
            }
            return Make(w, h, o);
        }

        static Bitmap Tga(byte[] b)
        {
            int type = b[2], w = BitConverter.ToUInt16(b, 12), h = BitConverter.ToUInt16(b, 14), bpp = b[16], n = bpp / 8;
            CheckSize(w, h);
            int mapLen = BitConverter.ToUInt16(b, 5), mapBytes = b[7] / 8, map = 18 + b[0], p = map + (b[1] == 1 ? mapLen * mapBytes : 0);
            bool rle = type >= 9; int t = type & 7;
            if (!((t == 2 && (n == 3 || n == 4)) || (t == 1 && n == 1 && mapBytes >= 3) || (t == 3 && n == 1))) throw new InvalidDataException("unsupported TGA");
            byte[] o = new byte[w * h * 4], px = new byte[4];
            bool top = (b[17] & 0x20) != 0; int left = 0; bool rep = false;
            for (int i = 0; i < w * h; i++)
            {
                bool read = true;
                if (rle)
                {
                    if (left == 0) { int c = b[p++]; rep = (c & 0x80) != 0; left = (c & 0x7F) + 1; } else if (rep) read = false;
                    left--;
                }
                if (read)
                {
                    if (p + n > b.Length) break;
                    if (t == 1) { int c = map + b[p] * mapBytes; px[0] = b[c]; px[1] = b[c + 1]; px[2] = b[c + 2]; px[3] = 255; }
                    else if (t == 3) { px[0] = px[1] = px[2] = b[p]; px[3] = 255; }
                    else { px[0] = b[p]; px[1] = b[p + 1]; px[2] = b[p + 2]; px[3] = n == 4 ? b[p + 3] : (byte)255; }
                    p += n;
                }
                int y = i / w; if (!top) y = h - 1 - y;
                Buffer.BlockCopy(px, 0, o, (y * w + i % w) * 4, 4);
            }
            return Make(w, h, o);
        }

        static Bitmap Dds(byte[] b)
        {
            int h = BitConverter.ToInt32(b, 12), w = BitConverter.ToInt32(b, 16);
            CheckSize(w, h);
            string cc = Encoding.ASCII.GetString(b, 84, 4);
            if (cc != "DXT1" && cc != "DXT3" && cc != "DXT5") throw new InvalidDataException("unsupported DDS " + cc);
            byte[] o = new byte[w * h * 4]; int p = 128; int[] c = new int[12], a = new int[8];
            for (int by = 0; by < h; by += 4)
                for (int bx = 0; bx < w; bx += 4)
                {
                    ulong abits = 0;
                    if (cc != "DXT1")
                    {
                        if (cc == "DXT5")
                        {
                            a[0] = b[p]; a[1] = b[p + 1];
                            for (int i = 0; i < 6; i++) abits |= (ulong)b[p + 2 + i] << (8 * i);
                            if (a[0] > a[1]) for (int i = 1; i < 7; i++) a[i + 1] = ((7 - i) * a[0] + i * a[1]) / 7;
                            else { for (int i = 1; i < 5; i++) a[i + 1] = ((5 - i) * a[0] + i * a[1]) / 5; a[6] = 0; a[7] = 255; }
                        }
                        else abits = BitConverter.ToUInt64(b, p);
                        p += 8;
                    }
                    int c0 = BitConverter.ToUInt16(b, p), c1 = BitConverter.ToUInt16(b, p + 2); uint bits = BitConverter.ToUInt32(b, p + 4); p += 8;
                    for (int k = 0; k < 2; k++) { int v = k == 0 ? c0 : c1; c[k * 3] = (v & 31) * 255 / 31; c[k * 3 + 1] = (v >> 5 & 63) * 255 / 63; c[k * 3 + 2] = (v >> 11) * 255 / 31; }
                    bool four = c0 > c1 || cc != "DXT1";
                    for (int k = 0; k < 3; k++)
                    {
                        c[6 + k] = four ? (2 * c[k] + c[3 + k]) / 3 : (c[k] + c[3 + k]) / 2;
                        c[9 + k] = four ? (c[k] + 2 * c[3 + k]) / 3 : 0;
                    }
                    for (int i = 0; i < 16; i++)
                    {
                        int x = bx + i % 4, y = by + i / 4, s = (int)(bits >> (2 * i) & 3);
                        if (x >= w || y >= h) continue;
                        int q = (y * w + x) * 4;
                        o[q] = (byte)c[s * 3]; o[q + 1] = (byte)c[s * 3 + 1]; o[q + 2] = (byte)c[s * 3 + 2];
                        o[q + 3] = cc == "DXT5" ? (byte)a[(int)(abits >> (3 * i) & 7)] : cc == "DXT3" ? (byte)((abits >> (4 * i) & 15) * 17) : (byte)(!four && s == 3 ? 0 : 255);
                    }
                }
            return Make(w, h, o);
        }

        static readonly int[] Step = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
        static readonly int[] Idx = { -1, -1, -1, -1, 2, 4, 6, 8 };

        // Most of the game's speech is mono IMA ADPCM, which .NET's player refuses, so it is unpacked to plain PCM.
        public static byte[] ToPcm(byte[] b, out double seconds)
        {
            int p = 12, tag = 0, ch = 0, rate = 0, align = 0, bits = 0, dp = -1, dl = 0;
            while (p + 8 <= b.Length)
            {
                string id = Encoding.ASCII.GetString(b, p, 4); int n = BitConverter.ToInt32(b, p + 4);
                if (n < 0) break;
                if (id == "fmt ") { tag = BitConverter.ToUInt16(b, p + 8); ch = BitConverter.ToUInt16(b, p + 10); rate = BitConverter.ToInt32(b, p + 12); align = BitConverter.ToUInt16(b, p + 20); bits = BitConverter.ToUInt16(b, p + 22); }
                if (id == "data") { dp = p + 8; dl = Math.Min(n, b.Length - dp); break; }
                p += 8 + n + (n & 1);
            }
            if (dp < 0 || rate <= 0) throw new InvalidDataException("no sound data");
            if (tag == 1) { seconds = dl / (double)(rate * Math.Max(1, align)); return Wav(b, dp, dl, ch, rate, bits); }
            if (tag != 17 || ch != 1 || align < 5) throw new InvalidDataException("unsupported sound format");
            MemoryStream o = new MemoryStream();
            for (int s = dp; s + 4 <= dp + dl; s += align)
            {
                int pred = BitConverter.ToInt16(b, s), ix = Math.Min(88, (int)b[s + 2]);
                o.WriteByte((byte)pred); o.WriteByte((byte)(pred >> 8));
                int end = Math.Min(s + align, dp + dl);
                for (int q = s + 4; q < end; q++)
                    for (int k = 0; k < 2; k++)
                    {
                        int c = k == 0 ? b[q] & 15 : b[q] >> 4, st = Step[ix], d = st >> 3;
                        if ((c & 1) != 0) d += st >> 2; if ((c & 2) != 0) d += st >> 1; if ((c & 4) != 0) d += st;
                        pred = Math.Max(-32768, Math.Min(32767, (c & 8) != 0 ? pred - d : pred + d));
                        ix = Math.Max(0, Math.Min(88, ix + Idx[c & 7]));
                        o.WriteByte((byte)pred); o.WriteByte((byte)(pred >> 8));
                    }
            }
            byte[] r = o.ToArray();
            seconds = r.Length / 2.0 / rate;
            return Wav(r, 0, r.Length, 1, rate, 16);
        }

        static byte[] Wav(byte[] d, int off, int len, int ch, int rate, int bits)
        {
            MemoryStream m = new MemoryStream(); BinaryWriter w = new BinaryWriter(m);
            w.Write(Encoding.ASCII.GetBytes("RIFF")); w.Write(36 + len); w.Write(Encoding.ASCII.GetBytes("WAVEfmt ")); w.Write(16); w.Write((short)1); w.Write((short)ch);
            w.Write(rate); w.Write(rate * ch * bits / 8); w.Write((short)(ch * bits / 8)); w.Write((short)bits); w.Write(Encoding.ASCII.GetBytes("data")); w.Write(len); w.Write(d, off, len);
            return m.ToArray();
        }
    }

    // Edits values in "key = value" files and leaves every other byte alone.
    // The game's player file: 16 bytes, five players of 25,948 bytes, 8 bytes. In a player: the name at 4 (16 bytes with the
    // closing zero) and 128 missions of 64 bytes at 0xD4. The totals are counted the way the game's own screen does it (0x4e3ad0).
    public class Player
    {
        const int Head = 16, Size = 25948, Slots = 5, Tail = 8, Longest = 15;
        static readonly Encoding E = Encoding.GetEncoding(28591);
        public readonly string File_; readonly int at;
        public string Name; public int Missions, Goals, Vehicles, Infantry, Civilians, Friendlies;
        static byte[] Read(string p) { try { byte[] b = File.ReadAllBytes(p); return b.Length == Head + Slots * Size + Tail && E.GetString(b, 0, 4) == "FPBC" ? b : null; } catch { return null; } }
        Player(string p, int slot, byte[] b)
        {
            File_ = p; at = Head + slot * Size; int n = 0; while (n < 16 && b[at + 4 + n] != 0) n++; Name = E.GetString(b, at + 4, n);
            for (int i = 0; i < 128; i++)
            {
                int m = at + 0xD4 + i * 64; if (b[m] == 0) continue;
                if (b[m + 1] > 0 && b[m + 2] > b[m + 3]) Missions++;
                Goals += b[m + 0x14]; Vehicles += BitConverter.ToInt16(b, m + 8); Infantry += BitConverter.ToInt16(b, m + 0xC); Civilians += BitConverter.ToInt16(b, m + 0x16); Friendlies += BitConverter.ToInt16(b, m + 0x18);
            }
        }
        public static Player Load(string dir)
        {
            string p = System.IO.Path.Combine(dir, "dfvplr.sav"); byte[] b = Read(p); if (b == null) return null;
            int slot = new KeyFile(System.IO.Path.Combine(dir, "dfv.cfg")).Int("player_index", 0);
            return new Player(p, slot < 0 || slot >= Slots ? 0 : slot, b);
        }
        // Letters the game's own fonts have. < and > are left out: the game uses them for colors in text.
        public static bool Letter(char c) { return c >= ' ' && c < 127 && "<>\\/\"%".IndexOf(c) < 0; }
        public static string Clean(string s) { StringBuilder t = new StringBuilder(); foreach (char c in s) if (Letter(c)) t.Append(c); string r = t.ToString().Trim(); return r.Length > Longest ? r.Substring(0, Longest).Trim() : r; }
        public void Rename(string name)
        {
            name = Clean(name); if (name.Length == 0 || name == "(Empty)") throw new IOException("type a name first.");
            byte[] b = Read(File_); if (b == null) throw new IOException("the player file has changed.");
            if (!File.Exists(File_ + ".before-launcher")) File.Copy(File_, File_ + ".before-launcher");
            byte[] n = E.GetBytes(name); Array.Clear(b, at + 4, 16); Array.Copy(n, 0, b, at + 4, n.Length);
            string tmp = File_ + ".tmp"; File.WriteAllBytes(tmp, b); File.Copy(tmp, File_, true); File.Delete(tmp); Name = name;
        }
    }

    public class KeyFile
    {
        static readonly Encoding E = Encoding.GetEncoding(28591);
        public readonly string Path; string text;
        public KeyFile(string path) { Path = path; text = File.Exists(path) ? E.GetString(File.ReadAllBytes(path)) : null; }
        public bool Exists { get { return text != null; } }
        static Regex Rx(string key) { return new Regex(@"^([ \t]*" + Regex.Escape(key) + @"[ \t]*=[ \t]*)([^\s/]*)", RegexOptions.Multiline | RegexOptions.IgnoreCase); }
        public string Get(string key) { if (text == null) return null; Match m = Rx(key).Match(text); return m.Success ? m.Groups[2].Value : null; }
        public int Int(string key, int def) { int v; return int.TryParse(Get(key), out v) ? v : def; }
        public bool Set(string key, string val)
        {
            Regex r = Rx(key);
            if (text == null || !r.IsMatch(text)) return false;
            text = r.Replace(text, delegate(Match m) { return m.Groups[1].Value + val; }, 1);
            return true;
        }
        public string Backup { get { return Path + ".before-launcher"; } }
        public void Save()
        {
            if (!File.Exists(Backup)) File.Copy(Path, Backup);
            byte[] b = E.GetBytes(text);
            string tmp = Path + ".tmp";
            File.WriteAllBytes(tmp, b);
            File.Copy(tmp, Path, true);
            File.Delete(tmp);
        }
    }

    // Our own mod: a d3d8.dll that sits next to the game and reads bhdmod.ini. It is stored inside the launcher.
    public static class Mod
    {
        public static string DllPath(string dir) { return System.IO.Path.Combine(dir, "d3d8.dll"); }
        public static string IniPath(string dir) { return System.IO.Path.Combine(dir, "bhdmod.ini"); }
        static string RunPath(string dir) { return System.IO.Path.Combine(dir, "bhdmod.run"); }
        // After a failed start the mod leaves parts out: 1 display and frames, 2 also field of view, 3 also resolution.
        public static int Step(string dir)
        {
            try { string[] t = File.ReadAllText(RunPath(dir)).Trim().Split(' '); int n; if (!int.TryParse(t[0], out n)) return 0; return Math.Min(3, t.Length > 1 ? n : n + 1); } catch { return 0; }
        }
        static byte[] Packed()
        {
            using (Stream s = System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("bhdmod.dll"))
            { if (s == null) return null; byte[] b = new byte[s.Length]; int n = 0; while (n < b.Length) n += s.Read(b, n, b.Length - n); return b; }
        }
        static bool IsOurs(byte[] b) { return E.GetString(b).IndexOf("BHDMOD-DLL", StringComparison.Ordinal) >= 0; }
        static readonly Encoding E = Encoding.GetEncoding(28591);
        // Another mod in the game folder, loaded by a dinput8.dll of its own. BHD_Asi for example sets the resolution as well, so the two work against each other.
        static string[] AsiDirs(string dir) { return new[] { dir, System.IO.Path.Combine(dir, "scripts"), System.IO.Path.Combine(dir, "plugins") }; }
        public static string Other(string dir)
        {
            try
            {
                if (!File.Exists(System.IO.Path.Combine(dir, "dinput8.dll"))) return null;
                foreach (string d in AsiDirs(dir)) if (Directory.Exists(d)) foreach (string f in Directory.GetFiles(d, "*.asi")) return System.IO.Path.GetFileNameWithoutExtension(f);
            }
            catch { }
            return null;
        }
        public static void OtherOff(string dir) // nothing is deleted: the files go to a folder of their own
        {
            string to = System.IO.Path.Combine(dir, "Other mods (off)");
            foreach (string d in AsiDirs(dir)) if (Directory.Exists(d))
            {
                string sub = d == dir ? to : System.IO.Path.Combine(to, System.IO.Path.GetFileName(d));
                foreach (string f in Directory.GetFiles(d, "*.asi")) foreach (string x in new[] { ".asi", ".ini", ".pdb" }) if (File.Exists(System.IO.Path.ChangeExtension(f, x))) Away(System.IO.Path.ChangeExtension(f, x), sub);
                if (d != dir && Directory.GetFileSystemEntries(d).Length == 0) Directory.Delete(d);
            }
            Away(System.IO.Path.Combine(dir, "dinput8.dll"), to);
        }
        static void Away(string f, string to)
        {
            Directory.CreateDirectory(to); string t = System.IO.Path.Combine(to, System.IO.Path.GetFileName(f));
            for (int i = 2; File.Exists(t); i++) t = System.IO.Path.Combine(to, i + " " + System.IO.Path.GetFileName(f));
            File.Move(f, t);
        }
        public static bool Foreign(string dir) { string p = DllPath(dir); return File.Exists(p) && !IsOurs(File.ReadAllBytes(p)); }
        public static bool Current(string dir)
        {
            if (!File.Exists(DllPath(dir)) || !File.Exists(IniPath(dir))) return false;
            byte[] a = File.ReadAllBytes(DllPath(dir)), b = Packed(); if (b == null || a.Length != b.Length) return false;
            for (int i = 0; i < a.Length; i++) if (a[i] != b[i]) return false;
            return true;
        }
        // The 4K menu pictures need the mod: without it the game shows only their top-left corner. So our menu file leaves and returns with the mod.
        static string MenuPath(string dir) { return System.IO.Path.Combine(dir, "exp4.pff"); }
        // The sharper pictures belong to the new graphics; without the mod nothing would switch them, so they leave with it too.
        static List<string> SharpPaths(string dir) // the enlarged originals, the ground and the people, and hd1 to hd9 with everything after that
        {
            List<string> l = new List<string>(); l.Add(System.IO.Path.Combine(dir, "exp2.pff")); l.Add(System.IO.Path.Combine(dir, "exp1.pff")); for (int i = 1; i < 10; i++) l.Add(System.IO.Path.Combine(dir, "hd" + i + ".pff")); return l;
        }
        static bool BigMenu(string dir) { return Marked(MenuPath(dir), "BHD_back.tga"); }
        // Lite brings its menus along as Menus.pff, next to the launcher. In the game folder that file is called exp4.pff.
        public static string OwnMenus { get { return System.IO.Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Menus.pff"); } }
        public static bool LiteOn(string dir) { return new KeyFile(IniPath(dir)).Int("Lite", 0) != 0; }
        public static bool FullHere(string dir) { foreach (string p in SharpPaths(dir)) if (Marked(p, "hdtex.mnu")) return true; return false; } // the full version is in this game folder too
        static void PutMenus(string dir)
        {
            string to = MenuPath(dir); bool there = File.Exists(to);
            if (there && !BigMenu(dir)) throw new IOException("there is already an exp4.pff from another mod in the game folder. Move it away first.");
            if (there && (!Marked(to, "Lite.mnu") || !File.Exists(OwnMenus) || new FileInfo(to).Length == new FileInfo(OwnMenus).Length)) return; // the full version's menus stay
            if (!File.Exists(OwnMenus)) throw new IOException("Menus.pff is missing. It belongs next to this launcher, so unpack the whole folder first.");
            string tmp = to + ".tmp"; File.Copy(OwnMenus, tmp, true); if (there) File.Delete(to); File.Move(tmp, to);
        }
        static string Section(string ini, string name) { Match m = Regex.Match(ini, @"(?ims)^\[" + name + @"\].*?(?=^\[|\z)"); return m.Success ? m.Value.TrimEnd() + "\r\n" : ""; }
        public static void LiteOff(string dir) { string t = File.ReadAllText(IniPath(dir)), s = Section(t, "Lite"); if (s.Length > 0) File.WriteAllText(IniPath(dir), t.Substring(0, t.IndexOf("[Lite]", StringComparison.OrdinalIgnoreCase)), Encoding.ASCII); } // always the last part
        static bool Marked(string path, string name)
        {
            if (!File.Exists(path)) return false;
            using (FileStream f = File.OpenRead(path))
            { byte[] b = new byte[(int)Math.Min(65536, f.Length)]; f.Seek(-b.Length, SeekOrigin.End); int n = 0, k; while (n < b.Length && (k = f.Read(b, n, b.Length - n)) > 0) n += k; return E.GetString(b).IndexOf(name, StringComparison.OrdinalIgnoreCase) >= 0; }
        }
        public static void Install(string dir, int w, int h, bool borderless, int fov, int fps, int graphics, bool sharp, int plants, int distance)
        {
            if (Foreign(dir)) throw new IOException("there is already a d3d8.dll from another program in the game folder. Move it away first.");
            if (Edition.Lite && !File.Exists(MenuPath(dir) + ".off")) PutMenus(dir); // first, so nothing is left half done when they are missing
            if (!Current(dir)) File.WriteAllBytes(DllPath(dir), Packed());
            if (File.Exists(MenuPath(dir) + ".off") && !File.Exists(MenuPath(dir))) File.Move(MenuPath(dir) + ".off", MenuPath(dir));
            if (File.Exists(RunPath(dir))) File.Delete(RunPath(dir)); // new settings get a fresh try
            string head = "; Written by the launcher\r\n[Display]\r\nWidth=" + w + "\r\nHeight=" + h + "\r\nBorderless=" + (borderless ? 1 : 0) + "\r\n[View]\r\nFov=" + fov + "\r\n[Frames]\r\nMax=" + fps + "\r\n";
            if (Edition.Lite)
            {
                PutMenus(dir);
                string was = File.Exists(IniPath(dir)) ? File.ReadAllText(IniPath(dir)) : ""; // what the full version has set stays in the file, for when it comes back
                File.WriteAllText(IniPath(dir), head + Section(was, "Weapons") + Section(was, "Graphics") + "[Lite]\r\nLite=1\r\nLiteDistance=" + distance + "\r\n", Encoding.ASCII); return;
            }
            // the choice between new and old weapons is made in the game, so it stays as it is
            bool old = File.Exists(IniPath(dir)) && System.Text.RegularExpressions.Regex.IsMatch(File.ReadAllText(IniPath(dir)), @"(?mi)^\s*New\s*=\s*0");
            foreach (string p in SharpPaths(dir)) if (File.Exists(p + ".off") && !File.Exists(p)) File.Move(p + ".off", p);
            File.WriteAllText(IniPath(dir), head + "[Weapons]\r\nNew=" + (old ? 0 : 1) + "\r\n[Graphics]\r\nShaders=" + (graphics > 0 ? 1 : 0) + "\r\nScale=" + (graphics > 0 ? graphics : 100) + "\r\nTextures=" + (sharp ? 1 : 0) + "\r\nPlants=" + plants + "\r\nDistance=" + distance + "\r\n", Encoding.ASCII);
        }
        public static void Remove(string dir)
        {
            if (File.Exists(DllPath(dir)) && !Foreign(dir)) File.Delete(DllPath(dir));
            if (!File.Exists(DllPath(dir)) && BigMenu(dir) && Marked(MenuPath(dir), "Lite.mnu")) File.Delete(MenuPath(dir)); // a copy of Menus.pff, so nothing is lost
            if (!File.Exists(DllPath(dir)) && BigMenu(dir)) { if (File.Exists(MenuPath(dir) + ".off")) File.Delete(MenuPath(dir) + ".off"); File.Move(MenuPath(dir), MenuPath(dir) + ".off"); }
            foreach (string p in SharpPaths(dir)) if (!File.Exists(DllPath(dir)) && Marked(p, "hdtex.mnu")) { if (File.Exists(p + ".off")) File.Delete(p + ".off"); File.Move(p, p + ".off"); }
            foreach (string p in new[] { IniPath(dir), System.IO.Path.Combine(dir, "bhdmod.log"), System.IO.Path.Combine(dir, "bhdmod.start"), RunPath(dir) }) if (File.Exists(p)) File.Delete(p);
        }
    }

    // Everything here follows the decompiled game: value ranges from 0x4d7c00, resolution slots from 0x46a650.
    public class Settings
    {
        public int Width, Height, Fov = 80, Fps, Mode, Shaders = 100, Textures, Terrain, Objects, Water, Shadows, Particles, Gamma, Plants = 2, Distance = 2; // Mode: 0 fullscreen, 1 borderless, 2 windowed. Gamma in tenths
        public bool Foliage, RotorWash, HasCfg, Installed, OldMod, Sharp = true; // Sharp: our own textures instead of the ones from 2003
        string dir, cfgPath; Size screen;

        public Settings(string dir, Size screen)
        {
            this.dir = dir; this.screen = screen;
            cfgPath = System.IO.Path.Combine(dir, "dfv.cfg");
            Width = screen.Width; Height = screen.Height;
            Load();
        }

        static int Clamp(int v, int lo, int hi) { return Math.Max(lo, Math.Min(hi, v)); }

        void Load()
        {
            KeyFile c = new KeyFile(cfgPath), i = new KeyFile(Mod.IniPath(dir));
            HasCfg = c.Exists || Fresh() != null; Installed = Mod.Current(dir) && Mod.LiteOn(dir) == Edition.Lite;
            if (Edition.Lite) { Mode = 1; Distance = 0; }
            OldMod = File.Exists(System.IO.Path.Combine(System.IO.Path.Combine(dir, "scripts"), "BHD_Asi.asi"));
            if (i.Exists)
            {
                Width = i.Int("Width", Width); Height = i.Int("Height", Height); Fov = Clamp(i.Int("Fov", 80), 60, 120); Fps = i.Int("Max", 0);
                int sc = Clamp(i.Int("Scale", 100), 100, 200); Shaders = i.Int("Shaders", 1) == 0 ? 0 : sc < 125 ? 100 : sc < 175 ? 150 : 200;
                Sharp = i.Int("Textures", 1) != 0; Plants = Clamp(i.Int("Plants", 2), 0, 2); Distance = Clamp(i.Int("Distance", 2), 0, 2);
                Mode = i.Int("Borderless", 0) != 0 ? 1 : Prefs.Get("windowed") == "1" ? 2 : 0;
                if (Edition.Lite) Distance = Clamp(i.Int("LiteDistance", 0), 0, 2);
                if (Mode == 0 && (Width != screen.Width || Height != screen.Height)) Mode = 1; // real fullscreen only at the screen's own size
            }
            if (Edition.Lite) { Shaders = 0; Sharp = false; Plants = 0; }
            Textures = Clamp(c.Int("texture_res", 0), 0, 2);
            Terrain = Clamp(c.Int("terrain_detail", 3), 0, 3);
            Objects = Clamp(c.Int("object_detail", 2), 0, 2);
            Water = Clamp(c.Int("water_quality", 3), 1, 3);
            Shadows = Clamp(c.Int("shadow_quality", 3), 0, 3); if (Shadows == 2) Shadows = 1;
            Particles = Clamp(c.Int("particle_density", 2), 0, 2);
            Foliage = c.Int("foliage", 1) != 0; RotorWash = c.Int("rotorwash", 1) != 0;
            double g; if (!double.TryParse(c.Get("gamma"), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out g)) g = 0.8;
            Gamma = Clamp((int)Math.Round(g * 10), 5, 15);
        }

        // The game makes dfv.cfg itself the first time it runs. Someone who hasn't started it yet gets the same file from us, with the online agreement not accepted.
        static byte[] Fresh()
        {
            using (Stream s = System.Reflection.Assembly.GetExecutingAssembly().GetManifestResourceStream("dfv.cfg"))
            { if (s == null) return null; byte[] b = new byte[s.Length]; int n = 0; while (n < b.Length) n += s.Read(b, n, b.Length - n); return b; }
        }

        public void Save()
        {
            KeyFile c = new KeyFile(cfgPath);
            if (!c.Exists) { byte[] b = Fresh(); if (b != null) { File.WriteAllBytes(cfgPath, b); c = new KeyFile(cfgPath); } }
            if (!c.Exists) throw new FileNotFoundException("dfv.cfg is missing. Start the game once so it creates its settings, then try again.");
            Mod.Install(dir, Width, Height, Mode == 1, Fov, Fps, Shaders, Sharp, Plants, Distance);
            // The mod gives every slot the chosen size. From slot 7 up the game leaves antialiasing off, which it can't do at these sizes.
            c.Set("game_res", "7"); c.Set("hw3d_res1280x1024", "1"); c.Set("antialias_mode", "1");
            c.Set("texture_res", Textures.ToString()); c.Set("terrain_detail", Terrain.ToString()); c.Set("object_detail", Objects.ToString());
            c.Set("water_quality", Water.ToString()); c.Set("shadow_quality", Shadows.ToString()); c.Set("particle_density", Particles.ToString());
            c.Set("foliage", Foliage ? "1" : "0"); c.Set("rotorwash", RotorWash ? "1" : "0");
            c.Set("gamma", (Gamma / 10) + "." + (Gamma % 10));
            c.Save();
            // The game's own code (0x4c75a0) skips the video card test when this file exists.
            string skip = System.IO.Path.Combine(dir, "_VIDTEST.TXT");
            if (!File.Exists(skip)) File.WriteAllText(skip, "Delta Force: Black Hawk Down skips its video card test while this file exists.\r\nDelete it if you ever want the test back.\r\n");
            Prefs.Set("windowed", Mode == 2 ? "1" : "0"); Prefs.Set("modoff", "0");
            Installed = true;
        }

        public bool BackToFull { get { return Edition.Lite && Installed && Mod.FullHere(dir); } } // Lite on top of the full version: only the switch goes back
        public bool CanUndo { get { return Edition.Lite && Mod.FullHere(dir) ? Installed : Installed || File.Exists(cfgPath + ".before-launcher"); } }
        public void Undo()
        {
            if (BackToFull) { Mod.LiteOff(dir); Prefs.Set("modoff", "1"); Load(); return; }
            Mod.Remove(dir);
            if (File.Exists(cfgPath + ".before-launcher")) File.Copy(cfgPath + ".before-launcher", cfgPath, true);
            Prefs.Set("windowed", "0"); Prefs.Set("modoff", "1"); Fov = 80; Fps = 0; Mode = 0;
            Load();
        }
    }

    public static class Prefs
    {
        static string FileName { get { return System.IO.Path.Combine(System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), Edition.Folder), "launcher.ini"); } }
        public static string Get(string k) { try { foreach (string l in File.ReadAllLines(FileName)) if (l.StartsWith(k + "=")) return l.Substring(k.Length + 1); } catch { } return null; }
        public static void Set(string k, string v)
        {
            try
            {
                List<string> o = new List<string>();
                if (File.Exists(FileName)) foreach (string l in File.ReadAllLines(FileName)) if (!l.StartsWith(k + "=")) o.Add(l);
                o.Add(k + "=" + v);
                Directory.CreateDirectory(System.IO.Path.GetDirectoryName(FileName));
                File.WriteAllLines(FileName, o.ToArray());
            }
            catch { }
        }
    }

    public static class Steam
    {
        public const string AppId = "32670";
        static string Reg(string v) { try { return Microsoft.Win32.Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", v, null) as string; } catch { return null; } }
        public static string ExePath { get { string s = Reg("SteamExe"); return s != null && File.Exists(s) ? s.Replace('/', '\\') : null; } }

        static List<string> Libraries()
        {
            List<string> libs = new List<string>();
            string root = Reg("SteamPath");
            if (root != null)
            {
                libs.Add(root);
                try
                {
                    foreach (Match m in Regex.Matches(File.ReadAllText(System.IO.Path.Combine(root, "steamapps/libraryfolders.vdf")), "\"path\"\\s+\"([^\"]+)\"")) libs.Add(m.Groups[1].Value.Replace("\\\\", "\\"));
                }
                catch { }
            }
            return libs;
        }
        // There can be more than one copy on a PC. Steam only starts the one in the library that has the game's manifest, so that's the one that counts.
        public static string Installed()
        {
            string best = null; DateTime at = DateTime.MinValue;
            foreach (string l in Libraries())
            {
                try
                {
                    string apps = System.IO.Path.Combine(l, "steamapps"), m = System.IO.Path.Combine(apps, "appmanifest_" + AppId + ".acf"); if (!File.Exists(m)) continue;
                    Match d = Regex.Match(File.ReadAllText(m), "\"installdir\"\\s+\"([^\"]+)\""); if (!d.Success) continue;
                    string g = System.IO.Path.GetFullPath(System.IO.Path.Combine(System.IO.Path.Combine(apps, "common"), d.Groups[1].Value.Replace("\\\\", "\\")));
                    if (Game.IsGameDir(g) && File.GetLastWriteTimeUtc(m) > at) { best = g; at = File.GetLastWriteTimeUtc(m); }
                }
                catch { }
            }
            return best;
        }
        public static bool InLibrary(string dir) { return dir != null && dir.IndexOf("steamapps", StringComparison.OrdinalIgnoreCase) >= 0; }

        public static string FindGame(string start)
        {
            for (DirectoryInfo d = new DirectoryInfo(start); d != null; d = d.Parent) if (Game.IsGameDir(d.FullName)) return d.FullName;
            foreach (string l in Libraries())
            {
                try { string g = System.IO.Path.Combine(l, @"steamapps\common\Delta Force Black Hawk Down"); if (Game.IsGameDir(g)) return System.IO.Path.GetFullPath(g); } catch { }
            }
            return null;
        }

        public static bool Running { get { try { return Process.GetProcessesByName("dfbhd").Length > 0; } catch { return false; } } }

        public static void Play(string dir, bool windowed)
        {
            string arg = windowed ? "/w" : "";
            string steam = ExePath;
            ProcessStartInfo p;
            if (steam != null && InLibrary(dir)) p = new ProcessStartInfo(steam, ("-applaunch " + AppId + " " + arg).Trim());
            else p = new ProcessStartInfo(System.IO.Path.Combine(dir, Game.Exe), arg);
            p.WorkingDirectory = dir;
            p.UseShellExecute = true;
            try { File.WriteAllText(System.IO.Path.Combine(dir, "bhdmod.start"), DateTime.UtcNow.ToFileTimeUtc().ToString(), Encoding.ASCII); } catch { } // so the log can tell how long starting takes
            Process.Start(p);
        }
    }
}
