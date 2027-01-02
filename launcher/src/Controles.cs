// Mapa de botões do jogo (teclado e controle) e leitura do controle conectado.
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Input;

namespace Largada
{
    public class PadButton
    {
        public string Id, Label, Key, Pad;
        public bool Stick; // direções dos analógicos: fixas no controle, livres no teclado
        public PadButton(string id, string label, string key, string pad, bool stick)
        {
            Id = id; Label = label; Key = key; Pad = pad; Stick = stick;
        }
    }

    // Teclas e botões do jogo, gravados em jogo\config.ini.
    public class PadProfile
    {
        // Na ordem em que aparecem no launcher. O nome é o que o botão faz no jogo; sem nome, o jogo não usa e a linha não aparece.
        public static readonly PadButton[] Buttons = {
            new PadButton("R2", "Acelerar", "W", "+RightTrigger", false),
            new PadButton("R1", "Frear e dar ré", "S", "RightShoulder", false),
            new PadButton("LLeft", "Virar à esquerda", "A", "-LeftX", true),
            new PadButton("LRight", "Virar à direita", "D", "+LeftX", true),
            new PadButton("L2", "Turbo", "E", "+LeftTrigger", false),
            new PadButton("L1", "Turbo vira energia", "Q", "LeftShoulder", false),
            new PadButton("Square", "Golpe para a esquerda", "J", "FaceWest", false),
            new PadButton("Circle", "Golpe para a direita", "L", "FaceEast", false),
            new PadButton("Cross", "Girar 180° · Confirmar", "Space", "FaceSouth", false),
            new PadButton("Triangle", "Olhar para trás · Voltar", "I", "FaceNorth", false),
            new PadButton("R3", "Pular", "C", "RightStick", false),
            new PadButton("Select", "Trocar a câmera", "Backspace", "Back", false),
            new PadButton("RUp", "Pulo para a frente", "T", "-RightY", true),
            new PadButton("RDown", "Pulo para trás", "G", "+RightY", true),
            new PadButton("RLeft", "Pulo para a esquerda", "F", "-RightX", true),
            new PadButton("RRight", "Pulo para a direita", "H", "+RightX", true),
            new PadButton("Up", "Menu: cima", "Up", "DPadUp", false),
            new PadButton("Down", "Menu: baixo", "Down", "DPadDown", false),
            new PadButton("Left", "Menu: esquerda · Virar", "Left", "DPadLeft", false),
            new PadButton("Right", "Menu: direita · Virar", "Right", "DPadRight", false),
            new PadButton("Start", "Pausar", "Return", "Start", false),
            new PadButton("L3", "Freio de mão", "Z", "LeftStick", false),
            new PadButton("LUp", "", "", "-LeftY", true),
            new PadButton("LDown", "", "", "+LeftY", true)
        };

        public readonly Dictionary<string, string> Keys = new Dictionary<string, string>();
        public readonly Dictionary<string, string> Pads = new Dictionary<string, string>();
        public int PadIndex;
        public bool Vibration;
        public string Deadzone;

        public PadProfile() { Reset(); }

        public void Reset()
        {
            foreach (PadButton b in Buttons) { Keys[b.Id] = b.Key; Pads[b.Id] = b.Pad; }
            PadIndex = 0; Vibration = true; Deadzone = "0.1"; // um controle parado sempre manda um restinho de movimento
        }

        public void Load(string path)
        {
            Reset();
            var ini = new Ini(path);
            foreach (PadButton b in Buttons)
            {
                Keys[b.Id] = ini.Get("Teclado", b.Id) ?? Keys[b.Id];
                Pads[b.Id] = ini.Get("Botoes", b.Id) ?? Pads[b.Id];
            }
            int n;
            if (int.TryParse(ini.Get("Controle", "Indice"), out n) && n >= 0 && n < 16) PadIndex = n;
            Vibration = ini.Get("Controle", "Vibrar") != "false";
            Deadzone = ini.Get("Controle", "ZonaMorta") ?? "0.1";
        }

        public void Save(string path)
        {
            var ini = new Ini(path);
            ini.Set("Controle", "Indice", PadIndex.ToString());
            ini.Set("Controle", "Vibrar", Vibration ? "true" : "false");
            ini.Set("Controle", "ZonaMorta", Deadzone);
            foreach (PadButton b in Buttons) { ini.Set("Teclado", b.Id, Keys[b.Id]); ini.Set("Botoes", b.Id, Pads[b.Id]); }
            ini.Save(path);
        }

        // Se o botão já era de outra ação, as duas trocam: nenhuma fica sem botão.
        public static void Assign(Dictionary<string, string> map, string id, string value)
        {
            string old = map[id];
            foreach (PadButton b in Buttons)
                if (b.Id != id && map[b.Id] == value) map[b.Id] = old;
            map[id] = value;
        }

        // ---- teclado
        // Só teclas com o mesmo nome em qualquer layout. null = tecla não aceita.
        public static string KeyName(Key k)
        {
            if (k >= Key.A && k <= Key.Z) return k.ToString();
            if (k >= Key.D0 && k <= Key.D9) return ((int)(k - Key.D0)).ToString();
            switch (k)
            {
                case Key.Up: case Key.Down: case Key.Left: case Key.Right:
                case Key.Delete: case Key.Insert: case Key.Home: case Key.End:
                case Key.PageUp: return k == Key.PageUp ? "PageUp" : k.ToString();
                case Key.PageDown: return "PageDown";
                case Key.Return: return "Return";
                case Key.Back: return "Backspace";
                case Key.Space: return "Space";
                case Key.Tab: return "Tab";
                case Key.LeftShift: case Key.RightShift: return "Shift";
                case Key.LeftCtrl: case Key.RightCtrl: return "Control";
                case Key.LeftAlt: case Key.RightAlt: return "Alt";
            }
            return null;
        }

        public static string KeyLabel(string k)
        {
            switch (k)
            {
                case "": return "—";
                case "Up": return L.F("Seta {0}", "↑"); case "Down": return L.F("Seta {0}", "↓"); case "Left": return L.F("Seta {0}", "←"); case "Right": return L.F("Seta {0}", "→");
                case "Return": return "Enter"; case "Space": return L.T("Espaço"); case "Control": return "Ctrl";
            }
            return k;
        }

        public static string PadLabel(string p, bool xbox)
        {
            switch (p)
            {
                case "": return "—";
                case "FaceSouth": return xbox ? "A" : L.T("Cruz");
                case "FaceEast": return xbox ? "B" : L.T("Círculo");
                case "FaceWest": return xbox ? "X" : L.T("Quadrado");
                case "FaceNorth": return xbox ? "Y" : L.T("Triângulo");
                case "LeftShoulder": return xbox ? "LB" : "L1";
                case "RightShoulder": return xbox ? "RB" : "R1";
                case "+LeftTrigger": return xbox ? "LT" : "L2";
                case "+RightTrigger": return xbox ? "RT" : "R2";
                case "LeftStick": return xbox ? "LS" : "L3";
                case "RightStick": return xbox ? "RS" : "R3";
                case "Start": return xbox ? "Menu" : "Options";
                case "Back": return xbox ? "View" : "Create / Share";
                case "DPadUp": return "D-pad ↑"; case "DPadDown": return "D-pad ↓";
                case "DPadLeft": return "D-pad ←"; case "DPadRight": return "D-pad →";
            }
            return p;
        }
    }

    public class PadInfo { public int Index; public string Name; public bool Xbox; public IntPtr Handle; public uint Id; }

    // Usa o mesmo SDL3 do jogo, para a numeração dos controles ser a mesma.
    public class PadReader : IDisposable
    {
        const string Lib = "SDL3.dll";
        const CallingConvention C = CallingConvention.Cdecl;
        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr LoadLibraryW(string path);
        [DllImport(Lib, CallingConvention = C)] [return: MarshalAs(UnmanagedType.I1)] static extern bool SDL_Init(uint flags);
        [DllImport(Lib, CallingConvention = C)] static extern void SDL_QuitSubSystem(uint flags);
        [DllImport(Lib, CallingConvention = C, CharSet = CharSet.Ansi)] [return: MarshalAs(UnmanagedType.I1)] static extern bool SDL_SetHint(string name, string value);
        [DllImport(Lib, CallingConvention = C)] static extern void SDL_UpdateGamepads();
        [DllImport(Lib, CallingConvention = C)] static extern IntPtr SDL_GetGamepads(out int count);
        [DllImport(Lib, CallingConvention = C)] static extern void SDL_free(IntPtr p);
        [DllImport(Lib, CallingConvention = C)] static extern IntPtr SDL_OpenGamepad(uint id);
        [DllImport(Lib, CallingConvention = C)] static extern void SDL_CloseGamepad(IntPtr g);
        [DllImport(Lib, CallingConvention = C)] static extern IntPtr SDL_GetGamepadName(IntPtr g);
        [DllImport(Lib, CallingConvention = C)] static extern int SDL_GetGamepadType(IntPtr g);
        [DllImport(Lib, CallingConvention = C)] static extern int SDL_GetGamepadPlayerIndex(IntPtr g);
        [DllImport(Lib, CallingConvention = C)] [return: MarshalAs(UnmanagedType.I1)] static extern bool SDL_GetGamepadButton(IntPtr g, int button);
        [DllImport(Lib, CallingConvention = C)] static extern short SDL_GetGamepadAxis(IntPtr g, int axis);
        const uint Gamepad = 0x2000;

        // Ordem de SDL_GamepadButton. O botão central (Guide) fica de fora.
        static readonly string[] Names = { "FaceSouth", "FaceEast", "FaceWest", "FaceNorth", "Back", null, "Start", "LeftStick", "RightStick",
            "LeftShoulder", "RightShoulder", "DPadUp", "DPadDown", "DPadLeft", "DPadRight" };

        public readonly List<PadInfo> Pads = new List<PadInfo>();
        bool running;
        public bool Listening { get { return running; } }

        public bool Start(string folder)
        {
            if (running) return true;
            string dll = Path.Combine(folder, Lib);
            if (!File.Exists(dll) || LoadLibraryW(dll) == IntPtr.Zero) return false;
            try
            {
                SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
                running = SDL_Init(Gamepad);
            }
            catch (EntryPointNotFoundException) { running = false; }
            return running;
        }

        // Atualiza a leitura. Devolve true se a lista de controles mudou.
        public bool Poll()
        {
            if (!running) return false;
            SDL_UpdateGamepads();
            int n;
            IntPtr list = SDL_GetGamepads(out n);
            var ids = new List<uint>();
            for (int i = 0; i < n; i++) ids.Add((uint)Marshal.ReadInt32(list, i * 4));
            if (list != IntPtr.Zero) SDL_free(list);

            bool changed = false;
            for (int i = Pads.Count - 1; i >= 0; i--)
                if (!ids.Contains(Pads[i].Id)) { SDL_CloseGamepad(Pads[i].Handle); Pads.RemoveAt(i); changed = true; }
            foreach (uint id in ids)
            {
                if (Pads.Exists(delegate(PadInfo p) { return p.Id == id; })) continue;
                IntPtr g = SDL_OpenGamepad(id);
                if (g == IntPtr.Zero) continue;
                int index = SDL_GetGamepadPlayerIndex(g);
                if (index < 0 || Used(index)) { index = 0; while (Used(index)) index++; }
                int type = SDL_GetGamepadType(g);
                Pads.Add(new PadInfo { Id = id, Handle = g, Index = index, Name = Marshal.PtrToStringAnsi(SDL_GetGamepadName(g)) ?? "Controle", Xbox = type < 4 || type > 6 });
                changed = true;
            }
            return changed;
        }

        bool Used(int index) { return Pads.Exists(delegate(PadInfo p) { return p.Index == index; }); }

        public HashSet<string> Pressed(int index)
        {
            var set = new HashSet<string>();
            PadInfo pad = Pads.Find(delegate(PadInfo p) { return p.Index == index; });
            if (pad == null) return set;
            for (int i = 0; i < Names.Length; i++)
                if (Names[i] != null && SDL_GetGamepadButton(pad.Handle, i)) set.Add(Names[i]);
            Axis(set, pad.Handle, 0, "LeftX"); Axis(set, pad.Handle, 1, "LeftY");
            Axis(set, pad.Handle, 2, "RightX"); Axis(set, pad.Handle, 3, "RightY");
            Axis(set, pad.Handle, 4, "LeftTrigger"); Axis(set, pad.Handle, 5, "RightTrigger");
            return set;
        }

        static void Axis(HashSet<string> set, IntPtr g, int axis, string name)
        {
            short v = SDL_GetGamepadAxis(g, axis);
            if (v > 16000) set.Add("+" + name); else if (v < -16000) set.Add("-" + name);
        }

        // Solta os controles antes de abrir o jogo.
        public void Dispose()
        {
            if (!running) return;
            foreach (PadInfo p in Pads) SDL_CloseGamepad(p.Handle);
            Pads.Clear();
            SDL_QuitSubSystem(Gamepad);
            running = false;
        }
    }
}
