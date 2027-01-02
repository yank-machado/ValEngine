using System.Diagnostics;
using System.Runtime.InteropServices;
using CUE4Parse.FileProvider;

// Extracts all weapons and skins at once, and keeps the original files of knives and buddies. Local data only: none of this goes
// to the repository.
// The main process lists and counts; workers convert in parallel and stop with it. Stopping and calling again continues where it
// was.
static class Extract {
    static readonly (string Folder, string Where)[] Originals = [("knives", "/Equippables/Melee/"),
        ("buddies", "/Equippables/Buddies/")];

    static bool IsReady(string file, string mark) {
        if (!File.Exists(file) || !Versions.IsCurrent(file)) return false;
        using var f = File.OpenRead(file);
        var m = new byte[4];
        return f.Read(m) == 4 && System.Text.Encoding.ASCII.GetString(m) == mark;
    }

    static IEnumerable<CUE4Parse.FileProvider.Objects.GameFile> Files(DefaultFileProvider p, string where) =>
        p.Files.Values.Where(f => f.Path.Contains(where, StringComparison.OrdinalIgnoreCase));
    static string Destination(string cache, string folder, string where, string path) => Path.Combine(cache, folder,
        path[(path.IndexOf(where, StringComparison.OrdinalIgnoreCase) + where.Length)..]);

    [StructLayout(LayoutKind.Sequential)] struct Memory {
        public uint Size, Load;
        public ulong Total, Free, TotalPage, FreePage, TotalVirtual, FreeVirtual, FreeExtended;
    }
    [DllImport("kernel32.dll")] static extern bool GlobalMemoryStatusEx(ref Memory m);

    // Half of the cores, up to 8: leaves machine to play while extracting. Each worker opens the game's files by itself, so more
    // than 5 also need 2 GB of free memory each.
    static int Workers() {
        var n = Math.Clamp(Environment.ProcessorCount / 2, 1, 8);
        var m = new Memory { Size = (uint)Marshal.SizeOf<Memory>() };
        var fit = GlobalMemoryStatusEx(ref m) ? (int)(m.Free >> 31) : 0;
        return Math.Min(n, Math.Max(fit, 5));
    }

    public static int Everything(DefaultFileProvider p, string cache, string? filter) {
        cache = Path.GetFullPath(cache);
        Directory.CreateDirectory(Path.Combine(cache, "skins"));
        var tasks = new List<string>();
        int total = 0, doneCount = 0, failures = 0;
        foreach (var a in Weapon.All.Select(x => x.Name).Append("Knife")) {
            var list = Path.Combine(cache, a + ".skins");
            new Weapon(p, a).Catalog(list);
            total++;
            if (IsReady(Path.Combine(cache, a + ".weapon"), "TRAm")) doneCount++;
            else tasks.Add($"weapon\t{a}");
            foreach (var l in File.ReadAllLines(list).Select(x => x.Split('\t')).Where(x => x.Length == 3)) {
                total++;
                if (IsReady(Path.Combine(cache, "skins", l[1][(l[1].LastIndexOf('/') + 1)..] + ".weapon"), "TRAt"))
                    doneCount++;
                else tasks.Add($"skin\t{l[0]}\t{l[1]}\t{l[2]}");
            }
        }
        foreach (var (folder, where) in Originals)
            for (var i = 0; i < 16; i++) {
                total++;
                if (File.Exists(Path.Combine(cache, folder, $"part{i}.ok"))) doneCount++;
                else tasks.Add($"originals\t{folder}\t{where}\t{i}");
            }
        if (filter != null) {
            tasks = [.. tasks.Where(t => filter == "existing" ? t.StartsWith("weapon\t") || t.StartsWith("skin\t")
                && File.Exists(Path.Combine(cache, "skins", t.Split('\t')[2] is var q ? q[(q.LastIndexOf('/') + 1)..] + ".weapon"
                : "")) : t.Contains(filter, StringComparison.OrdinalIgnoreCase))];
            total = tasks.Count;
            doneCount = 0;
        }
        // Skins in use first.
        var use = Path.Combine(cache, "loadout.txt");
        if (File.Exists(use)) {
            var at = File.ReadAllLines(use).Select(l => l.Split('\t')).Where(l => l.Length == 2).Select(l => l[1]).ToHashSet();
            tasks = [.. tasks.OrderBy(t => t.StartsWith("weapon\t") ? 0 : t.Split('\t') is { Length: 4 } c
                && at.Contains(c[2]) ? 1 : 2)];
        }
        var file = Path.Combine(cache, "extract_queue.txt");
        File.WriteAllLines(file, tasks);
        var clock = Stopwatch.StartNew();
        var start = doneCount;
        var gate = new object();
        Console.WriteLine($"PROGRESS {doneCount} {total} 0 -1");
        var n = Workers();
        var children = new List<Process>();
        for (var i = 0; i < n && tasks.Count > 0; i++) {
            var s = new ProcessStartInfo(Environment.ProcessPath!) { RedirectStandardOutput = true, UseShellExecute = false,
                CreateNoWindow = true };
            if (Path.GetFileNameWithoutExtension(Environment.ProcessPath) == "dotnet")
                s.ArgumentList.Add(typeof(Extract).Assembly.Location);
            foreach (var x in new[] { "worker", cache, i.ToString(), n.ToString(), Environment.ProcessId.ToString() })
                s.ArgumentList.Add(x);
            var f = Process.Start(s)!;
            try { f.PriorityClass = ProcessPriorityClass.BelowNormal; } catch {}
            children.Add(f);
            f.OutputDataReceived += (_, e) => {
                if (e.Data is not {} l || !(l.StartsWith("DONE\t") || l.StartsWith("FAILED\t"))) return;
                lock (gate) {
                    if (l.StartsWith("DONE")) doneCount++;
                    else {
                        failures++;
                        Console.WriteLine(l);
                    }
                    var did = doneCount + failures - start;
                    Console.WriteLine(
                        $"PROGRESS {doneCount} {total} {failures} {(int)(clock.Elapsed.TotalSeconds / did * (total - doneCount - failures))} {l.Split('\t')[1]}");
                }
            };
            f.BeginOutputReadLine();
        }
        foreach (var f in children) {
            f.WaitForExit();
            if (f.ExitCode != 0) {
                failures++;
                Console.WriteLine($"FAILED\tworker\tstopped with code {f.ExitCode}");
            }
        }
        if (failures == 0) Chunks.Clean(cache);
        Console.WriteLine($"PROGRESS {doneCount} {total} {failures} 0");
        return 0;
    }

    public static int Worker(DefaultFileProvider p, string cache, int i, int n, int parent) {
        try {
            var owner = Process.GetProcessById(parent);
            new Thread(() => {
                owner.WaitForExit();
                Environment.Exit(0);
            }) { IsBackground = true }.Start();
        } catch (ArgumentException) { return 0; }
        var outside = Console.Out;
        Console.SetOut(TextWriter.Null);
        var k = 0;
        foreach (var t in File.ReadAllLines(Path.Combine(cache, "extract_queue.txt")).Where(_ => k++ % n == i)) {
            var c = t.Split('\t');
            var name = c[1];
            for (var turn = 0; ; turn++)
                try // the app may have the file open at the time of the swap: tries again
                    {
                    if (c[0] == "weapon") {
                        var a = Path.Combine(cache, c[1] + ".weapon");
                        new Weapon(p, c[1]).ConvertAsset(a);
                        Shrink(a);
                        Versions.Done(a);
                    } else if (c[0] == "skin") {
                        var a = Path.Combine(cache, "skins", c[2][(c[2].LastIndexOf('/') + 1)..] + ".weapon");
                        foreach (var q in Weapon.ConvertSkin(p, a, c[2], c[3])) Chunks.Split(q, cache);
                        Versions.Done(a);
                    } else Store(p, cache, c[1], c[2], int.Parse(c[3]));
                    outside.WriteLine("DONE\t" + name);
                    break;
                } catch (Exception e) when (turn < 2 && (e is IOException and not FileNotFoundException
                    || e is UnauthorizedAccessException)) { Thread.Sleep(500); } catch (Exception e) {
                    outside.WriteLine($"FAILED\t{t.Replace('\t', ' ')}\t{e.GetType().Name}: {e.Message.ReplaceLineEndings(" ")}");
                    break;
                }
            outside.Flush();
        }
        return 0;
    }

    // Windows' own compression: the file takes about a third less space and opens the same. If it fails, it stays at normal size.
    public static void Shrink(string file) {
        try {
            using var c = Process.Start(new ProcessStartInfo("compact.exe", ["/c", "/exe:xpress8k", file]) { CreateNoWindow =
                true, UseShellExecute = false, RedirectStandardOutput = true });
            c!.StandardOutput.ReadToEnd();
            c.WaitForExit();
        } catch (Exception) {}
    }

    static void Store(DefaultFileProvider p, string cache, string folder, string where, int part) {
        var j = 0;
        foreach (var f in Files(p, where).OrderBy(f => f.Path, StringComparer.Ordinal).Where(_ => j++ % 16 == part)) {
            var d = Destination(cache, folder, where, f.Path);
            Directory.CreateDirectory(Path.GetDirectoryName(d)!);
            File.WriteAllBytes(d, f.Read());
        }
        File.WriteAllText(Path.Combine(cache, folder, $"part{part}.ok"), "");
    }
}
