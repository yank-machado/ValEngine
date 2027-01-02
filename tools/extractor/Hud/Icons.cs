using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Texture;

// The pictures of the Collection: the side view of every skin and the little square of each variant, in one file for each weapon
// (icons/<weapon>.icons), and what is behind each skin while it is looked at, which the skins of a line share (icons/Wallpapers.icons).
// "TRI1"; count; for each: name, format, width, height, where it starts after this list and its size; then the pictures.
// The name is the path of the color in the list of skins, with "#" in front for the square. The common look has no path.
static class Icons {
    const string Tag = "TRI1", Behind = "Wallpapers";

    public static int Everything(DefaultFileProvider game, string data, string? filter) {
        var folder = Directory.CreateDirectory(Path.Combine(data, "icons")).FullName;
        var names = Weapon.All.Select(w => w.Name).Append("Knife").Append(Behind).Where(n => filter == null || n.Contains(filter, StringComparison.OrdinalIgnoreCase)).ToArray();
        var failures = 0;
        Parallel.ForEach(names, new ParallelOptions { MaxDegreeOfParallelism = 3 }, name => {
            try {
                var output = Path.Combine(folder, name + ".icons");
                if (name == Behind) ReadWallpapers(game, output);
                else Read(game, name, output);
                Versions.Done(output);
            } catch (Exception e) {
                Interlocked.Increment(ref failures);
                Log.Step("FAILED to read the pictures of the skins", $"{name}: {e.Message}");
            }
        });
        return failures == 0 ? 0 : 1;
    }

    static void Read(DefaultFileProvider game, string weapon, string output) {
        var mats = new Materials(game) { OfWeapon = true };
        var list = new List<(string Name, int Texture)>();
        var lost = 0;
        // of a color: what its own data says, or the skin it belongs to
        void Add(string name, params string[] data) {
            string? icon = null, swatch = null;
            foreach (var file in data.Where(f => game.Files.ContainsKey("ShooterGame/Content" + f["/Game".Length..] + ".uasset"))) {
                var ui = Stats.Inheritance(Stats.Standard(game, file));
                icon ??= Stats.Package(Stats.Value(ui, "FullRender")) ?? Stats.Package(Stats.Value(ui, "DisplayIcon"));
                swatch ??= Stats.Package(Stats.Value(ui, "Swatch"));
            }
            foreach (var (key, file) in new[] { (name, icon), ("#" + name, swatch) })
                if (file != null && game.TryLoadPackageObject<UTexture2D>(file, out var t) && mats.Tex(t) is >= 0 and var i) list.Add((key, i));
                else if (!key.StartsWith('#')) lost++;
        }
        var (standard, skins) = new Weapon(game, weapon).Looks();
        if (standard != null) Add("", standard);
        foreach (var (color, level) in skins) {
            Add(color, color.Replace("_Chroma", "_UIData"), level.Replace("_Skin", "_UIData"), OfSkin(level) + "_UIData");
        }
        Save(output, mats, list, 1024);
        Log.Step("Pictures of the skins ready", $"{weapon}: {list.Count}{(lost > 0 ? $", {lost} without one" : "")}");
    }

    // The files of a skin, from its highest level, without their ending.
    internal static string OfSkin(string level) {
        var folder = level[..level.LastIndexOf("/Levels/", StringComparison.OrdinalIgnoreCase).OrEnd(level)];
        return folder + "/" + Path.GetFileName(level).Split("_Lv")[0];
    }

    static void ReadWallpapers(DefaultFileProvider game, string output) {
        var mats = new Materials(game) { OfWeapon = true };
        var list = new List<(string Name, int Texture)>();
        var ofSkin = new Dictionary<string, int>();
        foreach (var weapon in Weapon.All.Select(w => w.Name).Append("Knife"))
            foreach (var (color, level) in new Weapon(game, weapon).Looks().Skins) {
                var file = OfSkin(level) + "_PrimaryAsset";
                if (!ofSkin.TryGetValue(file, out var i))
                    ofSkin[file] = i = game.Files.ContainsKey("ShooterGame/Content" + file["/Game".Length..] + ".uasset")
                        && Stats.Package(Stats.Value(Stats.Inheritance(Stats.Standard(game, file)), "Wallpaper")) is { } picture
                        && game.TryLoadPackageObject<UTexture2D>(picture, out var t) ? mats.Tex(t) : -1;
                if (i >= 0) list.Add((color, i));
            }
        Save(output, mats, list, 1920);
        Log.Step("What is behind the skins ready", $"{list.Count} colors, {list.Select(x => x.Texture).Distinct().Count()} pictures");
    }

    static void Save(string output, Materials mats, List<(string Name, int Texture)> list, int most) {
        // some come much bigger than they are ever shown
        byte[] Shown(int i, out int w, out int h) {
            var t = mats.Textures[i];
            var k = 0;
            while (t.W >> k > most && k + 1 < t.Mips.Length) k++;
            (w, h) = (t.W >> k, t.H >> k);
            return t.Mips[k];
        }
        // the same picture serves the colors that share it
        var used = list.Select(x => x.Texture).Distinct().ToArray();
        var starts = new Dictionary<int, long>();
        long end = 0;
        foreach (var t in used) {
            starts[t] = end;
            end += Shown(t, out _, out _).Length;
        }
        using (var w = new BinaryWriter(File.Create(output + ".partial"))) {
            w.Write(System.Text.Encoding.ASCII.GetBytes(Tag));
            w.Write(list.Count);
            foreach (var (name, i) in list) {
                var picture = Shown(i, out var wide, out var tall);
                Weapon.Text(w, name);
                w.Write((int)mats.Textures[i].Format);
                w.Write(wide);
                w.Write(tall);
                w.Write(starts[i]);
                w.Write(picture.Length);
            }
            foreach (var t in used) w.Write(Shown(t, out _, out _));
        }
        File.Move(output + ".partial", output, true);
        Extract.Shrink(output);
    }

    static int OrEnd(this int at, string text) => at < 0 ? text.Length : at;
}
