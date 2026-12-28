// Ícones dos botões e das teclas, desenhados em vetor (sem logotipos de marcas).
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;

namespace Largada
{
    public static class Icons
    {
        static readonly Brush Dark = Hex("#0E1320"), Edge = Hex("#5B6884"), Ink = Hex("#EEF1F7");
        static readonly Color Silver = (Color)ColorConverter.ConvertFromString("#C4D0EC");
        static readonly FontFamily Font = new FontFamily("Bahnschrift, Segoe UI");

        static Brush Hex(string c) { var b = (Brush)new BrushConverter().ConvertFromString(c); b.Freeze(); return b; }
        static Color Mix(Color a, Color b, double t) { return Color.FromRgb((byte)(a.R + (b.R - a.R) * t), (byte)(a.G + (b.G - a.G) * t), (byte)(a.B + (b.B - a.B) * t)); }

        // Vidro escuro com um fio de luz em volta, igual aos ícones de dentro do jogo.
        static Brush Glass(Color c, double on)
        {
            var b = new LinearGradientBrush(Mix(Color.FromRgb(24, 27, 44), c, on), Mix(Color.FromRgb(9, 10, 20), c, on * 0.34), 90); b.Freeze(); return b;
        }

        static Brush Rim(Color c) { var b = new SolidColorBrush(Mix(c, Colors.White, 0.2)); b.Freeze(); return b; }
        static Brush Pale(Color c) { var b = new SolidColorBrush(Mix(c, Colors.White, 0.8)); b.Freeze(); return b; }

        // ---- controle: nome usado pelo SDL -> desenho
        public static FrameworkElement Pad(string id, bool xbox)
        {
            switch (id)
            {
                case "FaceSouth": return xbox ? Letter("A", "#62DE56") : Symbol("M7,7 L17,17 M17,7 L7,17", "#6CA0FF");
                case "FaceEast": return xbox ? Letter("B", "#FF4846") : Symbol("M12,6 A6,6 0 1 1 11.99,6 Z", "#FF545C");
                case "FaceWest": return xbox ? Letter("X", "#4096FF") : Symbol("M7,7 H17 V17 H7 Z", "#FF78CD");
                case "FaceNorth": return xbox ? Letter("Y", "#FFCE32") : Symbol("M12,5.5 L18,16.2 H6 Z", "#46E2AA");
                case "LeftShoulder": return Shoulder(xbox ? "LB" : "L1", "M4,21 V10 Q4,3 12,3 H32 Q36,3 36,7 V21 Z");
                case "RightShoulder": return Shoulder(xbox ? "RB" : "R1", "M36,21 V10 Q36,3 28,3 H8 Q4,3 4,7 V21 Z");
                case "+LeftTrigger": return Shoulder(xbox ? "LT" : "L2", "M7,23 Q4,23 4,19 Q4,1 20,1 H29 Q33,1 33,5 V19 Q33,23 29,23 Z");
                case "+RightTrigger": return Shoulder(xbox ? "RT" : "R2", "M33,23 Q36,23 36,19 Q36,1 20,1 H11 Q7,1 7,5 V19 Q7,23 11,23 Z");
                case "LeftStick": return Stick(xbox ? "LS" : "L3");
                case "RightStick": return Stick(xbox ? "RS" : "R3");
                case "Start": return xbox ? Small("M7.5,8.5 H16.5 M7.5,12 H16.5 M7.5,15.5 H16.5", true) : Small("M8,9 H16 M8,12 H16 M8,15 H16", false);
                case "Back": return xbox ? Small("M7,7 H13.5 V13 H7 Z M10.5,13 V16.5 H17 V10.5 H13.5", true) : Small("M12,8 V13 M8,9.5 L9.8,13.5 M16,9.5 L14.2,13.5", false);
                case "DPadUp": return Cross("M9,2 H15 V9 L12,12 L9,9 Z");
                case "DPadDown": return Cross("M9,22 H15 V15 L12,12 L9,15 Z");
                case "DPadLeft": return Cross("M2,9 V15 H9 L12,12 L9,9 Z");
                case "DPadRight": return Cross("M22,9 V15 H15 L12,12 L15,9 Z");
            }
            return Text(PadProfile.PadLabel(id, xbox), 13, Ink);
        }

        // ---- teclado: tecla com o nome gravado nela
        public static FrameworkElement Key(string key)
        {
            if (key == "") return Text("—", 13, Ink);
            string arrow = key == "Up" ? "M5,0 L10,6 H0 Z" : key == "Down" ? "M0,0 H10 L5,6 Z" : key == "Left" ? "M0,5 L6,0 V10 Z" : key == "Right" ? "M0,0 L6,5 L0,10 Z" : null;
            FrameworkElement face;
            if (arrow != null) face = new Path { Data = Geometry.Parse(arrow), Fill = Ink, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
            else face = Text(PadProfile.KeyLabel(key), key.Length > 1 ? 12 : 14, Ink);
            var body = new Grid(); body.Children.Add(face);
            body.Children.Add(new Rectangle { Width = 9, Height = 1.4, Fill = Rim(Silver), VerticalAlignment = VerticalAlignment.Bottom, HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, 0, 0, 1) });
            // A tecla é inclinada, como tudo no jogo; o nome fica em pé.
            var lean = new SkewTransform(-8, 0); face.RenderTransformOrigin = new Point(0.5, 0.5); face.RenderTransform = new SkewTransform(8, 0);
            return new Border
            {
                Height = 23, MinWidth = 27, Padding = new Thickness(key.Length > 1 && arrow == null ? 9 : 4, 0, key.Length > 1 && arrow == null ? 9 : 4, 0),
                Background = Glass(Silver, 0.17), BorderBrush = Rim(Silver), BorderThickness = new Thickness(1.4), CornerRadius = new CornerRadius(4), Child = body,
                RenderTransformOrigin = new Point(0.5, 0.5), RenderTransform = lean,
                HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center
            };
        }

        // ---- peças
        static Grid Canvas24(double width)
        {
            return new Grid { Width = width, Height = 24, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
        }

        static TextBlock Text(string s, double size, Brush color)
        {
            return new TextBlock { Text = s, FontFamily = Font, FontWeight = FontWeights.Bold, FontSize = size, Foreground = color, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
        }

        static Path Line(string data, Brush color, double thick)
        {
            return new Path { Data = Geometry.Parse(data), Stroke = color, StrokeThickness = thick, StrokeStartLineCap = PenLineCap.Round, StrokeEndLineCap = PenLineCap.Round, StrokeLineJoin = PenLineJoin.Round };
        }

        static Grid Round(string color)
        {
            var c = (Color)ColorConverter.ConvertFromString(color); Grid g = Canvas24(24);
            g.Children.Add(new Ellipse { Fill = Glass(c, 0.34), Stroke = Rim(c), StrokeThickness = 1.6 });
            return g;
        }

        static FrameworkElement Letter(string s, string color)
        {
            Grid g = Round(color);
            g.Children.Add(Text(s, 14, Pale((Color)ColorConverter.ConvertFromString(color))));
            return g;
        }

        static FrameworkElement Symbol(string data, string color)
        {
            Grid g = Round(color);
            Path sign = Line(data, Pale((Color)ColorConverter.ConvertFromString(color)), 2.2); sign.RenderTransformOrigin = new Point(0, 0); sign.RenderTransform = new ScaleTransform(0.84, 0.84, 12, 12); g.Children.Add(sign);
            return g;
        }

        static FrameworkElement Shoulder(string s, string shape)
        {
            Grid g = Canvas24(40);
            g.Children.Add(new Path { Data = Geometry.Parse(shape), Fill = Glass(Silver, 0.17), Stroke = Rim(Silver), StrokeThickness = 1.4 });
            TextBlock t = Text(s, 13, Ink); t.Margin = new Thickness(0, 1, 0, 0); g.Children.Add(t);
            return g;
        }

        static FrameworkElement Stick(string s)
        {
            Grid g = Canvas24(26); g.Height = 26;
            g.Children.Add(new Ellipse { Fill = Glass(Silver, 0.17), Stroke = Rim(Silver), StrokeThickness = 1.6 });
            g.Children.Add(new Ellipse { Stroke = Edge, StrokeThickness = 1, Margin = new Thickness(3.4) });
            g.Children.Add(Text(s, 11, Ink));
            return g;
        }

        static FrameworkElement Small(string data, bool round)
        {
            Grid g = Canvas24(24);
            if (round) g.Children.Add(new Ellipse { Fill = Glass(Silver, 0.17), Stroke = Rim(Silver), StrokeThickness = 1.4 });
            else g.Children.Add(new Rectangle { Fill = Glass(Silver, 0.17), Stroke = Rim(Silver), StrokeThickness = 1.4, RadiusX = 7, RadiusY = 7, Margin = new Thickness(3, 3, 3, 3) });
            g.Children.Add(Line(data, Ink, 1.6));
            return g;
        }

        static FrameworkElement Cross(string arm)
        {
            Grid g = Canvas24(24);
            g.Children.Add(new Path { Data = Geometry.Parse("M9,2 H15 V9 H22 V15 H15 V22 H9 V15 H2 V9 H9 Z"), Fill = Glass(Silver, 0.17), Stroke = Rim(Silver), StrokeThickness = 1.3, StrokeLineJoin = PenLineJoin.Round });
            g.Children.Add(new Path { Data = Geometry.Parse(arm), Fill = Hex("#FF4A4E") });
            return g;
        }
    }
}