// ASEQ (animation sequence + RLE cels) and RRGB (palette) decoder for ClueFinders 4th Grade (trinkets engine).
// Header layout from FUN_0049245b in 4THADV32.EXE.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

namespace Cf4 {

public class AseqStep { public short X, Y, Cel, Extra; }

public class AseqSeq {
    public int RegX, RegY, RegFlags;      // packed 12-bit registration point (+ flags byte)
    public List<AseqStep> Steps = new List<AseqStep>();
}

public class AseqCel {
    public int Offset, Type, Width, Height;
    public byte[] Pixels;                 // 8-bit indices, row-major
    public bool[] Opaque;
    public int BytesUsed;
    public string Error;
}

public class Aseq {
    public bool Swap;                     // byte 5: 1 = big-endian (Mac-authored), 0 = little-endian
    // Fps = header byte 4 (engine +0x10c). FUN_0048f247: frame delay = 1000/Fps ms; if Fps == 0 each cel
    // step's Extra is its own duration in ms. (Every resource in this game has Fps > 0.)
    public int Fps, Field6, Field8;
    public List<AseqSeq> Seqs = new List<AseqSeq>();
    public List<AseqCel> Cels = new List<AseqCel>();
    byte[] b;

    short S16(int o) { return Swap ? (short)(b[o] << 8 | b[o + 1]) : (short)(b[o] | b[o + 1] << 8); }
    int S32(int o) { return Swap ? (b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]) : BitConverter.ToInt32(b, o); }

    public static Aseq Load(byte[] data, bool decodePixels) {
        var a = new Aseq { b = data };
        a.Parse(decodePixels);
        return a;
    }

    void Parse(bool decode) {
        Swap = b[5] != 0;
        int nSeq = S16(0), nCel = S16(2);
        Fps = b[4]; Field6 = S16(6); Field8 = S16(8);
        if (nSeq < 0 || nCel < 0 || 10 + 4 * (nSeq + nCel) > b.Length) throw new InvalidDataException("bad header");
        var celOff = new int[nCel];
        for (int i = 0; i < nCel; i++) celOff[i] = S32(10 + 4 * i);
        int p = 10 + 4 * nCel;
        for (int i = 0; i < nSeq; i++) {
            var s = new AseqSeq();
            int x = b[p] + ((b[p + 2] & 0x0F) << 8), y = b[p + 1] + ((b[p + 2] & 0xF0) << 4);
            if (x > 0x800) x = 0x800 - x;
            if (y > 0x800) y = 0x800 - y;
            s.RegX = x; s.RegY = y; s.RegFlags = b[p + 3];
            Seqs.Add(s); p += 4;
        }
        foreach (var s in Seqs) {
            int n = S16(p); p += 2;
            for (int k = 0; k < n; k++, p += 8)
                s.Steps.Add(new AseqStep { X = S16(p), Y = S16(p + 2), Cel = S16(p + 4), Extra = S16(p + 6) });
        }
        int baseOff = p;
        for (int i = 0; i < nCel; i++) {
            var c = new AseqCel { Offset = baseOff + celOff[i] };
            if (c.Offset + 6 > b.Length) { c.Error = "offset past end"; Cels.Add(c); continue; }
            // The engine byte-swaps only width/height; the type word is stored as raw bytes "04 00" (or "00 00")
            // (some Mac files have it as "00 04"), so take whichever byte is set.
            c.Type = b[c.Offset] != 0 ? b[c.Offset] : b[c.Offset + 1]; c.Width = S16(c.Offset + 2); c.Height = S16(c.Offset + 4);
            if (decode) DecodeRle(c);
            Cels.Add(c);
        }
    }

    // Cel RLE (types 4 and 0 decode identically): FF c n = run of n x color c ; 00 n = skip n (transparent) ; k = k literal bytes
    void DecodeRle(AseqCel c) {
        if (c.Type != 4 && c.Type != 0) { c.Error = "unknown cel type " + c.Type; return; }
        if (c.Width <= 0 || c.Height <= 0 || c.Width > 4096 || c.Height > 4096) { c.Error = "bad size"; return; }
        int total = c.Width * c.Height;
        c.Pixels = new byte[total]; c.Opaque = new bool[total];
        int p = c.Offset + 6, o = 0;
        try {
            while (o < total) {
                int t = b[p++];
                if (t == 0xFF) {
                    byte col = b[p++]; int n = b[p++];
                    for (int k = 0; k < n && o < total; k++) { c.Pixels[o] = col; c.Opaque[o++] = true; }
                } else if (t == 0x00) {
                    int n = b[p++]; o += n;
                } else {
                    for (int k = 0; k < t && o < total; k++) { c.Pixels[o] = b[p++]; c.Opaque[o++] = true; }
                }
            }
        } catch (IndexOutOfRangeException) { c.Error = "RLE ran past end of data"; }
        c.BytesUsed = p - (c.Offset + 6);
    }
}

public static class Rrgb {
    // 256 x (u16 R, u16 G, u16 B), big-endian (Mac ColorSpec); high byte used.
    public static Color[] Load(byte[] d) {
        var pal = new Color[256];
        for (int i = 0; i < 256; i++) {
            int o = i * 6;
            pal[i] = o + 5 < d.Length ? Color.FromArgb(255, d[o], d[o + 2], d[o + 4]) : Color.Magenta;
        }
        return pal;
    }
    public static Color[] Gray() {
        var pal = new Color[256];
        for (int i = 0; i < 256; i++) pal[i] = Color.FromArgb(255, 255 - i, 255 - i, 255 - i);
        return pal;
    }
}

// Builds a compact JS data file (window.ASEQ_INDEX) for aseq-viewer.html. A <script> include is used
// instead of fetch() so the viewer works straight from file://.
public static class AseqIndex {
    static string J(string s) { return "\"" + s.Replace("\\", "/").Replace("\"", "\\\"") + "\""; }

    public static string Build(string rscDir, Func<string, int, string> paletteFor) {
        // wav id -> path relative to the viewer folder (prefer same archive at lookup time)
        var wavByArc = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var wavAny = new Dictionary<int, string>();
        foreach (var w in Directory.GetFiles(rscDir, "*.wav", SearchOption.AllDirectories)) {
            var dir = Path.GetDirectoryName(w); var arc = Path.GetFileName(Path.GetDirectoryName(dir));
            int id; if (!int.TryParse(Path.GetFileNameWithoutExtension(w), out id)) continue;
            string rel = "extracted/rsc/" + arc + "/" + Path.GetFileName(dir) + "/" + Path.GetFileName(w);
            wavByArc[arc + "|" + id] = rel;
            if (!wavAny.ContainsKey(id)) wavAny[id] = rel;
        }
        var sb = new StringBuilder("window.ASEQ_INDEX={arcs:[\n");
        var arcs = new List<string>(Directory.GetDirectories(rscDir));
        arcs.Sort(StringComparer.OrdinalIgnoreCase);
        var sounds = new Dictionary<string, string>();
        foreach (var arcDir in arcs) {
            var aseqDir = Path.Combine(arcDir, "ASEQ");
            if (!Directory.Exists(aseqDir)) continue;
            string arc = Path.GetFileName(arcDir);
            var files = new List<string>(Directory.GetFiles(aseqDir, "*.bin"));
            files.Sort((x, y) => int.Parse(Path.GetFileNameWithoutExtension(x)).CompareTo(int.Parse(Path.GetFileNameWithoutExtension(y))));
            sb.Append("{n:").Append(J(arc)).Append(",r:[\n");
            foreach (var f in files) {
                int id = int.Parse(Path.GetFileNameWithoutExtension(f));
                Aseq a;
                try { a = Aseq.Load(File.ReadAllBytes(f), false); } catch { continue; }
                sb.Append("{id:").Append(id).Append(",pal:").Append(J(paletteFor(arc, id))).Append(",fps:").Append(a.Fps).Append(",c:[");
                for (int i = 0; i < a.Cels.Count; i++) { if (i > 0) sb.Append(','); sb.Append('[').Append(a.Cels[i].Width).Append(',').Append(a.Cels[i].Height).Append(']'); }
                sb.Append("],s:[");
                for (int i = 0; i < a.Seqs.Count; i++) {
                    var s = a.Seqs[i]; if (i > 0) sb.Append(',');
                    sb.Append("{rx:").Append(s.RegX).Append(",ry:").Append(s.RegY).Append(",t:[");
                    for (int k = 0; k < s.Steps.Count; k++) {
                        var st = s.Steps[k]; if (k > 0) sb.Append(',');
                        sb.Append('[').Append(st.X).Append(',').Append(st.Y).Append(',').Append(st.Cel).Append(',').Append(st.Extra).Append(']');
                        if (st.Cel == -101) {
                            string key = arc + "|" + st.Extra, p;
                            if (!sounds.ContainsKey(key) && (wavByArc.TryGetValue(key, out p) || wavAny.TryGetValue(st.Extra, out p))) sounds[key] = p;
                        }
                    }
                    sb.Append("]}");
                }
                sb.Append("]},\n");
            }
            sb.Append("]},\n");
        }
        sb.Append("],\nsnd:{");
        bool first = true;
        foreach (var kv in sounds) { if (!first) sb.Append(','); first = false; sb.Append(J(kv.Key)).Append(':').Append(J(kv.Value)); }
        sb.Append("}};\n");
        return sb.ToString();
    }
}

public static class AseqExport {
    public static void SavePng(AseqCel c, Color[] pal, string path) {
        using (var bmp = new Bitmap(c.Width, c.Height, PixelFormat.Format32bppArgb)) {
            var bd = bmp.LockBits(new Rectangle(0, 0, c.Width, c.Height), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            var row = new int[c.Width];
            for (int y = 0; y < c.Height; y++) {
                for (int x = 0; x < c.Width; x++) {
                    int i = y * c.Width + x;
                    row[x] = c.Opaque[i] ? pal[c.Pixels[i]].ToArgb() : 0;
                }
                Marshal.Copy(row, 0, bd.Scan0 + y * bd.Stride, c.Width);
            }
            bmp.UnlockBits(bd);
            bmp.Save(path, ImageFormat.Png);
        }
    }

    public static string Describe(Aseq a) {
        var sb = new StringBuilder();
        sb.AppendFormat("swap(bigEndian)={0} fps={1} field6={2} field8={3} seqs={4} cels={5}\n", a.Swap, a.Fps, a.Field6, a.Field8, a.Seqs.Count, a.Cels.Count);
        for (int i = 0; i < a.Cels.Count; i++) {
            var c = a.Cels[i];
            sb.AppendFormat("cel {0}: {1}x{2} type={3} off=0x{4:X}{5}\n", i, c.Width, c.Height, c.Type, c.Offset, c.Error != null ? "  ERROR: " + c.Error : "");
        }
        for (int i = 0; i < a.Seqs.Count; i++) {
            var s = a.Seqs[i];
            sb.AppendFormat("seq {0}: reg=({1},{2}) flags={3}\n", i, s.RegX, s.RegY, s.RegFlags);
            foreach (var st in s.Steps) {
                // semantics from FUN_0048f2a7 (step interpreter)
                string what = st.Cel >= 0 ? "cel " + st.Cel : st.Cel == -1 ? "END" : st.Cel == -2 ? "LOOP" : st.Cel == -4 ? "PAUSE" : st.Cel == -101 ? "SOUND" : st.Cel <= -500 ? "EVENT " + st.Cel : "NOP " + st.Cel;
                sb.AppendFormat("    {0,-6} x={1} y={2} extra={3}\n", what, st.X, st.Y, st.Extra);
            }
        }
        return sb.ToString();
    }
}
}
