// Usa o launcher e a janelinha do F1 pelo controle: direcional anda, A/X confirma, B/círculo volta, L1/R1 troca de aba, Start joga.
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Media;

namespace Largada
{
    // Contorno do item escolhido.
    public class FocusRing : Adorner
    {
        static readonly Pen Line = new Pen(Brushes.White, 2.5);
        public FocusRing(UIElement e) : base(e) { IsHitTestVisible = false; }
        protected override void OnRender(DrawingContext d)
        {
            var r = new Rect(AdornedElement.RenderSize); r.Inflate(4, 4);
            d.DrawRoundedRectangle(null, Line, r, 10, 10);
        }
    }

    public partial class Launcher
    {
        static readonly string[] Tabs = { "Game", "Video", "Sound", "Pads", "Textures", "Extras", "Weak" };
        HashSet<string> held = new HashSet<string>();
        DateTime repeatAt, backSince;
        FocusRing ring;
        ComboBox openBox;

        bool StartPad()
        {
            if (!reader.Start(pc.Folder)) return false;
            timer.Start();
            return true;
        }

        void StopPad() { timer.Stop(); reader.Dispose(); held.Clear(); HideRing(); }

        void WatchPad(Window w)
        {
            w.Activated += delegate { StartPad(); };
            w.Deactivated += delegate { StopPad(); };
            w.PreviewMouseMove += delegate { if (openBox == null) HideRing(); };
        }

        Window Front { get { return Panel ?? Window; } }

        HashSet<string> AnyPad()
        {
            var all = new HashSet<string>();
            foreach (PadInfo p in reader.Pads) all.UnionWith(reader.Pressed(p.Index));
            return all;
        }

        // Uma leitura do controle. Só o que acabou de ser apertado conta; direções repetem se ficarem seguras.
        public void Navigate(HashSet<string> now)
        {
            DateTime t = DateTime.UtcNow;
            var fresh = new HashSet<string>(now); fresh.ExceptWith(held);
            bool testing = Section == "Pads" && !keysMode;
            if (now.Contains("FaceEast")) { if (!held.Contains("FaceEast")) backSince = t; }
            bool longBack = now.Contains("FaceEast") && backSince != DateTime.MaxValue && (t - backSince).TotalMilliseconds > 800;
            held = new HashSet<string>(now);
            if (testing)
            {
                // Na aba Controles os botões servem para testar e trocar. Segurar B/círculo sai dela.
                if (longBack && capturing == null) { backSince = DateTime.MaxValue; RadioButton first = Panel != null ? squareOf["Video"] : Get<RadioButton>("NavGame"); first.IsChecked = true; Focus(first); }
                return;
            }
            if (capturing != null) return;

            FocusNavigationDirection? go = Direction(fresh);
            if (go != null) repeatAt = t.AddMilliseconds(400);
            else if ((go = Direction(now)) != null)
            {
                if (t < repeatAt) go = null; else repeatAt = t.AddMilliseconds(110);
            }
            if (go != null) { Move(go.Value); return; }
            if (fresh.Contains("FaceSouth")) Confirm();
            else if (fresh.Contains("FaceEast")) Back();
            else if (openBox != null) return;
            else if (fresh.Contains("Start")) Press(Panel != null ? apply : Get<Button>("Play"));
            else if (fresh.Contains("LeftShoulder")) Turn(-1);
            else if (fresh.Contains("RightShoulder")) Turn(1);
        }

        static FocusNavigationDirection? Direction(HashSet<string> b)
        {
            if (b.Contains("DPadUp") || b.Contains("-LeftY")) return FocusNavigationDirection.Up;
            if (b.Contains("DPadDown") || b.Contains("+LeftY")) return FocusNavigationDirection.Down;
            if (b.Contains("DPadLeft") || b.Contains("-LeftX")) return FocusNavigationDirection.Left;
            if (b.Contains("DPadRight") || b.Contains("+LeftX")) return FocusNavigationDirection.Right;
            return null;
        }

        void Turn(int step)
        {
            string[] all = Panel != null ? PanelTabs : Tabs;
            string next = all[(Array.IndexOf(all, Section) + step + all.Length) % all.Length];
            RadioButton b = Panel != null ? squareOf[next] : Get<RadioButton>("Nav" + next);
            b.IsChecked = true;
            Focus(b);
        }

        // Item em foco que ainda está na tela.
        Control Current()
        {
            var c = Keyboard.FocusedElement as Control;
            return c != null && !(c is Window) && c.IsVisible && c.IsEnabled ? c : null;
        }

        void Move(FocusNavigationDirection d)
        {
            Control c = Current();
            if (openBox != null && !(c is ComboBoxItem)) { CloseBox(); c = Current(); }
            if (c == null)
            {
                if (Panel != null) Focus(squareOf[panelTab]);
                else Focus(Get<RadioButton>("Nav" + tab));
            }
            else if (ring == null && openBox == null) { Focus(c); return; } // o primeiro toque só mostra onde está
            else if (c is Slider && (d == FocusNavigationDirection.Left || d == FocusNavigationDirection.Right)) { var bar = (Slider)c; bar.Value += d == FocusNavigationDirection.Left ? -bar.SmallChange : bar.SmallChange; return; }
            else c.MoveFocus(new TraversalRequest(d));
            Focus(Current());
        }

        void Focus(Control c)
        {
            if (c == null) return;
            c.Focus();
            c.BringIntoView();
            HideRing();
            if (c is ComboBoxItem) return; // a lista já marca a linha
            AdornerLayer layer = AdornerLayer.GetAdornerLayer(c);
            if (layer != null) layer.Add(ring = new FocusRing(c));
        }

        void HideRing()
        {
            if (ring == null) return;
            var layer = VisualTreeHelper.GetParent(ring) as AdornerLayer;
            if (layer != null) layer.Remove(ring);
            ring = null;
        }

        void Confirm()
        {
            Control c = Current();
            if (openBox != null)
            {
                ComboBox box = openBox;
                var item = c as ComboBoxItem;
                int i = item == null ? -1 : box.ItemContainerGenerator.IndexFromContainer(item);
                CloseBox();
                if (i >= 0) box.SelectedIndex = i;
                return;
            }
            if (c == null || ring == null) { Move(FocusNavigationDirection.Down); return; }
            var list = c as ComboBox;
            if (list == null) { Press(c as ButtonBase); return; }
            list.IsDropDownOpen = true;
            openBox = list;
            list.UpdateLayout();
            var chosen = list.ItemContainerGenerator.ContainerFromIndex(Math.Max(0, list.SelectedIndex)) as ComboBoxItem;
            if (chosen != null) chosen.Focus();
        }

        void CloseBox()
        {
            ComboBox box = openBox; openBox = null;
            if (box == null) return;
            box.IsDropDownOpen = false;
            Focus(box);
        }

        void Back()
        {
            if (openBox != null) CloseBox();
            else if (Panel != null) ClosePanel(true);
            else { Get<ScrollViewer>("RowsScroll").ScrollToTop(); Focus(Get<RadioButton>("Nav" + tab)); }
        }

        // O mesmo que um clique, com tudo o que o botão faz.
        static void Press(ButtonBase b)
        {
            if (b != null && b.IsEnabled) typeof(ButtonBase).GetMethod("OnClick", BindingFlags.Instance | BindingFlags.NonPublic).Invoke(b, null);
        }

        // Depois de escolher uma qualidade pronta as linhas são refeitas; o contorno volta para a lista.
        void KeepFocus() { if (ring != null && presetBox != null) { presetBox.UpdateLayout(); Focus(presetBox); } }
    }
}