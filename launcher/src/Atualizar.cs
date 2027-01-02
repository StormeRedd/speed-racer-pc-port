// Versão nova do Speed Racer. jogo\atualizar.txt diz qual versão está instalada e o link de um arquivo pequeno (versao.txt)
// que diz qual é a mais nova e onde está o .zip dela. Jogos salvos, ajustes, ISO e texturas da pessoa nunca são mexidos.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;

namespace Largada
{
    public class Update
    {
        const string Section = "Atualizacao", ZipTop = "Speed Racer/", Launcher = "Speed Racer.exe";
        static readonly string[] Needed = { Launcher, "jogo\\SpeedRacer.exe", "jogo\\atualizar.txt" };
        static readonly string[] Personal = { "textura\\", "jogo\\salvos\\", "jogo\\cache\\", "jogo\\disco\\", "jogo\\config.ini", "jogo\\texturas-instaladas.txt", "largada.ini" };

        public readonly string Installed;
        public string Latest, News = "";
        public Download File;
        readonly string home, game, link, staging, old, mark;

        public Update(string home)
        {
            this.home = home;
            game = Path.Combine(home, "jogo");
            var ini = new Ini(Path.Combine(game, "atualizar.txt"));
            Installed = ini.Get(Section, "Versao") ?? "";
            link = ini.Get(Section, "Link") ?? "";
            staging = Path.Combine(game, "atualizacao");
            old = Path.Combine(game, "versao-anterior");
            mark = Path.Combine(game, "atualizando.txt");
        }

        // true = tem versão mais nova. Sem internet ou sem link, fica quieto.
        public bool Check()
        {
            Version mine, theirs;
            if (!Download.Safe(link) || !Version.TryParse(Installed, out mine)) return false;
            string text;
            try { text = Download.Text(link); }
            catch (System.Net.WebException) { return false; }
            catch (IOException) { return false; }
            catch (InvalidDataException) { return false; }
            var ini = new Ini(text.TrimStart('\uFEFF').Split(new[] { "\r\n", "\n" }, StringSplitOptions.None));
            string latest = ini.Get(Section, "Versao") ?? "", sha = (ini.Get(Section, "Sha256") ?? "").ToLowerInvariant();
            long size;
            if (!Version.TryParse(latest, out theirs) || theirs < mine) return false; // o site ainda está na versão anterior: as texturas de lá também
            try { TextureDownload.Learn(game, ini); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            try { LearnServer(ini.Get(Section, "Servidor") ?? ""); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            if (theirs == mine || !long.TryParse(ini.Get(Section, "Tamanho") ?? "", out size)) return false;
            var d = new Download(ini.Get(Section, "Link") ?? "", size, sha, Path.Combine(game, "atualizacao-" + (sha.Length >= 8 ? sha.Substring(0, 8) : "0") + ".part"), "da atualização", size * 2);
            if (!d.Complete) return false;
            Latest = latest; File = d;
            News = (ini.Get(Section, "Novidades-" + L.Codes[L.Now]) ?? ini.Get(Section, "Novidades") ?? "").Trim();
            if (News.Length > 300) News = News.Substring(0, 300) + "...";
            return true;
        }

        // O jogo aberto avisa a pessoa: a versão nova fica escrita num arquivo que ele olha. "" = não há nenhuma.
        public static void TellGame(string game, string latest)
        {
            string file = Path.Combine(game, "cache", "versao-nova.txt");
            try
            {
                if (latest.Length == 0) { if (System.IO.File.Exists(file)) System.IO.File.Delete(file); return; }
                Directory.CreateDirectory(Path.GetDirectoryName(file));
                System.IO.File.WriteAllText(file, latest + "\r\n");
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        // O endereço do servidor do online, se houver um: "nome:porta". "nenhum" volta ao jeito sem servidor; sem a linha, nada muda.
        void LearnServer(string at)
        {
            string file = Path.Combine(game, "servidor.txt");
            if (at == "nenhum") { if (System.IO.File.Exists(file)) System.IO.File.Delete(file); return; }
            if (!System.Text.RegularExpressions.Regex.IsMatch(at, @"\A[A-Za-z0-9][A-Za-z0-9.-]{2,79}:[0-9]{2,5}\z")) return;
            if (!System.IO.File.Exists(file) || System.IO.File.ReadAllText(file).Trim() != at) System.IO.File.WriteAllText(file, at + "\r\n");
        }

        // Troca os arquivos pelos do .zip. Se algo falhar no meio, volta tudo como estava. O jogo precisa estar fechado.
        public void Apply(string zip, Action<int, int> progress)
        {
            Remove(staging); Remove(old);
            List<string> files;
            try { files = Unpack(zip, progress); }
            catch { Remove(staging); throw; }
            var done = new List<string>();
            System.IO.File.WriteAllText(mark, Latest);
            try
            {
                foreach (string f in files)
                {
                    string target = Path.Combine(home, f), before = Path.Combine(old, f);
                    Directory.CreateDirectory(Path.GetDirectoryName(target));
                    if (System.IO.File.Exists(target))
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(before));
                        System.IO.File.Move(target, before); // o Windows deixa mudar de lugar até o programa que está aberto
                    }
                    done.Add(f);
                    System.IO.File.Move(Path.Combine(staging, f), target);
                }
            }
            catch
            {
                Back(done);
                System.IO.File.Delete(mark); Remove(staging); Remove(old);
                throw;
            }
            System.IO.File.Delete(mark);
            Remove(staging);
        }

        void Back(List<string> files)
        {
            for (int i = files.Count - 1; i >= 0; i--)
            {
                string target = Path.Combine(home, files[i]), before = Path.Combine(old, files[i]);
                if (System.IO.File.Exists(target)) System.IO.File.Delete(target);
                if (System.IO.File.Exists(before)) System.IO.File.Move(before, target);
            }
        }

        // Ao abrir: apaga o que sobrou da versão antiga. Devolve true se acabou de atualizar.
        // Se o computador desligou no meio da troca, volta para a versão que funcionava.
        public bool Finish()
        {
            try
            {
                bool cut = System.IO.File.Exists(mark), changed = Directory.Exists(old);
                if (cut && changed && !System.IO.File.Exists(Path.Combine(old, Launcher))) // o launcher é o último a ser trocado
                {
                    var files = new List<string>();
                    foreach (string f in Directory.GetFiles(old, "*", SearchOption.AllDirectories)) files.Add(f.Substring(old.Length + 1));
                    Back(files);
                    changed = false;
                }
                if (cut) System.IO.File.Delete(mark);
                Remove(staging); Remove(old);
                foreach (string f in Directory.GetFiles(game, "atualizacao-*.part")) if (changed) System.IO.File.Delete(f);
                return changed;
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { } // fica para a próxima vez
            return false;
        }

        List<string> Unpack(string zip, Action<int, int> progress)
        {
            var files = new List<string>();
            using (FileStream file = System.IO.File.OpenRead(zip))
            using (var z = new ZipArchive(file, ZipArchiveMode.Read))
            {
                int i = 0;
                foreach (ZipArchiveEntry e in z.Entries)
                {
                    if (i++ % 25 == 0) progress(i, z.Entries.Count);
                    string name = e.FullName.Replace('\\', '/');
                    if (name.EndsWith("/")) continue;
                    if (!name.StartsWith(ZipTop, StringComparison.Ordinal)) throw Wrong();
                    string f = name.Substring(ZipTop.Length).Replace('/', '\\');
                    string to = Path.GetFullPath(Path.Combine(staging, f));
                    if (f.IndexOf(':') >= 0 || !to.StartsWith(Path.GetFullPath(staging) + "\\", StringComparison.OrdinalIgnoreCase)) throw Wrong(); // o .zip não escolhe onde gravar
                    f = to.Substring(Path.GetFullPath(staging).Length + 1);
                    if (Array.Exists(Personal, delegate(string p) { return f.StartsWith(p, StringComparison.OrdinalIgnoreCase); })) continue;
                    Directory.CreateDirectory(Path.GetDirectoryName(to));
                    e.ExtractTo(to);
                    files.Add(f);
                }
            }
            foreach (string n in Needed) if (!files.Exists(delegate(string f) { return string.Equals(f, n, StringComparison.OrdinalIgnoreCase); })) throw Wrong();
            if (new Ini(Path.Combine(staging, "jogo\\atualizar.txt")).Get(Section, "Versao") != Latest) throw Wrong(); // senão pediria para atualizar para sempre
            files.RemoveAll(delegate(string f) { return string.Equals(f, Launcher, StringComparison.OrdinalIgnoreCase); });
            files.Add(Launcher);
            return files;
        }

        static InvalidDataException Wrong() { return new InvalidDataException(L.T("O arquivo da atualização não está completo. Nada foi mudado; avise quem te passou o jogo.")); }
        static void Remove(string dir) { if (Directory.Exists(dir)) Directory.Delete(dir, true); }
    }

    static class ZipExtra
    {
        public static void ExtractTo(this ZipArchiveEntry e, string to)
        {
            using (Stream input = e.Open())
            using (FileStream output = File.Create(to))
            {
                input.CopyTo(output);
                if (output.Length != e.Length) throw new InvalidDataException(L.T("O arquivo da atualização veio com defeito."));
            }
        }
    }
}
