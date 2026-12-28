// Baixa um arquivo grande por um link e confere se é ele mesmo. Se a internet cair, continua de onde parou.
// As texturas usam o link que está em jogo\baixar-texturas.txt; a atualização, o de Atualizar.cs.
using System;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading;

namespace Largada
{
    public class TextureDownload : Download
    {
        // As primeiras texturas distribuídas. Quem extraiu na mão não tem o registro de qual versão instalou.
        const string First = "b4eb8acc0d97444cf0ac6177aa989481b6839e2db3d21701d909beb2824206d9";
        readonly string[] packs;
        readonly string record;
        public TextureDownload(string gameFolder) : this(gameFolder, new Ini(Path.Combine(gameFolder, "baixar-texturas.txt"))) { }
        TextureDownload(string folder, Ini ini) : this(folder, ini, (ini.Get("Texturas", "Sha256") ?? "").ToLowerInvariant(), Number(ini.Get("Texturas", "Tamanho"))) { }
        TextureDownload(string folder, Ini ini, string sha, long size)
            : base(ini.Get("Texturas", "Link") ?? "", size, sha, Path.Combine(folder, "texturas-" + (sha.Length >= 8 ? sha.Substring(0, 8) : "0") + ".part"), "das texturas", size * 2)
        {
            record = Path.Combine(folder, "texturas-instaladas.txt");
            packs = (ini.Get("Texturas", "Pastas") ?? "").Split(new[] { '|' }, StringSplitOptions.RemoveEmptyEntries);
        }

        static long Number(string text) { long n; long.TryParse(text ?? "", out n); return n; }

        // Sem link, tamanho e conferência completos, o botão nem aparece.
        public bool Ready { get { return Complete && packs.Length > 0; } }

        // Também vale quando a pessoa extraiu com uma pasta a mais no caminho.
        public bool Installed(string textures)
        {
            return Array.TrueForAll(packs, delegate(string p) { return Places(textures, p).Count > 0; });
        }

        static List<string> Places(string textures, string pack)
        {
            var found = new List<string>();
            if (!Directory.Exists(textures)) return found;
            if (Directory.Exists(Path.Combine(textures, pack))) found.Add(Path.Combine(textures, pack));
            foreach (string d in Directory.GetDirectories(textures))
                if (!Path.GetFileName(d).StartsWith(".") && Directory.Exists(Path.Combine(d, pack))) found.Add(Path.Combine(d, pack));
            return found;
        }

        // As pastas que as texturas novas substituem.
        public List<string> Old(string textures)
        {
            var all = new List<string>();
            foreach (string p in packs) all.AddRange(Places(textures, p));
            return all;
        }

        // Tem as texturas, mas de uma versão anterior.
        public bool Outdated(string textures)
        {
            if (!Ready || !Installed(textures)) return false;
            return (File.Exists(record) ? File.ReadAllText(record).Trim() : First) != Sha256;
        }

        public void Record() { File.WriteAllText(record, Sha256); }

        // O versao.txt do site também diz quais são as texturas de agora. Guarda aqui para o botão usar.
        public static void Learn(string gameFolder, Ini site)
        {
            var now = new TextureDownload(gameFolder, site);
            var mine = new TextureDownload(gameFolder);
            if (!now.Ready || (now.Sha256 == mine.Sha256 && now.Link == mine.Link)) return;
            foreach (string p in now.packs) if (p.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 || p.Trim('.', ' ').Length == 0) return; // só nomes de pasta
            var ini = new Ini(Path.Combine(gameFolder, "baixar-texturas.txt"));
            foreach (string k in new[] { "Link", "Tamanho", "Sha256", "Pastas" }) ini.Set("Texturas", k, site.Get("Texturas", k));
            ini.Save(Path.Combine(gameFolder, "baixar-texturas.txt"));
        }

        // Pedaços de downloads de versões que já passaram.
        public void Tidy(string gameFolder)
        {
            foreach (string f in Directory.GetFiles(gameFolder, "texturas-*.part")) if (!Path.GetFileName(f).StartsWith("texturas-" + Sha256.Substring(0, 8))) File.Delete(f);
        }
    }

    public class Download
    {
        public readonly string Link, Sha256;
        public readonly long Size;
        readonly string part, what; // o nome do arquivo parcial leva a conferência: versão nova, arquivo novo
        readonly long unpacked;     // espaço para abrir depois de baixar
        volatile bool stop;
        volatile HttpWebRequest current;

        const int Tries = 6;
        public int Wait = 3000; // espera antes de tentar de novo quando a conexão cai

        public Download(string link, long size, string sha256, string part, string what, long unpacked)
        {
            Link = link; Size = size; Sha256 = sha256; this.part = part; this.what = what; this.unpacked = unpacked;
        }

        public Download(Download d) : this(d.Link, d.Size, d.Sha256, d.part, d.what, d.unpacked) { }

        public static bool Safe(string link)
        {
            Uri u;
            return Uri.TryCreate(link, UriKind.Absolute, out u) && (u.Scheme == Uri.UriSchemeHttps || (u.Scheme == Uri.UriSchemeHttp && u.IsLoopback));
        }

        public bool Complete { get { return Size > 0 && Regex.IsMatch(Sha256, "^[0-9a-f]{64}$") && Safe(Link); } }

        static HttpWebRequest Ask(string link, int wait)
        {
            ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072; // TLS 1.2
            var r = (HttpWebRequest)WebRequest.Create(Direct(link));
            r.UserAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) SpeedRacerLauncher";
            r.Timeout = r.ReadWriteTimeout = wait;
            return r;
        }

        // Um texto pequeno, sem guardar cópia: quem pergunta quer o de agora.
        public static string Text(string link)
        {
            HttpWebRequest r = Ask(link, 10000);
            r.CachePolicy = new System.Net.Cache.RequestCachePolicy(System.Net.Cache.RequestCacheLevel.NoCacheNoStore);
            using (var a = (HttpWebResponse)r.GetResponse())
            using (Stream input = a.GetResponseStream())
            {
                if (a.ContentType.StartsWith("text/html", StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException(L.T("O link abriu uma página."));
                var all = new MemoryStream();
                var buffer = new byte[8192];
                int n;
                while ((n = input.Read(buffer, 0, buffer.Length)) > 0) { all.Write(buffer, 0, n); if (all.Length > 65536) throw new InvalidDataException(L.T("Arquivo grande demais.")); }
                return System.Text.Encoding.UTF8.GetString(all.ToArray());
            }
        }

        public void Cancel()
        {
            stop = true;
            HttpWebRequest r = current;
            if (r != null) r.Abort();
        }

        // Os links de compartilhar abrem uma página; aqui viram o endereço do arquivo.
        public static string Direct(string link)
        {
            var u = new Uri(link);
            string host = u.Host.ToLowerInvariant();
            if (host == "drive.google.com" || host == "docs.google.com" || host == "drive.usercontent.google.com")
            {
                Match m = Regex.Match(link, @"(?:/d/|[?&]id=)([A-Za-z0-9_-]{10,})");
                if (m.Success) return "https://drive.usercontent.google.com/download?id=" + m.Groups[1].Value + "&export=download&confirm=t";
            }
            if (host == "www.dropbox.com" || host == "dropbox.com")
            {
                string clean = Regex.Replace(link, @"([?&])dl=[01](&|$)", "$1").TrimEnd('?', '&');
                return clean + (clean.IndexOf('?') < 0 ? "?" : "&") + "dl=1";
            }
            return link;
        }

        long Have { get { var f = new FileInfo(part); return f.Exists ? f.Length : 0; } }

        // Devolve o .zip conferido, ou null se a pessoa cancelou. progress recebe quantos bytes já chegaram.
        public string Run(Action<long> progress)
        {
            if (Have > Size) File.Delete(part);
            var drive = new DriveInfo(Path.GetPathRoot(part));
            if (drive.AvailableFreeSpace < Size - Have + unpacked) throw new IOException(L.F("Falta espaço em {0}. Precisa de uns {1} GB livres para baixar e abrir.", drive.Name, Math.Max(1, (Size + unpacked + (1L << 29)) >> 30)));
            int failed = 0;
            while (!stop && Have < Size)
            {
                long before = Have;
                try { Piece(progress); }
                catch (WebException e)
                {
                    if (stop) break;
                    var answer = e.Response as HttpWebResponse;
                    if (answer != null)
                    {
                        int code = (int)answer.StatusCode;
                        answer.Close();
                        if (code == 416) { File.Delete(part); before = 0; }
                        else if (code < 500 && code != 408 && code != 429) throw new InvalidDataException(L.F("O link " + what + " não está funcionando (erro {0}). Avise quem te passou o jogo.", code));
                    }
                }
                catch (IOException) { if (stop) break; if (drive.AvailableFreeSpace < (50L << 20)) throw; }
                if (stop || Have >= Size) break;
                failed = Have > before ? 0 : failed + 1;
                if (failed >= Tries) throw new IOException(L.T("A internet caiu ou o site não respondeu. Clique de novo para continuar de onde parou."));
                for (int i = 0; i < Wait && !stop; i += 100) Thread.Sleep(100);
            }
            if (stop) return null;
            if (Hash() != Sha256) { File.Delete(part); throw new InvalidDataException(L.T("O arquivo baixado veio com defeito. Foi apagado; tente de novo.")); }
            return part;
        }

        void Piece(Action<long> progress)
        {
            long have = Have;
            HttpWebRequest r = Ask(Link, 30000);
            if (have > 0) r.AddRange(have);
            current = r;
            try
            {
                if (stop) return;
                using (var a = (HttpWebResponse)r.GetResponse())
                {
                    if (a.ContentType.StartsWith("text/html", StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException(L.T("O link abriu uma página em vez do arquivo. Pode ser o limite de downloads do site: tente mais tarde ou avise quem te passou o jogo."));
                    bool goesOn = a.StatusCode == HttpStatusCode.PartialContent;
                    if (goesOn && !(a.Headers["Content-Range"] ?? "").StartsWith("bytes " + have + "-", StringComparison.OrdinalIgnoreCase)) { goesOn = false; if (have > 0) { File.Delete(part); return; } }
                    using (Stream input = a.GetResponseStream())
                    using (var output = new FileStream(part, goesOn ? FileMode.Append : FileMode.Create))
                    {
                        var buffer = new byte[81920];
                        long done = output.Position;
                        int n;
                        while (!stop && (n = input.Read(buffer, 0, buffer.Length)) > 0)
                        {
                            if (done + n > Size) { output.Close(); File.Delete(part); throw new InvalidDataException(L.T("O link não leva ao arquivo certo. Avise quem te passou o jogo.")); }
                            output.Write(buffer, 0, n);
                            done += n;
                            progress(done);
                        }
                    }
                }
            }
            finally { current = null; }
        }

        string Hash()
        {
            using (var sha = new SHA256CryptoServiceProvider())
            using (var f = new FileStream(part, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20))
                return BitConverter.ToString(sha.ComputeHash(f)).Replace("-", "").ToLowerInvariant();
        }

        public void Clean() { try { File.Delete(part); } catch (IOException) { } catch (UnauthorizedAccessException) { } }
    }
}
