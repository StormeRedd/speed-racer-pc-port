// Launcher do Speed Racer: confere a ISO, ajusta os gráficos e abre o jogo.
// Compila com o csc do .NET Framework (C# 5), que já vem no Windows.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;


namespace Largada
{
    // ---------------------------------------------------------------- ISO
    public class IsoReport
    {
        public bool Ok;            // pode jogar
        public bool KnownVersion;  // CRC igual ao da versão testada
        public string Serial = "", Crc = "", Video = "", Message = "";
        public int Files;
    }

    public static class IsoReader
    {
        public const string Serial = "SLUS-21812";
        public const string KnownCrc = "F2980E1A";
        public const string GameName = "Speed Racer (PS2)";
        const int Sector = 2048;

        class Entry { public string Name; public long Lba; public long Size; public bool Dir; }

        public static IsoReport Analyze(string path)
        {
            var r = new IsoReport();
            try
            {
                using (var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                    Analyze(fs, r);
            }
            catch (InvalidDataException e) { r.Ok = false; r.Message = e.Message; }
            catch (IOException e) { r.Ok = false; r.Message = L.F("Não consegui ler o arquivo: {0}", e.Message); }
            catch (UnauthorizedAccessException) { r.Ok = false; r.Message = L.T("Sem permissão para ler o arquivo."); }
            return r;
        }

        static void Analyze(Stream fs, IsoReport r)
        {
            byte[] pvd = Read(fs, 16, Sector);
            if (pvd[0] != 1 || Encoding.ASCII.GetString(pvd, 1, 5) != "CD001")
                throw new InvalidDataException(L.T("Este arquivo não é uma ISO de PS2 válida."));
            long declared = (long)BitConverter.ToUInt32(pvd, 80) * Sector;
            if (fs.Length < declared)
                throw new InvalidDataException(L.F("ISO incompleta: faltam {0} MB.", (declared - fs.Length) / 1048576 + 1));

            List<Entry> root = ReadDir(fs, BitConverter.ToUInt32(pvd, 158), BitConverter.ToUInt32(pvd, 166));
            r.Files = CountFiles(fs, root, 0);

            Entry cnf = Find(root, "SYSTEM.CNF");
            if (cnf == null || cnf.Size > 65536) throw new InvalidDataException(L.T("A ISO não tem o arquivo de inicialização do PS2."));
            string text = Encoding.ASCII.GetString(Read(fs, cnf.Lba, (int)cnf.Size));
            Match boot = Regex.Match(text, @"BOOT2\s*=\s*cdrom0:\\?([^;\s]+)", RegexOptions.IgnoreCase);
            if (!boot.Success) throw new InvalidDataException(L.T("Este disco não é de PS2."));
            Match video = Regex.Match(text, @"VMODE\s*=\s*(\w+)", RegexOptions.IgnoreCase);
            r.Video = video.Success ? video.Groups[1].Value.ToUpperInvariant() : "?";

            string exe = boot.Groups[1].Value;
            r.Serial = exe.Replace("_", "-").Replace(".", "").ToUpperInvariant();
            if (r.Serial != Serial)
                throw new InvalidDataException(L.F("Este é outro jogo ou outra região ({0}). O launcher aceita {1}.", r.Serial, Serial));

            Entry elf = Find(root, exe);
            if (elf == null || elf.Size < 4 || elf.Size > 64 * 1048576) throw new InvalidDataException(L.T("O executável do jogo não está na ISO."));
            byte[] code = Read(fs, elf.Lba, (int)elf.Size);
            if (code[0] != 0x7F || code[1] != 'E' || code[2] != 'L' || code[3] != 'F')
                throw new InvalidDataException(L.T("O executável do jogo está corrompido."));
            // Cada versão é identificada pelo XOR das palavras de 32 bits do executável.
            uint crc = 0;
            for (int i = 0; i + 3 < code.Length; i += 4) crc ^= BitConverter.ToUInt32(code, i);
            r.Crc = crc.ToString("X8");
            r.KnownVersion = r.Crc == KnownCrc;
            r.Ok = true;
            r.Message = r.KnownVersion ? L.T("ISO reconhecida, pronta para jogar.")
                                       : L.T("Jogo certo, mas versão modificada: pode ter diferenças.");
        }

        static byte[] Read(Stream fs, long lba, int len)
        {
            var b = new byte[len];
            fs.Seek(lba * Sector, SeekOrigin.Begin);
            int got = 0;
            while (got < len)
            {
                int n = fs.Read(b, got, len - got);
                if (n == 0) throw new InvalidDataException(L.T("A ISO termina antes do esperado."));
                got += n;
            }
            return b;
        }

        static List<Entry> ReadDir(Stream fs, long lba, long size)
        {
            if (size <= 0 || size > 4 * 1048576) throw new InvalidDataException(L.T("Pasta inválida dentro da ISO."));
            byte[] d = Read(fs, lba, (int)size);
            var list = new List<Entry>();
            int o = 0;
            while (o < d.Length)
            {
                int len = d[o];
                if (len == 0) { o = (o / Sector + 1) * Sector; continue; }
                if (len < 34 || o + len > d.Length || 33 + d[o + 32] > len) throw new InvalidDataException(L.T("Pasta corrompida dentro da ISO."));
                int nameLen = d[o + 32];
                if (nameLen > 1 || d[o + 33] > 1) // ignora "." e ".."
                {
                    string name = Encoding.ASCII.GetString(d, o + 33, nameLen);
                    int semi = name.IndexOf(';');
                    if (semi >= 0) name = name.Substring(0, semi);
                    list.Add(new Entry
                    {
                        Name = name,
                        Lba = BitConverter.ToUInt32(d, o + 2),
                        Size = BitConverter.ToUInt32(d, o + 10),
                        Dir = (d[o + 25] & 2) != 0
                    });
                }
                o += len;
            }
            return list;
        }

        static int CountFiles(Stream fs, List<Entry> dir, int depth)
        {
            if (depth > 8) return 0;
            int n = 0;
            foreach (Entry e in dir)
            {
                if (e.Lba * Sector + e.Size > fs.Length) throw new InvalidDataException(L.F("ISO incompleta: falta parte de {0}.", e.Name));
                if (e.Dir) { if (e.Size > 0) n += CountFiles(fs, ReadDir(fs, e.Lba, e.Size), depth + 1); }
                else n++;
            }
            return n;
        }

        static Entry Find(List<Entry> dir, string name)
        {
            return dir.Find(delegate(Entry e) { return !e.Dir && string.Equals(e.Name, name, StringComparison.OrdinalIgnoreCase); });
        }
    }

    // ---------------------------------------------------------------- INI
    // Edita linha a linha, para manter tudo o que já estava no arquivo.
    public class Ini
    {
        readonly List<string> lines = new List<string>();
        public Ini(string path) { if (File.Exists(path)) lines.AddRange(File.ReadAllLines(path)); }
        public Ini(IEnumerable<string> text) { lines.AddRange(text); }

        static bool Pair(string line, out string key, out string value)
        {
            key = value = null;
            int eq = line.IndexOf('=');
            if (eq <= 0 || line.TrimStart().StartsWith(";") || line.TrimStart().StartsWith("#")) return false;
            key = line.Substring(0, eq).Trim(); value = line.Substring(eq + 1).Trim();
            return true;
        }

        bool Range(string section, out int from, out int to)
        {
            from = lines.FindIndex(delegate(string l) { return l.Trim() == "[" + section + "]"; }) + 1;
            to = from;
            if (from == 0) return false;
            while (to < lines.Count && !lines[to].TrimStart().StartsWith("[")) to++;
            return true;
        }

        public List<string> GetAll(string section, string key)
        {
            var found = new List<string>();
            int a, b; string k, v;
            if (Range(section, out a, out b))
                for (int i = a; i < b; i++) if (Pair(lines[i], out k, out v) && k == key) found.Add(v);
            return found;
        }

        public string Get(string section, string key)
        {
            List<string> all = GetAll(section, key);
            return all.Count > 0 ? all[0] : null;
        }

        public void Set(string section, string key, string value)
        {
            int a, b; string k, v;
            if (Range(section, out a, out b))
                for (int i = a; i < b; i++)
                    if (Pair(lines[i], out k, out v) && k == key) { lines[i] = key + " = " + value; return; }
            Add(section, key, value);
        }

        public void Add(string section, string key, string value)
        {
            int a, b;
            if (!Range(section, out a, out b))
            {
                if (lines.Count > 0 && lines[lines.Count - 1].Trim() != "") lines.Add("");
                lines.Add("[" + section + "]");
                b = lines.Count;
            }
            while (b > 0 && lines[b - 1].Trim() == "") b--;
            lines.Insert(b, key + " = " + value);
        }

        public void RemoveAll(string section, string key)
        {
            foreach (string v in GetAll(section, key)) Remove(section, key, v);
        }

        public List<string> Values(string section)
        {
            var found = new List<string>();
            int a, b; string k, v;
            if (Range(section, out a, out b))
                for (int i = a; i < b; i++) if (Pair(lines[i], out k, out v)) found.Add(v);
            return found;
        }
        public void Remove(string section, string key, string value)
        {
            int a, b; string k, v;
            if (Range(section, out a, out b))
                for (int i = b - 1; i >= a; i--)
                    if (Pair(lines[i], out k, out v) && k == key && v == value) lines.RemoveAt(i);
        }

        public void Save(string path)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(path));
            string tmp = path + ".tmp";
            File.WriteAllLines(tmp, lines.ToArray(), new UTF8Encoding(false));
            if (File.Exists(path)) File.Replace(tmp, path, null); else File.Move(tmp, path);
        }
    }

    // ---------------------------------------------------------------- Jogo para PC
    // O próprio jogo como programa de Windows, na pasta "jogo". Os ajustes ficam em jogo\config.ini.
    public class PcGame
    {
        public readonly string Exe, Folder, Config;
        public PcGame(string home) { Folder = Path.Combine(home, "jogo"); Exe = Path.Combine(Folder, "SpeedRacer.exe"); Config = Path.Combine(Folder, "config.ini"); }

        // null = tudo certo
        public string Problem() { return File.Exists(Exe) ? null : L.T("Falta o arquivo jogo\\SpeedRacer.exe. Baixe o Speed Racer de novo."); }

        public bool Running()
        {
            foreach (Process p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(Exe)))
                using (p)
                {
                    try { if (string.Equals(p.MainModule.FileName, Exe, StringComparison.OrdinalIgnoreCase)) return true; }
                    catch (System.ComponentModel.Win32Exception) { return true; } // sem acesso: melhor não arriscar
                    catch (InvalidOperationException) { }                         // acabou de fechar
                }
            return false;
        }
    }

    // ---------------------------------------------------------------- Opções
    public class Choice
    {
        public string Label, Value;
        public Choice(string label, string value) { Label = label; Value = value; }
        public override string ToString() { return L.T(Label); }
    }

    // Texto que já vem na língua certa, como o nome de um controle.
    public class Plain : Choice
    {
        public Plain(string label, string value) : base(label, value) { }
        public override string ToString() { return Label; }
    }

    // Conjunto pronto de qualidade. Só mexe nestas opções; o resto fica como a pessoa deixou.
    public class Preset
    {
        public string Name;
        public string[] Values; // chave, valor, chave, valor...

        // Jogo para PC: nitidez, bordas e realce.
        public static Preset[] All()
        {
            return new[] { Pc("Leve · gasta menos", "2", "1", "0", "0", "60", "50"), Pc("Equilibrada · recomendada", "0", "2", "25", "60", "120", "100"), Pc("Máxima", "8", "3", "50", "60", "120", "100") };
        }

        static Preset Pc(string name, string samples, string smooth, string sharpen, string light, string rate, string rich)
        {
            return new Preset { Name = name, Values = new[] { "Amostras", samples, "Serrilhado", smooth, "Realce", sharpen, "Luzes", light, "TexturasNitidas", "true", "Quadros", rate, "Detalhes", rich, "Batidas", rich, "Barreira", rich } };
        }

        public bool Matches(Setting[] all) { return Each(all, delegate(Setting s, string v) { return s.Value == v; }); }
        public void Apply(Setting[] all) { Each(all, delegate(Setting s, string v) { s.Value = v; return true; }); }

        bool Each(Setting[] all, Func<Setting, string, bool> step)
        {
            for (int i = 0; i < Values.Length; i += 2)
                if (!step(Array.Find(all, delegate(Setting s) { return s.Key == Values[i]; }), Values[i + 1])) return false;
            return true;
        }
    }

    public class Setting
    {
        public string Tab, Title, Help, Section, Key, Default;
        public Choice[] Choices;
        public int Most; // barra de arrastar, de 0 até aqui
        public string Loaded, Value; // gravado / escolhido na tela

        public Setting(string tab, string title, string help, string section, string key, string def, params string[] labelValue)
        {
            Tab = tab; Title = title; Help = help; Section = section; Key = key; Default = def;
            Choices = new Choice[labelValue.Length / 2];
            for (int i = 0; i < Choices.Length; i++) Choices[i] = new Choice(labelValue[i * 2], labelValue[i * 2 + 1]);
        }

        public bool IsSwitch { get { return Choices.Length == 0 && Most == 0; } }

        // Valem na hora, sem reabrir.
        public static Setting[] All()
        {
            const string v = "Video", x = "Extras", t = "Textures";
            return new[] {
                new Setting(v, "Visual do jogo", "Moderno: menus, painel e placar redesenhados. Clássico: como no jogo original. Vale ao abrir o jogo.", "Video", "Visual", "moderno",
                    "Moderno · recomendado", "moderno", "Clássico", "classico"),
                new Setting(v, "Resolução", "No automático fica na melhor nitidez que o PC segura. Se você escolher um valor, ele fica sempre assim, em todas as partidas.", "Video", "Amostras", "0",
                    "Automática · recomendado", "0", "Original do PS2", "1", "2x", "2", "4x", "4", "8x · placa forte", "8", "16x · muito pesado", "16"),
                new Setting(v, "Quadros por segundo", "Nas corridas. Em 120 o movimento fica mais fluido, na mesma velocidade de jogo. Os menus ficam em 60.", "Jogo", "Quadros", "120",
                    "60 · gasta menos", "60", "120 · mais fluido", "120"),
                new Setting(v, "Formato da tela", "Preencher se ajusta a qualquer monitor, até ultra wide, sem faixa preta e sem esticar. Esticar deforma os carros.", "Video", "Formato", "Tela",
                    "Preencher · recomendado", "Tela", "16:9", "16:9", "4:3 original", "4:3", "Esticar", "Esticar"),
                new Setting(v, "Tirar serrilhado", "Alisa as bordas dos carros, da pista, das letras e do placar.", "Video", "Serrilhado", "2",
                    "Desligado", "0", "Leve", "1", "Alto · recomendado", "2", "Máximo", "3"),
                new Setting(v, "Luz e sombra", "Brilho nas luzes, sombras com mais relevo e cores mais vivas.", "Video", "Luzes", "60",
                    "Original", "0", "Moderna · recomendado", "60", "Forte", "100"),
                new Setting(v, "Reflexo nos carros", "O cenário aparece na lataria e se mexe junto com a pista.", "Video", "Reflexo", "100",
                    "Original do jogo", "0", "Leve", "60", "Moderno · recomendado", "100", "Forte", "150"),
                new Setting(v, "Vento e velocidade", "No turbo, o vento passa e as bordas da tela borram. Quanto mais rápido, mais forte.", "Video", "Velocidade", "100",
                    "Desligado", "0", "Leve", "50", "Realista · recomendado", "100", "Forte", "150"),
                new Setting(v, "Barreira da velocidade", "Quando você solta os 4 turbos seguidos: o ar aperta, o vapor fecha, o carro quebra a barreira e a luz estica.", "Video", "Barreira", "100",
                    "Original do jogo", "0", "Leve · sem tremer a tela", "50", "Completa · recomendado", "100"),
                new Setting(v, "Efeitos de batida", "Faíscas, pedaços, fumaça e marcas de raspão quando os carros se tocam ou explodem.", "Video", "Batidas", "100",
                    "Original do jogo", "0", "Leve", "50", "Completo · recomendado", "100"),
                new Setting(v, "Detalhes realistas", "Pintura, vidro e pneus dos carros, asfalto, muros, luzes e plateia das pistas. Se a placa de vídeo for fraca, deixe só nos carros.", "Video", "Detalhes", "100",
                    "Desligado", "0", "Só nos carros", "50", "Carros e pistas · recomendado", "100"),
                new Setting(v, "Clima das corridas", "Automático sorteia sol, nublado, chuva, neve, neblina ou noite em cada corrida, conforme a pista, e o tempo pode mudar no meio dela.", "Video", "Chuva", "auto",
                    "Automático · muda sozinho", "auto", "Sempre sol", "sol", "Sempre nublado", "nublado", "Sempre chovendo", "sempre", "Neblina", "neblina", "Neblina com chuva", "neblinachuva", "Noite estrelada", "noite", "Noite com chuva", "noitechuva", "Neve", "neve", "Noite com neve", "noiteneve", "Nevasca · neve com neblina", "nevasca", "Céu original do jogo", "nunca"),
                new Setting(v, "Água e neve na câmera", "Na chuva, gotas batem na lente, se juntam e escorrem com a velocidade e as curvas. Na neve, flocos grudam e derretem, e forma gelo nos cantos. Em túnel e lugar fechado a lente seca.", "Video", "Lente", "100",
                    "Desligado", "0", "Leve", "50", "Normal · recomendado", "100", "Forte", "160"),
                new Setting(v, "Tempestade nos planetas", "Só nas pistas do Grand Prix Space: areia no Cinturão, gelo no Planeta de Gelo, fogo no Templo do Sol e luz esticada no Buraco Negro. No online quem escolhe é a sala.", "Video", "Espaco", "proprio",
                    "Do planeta · recomendado", "proprio", "Desligada", "limpo", "Só poeira estelar", "poeira", "Tempestade solar", "solar", "Sorteada · muda sozinha", "auto"),
                new Setting(v, "Poeira estelar", "Poucos grãos que brilham no ar, da cor de cada planeta, sem atrapalhar a visão.", "Video", "Poeira", "true"),
                new Setting(v, "Clarão do sol", "Na tempestade solar, a imagem clareia de leve de vez em quando. Desligue se a luz incomodar os olhos.", "Video", "Clarao", "true"),
                new Setting(v, "Nuvem de poeira que cega", "Uma nuvem passa pela pista e esconde o caminho por alguns segundos. Deixa a corrida mais difícil.", "Video", "NuvemPoeira", "false"),
                new Setting(v, "V-Sync", "Sincroniza com o monitor e evita cortes na imagem.", "Video", "VSync", "true"),
                new Setting(v, "Monitor no ritmo do jogo", "Em tela cheia ou janela sem borda, o monitor fica em 120 Hz (ou no dobro) enquanto você joga, e o movimento fica liso. Volta sozinho ao sair.", "Video", "Monitor", "true"),
                new Setting("Weak", "Modo para PC fraco", "A imagem fica a mais leve possível: resolução do PS2, sem reflexos, luzes e detalhes extras. A corrida anda na mesma velocidade, e no online você corre com todo mundo. Ao desligar, seus ajustes de Vídeo voltam.", "Video", "Leve", "0",
                    "Desligado", "0", "60 FPS · recomendado", "60", "30 FPS · para os mais fracos", "30"),
                new Setting(x, "Desbloquear tudo", "Libera todos os pilotos, carros, pistas, classes e campeonatos. Desligou, volta como estava. Vale ao abrir o jogo.", "Jogo", "Desbloquear", "false"),
                new Setting(x, "Física dos carros", "Melhorada: responde mais rápido, segura melhor nas curvas e balança menos. A velocidade máxima é a mesma. Vale ao abrir o jogo.", "Jogo", "Fisica", "original",
                    "Original do jogo", "original", "Melhorada", "melhorada"),
                new Setting(x, "Botões na tela do jogo", "No automático, os desenhos mudam na hora para o que você apertar: teclado, PlayStation ou Xbox.", "Jogo", "Icones", "auto",
                    "Automático · o que eu apertar", "auto", "PlayStation", "playstation", "Xbox", "xbox", "Teclado", "teclado", "Original do jogo", "original"),
                new Setting(v, "Realce de nitidez", "Deixa os contornos mais definidos.", "Video", "Realce", "25",
                    "Desligado", "0", "Leve · recomendado", "25", "Médio", "50", "Forte", "75", "Máximo", "100"),
                Sound("Volume geral", "Volume do jogo todo, sem mexer no resto do Windows.", "Volume", 100),
                Sound("Música", "Só a música, nos menus e nas corridas.", "SomMusica", 150),
                Sound("Som do jogo", "Motores, vozes e batidas.", "SomJogo", 150),
                Sound("Som da chuva", "Tudo o que se ouve na chuva: água, trovão, respingos, batidas e deslizes.", "SomChuva", 200),
                Sound("Som da neve", "Tudo o que se ouve na neve: vento, batidas e deslizes.", "SomNeve", 200),
                new Setting(x, "Medir FPS", "O painel completo mostra FPS, média, mínimo, gráfico, processador, placa de vídeo e memória.", "Jogo", "Fps", "false",
                    "Desligado", "false", "Só o FPS", "true", "Painel completo", "completo"),
                new Setting(t, "Usar texturas personalizadas", "Liga ou desliga os pacotes de texturas, na hora. O painel e os menus modernos continuam; para tudo como no jogo original, escolha também o visual Clássico.", "Video", "Texturas", "true"),
                new Setting(t, "Texturas mais nítidas", "Desenha as texturas com a mesma nitidez do 3D.", "Video", "TexturasNitidas", "true"),
                new Setting(t, "Extrair texturas do jogo", "Para criar pacotes: salva cada textura sem troca que aparecer. Vale ao abrir o jogo.", "Video", "Extrair", "false")
            };
        }

        static Setting Sound(string title, string help, string key, int most)
        {
            return new Setting("Sound", title, help, "Jogo", key, "100") { Most = most };
        }

        public string Read(Ini game)
        {
            string v = game.Get(Section, Key) ?? Default;
            if (IsSwitch) v = (v == "1" || v.ToLowerInvariant() == "true") ? "true" : "false";
            return v;
        }

        public void Write(Ini game, string value) { game.Set(Section, Key, value); }
    }
}
