using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;

namespace Largada
{
    // As frases do launcher em sete línguas. A língua fica em jogo\idioma.txt e é a mesma do jogo:
    // o jogo grava ali quando a pessoa escolhe a bandeira, e o launcher grava quando ela troca por aqui.
    public static partial class L
    {
        public static readonly string[] Codes = { "pt", "en", "fr", "nl", "de", "it", "es" };
        public static readonly string[] Names = { "Português", "English", "Français", "Nederlands", "Deutsch", "Italiano", "Español" };
        public static readonly HashSet<string> Missing = new HashSet<string>(); // só para os testes
        public static int Now;
        static string file;
        static readonly Dictionary<string, int> where;

        static L() { where = Index(); } // depois da tabela, que fica no outro arquivo

        static Dictionary<string, int> Index()
        {
            var d = new Dictionary<string, int>();
            for (int i = 0; i < Table.Length; i += Codes.Length) d[Table[i]] = i;
            return d;
        }

        public static void Start(string gameFolder) { file = Path.Combine(gameFolder, "idioma.txt"); Now = Read(); }

        // Sem escolha ainda, vale a língua do Windows; se não for nenhuma das sete, inglês.
        static int Read()
        {
            try { if (File.Exists(file)) { int i = Array.IndexOf(Codes, File.ReadAllText(file).Trim().ToLowerInvariant()); if (i >= 0) return i; } }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            int w = Array.IndexOf(Codes, CultureInfo.CurrentUICulture.TwoLetterISOLanguageName);
            return w >= 0 ? w : 1;
        }

        // Verdadeiro quando a língua mudou, por exemplo pela bandeira escolhida no jogo.
        public static bool Reload() { int before = Now; Now = Read(); return Now != before; }

        public static void Choose(int language)
        {
            Now = language;
            try { File.WriteAllText(file, Codes[language]); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { } // pasta protegida: vale só até fechar
        }

        public static string T(string portuguese)
        {
            int i;
            if (string.IsNullOrEmpty(portuguese)) return portuguese;
            if (!where.TryGetValue(portuguese, out i)) { lock (Missing) Missing.Add(portuguese); return portuguese; }
            return Table[i + Now];
        }

        public static string F(string portuguese, params object[] parts) { return string.Format(CultureInfo.InvariantCulture, T(portuguese), parts); }

        // Os textos fixos da janela: guarda o português de cada um para poder trocar com ela aberta.
        public static List<Action> Fixed(DependencyObject root)
        {
            var all = new List<Action>();
            Walk(root, all);
            return all;
        }

        static void Walk(DependencyObject o, List<Action> all)
        {
            var t = o as TextBlock; var c = o as ContentControl; var f = o as FrameworkElement;
            if (t != null && where.ContainsKey(t.Text)) { string s = t.Text; all.Add(delegate { t.Text = T(s); }); }
            if (c != null && c.Content is string && where.ContainsKey((string)c.Content)) { string s = (string)c.Content; all.Add(delegate { c.Content = T(s); }); }
            if (f != null && f.ToolTip is string && where.ContainsKey((string)f.ToolTip)) { string s = (string)f.ToolTip; all.Add(delegate { f.ToolTip = T(s); }); }
            string name = AutomationProperties.GetName(o);
            if (!string.IsNullOrEmpty(name) && where.ContainsKey(name)) all.Add(delegate { AutomationProperties.SetName(o, T(name)); });
            foreach (object child in LogicalTreeHelper.GetChildren(o)) if (child is DependencyObject) Walk((DependencyObject)child, all);
        }
    }
}
