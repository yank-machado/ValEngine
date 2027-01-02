using CUE4Parse.Encryption.Aes;
using CUE4Parse.FileProvider;
using CUE4Parse.MappingsProvider.Usmap;
using CUE4Parse.UE4.Objects.Core.Misc;
using CUE4Parse.UE4.Versions;

// Opens the VALORANT packages read-only. The key and the type mappings come from Settings.
static class Game {
    public static DefaultFileProvider Open() {
        FAesKey key;
        try {
            key = new FAesKey(Settings.Need("VAL_AES_KEY"));
        } catch (Exception e) when (e is not SettingsException) {
            throw new SettingsException("VAL_AES_KEY is not 0x and 64 hexadecimal digits");
        }
        var mappings = Settings.NeedFile("VAL_MAPPINGS");
        var paks = PaksFolder();
        Log.Step("Opening the game packages", paks);
        var p = new DefaultFileProvider(paks, SearchOption.TopDirectoryOnly, new VersionContainer(EGame.GAME_Valorant),
            StringComparer.OrdinalIgnoreCase);
        try {
            p.MappingsContainer = new FileUsmapTypeMappingsProvider(mappings);
        } catch (Exception e) {
            throw new SettingsException($"VAL_MAPPINGS: {mappings} is not a whole file of type mappings ({e.Message})");
        }
        p.Initialize();
        p.SubmitKey(new FGuid(), key);
        // part of the packages opens without a key, so a wrong one would only show later as missing models
        if (!p.MountedVfs.Any(v => v.IsEncrypted))
            throw new SettingsException("VAL_AES_KEY does not open the installed game: it may be from another version");
        p.PostMount();
        Log.Step("Packages open", $"{p.Files.Count} files listed");
        return p;
    }

    // Where the game is installed: VAL_PAKS if set (environment or .env), then what the Riot Client recorded, then the default folder.
    static string PaksFolder() {
        const string inside = "ShooterGame/Content/Paks", entry = "product_install_full_path:";
        if (Settings.Get("VAL_PAKS") is { } chosen) return chosen;
        var record = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), "Riot Games",
            "Metadata", "valorant.live", "valorant.live.product_settings.yaml");
        var install = File.Exists(record) ? File.ReadLines(record).Select(l => l.Trim()).FirstOrDefault(l => l.StartsWith(entry))
            ?[entry.Length..].Trim().Trim('"') : null;
        var paks = Path.GetFullPath(Path.Combine(install ?? "C:/Riot Games/VALORANT/live", inside));
        return Directory.Exists(paks) ? paks
            : throw new DirectoryNotFoundException($"VALORANT not found in {paks}: install it or set VAL_PAKS");
    }
}

// Each line says what is being read and why; the engine's reading screen uses the same text.
static class Log {
    static readonly System.Diagnostics.Stopwatch Clock = System.Diagnostics.Stopwatch.StartNew();
    public static void Step(string reason, string detail) =>
        Console.WriteLine($"[{Clock.Elapsed.TotalSeconds,6:0.0}s] {reason}: {detail}");
}
