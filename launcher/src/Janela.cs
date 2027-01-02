// Janela do launcher. O desenho fica em Janela.xaml.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

[assembly: AssemblyTitle("Speed Racer (launcher não oficial)")]
[assembly: AssemblyVersion("0.3.0.0")]

namespace Largada
{
    public partial class Launcher
    {
        static readonly Brush Ink = Hex("#EEF1F7"), Dim = Hex("#A9B4C9"), Good = Hex("#68D391"), Bad = Hex("#FF8F8F"), Warn = Hex("#FFB066");
        static readonly Brush Field = Hex("#1C2740"), Lit = Hex("#1F6F6E"), Listening = Hex("#8A4A16"), Line = Hex("#22304D");

        public readonly Window Window;
        readonly string home = Path.GetDirectoryName(typeof(Launcher).Assembly.Location);
        Setting[] settings = Setting.All();
        readonly PadProfile profile = new PadProfile();
        readonly PadReader reader = new PadReader();
        readonly DispatcherTimer timer = new DispatcherTimer();
        readonly Dictionary<string, Button> bindButtons = new Dictionary<string, Button>();
        HashSet<string> before = new HashSet<string>();
        IsoReport report;
        readonly PcGame pc;
        TextureDownload download;
        Update update;
        bool downloading, updating, newer, newTextures;
        public static string Restart; // programa que abre depois que este fechar
        string texturesOff = ""; // pacotes desmarcados, separados por "|"
        string iso = "", tab = "Game", capturing;
        string screen = "cheia"; // cheia, sembordas ou janela
        bool importing, keysMode, xboxNames, filling, padDirty;
        int ticket;

        static Brush Hex(string c) { var b = (Brush)new BrushConverter().ConvertFromString(c); b.Freeze(); return b; }
        T Get<T>(string name) where T : class { return (T)Window.FindName(name); }
        string ConfigPath { get { return Path.Combine(home, "largada.ini"); } }
        bool Ready { get { return report != null && report.Ok; } }

        public Launcher()
        {
            using (Stream s = typeof(Launcher).Assembly.GetManifestResourceStream("Largada.Janela.xaml"))
                Window = (Window)XamlReader.Load(s);
            pc = new PcGame(home); firstTime = !File.Exists(pc.Config);
            L.Start(pc.Folder);
            words = L.Fixed(Window);
            foreach (Action word in words) word();

            cover = Picture("capa.png", 0);
            BitmapSource logo = Picture("logo.png", 0), emblem = Emblema(Path.Combine(home, "imagens", "logo.png"));
            Window.Icon = emblem;
            Get<Image>("Cover").Source = cover;
            Get<Image>("Logo").Source = logo ?? emblem;

            Get<Grid>("Bar").MouseLeftButtonDown += delegate { Window.DragMove(); };
            Get<Button>("Min").Click += delegate { Window.WindowState = WindowState.Minimized; };
            Get<Button>("Quit").Click += delegate { Window.Close(); };
            Get<Button>("Community").Click += delegate { OpenPage("https://discord.gg/kWzFeQhVzG"); };
            Get<Button>("PickIso").Click += delegate { Browse(L.T("Escolha a ISO do jogo"), L.T("Imagem de disco") + " (*.iso)|*.iso", SetIso); };
            Get<Button>("Save").Click += delegate { SaveAll(true); };
            Get<Button>("Play").Click += delegate { Play(); };
            download = new TextureDownload(pc.Folder);
            Get<Button>("TexGet").Click += delegate { if (!downloading) { pressed = Environment.TickCount; DownloadPack(); } else if (!TwoClicks()) download.Cancel(); };
            Get<Button>("GetNew").Click += delegate { if (newTextures) { Get<RadioButton>("NavTextures").IsChecked = true; pressed = Environment.TickCount; DownloadPack(); } else if (!updating) { pressed = Environment.TickCount; GetUpdate(); } else if (!TwoClicks()) update.File.Cancel(); };
            Get<Button>("TexZip").Click += delegate { Browse(L.T("Escolha o pacote de texturas"), L.T("Pacote de texturas") + " (*.zip)|*.zip", ImportPack); };
            Get<Button>("TexFolder").Click += delegate { BrowseFolder(); };
            Get<Button>("TexOpen").Click += delegate { OpenFolder(Inbox); };
            Get<Button>("TexDumps").Click += delegate { OpenFolder(Path.Combine(home, "texturas-extraidas")); };
            Get<Button>("Restore").Click += delegate { Restore(); };
            Get<Button>("PadReset").Click += delegate { profile.Reset(); PadChanged(); ShowPads(); };
            foreach (string t in Tabs)
            {
                string name = t;
                Get<RadioButton>("Nav" + t).Checked += delegate { ShowTab(name); };
            }
            Get<RadioButton>("ModePad").Checked += delegate { keysMode = false; ShowPads(); };
            Get<RadioButton>("ModeKeys").Checked += delegate { keysMode = true; ShowPads(); };
            Get<RadioButton>("StyleXbox").Checked += delegate { xboxNames = true; ShowPads(); };
            Get<RadioButton>("StylePs").Checked += delegate { xboxNames = false; ShowPads(); };
            CheckBox rumble = Get<CheckBox>("PadRumble");
            rumble.Click += delegate { profile.Vibration = rumble.IsChecked == true; PadChanged(); };
            ComboBox pick = Get<ComboBox>("PadPick"), dead = Get<ComboBox>("PadDead");
            pick.SelectionChanged += delegate { if (!filling && pick.SelectedIndex >= 0) { profile.PadIndex = pick.SelectedIndex; PadChanged(); } };
            dead.SelectionChanged += delegate { if (!filling && dead.SelectedItem != null) { profile.Deadzone = ((Choice)dead.SelectedItem).Value; PadChanged(); } };
            Window.PreviewKeyDown += OnKey;
            Window.Deactivated += delegate { StopCapture(null); };
            Window.Closed += delegate { timer.Stop(); reader.Dispose(); download.Cancel(); if (update.File != null) update.File.Cancel(); }; // o que já baixou fica guardado
            timer.Interval = TimeSpan.FromMilliseconds(16);
            timer.Tick += delegate { Tick(); };

            try { Directory.CreateDirectory(Inbox); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { } // pasta protegida: ainda dá para adicionar pelos botões
            Window.Activated += delegate { if (L.Reload() || retell) Retell(); RefreshTextures(); };
            WatchPad(Window);
            Window.Closing += OnClosing;
            Fit(SystemParameters.WorkArea.Width, SystemParameters.WorkArea.Height);

            update = new Update(home);
            bool updated = update.Finish();
            if (updated || update.Installed.Length == 0) update = new Update(home); // a troca pode ter voltado atrás
            TellVersion();
            Window.Loaded += delegate { if (updated) Say("Footer", L.F("Atualizado para a versão {0}.", update.Installed), Good); LookForUpdate(); };

            var cfg = new Ini(ConfigPath);
            screen = cfg.Get("Largada", "Tela") ?? (cfg.Get("Largada", "TelaCheia") == "false" ? "janela" : "cheia"); // TelaCheia: até a versão 1.0
            if (screen != "sembordas" && screen != "janela") screen = "cheia";
            xboxNames = cfg.Get("Largada", "NomesXbox") == "true";
            texturesOff = cfg.Get("Largada", "TexturasDesligadas") ?? "";
            TellPc();
            ComboBox language = Get<ComboBox>("Language");
            foreach (string l in L.Names) language.Items.Add(l);
            language.SelectedIndex = L.Now;
            language.SelectionChanged += delegate { if (language.SelectedIndex >= 0 && language.SelectedIndex != L.Now) { L.Choose(language.SelectedIndex); Window.Dispatcher.BeginInvoke((Action)Retell); } };
            Get<RadioButton>("ModePad").IsChecked = true;
            Get<RadioButton>(xboxNames ? "StyleXbox" : "StylePs").IsChecked = true;
            Get<RadioButton>("NavGame").IsChecked = true;
            Enable();
            string saved = cfg.Get("Largada", "Iso");
            if (!string.IsNullOrEmpty(saved)) Window.Loaded += delegate { SetIso(saved); };
        }

        // ---- idioma
        readonly List<Action> words; // os textos fixos da janela
        bool retell;

        // Troca todos os textos com a janela aberta, sem perder o que a pessoa mexeu e ainda não salvou.
        void Retell()
        {
            retell = false;
            foreach (Action word in words) word();
            Get<ComboBox>("Language").SelectedIndex = L.Now;
            TellVersion(); TellPc();
            if (newTextures) ShowTextureNews();
            else if (newer && !updating) TellUpdate();
            string path = iso; int mine = ticket;
            if (report != null && path.Length > 0)
            {
                var t = new Thread(delegate()
                {
                    IsoReport r = IsoReader.Analyze(path);
                    Window.Dispatcher.BeginInvoke((Action)delegate { if (mine == ticket) TellIso(r); });
                });
                t.IsBackground = true; t.Start();
            }
            if (Window.IsVisible) ShowTab(tab);
        }

        void TellVersion() { if (update.Installed.Length > 0) Get<TextBlock>("About").Text = L.F("Launcher não oficial · versão {0}", update.Installed); }
        void TellPc()
        {
            string wrong = pc.Problem(); TextBlock line = Get<TextBlock>("PcStatus"); // what is wrong with the game, or the words of the start when all is ready
            Say("PcStatus", wrong ?? (Ready ? L.T("Tudo pronto. É só acelerar!") : ""), wrong != null ? Bad : Brushes.White);
            line.FontStyle = wrong != null ? FontStyles.Normal : FontStyles.Italic; line.FontSize = wrong != null ? 14 : 18; line.Visibility = line.Text.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
            if (report == null && iso.Length == 0) Say("IsoStatus", L.T("Clique em Procurar e escolha a ISO do jogo, versão americana."), Dim);
        }
        void TellUpdate() { Get<TextBlock>("NewTitle").Text = L.F("Atualização disponível · versão {0}", update.Latest); Say("NewText", NewsText(), Dim); }
        void TellIso(IsoReport r)
        {
            Say("IsoStatus", r.Message, !r.Ok ? Bad : r.KnownVersion ? Good : Warn);
            Say("IsoDetail", r.Ok ? "Speed Racer · " + r.Serial + " · " + r.Video + " · " + L.F("versão {0}", r.Crc) + " · " + L.F("{0} arquivos", r.Files) : "", Dim);
            TellPc();
        }

        // Em telas pequenas ou com zoom alto do Windows, encolhe a janela inteira para caber.
        public void Fit(double width, double height)
        {
            double k = Math.Min(1, Math.Min(width / 1200, height / 740));
            Window.Width = 1200 * k; Window.Height = 740 * k;
            ((FrameworkElement)Window.Content).LayoutTransform = new ScaleTransform(k, k);
        }

        public bool AskOnClose;
        void OnClosing(object sender, System.ComponentModel.CancelEventArgs e)
        {
            if (!AskOnClose || !Pending()) return;
            MessageBoxResult r = MessageBox.Show(Window, L.T("Salvar os ajustes antes de fechar?"), "Speed Racer", MessageBoxButton.YesNoCancel, MessageBoxImage.Question);
            e.Cancel = r == MessageBoxResult.Cancel || (r == MessageBoxResult.Yes && !SaveAll(false));
        }

        // ---- imagens
        BitmapSource cover;
        readonly Dictionary<string, BitmapSource> art = new Dictionary<string, BitmapSource>();

        // Cada aba pode ter a sua foto em imagens\fundo-<aba>.jpg; sem ela, o fundo é a capa.
        void ShowArt()
        {
            BitmapSource b;
            if (!art.TryGetValue(tab, out b))
            {
                string name = tab == "Video" || tab == "Weak" ? "video" : tab == "Pads" ? "controles" : tab == "Textures" ? "texturas" : tab == "Extras" ? "extras" : "jogo";
                art[tab] = b = Picture("fundo-" + name + ".jpg", 1920) ?? cover;
            }
            Image i = Get<Image>("Art");
            if (i.Source == b) return;
            i.Source = b;
            // Empurra a foto para o lado livre da janela, para o painel não cobrir o assunto; a borda esquerda some no escuro.
            double shift = b == cover ? -58 : tab == "Pads" ? 420 : tab == "Video" || tab == "Weak" ? 330 : tab == "Extras" ? 400 : tab == "Textures" ? 110 : -58;
            Canvas.SetLeft(i, shift);
            i.OpacityMask = shift > 0 ? new LinearGradientBrush(Colors.Transparent, Colors.Black, new Point(0, 0), new Point(0.35, 0)) : null;
            if (SystemParameters.ClientAreaAnimation)
                i.BeginAnimation(UIElement.OpacityProperty, new System.Windows.Media.Animation.DoubleAnimation(0.2, 1, TimeSpan.FromMilliseconds(260)));
        }

        BitmapSource Picture(string name, int width)
        {
            string path = Path.Combine(home, "imagens", name);
            try
            {
                if (!File.Exists(path)) return null;
                using (var m = new MemoryStream(File.ReadAllBytes(path)))
                {
                    var b = new BitmapImage();
                    b.BeginInit(); b.CacheOption = BitmapCacheOption.OnLoad; b.StreamSource = m;
                    if (width > 0) b.DecodePixelWidth = width; // fotos 4K não precisam ocupar a memória toda
                    b.EndInit(); b.Freeze();
                    return b;
                }
            }
            catch (IOException) { return null; }
            catch (UnauthorizedAccessException) { return null; }
            catch (NotSupportedException) { return null; } // não é uma imagem
            catch (FileFormatException) { return null; }
        }

        static BitmapSource Emblema(string imagePath)
        {
            using (var m = new MemoryStream())
            using (System.Drawing.Bitmap b = Emblem.Square(imagePath, 256))
            {
                b.Save(m, System.Drawing.Imaging.ImageFormat.Png);
                m.Position = 0;
                return BitmapFrame.Create(m, BitmapCreateOptions.None, BitmapCacheOption.OnLoad);
            }
        }

        // ---- navegação
        public void ShowTab(string name)
        {
            StopCapture(null);
            tab = name;
            Say("Footer", "", Dim);
            ShowArt();
            Get<Image>("Cover").Visibility = Vis(name == "Game");
            Get<Border>("NewVersion").Visibility = Vis(name == "Game" && (newer || newTextures));
            CheckCard(); ShowCard();
            Get<StackPanel>("PageGame").Visibility = Vis(name == "Game");
            Get<DockPanel>("PageOptions").Visibility = Vis(name == "Video" || name == "Sound" || name == "Extras" || name == "Weak");
            Get<DockPanel>("PagePads").Visibility = Vis(name == "Pads");
            Get<DockPanel>("PageTextures").Visibility = Vis(name == "Textures");
            if (name == "Video" || name == "Sound" || name == "Extras" || name == "Weak") ShowOptions();
            if (name == "Textures") ShowTextures();
            if (name == "Pads")
            {
                if (!StartPad()) Say("Footer", L.T("Não consegui ler o controle por aqui. O teclado continua disponível."), Warn);
                reader.Poll();
                ShowPads();
            }
        }

        static Visibility Vis(bool on) { return on ? Visibility.Visible : Visibility.Collapsed; }
        void Say(string label, string text, Brush color) { TextBlock t = Get<TextBlock>(label); t.Text = text; t.Foreground = color; }

        void ShowOptions()
        {
            Get<TextBlock>("OptTitle").Text = L.T(SectionName(tab));
            Get<TextBlock>("OptSub").Text = L.T(Ready ? "No jogo, F1 abre estes ajustes. Eles valem na hora." : "Escolha a ISO na seção Jogo para liberar estas opções.");
            StackPanel rows = Get<StackPanel>("Rows");
            afterPreset = delegate(string name)
            {
                if (tab != "Video") return;
                ShowOptions(); KeepFocus();
                Say("Footer", L.F("{0} na tela. Clique em Salvar ajustes para confirmar.", L.T(name)), Dim);
            };
            Get<ScrollViewer>("RowsScroll").ScrollToTop();
            presetBox = null;
            ShowCards(rows, tab, SaveConfig);
        }

        Preset[] presets = Preset.All();
        ComboBox presetBox;
        bool syncing;
        Action<string> afterPreset;

        static string SectionName(string section) { return section == "Video" ? "Vídeo" : section == "Sound" ? "Som" : section == "Pads" ? "Controles" : section == "Textures" ? "Texturas" : section == "Extras" ? "Extras" : section == "Weak" ? "PC fraco" : "Jogo"; }

        // Cada assunto no seu quadrado: título e as opções dele. "@tela" e "@pronta" não são ajustes do jogo, são daqui.
        static string[][] Cards(string section)
        {
            switch (section)
            {
                case "Video": return new[] {
                    new[] { "Tela", "@tela", "Quadros", "Formato", "VSync", "Monitor" },
                    new[] { "Qualidade da imagem", "@pronta", "Amostras", "Serrilhado", "Detalhes", "Realce", "Visual" },
                    new[] { "Efeitos", "Luzes", "Reflexo", "Velocidade", "Barreira", "Batidas" },
                    new[] { "Clima", "Chuva", "Lente" },
                    new[] { "Pistas do espaço", "Espaco", "Poeira", "Clarao", "NuvemPoeira" } };
                case "Sound": return new[] {
                    new[] { "Jogo", "Volume", "SomMusica", "SomJogo" },
                    new[] { "Clima", "SomChuva", "SomNeve" } };
                case "Weak": return new[] { new[] { "Imagem leve", "Leve", "Formato", "Texturas" } };
                case "Textures": return new[] { new[] { "Texturas", "Texturas", "TexturasNitidas", "Extrair" } };
                default: return new[] {
                    new[] { "Na tela", "Fps", "Icones" },
                    new[] { "Na corrida", "Desbloquear", "Fisica" } };
            }
        }

        // Estes só valem ao abrir o jogo: no F1 não aparecem.
        static readonly string[] OnlyAtStart = { "Extrair", "Visual", "Desbloquear", "Fisica" };

        void ShowCards(StackPanel rows, string section, Action screenChanged)
        {
            rows.Children.Clear();
            if (section == "Video" && Panel == null)
            {
                var own = new StackPanel(); AddAnalysis(own);
                ((Border)own.Children[0]).BorderThickness = new Thickness(0);
                Card(rows, "Seu PC", own);
            }
            if (section == "Video" && Array.Find(settings, delegate(Setting s) { return s.Key == "Leve"; }).Value != "0" && Ready)
                rows.Children.Add(Note(L.T("O modo para PC fraco está ligado. Enquanto isso, a maioria destas opções não muda a imagem.")));
            foreach (string[] card in Cards(section))
            {
                var inside = new StackPanel();
                for (int i = 1; i < card.Length; i++)
                {
                    string key = card[i];
                    if (key == "@tela") AddScreen(inside, screenChanged);
                    else if (key == "@pronta") AddPresets(inside);
                    else if (Panel == null || Array.IndexOf(OnlyAtStart, key) < 0) AddSettings(inside, delegate(Setting s) { return s.Key == key; });
                }
                if (inside.Children.Count == 0) continue;
                ((Border)inside.Children[0]).BorderThickness = new Thickness(0);
                Card(rows, card[0], inside);
            }
        }

        static void Card(StackPanel rows, string title, UIElement inside)
        {
            var head = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 0, 2) };
            head.Children.Add(new System.Windows.Shapes.Rectangle { Width = 14, Height = 4, Fill = Hex("#E3342F"), VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 1, 9, 0), RenderTransform = new SkewTransform(-35, 0) });
            head.Children.Add(new TextBlock { Text = L.T(title), FontFamily = new FontFamily("Bahnschrift, Segoe UI"), FontSize = 16, Foreground = Hex("#C3CBDA") });
            var all = new StackPanel(); all.Children.Add(head); all.Children.Add(inside);
            rows.Children.Add(new Border { Background = Hex("#FF121A2C"), BorderBrush = Hex("#1FFFFFFF"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(12), Padding = new Thickness(18, 12, 18, 6), Margin = new Thickness(0, 0, 0, 12), Child = all });
        }

        void AddPresets(StackPanel rows)
        {
            var box = new ComboBox { IsEnabled = Ready };
            box.Items.Add(L.T("Personalizada"));
            foreach (Preset p in presets) box.Items.Add(L.T(p.Name));
            AddRow(rows, "Qualidade pronta", "Ajusta resolução, bordas e nitidez de uma vez.", box);
            presetBox = box;
            SyncPreset();
            box.SelectionChanged += delegate
            {
                if (syncing || box.SelectedIndex < 1) return;
                Preset p = presets[box.SelectedIndex - 1];
                p.Apply(settings);
                // Refaz a lista depois que o menu fechar, para mostrar os valores novos.
                Window.Dispatcher.BeginInvoke((Action)delegate { afterPreset(p.Name); });
            };
        }

        void SyncPreset()
        {
            NoteChange();
            if (presetBox == null) return;
            syncing = true;
            presetBox.SelectedIndex = Ready ? 1 + Array.FindIndex(presets, delegate(Preset p) { return p.Matches(settings); }) : 0;
            syncing = false;
        }

        void AddSettings(StackPanel rows, Predicate<Setting> show)
        {
            foreach (Setting item in settings)
            {
                if (!show(item)) continue;
                Setting s = item;
                FrameworkElement editor;
                if (s.IsSwitch) editor = Switch(s.Value == "true", delegate(bool on) { s.Value = on ? "true" : "false"; SyncPreset(); });
                else if (s.Most > 0) editor = Bar(s);
                else
                {
                    var box = new ComboBox();
                    foreach (Choice c in s.Choices) box.Items.Add(c);
                    int i = Array.FindIndex(s.Choices, delegate(Choice c) { return c.Value == s.Value; });
                    if (i < 0 && s.Value != null) i = box.Items.Add(new Plain(L.F("Atual: {0}", s.Value), s.Value));
                    box.SelectedIndex = i;
                    box.SelectionChanged += delegate { s.Value = ((Choice)box.SelectedItem).Value; SyncPreset(); };
                    editor = box;
                }
                editor.IsEnabled = Ready;
                if (s.Key == "Desbloquear") editor = Padlock((CheckBox)editor);
                AddRow(rows, s.Title, s.Help, editor);
            }
        }

        // Barra de arrastar: do mudo ao alto, de 5 em 5. A marca pequena é o normal, 100%.
        FrameworkElement Bar(Setting s)
        {
            int now; if (!int.TryParse(s.Value, out now)) now = 100;
            var bar = new Slider { Minimum = 0, Maximum = s.Most, Value = Math.Max(0, Math.Min(s.Most, now)), TickFrequency = 5, IsSnapToTickEnabled = true, SmallChange = 5, LargeChange = 10, IsMoveToPointEnabled = true, VerticalAlignment = VerticalAlignment.Center };
            var level = new TextBlock { Width = 60, TextAlignment = TextAlignment.Right, FontWeight = FontWeights.SemiBold, VerticalAlignment = VerticalAlignment.Center };
            Action show = delegate { level.Text = bar.Value < 1 ? L.T("Mudo") : (int)Math.Round(bar.Value) + "%"; level.Foreground = bar.Value < 1 ? Dim : Ink; };
            show();
            AutomationProperties.SetName(bar, L.T(s.Title));
            bar.ValueChanged += delegate { show(); s.Value = ((int)Math.Round(bar.Value)).ToString(); SoundSoon(); };
            // As setas de cima e de baixo andam pela lista, como nas outras opções.
            bar.PreviewKeyDown += delegate(object o, KeyEventArgs e)
            {
                if (e.Key != Key.Up && e.Key != Key.Down) return;
                e.Handled = true; bar.MoveFocus(new TraversalRequest(e.Key == Key.Up ? FocusNavigationDirection.Up : FocusNavigationDirection.Down));
            };
            var both = new DockPanel();
            DockPanel.SetDock(level, Dock.Right);
            both.Children.Add(level); both.Children.Add(bar);
            return both;
        }

        // Quem arrasta muda muitas vezes por segundo: grava dez vezes por segundo no máximo, e nunca perde a última.
        DispatcherTimer soundSoon;
        void SoundSoon()
        {
            if (soundSoon == null) { soundSoon = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(100) }; soundSoon.Tick += delegate { FlushSound(); }; }
            if (!soundSoon.IsEnabled) soundSoon.Start();
        }

        void FlushSound()
        {
            if (soundSoon == null || !soundSoon.IsEnabled) return;
            soundSoon.Stop(); SyncPreset();
        }

        // O cadeado abre e fecha junto com o botão.
        FrameworkElement Padlock(CheckBox box)
        {
            var lockIcon = new System.Windows.Shapes.Path { Width = 24, Height = 24, StrokeThickness = 2.4, StrokeStartLineCap = PenLineCap.Round, StrokeEndLineCap = PenLineCap.Round, StrokeLineJoin = PenLineJoin.Round, Margin = new Thickness(0, 0, 14, 0), VerticalAlignment = VerticalAlignment.Center };
            Action show = delegate
            {
                bool open = box.IsChecked == true;
                lockIcon.Data = Geometry.Parse("M4,11 H20 V22 H4 Z M12,15.5 V18 " + (open ? "M7.5,11 V6.5 A4.5,4.5 0 0 1 16.2,4.8" : "M7.5,11 V6.5 A4.5,4.5 0 0 1 16.5,6.5 V11"));
                lockIcon.Stroke = open ? Good : Dim;
            };
            show();
            box.Click += delegate { show(); };
            var both = new StackPanel { Orientation = Orientation.Horizontal };
            both.Children.Add(lockIcon); both.Children.Add(box);
            return both;
        }

        void AddScreen(StackPanel rows, Action changed)
        {
            var all = new[] { new Choice("Tela cheia", "cheia"), new Choice("Janela sem borda", "sembordas"), new Choice("Modo janela", "janela") };
            var box = new ComboBox();
            foreach (Choice c in all) box.Items.Add(c);
            box.SelectedIndex = Math.Max(0, Array.FindIndex(all, delegate(Choice c) { return c.Value == screen; }));
            box.SelectionChanged += delegate { screen = ((Choice)box.SelectedItem).Value; changed(); };
            AddRow(rows, "Modo de tela", "Janela sem borda ocupa a tela toda e deixa abrir outras janelas por cima. F11 troca para a janela.", box);
        }

        CheckBox Switch(bool on, Action<bool> changed)
        {
            var c = new CheckBox { Style = (Style)Window.FindResource("Switch"), IsChecked = on, Content = L.T(on ? "Ligado" : "Desligado"), HorizontalAlignment = HorizontalAlignment.Left };
            c.Click += delegate { bool v = c.IsChecked == true; c.Content = L.T(v ? "Ligado" : "Desligado"); changed(v); };
            return c;
        }

        static void ToTop(StackPanel rows)
        {
            UIElement last = rows.Children[rows.Children.Count - 1];
            rows.Children.Remove(last); rows.Children.Insert(0, last);
        }

        static void AddRow(StackPanel rows, string title, string help, FrameworkElement editor)
        {
            title = L.T(title); help = L.T(help);
            var g = new Grid { MinHeight = 66 };
            g.ColumnDefinitions.Add(new ColumnDefinition());
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(250) });
            var text = new StackPanel { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 8, 18, 8) };
            text.Children.Add(new TextBlock { Text = title, FontWeight = FontWeights.SemiBold, FontSize = 15 });
            text.Children.Add(new TextBlock { Text = help, Foreground = Dim, FontSize = 13, TextWrapping = TextWrapping.Wrap });
            editor.VerticalAlignment = VerticalAlignment.Center;
            AutomationProperties.SetName(editor, title);
            Grid.SetColumn(editor, 1);
            g.Children.Add(text); g.Children.Add(editor);
            rows.Children.Add(new Border { BorderBrush = Line, BorderThickness = new Thickness(0, 1, 0, 0), Child = g });
        }

        // Os botões de baixar viram L.T("Cancelar"): quem clica duas vezes seguidas não quer cancelar.
        int pressed;
        bool TwoClicks() { return Environment.TickCount - pressed < 1200; }

        // ---- versão nova
        void LookForUpdate()
        {
            Update u = update;
            var t = new Thread(delegate()
            {
                bool found = u.Check();
                Window.Dispatcher.BeginInvoke((Action)delegate
                {
                    if (!downloading) download = new TextureDownload(pc.Folder); // o site pode ter dito que as texturas mudaram
                    if (tab == "Textures" && !importing) ShowTextures();
                    if (!found) { ShowTextureNews(); return; }
                    newer = true;
                    TellUpdate();
                    Get<Border>("NewVersion").Visibility = Vis(tab == "Game");
                });
            });
            t.IsBackground = true; t.Start();
        }

        // Só para quem já usa as texturas. A versão nova do jogo vem primeiro; este aviso fica para depois dela.
        void ShowTextureNews()
        {
            newTextures = !newer && !downloading && OldTextures();
            if (newTextures)
            {
                Get<TextBlock>("NewTitle").Text = L.T("Texturas novas disponíveis");
                Say("NewText", L.F("{0} MB. Entram no lugar das que você já baixou; as antigas vão para a Lixeira.", (download.Size + 500000) / 1000000), Dim);
                Get<Button>("GetNew").Content = L.T("Baixar agora");
            }
            if (!newer) Get<Border>("NewVersion").Visibility = Vis(tab == "Game" && newTextures);
        }

        bool OldTextures()
        {
            try { return download.Outdated(Inbox); }
            catch (IOException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }

        string NewsText() { return (update.News.Length > 0 ? update.News + "\n" : "") + L.F("{0} MB. Seus jogos salvos, ajustes e texturas continuam.", (update.File.Size + 500000) / 1000000); }

        // Dá para jogar enquanto baixa. A troca só acontece com o jogo fechado, e o launcher abre de novo sozinho.
        void GetUpdate()
        {
            if (updating || importing || !newer) return;
            Update u = update;
            updating = true; Get<Button>("GetNew").Content = L.T("Cancelar"); Say("NewText", L.T("Ligando para o site..."), Dim);
            var t = new Thread(delegate()
            {
                string message = null; bool ok = false, mine = false;
                try
                {
                    int last = 0;
                    string zip = u.File.Run(delegate(long done)
                    {
                        int now = Environment.TickCount;
                        if (now - last < 250 && done < u.File.Size) return;
                        last = now;
                        Window.Dispatcher.BeginInvoke((Action)delegate { if (updating) Say("NewText", L.F("Baixando: {0} de {1} MB ({2}%)", done / 1000000, (u.File.Size + 500000) / 1000000, done * 100 / u.File.Size), Dim); });
                    });
                    if (zip != null)
                    {
                        while (!(bool)Window.Dispatcher.Invoke((Func<bool>)delegate
                        {
                            if (importing || pc.Running()) return false;
                            if (Pending() && !SaveAll(false)) throw new IOException(L.T("Não consegui salvar os seus ajustes. A atualização não foi feita."));
                            StopPad();
                            importing = mine = true; Enable(); Get<Button>("GetNew").IsEnabled = false; Say("NewText", L.T("Trocando os arquivos. Não desligue o computador..."), Dim);
                            return true;
                        })) Thread.Sleep(1000);
                        Thread.CurrentThread.IsBackground = false; // fechar a janela não corta a troca no meio
                        u.Apply(zip, delegate(int i, int all) { });
                        ok = true;
                    }
                }
                catch (InvalidDataException e) { message = e.Message; u.File.Clean(); }
                catch (IOException e) { message = e.Message; }
                catch (UnauthorizedAccessException) { message = L.T("Sem permissão para trocar os arquivos. Nada foi mudado."); }
                catch (System.Threading.Tasks.TaskCanceledException) { return; } // o launcher fechou
                Window.Dispatcher.BeginInvoke((Action)delegate
                {
                    updating = false;
                    if (ok) { u.File.Clean(); Restart = Path.Combine(home, "Speed Racer.exe"); AskOnClose = false; Window.Close(); return; }
                    if (mine) { importing = false; Enable(); }
                    Get<Button>("GetNew").Content = L.T(message == null ? "Atualizar agora" : "Tentar de novo"); Get<Button>("GetNew").IsEnabled = true;
                    u.File = new Download(u.File); // um download cancelado não serve de novo; o que já baixou continua guardado
                    Say("NewText", message ?? NewsText(), message == null ? Dim : Bad);
                });
            });
            t.IsBackground = true;
            t.Start();
        }

        // ---- texturas
        TextureLibrary Library { get { return new TextureLibrary(Inbox, texturesOff.Split('|')); } }
        string Inbox { get { return Path.Combine(home, TextureLibrary.FolderName); } }

        string textureSignature;

        // Só refaz a lista se algo mudou: refazer sempre engolia o primeiro clique ao voltar para a janela.
        public void RefreshTextures()
        {
            if (tab != "Textures" || importing || !Ready) return;
            try { if (Library.Signature() != textureSignature) ShowTextures(); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        void ShowTextures()
        {
            Get<StackPanel>("TexRows").Children.Clear(); AddSettings(Get<StackPanel>("TexRows"), delegate(Setting s) { return s.Tab == "Textures"; });
            foreach (string b in new[] { "TexZip", "TexFolder", "TexDumps", "TexOpen" }) Get<Button>(b).IsEnabled = Ready && !importing;
            Button get = Get<Button>("TexGet");
            bool renew = !downloading && OldTextures();
            get.Visibility = Vis(downloading || renew || (download.Ready && !HasDownloaded()));
            get.Content = downloading ? L.T("Cancelar download") : L.F(renew ? "Atualizar texturas ({0} MB)" : "Baixar texturas ({0} MB)", (download.Size + 500000) / 1000000);
            get.IsEnabled = Ready && !importing;
            StackPanel list = Get<StackPanel>("Packs");
            list.Children.Clear();
            if (!Ready) { list.Children.Add(Note(L.T("Escolha a ISO na seção Jogo para liberar as texturas."))); return; }
            List<TexturePack> packs;
            try { TextureLibrary lib = Library; textureSignature = lib.Signature(); packs = lib.List(); }
            catch (IOException e) { Say("Footer", e.Message, Bad); return; }
            catch (UnauthorizedAccessException e) { Say("Footer", e.Message, Bad); return; }
            if (packs.Count == 0) list.Children.Add(Note(L.T(download.Ready ? "Nenhum pacote ainda. O jogo funciona sem eles; para a imagem mais nítida, clique em Baixar texturas." : "Nenhum pacote ainda. Coloque um .zip ou uma pasta de texturas deste jogo na pasta textura e volte aqui.")));
            foreach (TexturePack item in packs)
            {
                TexturePack p = item;
                var text = new StackPanel();
                text.Children.Add(new TextBlock { Text = Shown(p), FontWeight = FontWeights.SemiBold, TextTrimming = TextTrimming.CharacterEllipsis });
                text.Children.Add(new TextBlock { Text = p.Files == 0 ? L.T("Nenhuma textura deste jogo aqui") : (p.Files == 1 ? L.T("1 textura") : L.F("{0} texturas", p.Files)) + " · " + (p.Bytes < 1048576 ? L.T("menos de 1 MB") : (p.Bytes >> 20) + " MB") + (p.Zip ? " · " + L.T("marque para abrir o .zip") : ""), FontSize = 13, Foreground = Dim });
                var tick = new CheckBox { Style = (Style)Window.FindResource("Tick"), IsChecked = p.On, Content = text, IsEnabled = !importing && p.Files > 0 };
                AutomationProperties.SetName(tick, L.F("Usar {0}", Shown(p)));
                tick.Click += delegate { bool on = tick.IsChecked == true; if (p.Zip) { ImportPack(p.Path); return; } SetPack(p.Name, on); Change(delegate { SaveAll(false); }, L.F(on ? "{0} ligado." : "{0} desligado.", Shown(p))); };
                var remove = new Button { Content = L.T("Remover"), IsEnabled = !importing, VerticalAlignment = VerticalAlignment.Center };
                AutomationProperties.SetName(remove, L.F("Remover {0}", Shown(p)));
                remove.Click += delegate
                {
                    if (MessageBox.Show(Window, L.F("Mandar o pacote \"{0}\" para a Lixeira?", Shown(p)), L.T("Remover pacote"), MessageBoxButton.YesNo, MessageBoxImage.Question) == MessageBoxResult.Yes)
                        Change(delegate { TextureLibrary.Remove(p); }, L.F("{0} foi para a Lixeira.", Shown(p)));
                };
                var row = new DockPanel { Margin = new Thickness(0, 0, 6, 10) };
                DockPanel.SetDock(remove, Dock.Right);
                if (p.Path != Inbox) row.Children.Add(remove);
                row.Children.Add(tick);
                list.Children.Add(row);
            }
        }

        static string Shown(TexturePack p) { return p.Name == TextureLibrary.LooseName ? L.T(p.Name) : p.Name; }

        void SetPack(string name, bool on)
        {
            var off = new List<string>(texturesOff.Split(new[] { '|' }, StringSplitOptions.RemoveEmptyEntries));
            off.RemoveAll(delegate(string n) { return string.Equals(n, name, StringComparison.OrdinalIgnoreCase); });
            if (!on) off.Add(name);
            texturesOff = string.Join("|", off.ToArray());
        }

        static TextBlock Note(string text) { return new TextBlock { Text = text, Foreground = Dim, TextWrapping = TextWrapping.Wrap }; }

        void Change(Action action, string done)
        {
            if (pc.Running()) { ShowTextures(); Say("Footer", L.T("Feche o jogo antes de mudar os pacotes."), Bad); return; }
            string message = done; Brush color = Good;
            try { action(); }
            catch (IOException e) { message = e.Message; color = Bad; }
            catch (UnauthorizedAccessException e) { message = e.Message; color = Bad; }
            catch (OperationCanceledException) { message = ""; }
            ShowTextures();
            Say("Footer", message, color);
        }

        void BrowseFolder()
        {
            using (var d = new System.Windows.Forms.FolderBrowserDialog { Description = L.T("Escolha a pasta com as texturas"), ShowNewFolderButton = false })
                if (d.ShowDialog() == System.Windows.Forms.DialogResult.OK) ImportPack(d.SelectedPath);
        }

        void OpenPage(string address) // in the person's own browser, or in the program that Windows has for it
        {
            try { Process.Start(new ProcessStartInfo(address) { UseShellExecute = true }); }
            catch (System.ComponentModel.Win32Exception) { Say("Footer", L.F("Não consegui abrir o navegador. O convite é {0}", address), Bad); }
        }

        void OpenFolder(string dir)
        {
            try { Directory.CreateDirectory(dir); Process.Start("explorer.exe", "\"" + dir + "\""); }
            catch (IOException e) { Say("Footer", e.Message, Bad); }
            catch (UnauthorizedAccessException e) { Say("Footer", e.Message, Bad); }
        }

        bool HasDownloaded()
        {
            try { return download.Installed(Inbox); }
            catch (IOException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }

        // Dá para jogar enquanto baixa. Os pacotes só entram com o jogo fechado.
        void DownloadPack()
        {
            if (downloading || importing || !Ready || !download.Ready) return;
            download = new TextureDownload(pc.Folder);
            TextureDownload d = download;
            downloading = true; newTextures = false; if (!newer) Get<Border>("NewVersion").Visibility = Visibility.Collapsed;
            ShowTextures();
            Say("Footer", L.T("Ligando para o site das texturas..."), Dim);
            var t = new Thread(delegate()
            {
                string message = L.T("Download cancelado. O que já baixou fica guardado."); List<string> names = new List<string>(); bool ok = false, bad = false, mine = false;
                try
                {
                    int last = 0;
                    d.Tidy(pc.Folder);
                    string zip = d.Run(delegate(long done)
                    {
                        int now = Environment.TickCount;
                        if (now - last < 250 && done < d.Size) return;
                        last = now;
                        Window.Dispatcher.BeginInvoke((Action)delegate { if (downloading) Say("Footer", done < d.Size ? L.F("Baixando texturas: {0} de {1} MB ({2}%)", done / 1000000, (d.Size + 500000) / 1000000, done * 100 / d.Size) : L.T("Conferindo o arquivo..."), Dim); });
                    });
                    if (zip != null)
                    {
                        while (!(bool)Window.Dispatcher.Invoke((Func<bool>)delegate
                        {
                            if (importing || pc.Running()) return false;
                            downloading = false; importing = mine = true; Enable(); if (tab == "Textures") ShowTextures();
                            return true;
                        })) Thread.Sleep(1000);
                        Thread.CurrentThread.IsBackground = false; // fechar a janela não corta a cópia no meio
                        bool renew = d.Outdated(Inbox);
                        int n = !renew && d.Installed(Inbox) ? 0 : Library.Import(zip, !renew, renew ? d.Old(Inbox) : new List<string>(), delegate(int i, int all) { Window.Dispatcher.BeginInvoke((Action)delegate { if (importing) Say("Footer", L.F("Abrindo texturas: {0} de {1}", i, all), Dim); }); }, out names);
                        d.Clean(); d.Record();
                        message = n == 0 ? L.T("As texturas já estavam na pasta.") : L.F("{0} texturas baixadas e ligadas.", n); ok = true;
                    }
                }
                catch (InvalidDataException e) { message = e.Message; bad = true; }
                catch (IOException e) { message = e.Message; bad = true; }
                catch (UnauthorizedAccessException e) { message = e.Message; bad = true; }
                catch (NotSupportedException e) { message = e.Message; bad = true; }
                catch (System.Threading.Tasks.TaskCanceledException) { return; } // o launcher fechou
                Window.Dispatcher.BeginInvoke((Action)delegate
                {
                    downloading = false;
                    ShowTextureNews();
                    if (mine) { PacksIn(names, ok, message, bad ? Bad : ok ? Good : Dim); return; }
                    if (tab == "Textures") ShowTextures(); // parou antes de abrir o pacote: não mexe em outra cópia que esteja andando
                    Say("Footer", message, bad ? Bad : Dim);
                });
            });
            t.IsBackground = true;
            t.Start();
        }

        void PacksIn(List<string> names, bool ok, string message, Brush color)
        {
            importing = false; Enable();
            if (ok) { foreach (string n in names) SetPack(n, true); Array.Find(settings, delegate(Setting s) { return s.Key == "Texturas"; }).Value = "true"; SaveAll(false); }
            if (tab == "Textures") ShowTextures();
            Say("Footer", message, color);
        }

        public void ImportPack(string source)
        {
            if (importing || !Ready) return;
            if (pc.Running()) { ShowTextures(); Say("Footer", L.T("Feche o jogo antes de mudar os pacotes."), Bad); return; }
            importing = true; Enable(); ShowTextures();
            Say("Footer", L.T("Copiando texturas..."), Dim);
            TextureLibrary lib = Library;
            var t = new Thread(delegate()
            {
                string message; List<string> names = null; bool ok = false;
                try
                {
                    int n = lib.Import(source, delegate(int i, int all) { Window.Dispatcher.BeginInvoke((Action)delegate { if (importing) Say("Footer", L.F("Copiando texturas: {0} de {1}", i, all), Dim); }); }, out names);
                    message = L.F("{0} texturas adicionadas e ligadas.", n); ok = true;
                }
                catch (InvalidDataException e) { message = e.Message; }
                catch (IOException e) { message = e.Message; }
                catch (UnauthorizedAccessException e) { message = e.Message; }
                catch (NotSupportedException e) { message = e.Message; }
                Window.Dispatcher.BeginInvoke((Action)delegate { PacksIn(names, ok, message, ok ? Good : Bad); });
            });
            t.Start(); // não é de fundo: fechar a janela não corta a cópia no meio
        }

        // ---- controles
        void PadChanged()
        {
            if (filling) return;
            padDirty = true;
            if (Panel != null) ApplyNow(); // no F1 vale na hora
        }

        void ShowPads()
        {
            StopCapture(null);
            filling = true;
            bool ready = Ready;
            Get<StackPanel>("Icons").Visibility = Vis(!keysMode);
            Get<Grid>("PadOptions").Visibility = Vis(!keysMode);
            Get<Grid>("PadOptions").IsEnabled = ready; Get<Button>("PadReset").IsEnabled = ready;

            ComboBox pick = Get<ComboBox>("PadPick"), dead = Get<ComboBox>("PadDead");
            pick.Items.Clear(); dead.Items.Clear();
            for (int i = 0; i < Math.Max(4, profile.PadIndex + 1); i++)
            {
                PadInfo p = reader.Pads.Find(delegate(PadInfo q) { return q.Index == i; });
                pick.Items.Add(new Plain((i + 1) + (L.Now == 0 ? "º · " : " · ") + (p == null ? L.T("não conectado") : p.Name), i.ToString()));
            }
            pick.SelectedIndex = profile.PadIndex;
            foreach (string z in new[] { "0", "0.1", "0.2", "0.3" }) dead.Items.Add(new Plain(z == "0" ? L.T("Sem zona morta") : L.F("Zona morta {0}", z.Substring(2) + "0%"), z));
            foreach (Choice c in dead.Items) if (c.Value == profile.Deadzone) dead.SelectedItem = c;
            if (dead.SelectedItem == null) dead.SelectedIndex = dead.Items.Add(new Plain(L.F("Zona morta {0}", profile.Deadzone), profile.Deadzone));
            Get<CheckBox>("PadRumble").IsChecked = profile.Vibration;

            Panel grid = Get<System.Windows.Controls.Primitives.UniformGrid>("Binds");
            grid.Children.Clear(); bindButtons.Clear();
            foreach (PadButton item in PadProfile.Buttons)
            {
                if (item.Label == "" || item.Stick && !keysMode) continue;
                PadButton b = item;
                var g = new Grid { Height = keysMode ? 29 : 40, Margin = new Thickness(0, 0, 14, 0) };
                g.ColumnDefinitions.Add(new ColumnDefinition());
                g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(112) });
                g.Children.Add(new TextBlock { Text = L.T(b.Label), FontSize = 13, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis });
                var k = new Button { Padding = new Thickness(4, 0, 4, 0), Margin = new Thickness(0, keysMode ? 1 : 2, 0, keysMode ? 1 : 2), FontSize = 13, IsEnabled = ready };
                AutomationProperties.SetName(k, L.F("Trocar {0}", L.T(b.Label)));
                k.Click += delegate { BeginCapture(b.Id); };
                Grid.SetColumn(k, 1); g.Children.Add(k); grid.Children.Add(g);
                bindButtons[b.Id] = k;
            }
            Paint(new HashSet<string>());
            Hint();
            filling = false;
        }

        void Hint()
        {
            Say("PadHint", L.T(!Ready ? "Escolha a ISO na seção Jogo para configurar os controles."
                : keysMode ? "Para trocar: clique na tecla e aperte a nova. Esc cancela. Se ela já estiver em uso, as duas trocam. Os desenhos dentro do jogo mudam junto."
                : "Para trocar: clique no botão e aperte o novo no controle. Aperte os botões para testar: a linha acende. Segure B ou círculo para sair daqui pelo controle."), Dim);
        }

        string LabelFor(string id) { return keysMode ? PadProfile.KeyLabel(profile.Keys[id]) : PadProfile.PadLabel(profile.Pads[id], xboxNames); }

        void Paint(HashSet<string> pressed)
        {
            foreach (KeyValuePair<string, Button> k in bindButtons)
            {
                bool wait = capturing == k.Key;
                // Só redesenha o ícone quando ele muda: esta função roda a cada leitura do controle.
                string look = wait ? "..." : (keysMode ? "k" : xboxNames ? "x" : "p") + (keysMode ? profile.Keys : profile.Pads)[k.Key];
                if (!look.Equals(k.Value.Tag))
                {
                    k.Value.Tag = look;
                    k.Value.Content = wait ? L.T("Aperte...") : keysMode ? (object)Icons.Key(profile.Keys[k.Key]) : Icons.Pad(profile.Pads[k.Key], xboxNames);
                    if (!wait && !keysMode) ((FrameworkElement)k.Value.Content).LayoutTransform = new ScaleTransform(1.25, 1.25);
                    k.Value.ToolTip = LabelFor(k.Key);
                    AutomationProperties.SetHelpText(k.Value, L.F("Agora: {0}", LabelFor(k.Key)));
                }
                k.Value.Background = wait ? Listening : !keysMode && pressed.Contains(profile.Pads[k.Key]) ? Lit : Field;
            }
        }

        void BeginCapture(string id)
        {
            if (!keysMode && !reader.Pads.Exists(delegate(PadInfo p) { return p.Index == profile.PadIndex; }))
            {
                Say("PadHint", L.T("Conecte o controle escolhido abaixo e tente de novo."), Warn);
                return;
            }
            capturing = id;
            before = reader.Pressed(profile.PadIndex); // o que já estava apertado não conta
            Hint(); Paint(before);
        }

        void StopCapture(string message)
        {
            if (capturing == null) return;
            capturing = null;
            Paint(new HashSet<string>());
            if (message != null) Say("PadHint", message, Warn); else Hint();
        }

        void Tick()
        {
            bool changed = reader.Poll();
            Navigate(AnyPad());
            if (Section != "Pads") return;
            if (changed)
            {
                PadInfo first = reader.Pads.Find(delegate(PadInfo p) { return p.Index == profile.PadIndex; });
                if (first != null && first.Xbox != xboxNames) Get<RadioButton>(first.Xbox ? "StyleXbox" : "StylePs").IsChecked = true;
                ShowPads();
            }
            if (keysMode) return;
            HashSet<string> now = reader.Pressed(profile.PadIndex);
            if (capturing != null)
            {
                foreach (string b in now)
                {
                    if (before.Contains(b) || b.EndsWith("X") || b.EndsWith("Y")) continue; // analógicos ficam fixos
                    Assign(profile.Pads, b);
                    return;
                }
                before.IntersectWith(now);
            }
            Paint(now);
        }

        void Assign(Dictionary<string, string> map, string value)
        {
            PadProfile.Assign(map, capturing, value);
            capturing = null;
            PadChanged(); Paint(new HashSet<string>()); Hint();
        }

        void OnKey(object sender, KeyEventArgs e)
        {
            if (capturing == null) return;
            e.Handled = true;
            Key key = e.Key == Key.System ? e.SystemKey : e.Key;
            if (key == Key.Escape) { StopCapture(null); return; }
            if (!keysMode) return;
            TryKey(key);
        }

        public void TryKey(Key key)
        {
            string name = PadProfile.KeyName(key);
            if (name == null) StopCapture(L.T("Essa tecla não é aceita. Use letras, números, setas, Enter, Shift, Ctrl ou Alt."));
            else Assign(profile.Keys, name);
        }

        // ---- ISO e ajustes
        void Browse(string title, string filter, Action<string> done)
        {
            var d = new Microsoft.Win32.OpenFileDialog { Title = title, Filter = filter };
            if (d.ShowDialog(Window) == true) done(d.FileName);
        }

        public void SetIso(string path)
        {
            iso = path; report = null;
            Get<TextBox>("IsoPath").Text = path;
            Say("IsoStatus", L.T("Analisando a ISO..."), Dim); Say("IsoDetail", "", Dim); TellPc();
            Enable();
            int mine = ++ticket;
            var t = new Thread(delegate()
            {
                IsoReport r = IsoReader.Analyze(path);
                Window.Dispatcher.BeginInvoke((Action)delegate { if (mine == ticket) ShowReport(r); });
            });
            t.IsBackground = true; t.Start();
        }

        public void ShowReport(IsoReport r)
        {
            report = r;
            TellIso(r);
            LoadAll();
            if (r.Ok) SaveConfig();
            if (Ready && firstTime) Analyse(); // quem acabou de baixar já começa com o jogo no jeito do PC
        }

        void LoadAll()
        {
            if (Ready)
            {
                var game = new Ini(pc.Config);
                foreach (Setting s in settings) s.Loaded = s.Value = s.Read(game); firstSamples = game.Get("Video", "Comeco");
                profile.Load(pc.Config);
                padDirty = false;
            }
            Enable();
            if (tab == "Pads") ShowPads(); else if (tab == "Textures") ShowTextures(); else if (tab != "Game") ShowOptions();
        }

        void Restore()
        {
            if (!Ready) return;
            foreach (Setting s in settings) if (s.Tab == tab) s.Value = s.Default;
            ShowOptions();
            Say("Footer", L.T("Valores de fábrica na tela. Clique em Salvar ajustes para confirmar."), Dim);
        }

        void Enable()
        {
            Get<Button>("Save").IsEnabled = Ready && !importing;
            Get<Button>("Play").IsEnabled = Ready && !importing && pc.Problem() == null && report.KnownVersion;
        }

        public bool Pending()
        {
            if (!Ready) return false;
            bool pending = padDirty;
            foreach (Setting s in settings) pending |= s.Value != s.Loaded;
            return pending;
        }

        public bool SaveAll(bool tell)
        {
            if (!Ready) return false;
            bool pending = Pending();
            try
            {
                profile.Save(pc.Config); SaveGame();
                padDirty = false;
                SaveConfig();
                if (tell) Say("Footer", L.T(pending ? "Ajustes salvos." : "Nada mudou."), Good);
                return true;
            }
            catch (IOException e) { Say("Footer", L.F("Não consegui salvar: {0}", e.Message), Bad); }
            catch (UnauthorizedAccessException) { Say("Footer", L.T("Sem permissão para salvar na pasta do jogo."), Bad); }
            return false;
        }

        // O jogo lê este arquivo ao abrir e sempre que ele muda.
        void SaveGame()
        {
            var ini = new Ini(pc.Config);
            ini.Set("Jogo", "Iso", iso);
            ini.Set("Jogo", "Tela", screen); ini.RemoveAll("Jogo", "TelaCheia");
            foreach (Setting s in settings) if (s.Value != null) { s.Write(ini, s.Value); s.Loaded = s.Value; }
            if (firstSamples != null) ini.Set("Video", "Comeco", firstSamples);
            bool modern = ini.Get("Video", "Visual") != "classico";
            ini.Set("Video", "Pacotes", new GameLook(pc.Folder).Folders(Library.ForGame(), modern, profile));
            ini.Save(pc.Config);
        }

        void SaveConfig()
        {
            try
            {
                var cfg = new Ini(ConfigPath);
                cfg.Set("Largada", "Iso", iso);
                cfg.RemoveAll("Largada", "Pcsx2"); cfg.RemoveAll("Largada", "TexturasPcsx2"); // de versões antigas
                cfg.Set("Largada", "TexturasDesligadas", texturesOff);
                cfg.Set("Largada", "Tela", screen); cfg.RemoveAll("Largada", "TelaCheia");
                cfg.Set("Largada", "NomesXbox", xboxNames ? "true" : "false");
                cfg.Save(ConfigPath);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { } // sem isso só perde a lembrança dos caminhos
        }

        void Play()
        {
            StopAnalysis();
            StopCardCheck();
            if (pc.Running()) { Say("Footer", L.T("O jogo já está aberto."), Bad); return; }
            if (Weak != null && !warnedCard) { warnedCard = true; Say("Footer", L.T("Esta placa não roda o jogo direito. Clique em Jogar de novo para abrir assim mesmo."), Warn); return; }
            if (!File.Exists(iso)) { Say("Footer", L.T("A ISO não está mais nesse lugar."), Bad); return; }
            if (!SaveAll(false)) return;
            StopPad(); // solta o controle para o jogo
            falls = 0;
            try { StartGame(); }
            catch (System.ComponentModel.Win32Exception e) { Say("Footer", L.F("Não consegui abrir o jogo: {0}", e.Message), Bad); }
        }

        void StartGame()
        {
            var info = new ProcessStartInfo(pc.Exe, "\"" + iso + "\"");
            info.WorkingDirectory = pc.Folder;
            info.UseShellExecute = false;
            Process p = Process.Start(info);
            p.EnableRaisingEvents = true;
            DateTime opened = DateTime.UtcNow;
            p.Exited += delegate
            {
                Window.Dispatcher.BeginInvoke((Action)delegate
                {
                    StopWatch();
                    DropPanel();
                    ShowLauncher(); Say("Footer", "", Dim); LoadAll();
                    // Caiu ao abrir: o proprio jogo anotou o que foi e, na proxima vez, abre sem essa parte.
                    if (Fell(p.ExitCode, (DateTime.UtcNow - opened).TotalSeconds) && ++falls <= 3)
                    {
                        Say("Footer", L.T("O jogo caiu ao abrir. Abrindo de novo em modo seguro..."), Warn);
                        var wait = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1.5) };
                        wait.Tick += delegate { wait.Stop(); if (!pc.Running()) try { StopPad(); StartGame(); } catch (System.ComponentModel.Win32Exception) { } };
                        wait.Start();
                        return;
                    }
                    if (p.ExitCode != 0 && p.ExitCode != 2) Say("Footer", L.T("O jogo fechou por um erro. Os detalhes ficaram em jogo\\registro.txt."), Bad);
                });
            };
            WatchGame(p);
            WatchVersion(p);
            Say("Footer", L.T("Jogo aberto. No jogo, F1 abre as configurações."), Good);
            Window.Hide(); // na barra de tarefas fica só o jogo
        }

        // Com o jogo aberto, continua procurando versão nova. Achou: o jogo avisa na tela, e aqui o botão de atualizar já fica pronto.
        void WatchVersion(Process p)
        {
            Update.TellGame(pc.Folder, newer ? update.Latest : "");
            var t = new Thread(delegate()
            {
                for (int wait = 60; ; wait = 300)
                {
                    try { if (p.WaitForExit(wait * 1000)) return; }
                    catch (InvalidOperationException) { return; }
                    if (newer) return; // já avisado
                    var u = new Update(home);
                    if (!u.Check()) continue;
                    Update.TellGame(pc.Folder, u.Latest);
                    Window.Dispatcher.BeginInvoke((Action)delegate
                    {
                        if (newer || updating) return;
                        update = u; newer = true; TellUpdate();
                        Get<Button>("GetNew").Content = L.T("Atualizar agora");
                        Get<Border>("NewVersion").Visibility = Vis(tab == "Game");
                    });
                    return;
                }
            });
            t.IsBackground = true; t.Start();
        }

        int falls; // seguidas, desde o ultimo Jogar

        // Verdadeiro se o jogo caiu ainda abrindo. O codigo do Windows fica no registro, que e o que a pessoa manda.
        bool Fell(int code, double seconds)
        {
            if ((code >= 0 && code != 3) || code == -1) return false; // fechado pela pessoa ou pelo Gerenciador de Tarefas
            try { File.AppendAllText(Path.Combine(pc.Folder, "registro.txt"), string.Format(CultureInfo.InvariantCulture, "[launcher] the game ended with {0:X8} after {1:0} s\r\n", code, seconds)); }
            catch (IOException) { } catch (UnauthorizedAccessException) { }
            try
            {
                string file = Path.Combine(pc.Folder, "cache", "abertura.txt");
                if (!File.Exists(file)) return false;
                string text = File.ReadAllText(file);
                bool opening = text.Contains("cedo=1") && !text.Contains("estado=fechou");
                if (text.Contains("estado=abrindo")) // o Windows parou o jogo sem ele conseguir anotar
                    File.WriteAllText(file, text.Replace("estado=abrindo", "estado=caiu").Replace("motivo=", "motivo=" + code.ToString("X8")));
                return opening;
            }
            catch (IOException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }

        void ShowLauncher() { Window.Show(); Window.WindowState = WindowState.Normal; Window.Activate(); }
    }

    static class Program
    {
        [STAThread]
        static void Main()
        {
            bool first;
            using (new Mutex(true, "SpeedRacerLauncher", out first))
            {
                L.Start(Path.Combine(Path.GetDirectoryName(typeof(Launcher).Assembly.Location), "jogo"));
                if (!first) { MessageBox.Show(L.T("O launcher já está aberto."), "Speed Racer"); return; }
                var app = new Application();
                // Um erro inesperado mostra o motivo em vez de fechar a janela sem aviso.
                app.DispatcherUnhandledException += delegate(object s, DispatcherUnhandledExceptionEventArgs e)
                {
                    MessageBox.Show(L.F("Algo deu errado: {0}", e.Exception.Message), "Speed Racer", MessageBoxButton.OK, MessageBoxImage.Warning);
                    e.Handled = true;
                };
                app.Run(new Launcher { AskOnClose = true }.Window);
            }
            if (Launcher.Restart != null) Process.Start(new ProcessStartInfo(Launcher.Restart) { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(Launcher.Restart) }); // só depois de soltar a trava de "já está aberto"
        }
    }
}
