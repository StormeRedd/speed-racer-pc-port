// Janelinha do F1: muda os ajustes com o jogo aberto e volta ao mesmo ponto.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;

namespace Largada
{
    // Teclado e janela em foco do Windows.
    public static class Win
    {
        [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
        [DllImport("user32", SetLastError = true)] public static extern bool RegisterHotKey(IntPtr h, int id, uint mods, uint vk);
        [DllImport("user32")] public static extern bool UnregisterHotKey(IntPtr h, int id);
        [DllImport("user32")] public static extern IntPtr GetForegroundWindow();
        [DllImport("user32")] public static extern bool SetForegroundWindow(IntPtr h);
        [DllImport("user32")] public static extern bool GetWindowRect(IntPtr h, out Rect r);
        [DllImport("user32")] static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
        [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);

        // Recado para o jogo: 0 continua, 1 pausa, 2 leu ajustes novos.
        public static void Tell(IntPtr h, int what) { PostMessage(h, 0x8051, new IntPtr(what), IntPtr.Zero); }

        public static int ProcessOf(IntPtr h) { uint pid; GetWindowThreadProcessId(h, out pid); return (int)pid; }
    }

    public partial class Launcher
    {
        const int HotKeyId = 0x5352;
        readonly DispatcherTimer watch = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(150) };
        Process game;
        IntPtr gameWindow;
        bool hotKeyOn, leaving;
        public Window Panel;
        Button apply;
        TextBlock note;

        // ---- atalho: F1 só é nosso enquanto o jogo está na frente. Esc é do jogo.
        void WatchGame(Process p)
        {
            game = p;
            if (watch.Tag == null)
            {
                watch.Tag = "ok";
                watch.Tick += delegate { UpdateHotKey(); };
                HwndSource.FromHwnd(new WindowInteropHelper(Window).EnsureHandle()).AddHook(OnMessage);
                Window.Closed += delegate { StopWatch(); };
            }
            watch.Start();
        }

        void StopWatch() { watch.Stop(); SetHotKey(false); game = null; }

        void UpdateHotKey()
        {
            bool front = game != null && !game.HasExited && Win.ProcessOf(Win.GetForegroundWindow()) == game.Id;
            SetHotKey(front);
            if (game != null && !game.HasExited) GameWindow.Dress(game.Id);
        }

        void SetHotKey(bool on)
        {
            if (on == hotKeyOn) return;
            IntPtr h = new WindowInteropHelper(Window).Handle;
            if (on)
                hotKeyOn = Win.RegisterHotKey(h, HotKeyId, 0x4000, 0x70); // F1, sem repetição
            else { Win.UnregisterHotKey(h, HotKeyId); hotKeyOn = false; }
        }

        IntPtr OnMessage(IntPtr h, int msg, IntPtr w, IntPtr l, ref bool handled)
        {
            if (msg == 0x0312 && w.ToInt32() == HotKeyId) { handled = true; OpenPanel(); }
            return IntPtr.Zero;
        }

        void OpenPanel()
        {
            if (Panel != null) return;
            gameWindow = Win.GetForegroundWindow();
            SetHotKey(false); watch.Stop();
            Win.Tell(gameWindow, 1);
            ShowPanel();
        }

        // ---- janelinha
        public void ShowPanel()
        {
            retell |= L.Reload(); // a bandeira escolhida no jogo vale aqui também
            foreach (Setting s in settings) s.Value = s.Loaded;
            note = new TextBlock { Foreground = Dim, FontSize = 13, TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 16, 0) };
            // As mudanças valem na hora: não precisa de Aplicar.
            apply = new Button { Content = L.T("Voltar ao jogo"), Height = 42, Padding = new Thickness(26, 0, 26, 0), Background = Hex("#E5322B"), FontWeight = FontWeights.SemiBold, FontSize = 15 };
            var quit = new Button { Content = L.T("Sair do jogo"), Height = 42, Margin = new Thickness(0, 0, 8, 0) };
            apply.Click += delegate { ClosePanel(true); };
            quit.Click += delegate { QuitGame(); };
            var bottom = new DockPanel { Margin = new Thickness(0, 14, 0, 0) };
            DockPanel.SetDock(apply, Dock.Right); DockPanel.SetDock(quit, Dock.Right);
            bottom.Children.Add(apply); bottom.Children.Add(quit); bottom.Children.Add(note);
            var title = new TextBlock { Text = L.T("Configurações"), Style = (Style)Window.FindResource("H"), Margin = new Thickness(0, 0, 0, 10) };
            inside = new Border();
            UIElement squares = Squares();
            var body = new DockPanel { Margin = new Thickness(24, 14, 24, 18) };
            DockPanel.SetDock(title, Dock.Top); DockPanel.SetDock(squares, Dock.Top); DockPanel.SetDock(bottom, Dock.Bottom);
            body.Children.Add(title); body.Children.Add(squares); body.Children.Add(bottom);
            body.Children.Add(inside);

            Panel = new Window
            {
                Title = "Speed Racer · " + L.T("Configurações"), Width = 800, Height = Math.Min(740, SystemParameters.WorkArea.Height), WindowStyle = WindowStyle.None, ResizeMode = ResizeMode.NoResize,
                AllowsTransparency = true, Background = Brushes.Transparent, Topmost = true, ShowInTaskbar = false, Icon = Window.Icon,
                Foreground = Ink, FontFamily = Window.FontFamily, FontSize = 14, UseLayoutRounding = true,
                Content = new Border { Background = Hex("#F20F1422"), BorderBrush = Hex("#33FFFFFF"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(14), Child = body }
            };
            Panel.Resources.MergedDictionaries.Add(Window.Resources);
            title.MouseLeftButtonDown += delegate { Panel.DragMove(); };
            Panel.PreviewKeyDown += OnKey; // trocar uma tecla vem primeiro
            Panel.PreviewKeyDown += delegate(object s, KeyEventArgs e)
            {
                if (e.Key != Key.F1) return;
                e.Handled = true; ClosePanel(true);
            };
            Panel.Deactivated += delegate { StopCapture(null); };
            Panel.Closing += delegate { FlushSound(); GiveBack(); };
            Panel.Closed += delegate
            {
                Panel = null; openBox = null; apply = null; note = null; presetBox = null; inside = null; squareOf.Clear();
                if (!leaving) ClosePanel(true); // Alt+F4 também volta ao jogo
            };
            WatchPad(Panel);
            squareOf[panelTab].IsChecked = true;
            Place(Panel);
            Panel.Show(); Panel.Activate();
        }

        // ---- os quadradinhos: um assunto de cada vez
        static readonly string[] PanelTabs = { "Video", "Sound", "Pads", "Textures", "Extras", "Weak" };
        string panelTab = "Video"; // volta no último que a pessoa abriu
        string Section { get { return Panel != null ? panelTab : tab; } }
        readonly Dictionary<string, RadioButton> squareOf = new Dictionary<string, RadioButton>();
        Border inside;
        Grid padsHome; // de onde a página dos controles veio

        static string Drawing(string section)
        {
            switch (section)
            {
                case "Video": return "M3,4.5 H21 V16.5 H3 Z M12,16.5 V20 M8,20 H16";
                case "Sound": return "M3.5,9.3 H7.3 L12.3,5 V19 L7.3,14.7 H3.5 Z M15.8,9 A4.4,4.4 0 0 1 15.8,15 M18.4,6.4 A8,8 0 0 1 18.4,17.6";
                case "Pads": return "M7.2,6.8 H16.8 A5.2,5.2 0 0 1 22,12 V15 A2.8,2.8 0 0 1 16.9,16.6 L15.6,14.6 H8.4 L7.1,16.6 A2.8,2.8 0 0 1 2,15 V12 A5.2,5.2 0 0 1 7.2,6.8 Z M7.4,9.2 V12.4 M5.8,10.8 H9 M15.4,11.9 H15.5 M17.6,9.8 H17.7";
                case "Weak": return "M13.5,3 L5,13.6 H11 L10,21 L19,10 H12.6 Z";
                case "Textures": return "M4,4 H20 V20 H4 Z M4,15 L9,10 L13,14 L15.5,11.5 L20,16 M15.4,7.8 H15.5";
                default: return "M4,6.5 H12 M16.4,6.5 H20 M14.2,4.3 V8.7 M4,12 H6.4 M10.8,12 H20 M8.6,9.8 V14.2 M4,17.5 H13 M17.4,17.5 H20 M15.2,15.3 V19.7";
            }
        }

        UIElement Squares()
        {
            var all = new UniformGrid { Rows = 1, Height = 78, Margin = new Thickness(-4, 0, -4, 14) };
            foreach (string t in PanelTabs)
            {
                string section = t;
                var face = new StackPanel();
                var icon = new System.Windows.Shapes.Path { Width = 24, Height = 24, StrokeThickness = 2, StrokeStartLineCap = PenLineCap.Round, StrokeEndLineCap = PenLineCap.Round, StrokeLineJoin = PenLineJoin.Round, HorizontalAlignment = HorizontalAlignment.Center, Data = Geometry.Parse(Drawing(section)) };
                var square = new RadioButton { Style = (Style)Window.FindResource("Tile"), GroupName = "f1" };
                icon.SetBinding(System.Windows.Shapes.Shape.StrokeProperty, new System.Windows.Data.Binding("Foreground") { Source = square });
                face.Children.Add(icon);
                face.Children.Add(new TextBlock { Text = L.T(SectionName(section)), FontFamily = new FontFamily("Bahnschrift, Segoe UI"), FontSize = 15, HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, 5, 0, 0) });
                square.Content = face;
                AutomationProperties.SetName(square, L.T(SectionName(section)));
                square.Checked += delegate { OpenSection(section); };
                squareOf[section] = square; all.Children.Add(square);
            }
            return all;
        }

        void OpenSection(string section)
        {
            StopCapture(null); FlushSound(); GiveBack();
            panelTab = section; presetBox = null;
            if (section == "Pads")
            {
                // A mesma página do launcher, emprestada enquanto o F1 está aberto.
                DockPanel page = Get<DockPanel>("PagePads");
                padsHome = (Grid)page.Parent; padsHome.Children.Remove(page);
                inside.Child = page; page.Visibility = Visibility.Visible;
                ShowPads();
            }
            else
            {
                var rows = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
                afterPreset = delegate { OpenSection(section); KeepFocus(); };
                ShowCards(rows, section, delegate { SaveConfig(); ApplyNow(); });
                if (section == "Textures") rows.Children.Add(Note(L.T("Para baixar, adicionar ou tirar pacotes, feche o jogo e abra Texturas no launcher.")));
                inside.Child = new ScrollViewer { Focusable = false, VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Content = rows };
            }
            NoteChange();
        }

        void GiveBack()
        {
            if (padsHome == null) return;
            StopCapture(null);
            DockPanel page = Get<DockPanel>("PagePads");
            inside.Child = null; page.Visibility = Vis(tab == "Pads");
            padsHome.Children.Add(page); padsHome = null;
        }

        bool Changed() { return Array.Exists(settings, delegate(Setting s) { return s.Value != s.Loaded; }); }

        void NoteChange()
        {
            if (apply == null) return;
            note.Text = L.T("As mudanças valem na hora. F1 volta ao jogo.");
            if (Changed()) ApplyNow();
        }

        // Grava e avisa o jogo, que troca a imagem na mesma hora.
        void ApplyNow()
        {
            if (SaveAll(false)) { Win.Tell(gameWindow, 2); return; }
            note.Foreground = Bad; note.Text = L.T("Não consegui salvar os ajustes na pasta do jogo.");
        }

        void QuitGame()
        {
            if (game == null || MessageBox.Show(Panel, L.T("Sair do jogo? O que não foi salvo no jogo se perde."), "Speed Racer", MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes) return;
            Win.Tell(gameWindow, 0);
            Process p = game;
            DropPanel(); // quando o jogo fecha, o launcher volta sozinho
            p.CloseMainWindow();
        }

        // Centro da janela do jogo, no monitor em que ela estiver.
        void Place(Window p)
        {
            p.WindowStartupLocation = WindowStartupLocation.CenterScreen;
            Win.Rect r;
            if (gameWindow == IntPtr.Zero || !Win.GetWindowRect(gameWindow, out r) || r.Right <= r.Left) return;
            Matrix m = HwndSource.FromHwnd(new WindowInteropHelper(Window).EnsureHandle()).CompositionTarget.TransformFromDevice;
            p.WindowStartupLocation = WindowStartupLocation.Manual;
            p.Left = (r.Left + r.Right) / 2.0 * m.M11 - p.Width / 2;
            p.Top = Math.Max(r.Top * m.M22, (r.Top + r.Bottom) / 2.0 * m.M22 - p.Height / 2);
        }

        void DropPanel()
        {
            leaving = true;
            if (Panel != null) Panel.Close();
            leaving = false;
        }

        async void ClosePanel(bool resume)
        {
            FlushSound();
            foreach (Setting s in settings) s.Value = s.Loaded;
            DropPanel();
            if (game == null || game.HasExited) { StopWatch(); ShowLauncher(); LoadAll(); return; }
            if (!resume) return;
            Win.SetForegroundWindow(gameWindow);
            await Task.Delay(120);
            Win.Tell(gameWindow, 0);
            watch.Start();
        }
    }
}
