// Pacotes de texturas do jogo. Ficam na pasta "textura", ao lado do programa, e o jogo lê direto de lá.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Text.RegularExpressions;

namespace Largada
{
    public class TexturePack
    {
        public string Name;
        public string Path;  // pasta do pacote; em um .zip, o arquivo
        public bool Zip, On;
        public int Files;
        public long Bytes;
    }

    public class TextureLibrary
    {
        // Nome original de cada textura do jogo, por exemplo 1005fccd5389e96b-1ce192bb709a4380-00005de4.dds
        static readonly Regex Valid = new Regex(@"^[0-9a-f]{1,16}(-[0-9a-f]{1,16})?-[0-9a-f]{8}\.(png|dds)$", RegexOptions.IgnoreCase);

        public const string FolderName = "textura", LooseName = "Texturas soltas";
        public readonly string Root;
        readonly HashSet<string> off;

        public TextureLibrary(string root, IEnumerable<string> disabled)
        {
            Root = root;
            off = new HashSet<string>(disabled, StringComparer.OrdinalIgnoreCase);
        }

        public static bool IsTexture(string file) { return Valid.IsMatch(System.IO.Path.GetFileName(file)); }

        // Muda quando algo entra ou sai da pasta.
        public string Signature()
        {
            var s = new System.Text.StringBuilder();
            if (Directory.Exists(Root))
                foreach (FileSystemInfo f in new DirectoryInfo(Root).GetFileSystemInfos())
                    s.Append(f.FullName).Append(f.LastWriteTimeUtc.Ticks).Append(f is FileInfo ? ((FileInfo)f).Length : 0).Append('|');
            return s.ToString();
        }

        static List<FileInfo> Textures(string dir, bool deep)
        {
            var found = new List<FileInfo>();
            if (Directory.Exists(dir))
                foreach (FileInfo f in new DirectoryInfo(dir).GetFiles("*", deep ? SearchOption.AllDirectories : SearchOption.TopDirectoryOnly))
                    if (IsTexture(f.Name)) found.Add(f);
            return found;
        }

        // Pastas primeiro; um .zip só aparece enquanto não foi aberto.
        public List<TexturePack> List()
        {
            var packs = new List<TexturePack>();
            if (!Directory.Exists(Root)) return packs;
            foreach (string dir in Directory.GetDirectories(Root))
                if (!System.IO.Path.GetFileName(dir).StartsWith(".")) Add(packs, new TexturePack { Name = System.IO.Path.GetFileName(dir), Path = dir }, Textures(dir, true)); // "." = cópia que não terminou
            List<FileInfo> loose = Textures(Root, false);
            if (loose.Count > 0) Add(packs, new TexturePack { Name = LooseName, Path = Root }, loose);
            foreach (string zip in Directory.GetFiles(Root, "*.zip"))
            {
                string name = NameFor(zip);
                if (packs.Exists(delegate(TexturePack q) { return string.Equals(q.Name, name, StringComparison.OrdinalIgnoreCase); })) continue;
                var p = new TexturePack { Name = name, Path = zip, Zip = true };
                var inside = new List<string>();
                try
                {
                    using (ZipArchive z = OpenZip(zip))
                    {
                        Func<string, string> packOf = Packs(Paths(z), name);
                        foreach (ZipArchiveEntry e in z.Entries)
                            if (e.Length > 0 && IsTexture(e.Name)) { p.Files++; p.Bytes += e.Length; string pack = packOf(e.FullName); if (!Has(inside, pack)) inside.Add(pack); }
                    }
                }
                catch (InvalidDataException) { } // corrompido: aparece com 0 texturas
                catch (IOException) { }          // ainda sendo copiado
                if (inside.Count == 0 || !inside.TrueForAll(delegate(string n) { return Directory.Exists(System.IO.Path.Combine(Root, n)); })) packs.Add(p);
            }
            packs.Sort(delegate(TexturePack a, TexturePack b) { return string.Compare(a.Name, b.Name, StringComparison.CurrentCultureIgnoreCase); });
            return packs;
        }

        void Add(List<TexturePack> packs, TexturePack p, List<FileInfo> files)
        {
            p.Files = files.Count; p.On = files.Count > 0 && !off.Contains(p.Name);
            foreach (FileInfo f in files) p.Bytes += f.Length;
            packs.Add(p);
        }

        // O que o jogo lê: pastas separadas por "|". "\*" = só os arquivos dela, sem as pastas de dentro.
        public string ForGame()
        {
            var on = new List<string>();
            if (Directory.Exists(Root))
            {
                var dirs = new List<string>(Directory.GetDirectories(Root));
                dirs.Sort(StringComparer.CurrentCultureIgnoreCase);
                if (!off.Contains(LooseName)) on.Add(System.IO.Path.Combine(Root, "*")); // texturas soltas valem mais que as dos pacotes
                foreach (string dir in dirs)
                {
                    string name = System.IO.Path.GetFileName(dir);
                    if (!name.StartsWith(".") && !off.Contains(name)) AddFolders(on, dir);
                }
            }
            return string.Join("|", on.ToArray());
        }

        // O Windows cria uma pasta a mais ao extrair um .zip: aí vale a pasta de dentro, onde estão as texturas e a lista de nomes iguais.
        static void AddFolders(List<string> on, string dir)
        {
            string[] inner = Directory.GetDirectories(dir);
            if (inner.Length == 0 || Textures(dir, false).Count > 0) { on.Add(dir); return; }
            Array.Sort(inner, StringComparer.CurrentCultureIgnoreCase);
            foreach (string d in inner) AddFolders(on, d);
        }

        static string NameFor(string source) { return CleanName(File.Exists(source) ? System.IO.Path.GetFileNameWithoutExtension(source) : new DirectoryInfo(source).Name); }

        // "iguais.txt" diz quais nomes são a mesma imagem. Sem ele, parte das texturas não aparece no jogo.
        const string SameNames = "iguais.txt";
        static bool IsList(string file, long bytes) { return string.Equals(System.IO.Path.GetFileName(file), SameNames, StringComparison.OrdinalIgnoreCase) && bytes < (16L << 20); }

        // Uma origem com várias pastas de texturas na raiz traz um pacote em cada uma; as outras viram um pacote só, com o nome da origem.
        static Func<string, string> Packs(IEnumerable<string> paths, string name)
        {
            var tops = new List<string>();
            foreach (string path in paths)
            {
                if (!IsTexture(path)) continue;
                string top = Top(path);
                if (top.Length == 0) return delegate { return name; };
                if (!Has(tops, top)) tops.Add(top);
            }
            if (tops.Count < 2) return delegate { return name; };
            return delegate(string path) { return CleanName(Top(path)); };
        }

        static string Top(string path) { int cut = path.IndexOfAny(new[] { '/', '\\' }); return cut < 0 ? "" : path.Substring(0, cut); }

        class Piece { public string Pack, Name; public long Bytes; public Func<Stream> Open; }

        // Copia para a pasta "textura" só as texturas válidas de uma pasta ou .zip. Devolve os pacotes e quantas entraram.
        public int Import(string source, Action<int, int> progress, out List<string> names) { return Import(source, false, new List<string>(), progress, out names); }

        // missingOnly: os pacotes que a pessoa já tem ficam como estão e só entram os que faltam.
        // old: pastas de uma versão anterior, que vão para a Lixeira quando as novas estiverem prontas.
        public int Import(string source, bool missingOnly, List<string> old, Action<int, int> progress, out List<string> names)
        {
            string name = NameFor(source);
            if (File.Exists(source))
                using (ZipArchive z = OpenZip(source))
                {
                    var pieces = new List<Piece>();
                    Func<string, string> packOf = Packs(Paths(z), name);
                    foreach (ZipArchiveEntry item in z.Entries)
                    {
                        ZipArchiveEntry e = item;
                        if (e.Length > 0 && (IsTexture(e.Name) || IsList(e.Name, e.Length))) pieces.Add(new Piece { Pack = packOf(e.FullName), Name = e.Name, Bytes = e.Length, Open = delegate { return e.Open(); } });
                    }
                    if (missingOnly) pieces.RemoveAll(delegate(Piece p) { return Directory.Exists(System.IO.Path.Combine(Root, p.Pack)); });
                    return Copy(pieces, old, progress, out names);
                }
            if (Inside(source, Root)) throw new IOException(L.T("Essa pasta já está dentro da pasta textura. É só marcar."));
            var found = new List<Piece>();
            var files = new List<FileInfo>(new DirectoryInfo(source).GetFiles("*", SearchOption.AllDirectories));
            int root = System.IO.Path.GetFullPath(source).TrimEnd('\\').Length + 1;
            Func<string, string> pack = Packs(files.ConvertAll(delegate(FileInfo f) { return f.FullName.Substring(root); }), name);
            foreach (FileInfo item in files)
            {
                FileInfo f = item;
                if (IsTexture(f.Name) || IsList(f.Name, f.Length)) found.Add(new Piece { Pack = pack(f.FullName.Substring(root)), Name = f.Name, Bytes = f.Length, Open = delegate { return f.OpenRead(); } });
            }
            return Copy(found, old, progress, out names);
        }

        int Copy(List<Piece> pieces, List<string> old, Action<int, int> progress, out List<string> names)
        {
            names = new List<string>();
            long total = 0;
            foreach (Piece p in pieces)
            {
                total += p.Bytes;
                if (IsTexture(p.Name) && !Has(names, p.Pack)) names.Add(p.Pack);
            }
            if (names.Count == 0) throw new InvalidDataException(L.T("Não achei texturas deste jogo aí. Os arquivos precisam ser .png ou .dds com o nome original da textura."));
            foreach (string n in names)
                if (Directory.Exists(System.IO.Path.Combine(Root, n)) && !Has(old, System.IO.Path.Combine(Root, n))) throw new IOException(L.F("O pacote {0} já foi adicionado. Remova o antigo primeiro.", n));
            CheckSpace(total);
            Directory.CreateDirectory(Root);
            try
            {
                foreach (string n in names)
                {
                    string temp = System.IO.Path.Combine(Root, "." + n); // só ganha o nome final quando estiver completa
                    if (Directory.Exists(temp)) Directory.Delete(temp, true);
                    Directory.CreateDirectory(temp);
                }
                for (int i = 0; i < pieces.Count; i++)
                {
                    Piece p = pieces[i];
                    if (!Has(names, p.Pack)) continue;
                    // Usa só o nome do arquivo, já validado: o .zip não escolhe onde gravar.
                    using (Stream input = p.Open())
                    using (var output = new FileStream(System.IO.Path.Combine(Root, "." + p.Pack, IsTexture(p.Name) ? p.Name : SameNames), IsTexture(p.Name) ? FileMode.Create : FileMode.Append))
                        CopyExactly(input, output, p.Bytes);
                    if (i % 25 == 0) progress(i, pieces.Count);
                }
                int done = 0;
                var aside = new List<string>();
                var moved = new List<string>();
                try
                {
                    for (int i = 0; i < old.Count; i++)
                    {
                        string away = System.IO.Path.Combine(Root, ".antigo-" + i);
                        if (Directory.Exists(away)) Directory.Delete(away, true);
                        Directory.Move(old[i], away);
                        aside.Add(away);
                    }
                    foreach (string n in names)
                    {
                        string target = System.IO.Path.Combine(Root, n);
                        Directory.Move(System.IO.Path.Combine(Root, "." + n), target);
                        moved.Add(target);
                        done += Textures(target, false).Count;
                    }
                }
                catch
                {
                    // Volta como estava: sai o que entrou e as antigas retornam ao lugar.
                    foreach (string target in moved) Directory.Delete(target, true);
                    for (int i = aside.Count - 1; i >= 0; i--) Directory.Move(aside[i], old[i]);
                    throw;
                }
                for (int i = 0; i < aside.Count; i++)
                {
                    try
                    {
                        Remove(new TexturePack { Path = aside[i] });
                        string parent = System.IO.Path.GetDirectoryName(old[i]);
                        if (!string.Equals(parent, Root, StringComparison.OrdinalIgnoreCase) && Directory.GetFileSystemEntries(parent).Length == 0) Directory.Delete(parent);
                    }
                    catch (IOException) { } // as novas já estão no lugar; a antiga fica escondida até a próxima vez
                    catch (UnauthorizedAccessException) { }
                    catch (OperationCanceledException) { }
                }
                return done;
            }
            finally
            {
                foreach (string n in names)
                {
                    string temp = System.IO.Path.Combine(Root, "." + n);
                    if (Directory.Exists(temp)) Directory.Delete(temp, true);
                }
            }
        }

        static bool Has(List<string> names, string name) { return names.Exists(delegate(string n) { return string.Equals(n, name, StringComparison.OrdinalIgnoreCase); }); }

        static List<string> Paths(ZipArchive z)
        {
            var all = new List<string>();
            foreach (ZipArchiveEntry e in z.Entries) all.Add(e.FullName);
            return all;
        }

        static ZipArchive OpenZip(string path)
        {
            FileStream file = File.OpenRead(path);
            try { return new ZipArchive(file, ZipArchiveMode.Read); }
            catch (InvalidDataException) { file.Dispose(); throw new InvalidDataException(L.T("Este .zip está corrompido ou incompleto. Baixe ou copie de novo.")); }
        }

        static void CopyExactly(Stream input, Stream output, long size)
        {
            var buffer = new byte[81920];
            long left = size;
            int n;
            while ((n = input.Read(buffer, 0, buffer.Length)) > 0)
            {
                left -= n;
                if (left < 0) throw new InvalidDataException(L.T("O arquivo .zip está corrompido."));
                output.Write(buffer, 0, n);
            }
            if (left != 0) throw new InvalidDataException(L.T("O arquivo .zip está incompleto."));
        }

        void CheckSpace(long bytes)
        {
            var drive = new DriveInfo(System.IO.Path.GetPathRoot(Root));
            if (drive.AvailableFreeSpace < bytes + (200L << 20)) throw new IOException(L.F("Não há espaço livre suficiente em {0} para este pacote.", drive.Name));
        }

        static bool Inside(string path, string parent)
        {
            string p = System.IO.Path.GetFullPath(path).TrimEnd('\\') + "\\", q = System.IO.Path.GetFullPath(parent).TrimEnd('\\') + "\\";
            return p.StartsWith(q, StringComparison.OrdinalIgnoreCase);
        }

        static string CleanName(string name)
        {
            foreach (char c in System.IO.Path.GetInvalidFileNameChars()) name = name.Replace(c, '_');
            name = name.Trim(' ', '.');
            return name.Length == 0 ? "Pacote" : name.Length > 60 ? name.Substring(0, 60).Trim(' ', '.') : name;
        }

        // Vai para a Lixeira, para dar para recuperar.
        public static void Remove(TexturePack p)
        {
            var ui = Microsoft.VisualBasic.FileIO.UIOption.OnlyErrorDialogs; var bin = Microsoft.VisualBasic.FileIO.RecycleOption.SendToRecycleBin;
            if (p.Zip) Microsoft.VisualBasic.FileIO.FileSystem.DeleteFile(p.Path, ui, bin);
            else Microsoft.VisualBasic.FileIO.FileSystem.DeleteDirectory(p.Path, ui, bin);
        }
    }
}
