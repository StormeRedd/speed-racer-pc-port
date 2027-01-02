using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Threading;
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

        public bool Busy { get { return Number("ocupado") >= 25 || Number("placaocupada") >= 25; } } // outro programa pesado aberto durante o teste

        double Pixels
        {
            get
            {
                string size = Text("tela") ?? ""; int x = size.IndexOf('x'); double w, h;
                return x > 0 && double.TryParse(size.Substring(0, x), out w) && double.TryParse(size.Substring(x + 1), out h) ? w * h : 1920.0 * 1080;
            }
        }

        // Medido no PC em que o jogo foi feito (RTX 5070, Ryzen 9 5900X), com 8 carros: a corrida pesa na placa um tanto de vezes o desenho do teste,
        // em cada nitidez, e o processador leva um tempo fixo por quadro. Os dois trabalham ao mesmo tempo: vale o mais lento, e um pouco do outro. (Conferido de 1x a 16x, com sol e com chuva: erra até 5%.)
        const double CardRain = 1.8, CardSun = 1.62, CpuSun = 0.905, CpuTest = 21.5;
        double Test(int samples)
        {
            double t = Number("quadro" + samples);
            return t > 0 ? t : samples == 16 ? Number("quadro8") * 2 : 0; // placa que nunca usaria 16x: não foi medida
        }
        // O tempo do processador por quadro: uma parte só ele faz sozinha, a outra se divide pelos núcleos (medido com 2, 4 e 12 núcleos).
        double Processor
        {
            get
            {
                double together = Number("juntos"), threads = Number("nucleos");
                if (together <= 0) together = Math.Min(7, Math.Max(1, threads * 0.8));
                return (4.9 + 10.1 / together) * Number("cpu") / CpuTest;
            }
        }
        // Quantos quadros por segundo este PC faz na corrida.
        public double Fps(int samples, bool rain)
        {
            double card = Test(samples) * (rain ? CardRain : CardSun) + 0.2 * Test(1) / 2.24 * Math.Max(0, Pixels / (1920.0 * 1080) - 1), cpu = Processor * (rain ? 1 : CpuSun);
            return card <= 0 ? 0 : 1000 / Math.Pow(Math.Pow(card, 3) + Math.Pow(cpu, 3), 1 / 3.0);
        }

        // As quatro pistas do espaço são maiores: o processador trabalha mais por quadro (medido nas quatro, com a tempestade de cada uma). A margem conta 12 carros.
        const double CpuSpace = 1.25, CardSpace = 1.7;
        public double Space(int samples)
        {
            double card = Test(samples) * CardSpace + 0.2 * Test(1) / 2.24 * Math.Max(0, Pixels / (1920.0 * 1080) - 1), cpu = Processor * CpuSpace;
            return card <= 0 ? 0 : 1000 / Math.Pow(Math.Pow(card, 3) + Math.Pow(cpu, 3), 1 / 3.0);
        }

        public bool ScreenHolds { get; private set; } // o monitor é que só mostra 60
        public Level[] Levels { get; private set; }
        public Level Best { get; private set; }

        public void Decide()
        {
            double top = Math.Max(Number("hz"), Number("hzmaximo"));
            ScreenHolds = top > 0 && top < 100;
            bool few = Number("video") > 0 && Number("video") < 2000 && Number("memoria") < 7500, measured = !NoCard && Number("quadro8") > 0;
            Levels = new[] {
                new Level("Fraco", "imagem leve", new[] { "Serrilhado", "1", "Realce", "0", "Luzes", "0", "Reflexo", "0", "Velocidade", "50", "Barreira", "50", "Batidas", "50", "Lente", "50", "Detalhes", "0", "TexturasNitidas", "false", "Texturas", few ? "false" : "true" }),
                new Level("Médio", "imagem boa", new[] { "Serrilhado", "2", "Realce", "25", "Luzes", "60", "Reflexo", "60", "Velocidade", "100", "Barreira", "100", "Batidas", "100", "Lente", "100", "Detalhes", "50", "TexturasNitidas", "true", "Texturas", few ? "false" : "true" }),
                new Level("Alto", "tudo ligado", new[] { "Serrilhado", "2", "Realce", "25", "Luzes", "60", "Reflexo", "100", "Velocidade", "100", "Barreira", "100", "Batidas", "100", "Lente", "100", "Detalhes", "100", "TexturasNitidas", "true", "Texturas", "true" }),
                new Level("Ultra", "tudo no máximo", new[] { "Serrilhado", "3", "Realce", "50", "Luzes", "100", "Reflexo", "150", "Velocidade", "150", "Barreira", "100", "Batidas", "100", "Lente", "160", "Detalhes", "100", "TexturasNitidas", "true", "Texturas", "true" }) };
            // Do mais nítido para o mais leve de cada nível: fica o primeiro que o PC segura na corrida mais pesada; se nenhum, o último.
            int[][] tries = { new[] { 60, 2, 60, 1, 30, 1 }, new[] { 120, 4, 120, 2, 60, 4, 60, 2 }, new[] { 120, 8, 120, 4, 60, 16, 60, 8, 60, 4 }, new[] { 120, 16, 120, 8 } };
            if (ScreenHolds) tries = new[] { tries[0], new[] { 60, 4, 60, 2 }, new[] { 60, 8, 60, 4 }, new[] { 60, 16 } };
            Best = Levels[0];
            for (int i = 0; i < Levels.Length; i++)
            {
                Level l = Levels[i];
                for (int k = 0; k < tries[i].Length && !l.Fits; k += 2)
                {
                    l.Rate = tries[i][k]; l.Samples = tries[i][k + 1];
                    l.Rain = Fps(l.Samples, true); l.Sun = Fps(l.Samples, false); l.Space = Space(l.Samples);
                    l.Fits = measured && l.Rain >= l.Rate * 1.04 && (l.Samples < 16 || Number("video") >= 5500);
                }
                if (l.Fits) Best = l;
            }
        }
    }

    // Um nível de imagem, e o que este PC faz com ele.
    public class Level
    {
        public string Name, Look;
        public int Rate, Samples;
        public double Rain, Sun, Space; // quadros por segundo que o PC consegue
        public bool Fits;
        readonly string[] picture;
        public Level(string name, string look, string[] values) { Name = name; Look = look; picture = values; }

        // Os mesmos nomes das opções. A resolução fica no automático: começa no que o teste achou e o jogo continua cuidando na corrida.
        public string[] Values()
        {
            // Só cabe na resolução do PS2: é o modo para PC fraco que dá conta, com 60 ou 30 quadros.
            var all = new List<string> { "Amostras", "0", "Quadros", Math.Max(60, Rate).ToString(), "VSync", "true", "Monitor", "true", "Leve", Samples == 1 ? Rate.ToString() : "0" };
            all.AddRange(picture);
            return all.ToArray();
        }
    }

    public partial class Launcher
    {
        string firstSamples; // com quantas amostras o automático começa, depois de analisar
        PcReport pcReport;
        bool firstTime, stopped, fresh; // fresh: acabou de baixar, ainda não escolheu nada
        Process measuring;
        StackPanel findings;
        Button analyse;

        void AddAnalysis(StackPanel rows)
        {
            analyse = new Button { Background = Hex("#E3342F"), HorizontalAlignment = HorizontalAlignment.Left, MinWidth = 150, IsEnabled = Ready };
            AddRow(rows, "Analise minhas configurações", "Testa a placa de vídeo, o processador, a memória e o monitor e mostra quantos quadros por segundo o seu PC faz em cada nível: fraco, médio, alto e ultra. Leva uns 10 segundos.", analyse);
            ToTop(rows);
            findings = new StackPanel { Margin = new Thickness(0, 0, 0, 10), Visibility = Visibility.Collapsed };
            rows.Children.Insert(1, findings);
            analyse.Click += delegate { Analyse(); };
            ShowFindings();
        }

        // A placa desenha o jogo? O próprio jogo responde, em cerca de um segundo, sem janela. Placa aprovada só é vista de novo quando o jogo muda.
        PcReport card;
        PcReport Weak { get { return pcReport != null && pcReport.Finished && pcReport.NoCard ? pcReport : card != null && card.Finished && card.Text("serve") == "0" ? card : null; } }
        bool askedCard, warnedCard;
        Process checking;

        static string CardText(PcReport r)
        {
            string name = r.Text("placa");
            return L.F("{0}: falta o Vulkan 1.3, que o jogo usa para desenhar. Atualize o driver no site da fabricante e abra o launcher de novo. Se este aviso continuar, a placa é antiga demais: o jogo abre, mas fica lento e não dá para correr.", string.IsNullOrEmpty(name) ? L.T("Placa de vídeo") : name)
                + (r.Text("fabricante") == "Intel" ? " " + L.T("Na Intel, os processadores da 6ª geração em diante costumam ter.") : "");
        }

        void ShowCard()
        {
            bool show = Weak != null && tab == "Game" && Get<Border>("NewVersion").Visibility != Visibility.Visible;
            if (show) Get<TextBlock>("WeakText").Text = CardText(Weak);
            Get<Border>("WeakCard").Visibility = Vis(show);
        }

        void CheckCard()
        {
            if (askedCard || pc.Problem() != null || pc.Running() || measuring != null) return;
            askedCard = true;
            Get<Border>("NewVersion").IsVisibleChanged += delegate { ShowCard(); }; // os dois avisos usam o mesmo lugar: a versão nova vem primeiro
            string exe = pc.Exe, folder = pc.Folder, file = Path.Combine(Path.Combine(folder, "cache"), "placa.txt");
            var t = new Thread(delegate()
            {
                PcReport found = null;
                try
                {
                    if (File.Exists(file) && File.GetLastWriteTimeUtc(file) > File.GetLastWriteTimeUtc(exe)) found = new PcReport(File.ReadAllText(file, Encoding.UTF8));
                    if (found == null || found.Text("serve") != "1")
                    {
                        found = null;
                        if (File.Exists(file)) File.Delete(file);
                        using (Process p = checking = Process.Start(new ProcessStartInfo(exe, "--placa") { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = folder }))
                            if (!p.WaitForExit(20000)) p.Kill();
                            else if (File.Exists(file)) found = new PcReport(File.ReadAllText(file, Encoding.UTF8));
                    }
                }
                catch (Exception) { } // sem resposta, não avisa nada
                checking = null;
                if (found != null) Window.Dispatcher.BeginInvoke((Action)delegate { card = found; ShowCard(); });
            });
            t.IsBackground = true; t.Start();
        }

        // Quem clica em Jogar no meio desta olhada quer jogar.
        void StopCardCheck()
        {
            Process p = checking;
            if (p == null) return;
            try { p.Kill(); p.WaitForExit(2000); } catch (Exception) { }
        }

        static string File_(string folder) { return Path.Combine(Path.Combine(folder, "cache"), "analise.txt"); }

        public void Analyse()
        {
            if (measuring != null || !Ready) return;
            fresh = firstTime; firstTime = stopped = false;
            pcReport = null;
            StopCardCheck();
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
                pcReport.Decide(); ShowCard();
                if (fresh) Configure(pcReport.Best);
                else { ShowFindings(); Say("Footer", L.T("Pronto. Suas opções continuam iguais: clique em Usar no nível que você quiser."), Good); }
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

        bool Uses(Level l)
        {
            string[] v = l.Values();
            for (int i = 0; i < v.Length; i += 2) if (Array.Find(settings, delegate(Setting s) { return s.Key == v[i]; }).Value != v[i + 1]) return false;
            return firstSamples == l.Samples.ToString();
        }

        void Configure(Level l)
        {
            string[] v = l.Values();
            for (int i = 0; i < v.Length; i += 2) Array.Find(settings, delegate(Setting s) { return s.Key == v[i]; }).Value = v[i + 1];
            firstSamples = l.Samples.ToString();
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
            Finding("Placa de vídeo", r.NoCard ? (string.IsNullOrEmpty(r.Text("placa")) ? "?" : r.Text("placa")) : r.Text("quadro8") != null || r.Finished ? r.Text("placa") : null);
            if (measuring != null || !r.Finished) return;
            if (r.NoCard) { Note("Esta placa de vídeo não roda o jogo", Warn, true); Note(CardText(r), Warn, false); return; }
            Note(L.F("Seu PC é de nível {0}.", L.T(r.Best.Name)), Good, true);
            for (int i = r.Levels.Length - 1; i >= 0; i--) LevelRow(r.Levels[i], r.Levels[i] == r.Best);
            if (r.ScreenHolds) Note(L.F("Seu monitor mostra até {0} Hz, por isso ficou em 60.", r.Text("hzmaximo")), Dim, false);
            else if (r.Best.Rate == 120 && r.Number("hz") + 1 < 120) Note(L.F("Seu monitor chega a {0} Hz, mas está em {1} Hz. Em tela cheia ou janela sem borda, o jogo muda sozinho na corrida.", r.Text("hzmaximo"), r.Text("hz")), Dim, false);
            if (r.Busy) Note(L.F("Outros programas estão usando {0}% do processador e {1}% da placa de vídeo, e isso baixa as contas. Feche tudo e analise de novo.", r.Text("ocupado"), r.Text("placaocupada")), Warn, true);
            if (r.Number("bateria") > 0) Note("O notebook está na bateria e fica mais lento assim. Ligue na tomada e analise de novo.", Warn, false);
            if (r.Number("livre") > 0 && r.Number("livre") < 1500) Note("Há pouca memória livre. Feche outros programas antes de jogar.", Warn, false);
            Note("Se uma corrida pesar, o jogo alivia a imagem sozinho para não travar.", Dim, false);
        }

        // Uma linha por nível: o que ele usa, quantos quadros este PC faz e o botão para usar.
        void LevelRow(Level l, bool best)
        {
            var g = new Grid { Margin = new Thickness(0, 7, 0, 7) };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(84) });
            g.ColumnDefinitions.Add(new ColumnDefinition());
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(128) });
            var name = new TextBlock { Text = L.T(l.Name), FontWeight = FontWeights.Bold, FontSize = 16, Foreground = best ? Good : l.Fits ? Ink : Dim, VerticalAlignment = VerticalAlignment.Center };
            var text = new StackPanel { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 12, 0) };
            text.Children.Add(new TextBlock { Text = L.F("{0} FPS, resolução {1}x, {2}", l.Rate, l.Samples, L.T(l.Look)) + (best ? " · " + L.T("o melhor para o seu PC") : ""), TextWrapping = TextWrapping.Wrap });
            text.Children.Add(new TextBlock { Text = L.F(l.Fits || best ? "Seu PC faz uns {0} FPS com sol e {1} na chuva forte." : "Pesado: seu PC faz uns {0} FPS com sol e {1} na chuva forte.", Round(l.Sun), Round(l.Rain)), Foreground = l.Fits || best ? Dim : Warn, FontSize = 13, TextWrapping = TextWrapping.Wrap });
            if (l.Space > 0) text.Children.Add(new TextBlock { Text = L.F("Nas pistas do espaço, perto de {0} FPS.", Round(l.Space)), Foreground = Dim, FontSize = 13, TextWrapping = TextWrapping.Wrap });
            bool now = Uses(l);
            var use = new Button { Content = L.T(now ? "Em uso" : "Usar"), IsEnabled = !now, MinWidth = 100, HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Center };
            if (best && !now) use.Background = Hex("#E3342F");
            System.Windows.Automation.AutomationProperties.SetName(use, L.T("Usar") + " " + L.T(l.Name));
            use.Click += delegate { Configure(l); ShowFindings(); };
            Grid.SetColumn(text, 1); Grid.SetColumn(use, 2);
            g.Children.Add(name); g.Children.Add(text); g.Children.Add(use);
            findings.Children.Add(new Border { BorderBrush = Line, BorderThickness = new Thickness(0, 1, 0, 0), Child = g });
        }
        static int Round(double fps) { return (int)Math.Round(fps / 5) * 5; }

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
