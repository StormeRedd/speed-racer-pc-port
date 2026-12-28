// O visual do jogo: Moderno ou Clássico, e os botões que aparecem na tela (PlayStation, Xbox ou teclado).
// As imagens ficam em jogo\moderno. No teclado, as teclas vêm em branco e ganham aqui o nome das teclas da pessoa.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.IO;
using System.Runtime.InteropServices;

namespace Largada
{
    public class GameLook
    {
        readonly string root;
        public GameLook(string gameFolder) { root = Path.Combine(gameFolder, "moderno"); }

        // As texturas soltas da pessoa valem mais; depois o visual moderno e os pacotes. Os botões o jogo escolhe sozinho,
        // na hora; daqui só vão as teclas com os nomes certos.
        public string Folders(string packs, bool modern, PadProfile keys)
        {
            var all = new List<string>(packs.Length == 0 ? new string[0] : packs.Split('|'));
            int at = all.Count > 0 && all[0].EndsWith("\\*") ? 1 : 0;
            if (modern && Directory.Exists(Path.Combine(root, "textura"))) all.Insert(at, Path.Combine(root, "textura"));
            // Por último, os brilhos das lâmpadas: os do jogo original têm poucos tons e viram manchas numa tela grande. Quem tem o pacote das pistas usa os dele.
            if (modern && Directory.Exists(Path.Combine(root, "luzes"))) all.Add(Path.Combine(root, "luzes"));
            Keyboard(keys);
            return string.Join("|", all.ToArray());
        }

        static string Label(PadProfile p, string code)
        {
            string id = code == "CR" ? "Cross" : code == "CI" ? "Circle" : code == "SQ" ? "Square" : code == "TR" ? "Triangle"
                : code == "LS" ? "L3" : code == "RS" ? "R3" : code == "ST" ? "Start" : code == "SE" ? "Select" : code;
            string k;
            if (!p.Keys.TryGetValue(id, out k)) return "";
            switch (k)
            {
                case "Up": return "↑"; case "Down": return "↓"; case "Left": return "←"; case "Right": return "→";
                case "Backspace": return "←"; case "PageUp": return "PG↑"; case "PageDown": return "PG↓"; case "Delete": return "DEL"; case "Insert": return "INS";
            }
            return PadProfile.KeyLabel(k).ToUpperInvariant();
        }

        // Só refaz quando a pessoa troca alguma tecla.
        string Keyboard(PadProfile keys)
        {
            string blank = Path.Combine(root, "botoes", "teclado"), made = Path.Combine(root, "botoes", "teclado-pronto"), places = Path.Combine(blank, "lugares.txt"), mark = Path.Combine(made, "teclas.txt");
            if (!File.Exists(places)) return null;
            string now = "3";
            foreach (string c in new[] { "CR", "CI", "SQ", "TR", "L1", "R1", "L2", "R2", "LS", "RS", "ST", "SE" }) now += "|" + Label(keys, c);
            try
            {
                if (File.Exists(mark) && File.ReadAllText(mark) == now) return made;
                Directory.CreateDirectory(made);
                if (File.Exists(mark)) File.Delete(mark);
                foreach (string line in File.ReadAllLines(places))
                {
                    string[] part = line.Split(';');
                    if (part.Length < 3 || !File.Exists(Path.Combine(blank, part[0] + ".png"))) continue;
                    Draw(Path.Combine(blank, part[0] + ".png"), Path.Combine(made, part[0] + ".png"), part[2], keys);
                }
                File.WriteAllText(mark, now);
                return made;
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            catch (ExternalException) { }
            return null;
        }

        static void Draw(string from, string to, string places, PadProfile keys)
        {
            using (var file = new Bitmap(from))
            using (var image = new Bitmap(file.Width, file.Height, PixelFormat.Format32bppArgb))
            {
                using (Graphics g = Graphics.FromImage(image))
                {
                    g.CompositingMode = CompositingMode.SourceCopy;
                    g.DrawImage(file, new Rectangle(0, 0, file.Width, file.Height));
                    g.CompositingMode = CompositingMode.SourceOver;
                    g.SmoothingMode = SmoothingMode.AntiAlias; g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
                    float s = file.Width / 256f;
                    foreach (string place in places.Split(' '))
                    {
                        string[] v = place.Split(',');
                        if (v.Length != 5 || v[0].StartsWith("A")) continue; // as setas já vêm desenhadas
                        string text = Label(keys, v[0]);
                        if (text == "" || text == "—") continue;
                        float x = int.Parse(v[1]) * s, y = int.Parse(v[2]) * s, w = int.Parse(v[3]) * s - x, h = int.Parse(v[4]) * s - y;
                        // Numa tecla estreita o nome da barra de espaço ficaria pequeno demais para ler: entra o sinal dela.
                        if (w < h * 1.6f && text == PadProfile.KeyLabel("Space").ToUpperInvariant())
                        {
                            float a = x + w * 0.27f, b = x + w * 0.73f, top = y + h * 0.40f, low = y + h * 0.60f, q = h * 0.085f;
                            g.FillPolygon(Brushes.White, new[] { new PointF(a, top), new PointF(a + q, top), new PointF(a + q, low - q), new PointF(b - q, low - q), new PointF(b - q, top), new PointF(b, top), new PointF(b, low), new PointF(a, low) });
                            continue;
                        }
                        using (var path = new GraphicsPath())
                        using (var family = new FontFamily("Segoe UI"))
                        {
                            path.AddString(text, family, (int)FontStyle.Bold, 100, PointF.Empty, StringFormat.GenericTypographic);
                            RectangleF b = path.GetBounds();
                            // A altura vem de uma letra maiúscula, para todas as teclas ficarem do mesmo tamanho.
                            float size = Math.Min(h * 0.42f / 70f, b.Width > 0 ? w * 0.68f / b.Width : 1f);
                            using (var m = new Matrix())
                            {
                                m.Translate(x + w / 2, y + h * 0.46f);
                                m.Scale(size, size);
                                m.Translate(-(b.X + b.Width / 2), -(b.Y + b.Height / 2));
                                path.Transform(m);
                            }
                            g.FillPath(Brushes.White, path);
                        }
                    }
                }
                Half(image);
                image.Save(to, ImageFormat.Png);
            }
        }

        // O jogo trabalha com a transparência pela metade: 128 é cheio.
        static void Half(Bitmap image)
        {
            BitmapData d = image.LockBits(new Rectangle(0, 0, image.Width, image.Height), ImageLockMode.ReadWrite, PixelFormat.Format32bppArgb);
            var row = new byte[d.Stride];
            for (int y = 0; y < image.Height; y++)
            {
                IntPtr p = new IntPtr(d.Scan0.ToInt64() + (long)y * d.Stride);
                Marshal.Copy(p, row, 0, row.Length);
                for (int i = 3; i < row.Length; i += 4) row[i] = (byte)((row[i] * 128 + 127) / 255);
                Marshal.Copy(row, 0, p, row.Length);
            }
            image.UnlockBits(d);
        }
    }
}
