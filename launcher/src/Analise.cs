using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;

namespace Largada
{
    // O que o teste rápido (SpeedRacer.exe --medir) contou sobre este PC, e a configuração que ele pede.
    public class PcReport
    {
        readonly Dictionary<string, string> all = new Dictionary<string, string>();
        public PcReport(string text)
        {
            foreach (string line in text.Split('\n'))
            {
                int eq = line.IndexOf('=');
                if (eq > 0) all[line.Substring(0, eq)] = line.Substring(eq + 1).Trim();
            }
        }
        public string Text(string key) { string v; return all.TryGetValue(key, out v) ? v : null; }
        public double Number(string key) { double d; return double.TryParse(Text(key), NumberStyles.Float, CultureInfo.InvariantCulture, out d) ? d : 0; }
        public bool Finished { get { return Text("pronto") != null; } }
        public bool NoCard { get { return Text("erro") != null; } }

        // Medido no PC em que o jogo foi feito: o desenho do teste leva 5,5 ms, a corrida mais pesada (8 carros, chuva) 8,2 ms;
        // a conta do processador leva 21,9 ms, a parte dele na corrida 5,5 ms.
        double Pixels
        {
            get
            {
                string size = Text("tela") ?? ""; int x = size.IndexOf('x'); double w, h;
                return x > 0 && double.TryParse(size.Substring(0, x), out w) && double.TryParse(size.Substring(x + 1), out h) ? w * h : 1920.0 * 1080;
            }
        }
        double Card(int samples)
        {
            double most = 8.2 * Number("quadro8") / 5.5;
            return most * (0.32 + 0.085 * samples) + 0.3 * most / 8.2 * Math.Max(0, Pixels / (1920.0 * 1080) - 1);
        }
        double Processor { get { double threads = Number("nucleos"); return 5.5 * Number("cpu") / 21.9 * (threads <= 2 ? 2 : threads <= 4 ? 1.35 : 1); } }

        public int Rate { get; private set; }
        public int Samples { get; private set; }
        public double Spare { get; private set; } // o que sobra do tempo de um quadro, em ms
        public bool ScreenHolds { get; private set; } // o monitor é que só mostra 60
        public string Verdict { get; private set; }

        public void Decide()
        {
            double top = Math.Max(Number("hz"), Number("hzmaximo"));
            ScreenHolds = top > 0 && top < 100;
            Rate = 60; Samples = 1;
            if (NoCard || Number("quadro8") <= 0) { Verdict = "Seu PC é mais simples: deixei tudo no leve para a corrida não travar."; return; }
            if (!ScreenHolds && Processor <= 8.6)
            {
                foreach (int n in new[] { 8, 4 }) if (Card(n) <= 7.8) { Rate = 120; Samples = n; break; }
                if (Rate == 60 && Card(2) <= 9.2) { Rate = 120; Samples = 2; } // sem os detalhes da pista ainda sobra um pouco
            }
            // Em 60 há o dobro do tempo por quadro: quem tem placa forte e monitor de 60 Hz ganha a imagem mais nítida que existe.
            if (Rate == 60)
                foreach (int n in new[] { 16, 8, 4, 2 }) if (Card(n) <= (n == 16 ? 13.9 : 14.5)) { Samples = n; break; }
            Spare = (Rate == 120 ? 7.8 : 14.5) - Card(Samples);
            Verdict = Rate == 120 ? (Samples == 8 ? "Seu PC é muito forte: 120 quadros por segundo com tudo no máximo." : Samples == 4 ? "Seu PC é forte: 120 quadros por segundo com tudo ligado."
                                   : "Seu PC é bom: 120 quadros por segundo, com a imagem um pouco mais leve.")
                    : Samples >= 4 ? "O melhor para o seu PC é 60 quadros por segundo, com a imagem caprichada." : Samples == 2 ? "O melhor para o seu PC é 60 quadros por segundo, com a imagem mais leve."
                    : "Seu PC é mais simples: deixei tudo no leve para a corrida não travar.";
        }

        // Os mesmos nomes das opções. A resolução fica no automático: começa no que o teste achou e o jogo continua cuidando na corrida.
        public string[] Values()
        {
            // Medido na corrida com chuva: os efeitos quase não pesam, os detalhes da pista pesam uns 4%, alisar as bordas no máximo 0,2 ms por tela de 1920x1080.
            bool weak = Samples == 1, some = !weak || Spare >= 1.5, full = Samples >= 4 || (!weak && Spare >= (Rate == 120 ? 0.9 : 2));
            string effects = full ? "100" : "50";
            return new[] { "Amostras", "0", "Quadros", Rate.ToString(), "Serrilhado", weak ? "1" : Samples >= 4 && Spare >= 0.2 * Pixels / (1920.0 * 1080) ? "3" : "2", "Realce", some ? "25" : "0", "Luzes", some ? "60" : "0",
                           "Reflexo", full ? "100" : some ? "60" : "0", "Velocidade", some ? "100" : "50", "Barreira", effects, "Batidas", effects, "Detalhes", full ? "100" : some ? "50" : "0", "TexturasNitidas", weak ? "false" : "true",
                           "Texturas", Number("video") > 0 && Number("video") < 2000 && Number("memoria") < 7500 ? "false" : "true", "VSync", "true", "Monitor", "true" };
        }
    }

    public partial class Launcher
    {
        string firstSamples; // com quantas amostras o automático começa, depois de analisar
        PcReport pcReport;
        bool firstTime, stopped;
        Process measuring;
        StackPanel findings;
        Button analyse;

        void AddAnalysis(StackPanel rows)
        {
            analyse = new Button { Background = Hex("#E3342F"), HorizontalAlignment = HorizontalAlignment.Left, MinWidth = 150, IsEnabled = Ready };
            AddRow(rows, "Analise minhas configurações", "Testa a placa de vídeo, o processador, a memória e o monitor e já deixa o jogo configurado para o seu PC, online e offline. Leva uns 6 segundos.", analyse);
            ToTop(rows);
            findings = new StackPanel { Margin = new Thickness(0, 0, 0, 10), Visibility = Visibility.Collapsed };
            rows.Children.Insert(1, findings);
            analyse.Click += delegate { Analyse(); };
            ShowFindings();
        }

        static string File_(string folder) { return Path.Combine(Path.Combine(folder, "cache"), "analise.txt"); }

        public void Analyse()
        {
            if (measuring != null || !Ready) return;
            firstTime = stopped = false;
            pcReport = null;
            if (pc.Running()) { Failed(); return; }
            string file = File_(pc.Folder);
            try
            {
                if (File.Exists(file)) File.Delete(file);
                measuring = Process.Start(new ProcessStartInfo(pc.Exe, "--medir") { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = pc.Folder });
            }
            catch (Exception) { measuring = null; }
            if (measuring == null) { Failed(); return; }
            int began = Environment.TickCount;
            var look = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(150) };
            look.Tick += delegate
            {
                bool over = measuring.HasExited;
                try
                {
                    using (var stream = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite)) pcReport = new PcReport(new StreamReader(stream, Encoding.UTF8).ReadToEnd());
                }
                catch (IOException) { }
                if (!over && Environment.TickCount - began > 60000) { try { measuring.Kill(); } catch (Exception) { } over = true; }
                if (!over) { ShowFindings(); return; }
                look.Stop();
                measuring.Dispose(); measuring = null;
                if (stopped) { pcReport = null; ShowFindings(); return; }
                if (pcReport == null || !pcReport.Finished) { pcReport = null; Failed(); return; }
                Configure();
            };
            look.Start();
            Say("Footer", L.T("Analisando..."), Dim);
            ShowFindings();
        }

        // Quem clica em Jogar no meio do teste quer jogar.
        void StopAnalysis()
        {
            if (measuring == null) return;
            stopped = true;
            try { measuring.Kill(); measuring.WaitForExit(2000); } catch (Exception) { }
        }

        void Failed() { ShowFindings(); Say("Footer", L.T("Não consegui fazer o teste. Feche o jogo e tente de novo."), Bad); }

        void Configure()
        {
            pcReport.Decide();
            string[] v = pcReport.Values();
            for (int i = 0; i < v.Length; i += 2) Array.Find(settings, delegate(Setting s) { return s.Key == v[i]; }).Value = v[i + 1];
            firstSamples = pcReport.Samples.ToString();
            bool saved = SaveAll(false);
            if (tab == "Video") { ShowOptions(); KeepFocus(); }
            if (saved) Say("Footer", L.T("Jogo configurado para o seu PC. Já está salvo."), Good);
        }

        void ShowFindings()
        {
            if (findings == null) return;
            analyse.Content = L.T(measuring != null ? "Analisando..." : pcReport != null ? "Analisar de novo" : "Analisar");
            analyse.IsEnabled = Ready && measuring == null;
            findings.Children.Clear();
            findings.Visibility = Vis(measuring != null || pcReport != null);
            if (measuring == null && pcReport == null) return;
            PcReport r = pcReport ?? new PcReport("");
            Finding("Processador", r.Text("processador"));
            string free = r.Text("memoria"); Finding("Memória", free == null ? null : Math.Round(r.Number("memoria") / 1024.0) + " GB");
            string size = (r.Text("tela") ?? "").Replace("x", " x ");
            Finding("Monitor", size == "" ? null : r.Number("hzmaximo") > r.Number("hz") + 1 ? L.F("{0}, em {1} Hz de até {2} Hz", size, r.Text("hz"), r.Text("hzmaximo")) : size + ", " + r.Text("hz") + " Hz");
            Finding("Placa de vídeo", r.NoCard ? "?" : r.Text("quadro8") != null || r.Finished ? r.Text("placa") : null);
            if (measuring != null || !r.Finished) return;
            Note(r.Verdict, Good, true);
            // O que ficou escolhido, com os mesmos nomes das opções.
            foreach (string key in new[] { "Quadros", "Amostras", "Serrilhado", "Detalhes", "Reflexo", "Luzes", "Batidas", "Texturas" })
            {
                Setting s = Array.Find(settings, delegate(Setting one) { return one.Key == key; });
                string value = key == "Amostras" ? L.F("Automática, começa em {0}x", r.Samples) : s.IsSwitch ? L.T(s.Value == "true" ? "Ligado" : "Desligado") : null;
                if (value == null) foreach (Choice o in s.Choices) if (o.Value == s.Value) { value = L.T(o.Label); int dot = value.IndexOf(" · "); if (dot > 0) value = value.Substring(0, dot); }
                Finding(key == "Texturas" ? "Texturas" : s.Title, value ?? s.Value);
            }
            if (r.NoCard) Note("A placa de vídeo não respondeu ao teste. Atualize o driver dela e analise de novo.", Warn, false);
            if (r.ScreenHolds) Note(L.F("Seu monitor mostra até {0} Hz, por isso ficou em 60.", r.Text("hzmaximo")), Dim, false);
            else if (r.Rate == 120 && r.Number("hz") + 1 < 120) Note(L.F("Seu monitor chega a {0} Hz, mas está em {1} Hz. Em tela cheia ou janela sem borda, o jogo muda sozinho na corrida.", r.Text("hzmaximo"), r.Text("hz")), Dim, false);
            if (r.Number("bateria") > 0) Note("O notebook está na bateria e fica mais lento assim. Ligue na tomada e analise de novo.", Warn, false);
            if (r.Number("livre") > 0 && r.Number("livre") < 1500) Note("Há pouca memória livre. Feche outros programas antes de jogar.", Warn, false);
            Note("Se uma corrida pesar, o jogo alivia a imagem sozinho para não travar.", Dim, false);
        }

        void Finding(string what, string found)
        {
            var g = new Grid { Margin = new Thickness(0, 3, 0, 3) };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(26) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(190) });
            g.ColumnDefinitions.Add(new ColumnDefinition());
            var mark = new System.Windows.Shapes.Path { Width = 16, Height = 16, StrokeThickness = 2.4, StrokeStartLineCap = PenLineCap.Round, StrokeEndLineCap = PenLineCap.Round, StrokeLineJoin = PenLineJoin.Round, HorizontalAlignment = HorizontalAlignment.Left,
                                                       Stroke = found != null ? Good : Dim, Data = Geometry.Parse(found != null ? "M2,8 L6.5,12.5 L14,3.5" : "M3,8 H3.1 M8,8 H8.1 M13,8 H13.1") };
            var name = new TextBlock { Text = L.T(what), Foreground = Dim }; var value = new TextBlock { Text = found ?? "", TextTrimming = TextTrimming.CharacterEllipsis };
            Grid.SetColumn(name, 1); Grid.SetColumn(value, 2);
            g.Children.Add(mark); g.Children.Add(name); g.Children.Add(value);
            findings.Children.Add(g);
        }

        void Note(string text, Brush color, bool strong)
        {
            findings.Children.Add(new TextBlock { Text = L.T(text), Foreground = color, FontSize = strong ? 16 : 13, FontWeight = strong ? FontWeights.SemiBold : FontWeights.Normal, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, strong ? 8 : 3, 0, strong ? 2 : 0) });
        }
    }
}
