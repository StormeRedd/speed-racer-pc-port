// Emblema original do launcher: placa escura, seta dupla e faixa quadriculada.
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;

namespace Largada
{
    public static class Emblem
    {
        public static Bitmap Draw(int size)
        {
            var bmp = new Bitmap(size, size, PixelFormat.Format32bppArgb);
            using (Graphics g = Graphics.FromImage(bmp))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.ScaleTransform(size / 64f, size / 64f);
                using (var plate = new GraphicsPath())
                {
                    plate.AddArc(1, 1, 20, 20, 180, 90); plate.AddArc(43, 1, 20, 20, 270, 90);
                    plate.AddArc(43, 43, 20, 20, 0, 90); plate.AddArc(1, 43, 20, 20, 90, 90);
                    plate.CloseFigure();
                    using (var b = new LinearGradientBrush(new Rectangle(0, 0, 64, 64), Color.FromArgb(48, 58, 84), Color.FromArgb(18, 22, 34), 90f)) g.FillPath(b, plate);
                    g.SetClip(plate);
                    for (int row = 0; row < 2; row++)
                        for (int col = 0; col < 11; col++)
                            using (var b = new SolidBrush((row + col) % 2 == 0 ? Color.FromArgb(238, 240, 245) : Color.FromArgb(18, 22, 34)))
                                g.FillRectangle(b, col * 6, 50 + row * 6, 6, 6);
                    g.ResetClip();
                }
                Arrow(g, 10, Color.FromArgb(255, 138, 48));
                Arrow(g, 29, Color.FromArgb(64, 201, 198));
            }
            return bmp;
        }

        static void Arrow(Graphics g, float x, Color c)
        {
            using (var b = new SolidBrush(c))
                g.FillPolygon(b, new[] { new PointF(x, 10), new PointF(x + 11, 10), new PointF(x + 25, 27), new PointF(x + 11, 44), new PointF(x, 44), new PointF(x + 14, 27) });
        }

        // Imagem do usuário centralizada em um quadrado; sem ela, o emblema original.
        public static Bitmap Square(string imagePath, int size)
        {
            if (!File.Exists(imagePath)) return Draw(size);
            var bmp = new Bitmap(size, size, PixelFormat.Format32bppArgb);
            using (var m = new MemoryStream(File.ReadAllBytes(imagePath)))
            using (Image i = Image.FromStream(m))
            using (Graphics g = Graphics.FromImage(bmp))
            {
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                float k = System.Math.Min((float)size / i.Width, (float)size / i.Height);
                g.DrawImage(i, (size - i.Width * k) / 2, (size - i.Height * k) / 2, i.Width * k, i.Height * k);
            }
            return bmp;
        }

        public static void SaveIcon(string path, string imagePath)
        {
            int[] sizes = { 16, 24, 32, 48, 64, 256 };
            var images = new List<byte[]>();
            foreach (int s in sizes)
                using (Bitmap b = Square(imagePath, s))
                using (var m = new MemoryStream()) { b.Save(m, ImageFormat.Png); images.Add(m.ToArray()); }
            using (var o = new BinaryWriter(File.Create(path)))
            {
                o.Write((short)0); o.Write((short)1); o.Write((short)sizes.Length);
                int offset = 6 + 16 * sizes.Length;
                for (int i = 0; i < sizes.Length; i++)
                {
                    byte d = (byte)(sizes[i] == 256 ? 0 : sizes[i]);
                    o.Write(d); o.Write(d); o.Write((short)0); o.Write((short)1); o.Write((short)32);
                    o.Write(images[i].Length); o.Write(offset); offset += images[i].Length;
                }
                foreach (byte[] img in images) o.Write(img);
            }
        }
    }
}