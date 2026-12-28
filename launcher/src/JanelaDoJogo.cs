// Aparência da janela do jogo: símbolo do Speed Racer, bordas brancas e um botão próprio na barra de tarefas.
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.InteropServices;

namespace Largada
{
    public static class GameWindow
    {
        [StructLayout(LayoutKind.Sequential, Pack = 4)] struct Key { public Guid Set; public uint Id; }
        [StructLayout(LayoutKind.Explicit, Size = 24)] struct Value { [FieldOffset(0)] public ushort Type; [FieldOffset(8)] public IntPtr Text; }
        [ComImport, Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        interface IStore { void Count(out uint n); void At(uint i, out Key k); void Get(ref Key k, out Value v); void Set(ref Key k, ref Value v); void Commit(); }

        delegate bool EnumProc(IntPtr h, IntPtr l);
        [DllImport("user32")] static extern bool EnumWindows(EnumProc f, IntPtr l);
        [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
        [DllImport("user32")] static extern int GetSystemMetrics(int i);
        [DllImport("user32", CharSet = CharSet.Unicode)] static extern uint PrivateExtractIcons(string file, int index, int cx, int cy, out IntPtr icon, out uint id, uint n, uint flags);
        [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr h, uint msg, IntPtr w, IntPtr l, uint flags, uint ms, out IntPtr result);
        [DllImport("dwmapi")] static extern int DwmSetWindowAttribute(IntPtr h, int attribute, ref int value, int size);
        [DllImport("shell32")] static extern int SHGetPropertyStoreForWindow(IntPtr h, ref Guid iid, out IStore store);
        [DllImport("ole32")] static extern int PropVariantClear(ref Value v);

        const uint GetIcon = 0x7F, SetIcon = 0x80;
        const string AppId = "SpeedRacer.Jogo";
        static readonly string Exe = Assembly.GetExecutingAssembly().Location;
        static IntPtr small, big;

        // Chamado várias vezes: só mexe na janela que ainda não está com o nosso símbolo.
        public static void Dress(int process)
        {
            foreach (IntPtr h in Windows(process))
                if (!Dressed(h)) Apply(h);
        }

        public static List<IntPtr> Windows(int process)
        {
            var list = new List<IntPtr>();
            EnumWindows(delegate(IntPtr h, IntPtr l) { if (IsWindowVisible(h) && Win.ProcessOf(h) == process) list.Add(h); return true; }, IntPtr.Zero);
            return list;
        }

        public static bool Dressed(IntPtr h) { return big != IntPtr.Zero && Ask(h, GetIcon, 1, IntPtr.Zero) == big && Ask(h, GetIcon, 0, IntPtr.Zero) == small; }

        // 2 = desiste se a janela estiver travada, sem prender o launcher
        static IntPtr Ask(IntPtr h, uint msg, int w, IntPtr l) { IntPtr r; return SendMessageTimeout(h, msg, new IntPtr(w), l, 2, 100, out r) == IntPtr.Zero ? IntPtr.Zero : r; }

        static void Apply(IntPtr h)
        {
            uint id;
            if (small == IntPtr.Zero) PrivateExtractIcons(Exe, 0, GetSystemMetrics(49), GetSystemMetrics(50), out small, out id, 1, 0);
            if (big == IntPtr.Zero) PrivateExtractIcons(Exe, 0, GetSystemMetrics(11), GetSystemMetrics(12), out big, out id, 1, 0);
            Ask(h, SetIcon, 0, small);
            Ask(h, SetIcon, 1, big);
            Color(h, 20, 0);          // barra clara
            Color(h, 35, 0xFFFFFF);   // fundo da barra
            Color(h, 36, 0x000000);   // texto da barra
            Color(h, 34, 0xFFFFFF);   // borda
            Taskbar(h);
        }

        static void Color(IntPtr h, int attribute, int value) { DwmSetWindowAttribute(h, attribute, ref value, 4); }

        static void Taskbar(IntPtr h)
        {
            var iid = new Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99");
            IStore store;
            if (SHGetPropertyStoreForWindow(h, ref iid, out store) != 0) return;
            try
            {
                Text(store, 2, "\"" + Exe + "\"");
                Text(store, 4, "Speed Racer");
                Text(store, 3, Exe + ",0");
                Text(store, 5, AppId); // por último: é o que faz a barra de tarefas reler os outros
                store.Commit();
            }
            catch (COMException) { } // sem isso a barra só agrupa pelo programa original
            finally { Marshal.ReleaseComObject(store); }
        }

        static void Text(IStore store, uint id, string text)
        {
            var k = new Key { Set = new Guid("9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3"), Id = id };
            var v = new Value { Type = 31, Text = Marshal.StringToCoTaskMemUni(text) };
            try { store.Set(ref k, ref v); } finally { PropVariantClear(ref v); }
        }
    }
}