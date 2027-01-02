using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets;
using CUE4Parse.UE4.Objects.Core.i18N;

sealed partial class Weapon {
    // A separate reader keeps the base catalog, its paths and its order independent of the UI language.
    // The localized files live only in the player's data folder. A missing text pack is not a setup error.
    public static int SkinText(DefaultFileProvider game, string data, string first) {
        if (!game.TryChangeCulture("zh-CN") || game.Internationalization.Count == 0) return 0;
        var folder = Directory.CreateDirectory(Path.Combine(data, "zh-CN")).FullName;
        using var pinyin = new Pinyin();
        foreach (var weapon in All.Select(w => w.Name).Append("Knife").OrderByDescending(w => w == first)) {
            var source = Path.Combine(data, weapon + ".skins");
            if (!File.Exists(source)) continue;
            var stamp = File.GetLastWriteTimeUtc(source);
            var target = Path.Combine(folder, weapon + ".skins");
            if (File.Exists(target) && File.GetLastWriteTimeUtc(target) == stamp) continue;

            var rows = new List<string>();
            foreach (var skin in new Weapon(game, weapon).Skins()) {
                var name = skin.Name;
                string english = "";
                // A few base colours have only a generic label. Try the same parent as the icon.
                if (name.EndsWith("(no name in the game)")) {
                    foreach (var file in new[] { Icons.OfSkin(skin.Level) + "_UIData", skin.Level.Replace("_Skin", "_UIData") }) {
                        if (!game.Files.ContainsKey("ShooterGame/Content" + file["/Game".Length..] + ".uasset")) continue;
                        var text = game.LoadPackage(file).GetExports().Select(e => e.GetOrDefault<FText?>("DisplayName"))
                            .FirstOrDefault(t => !string.IsNullOrWhiteSpace(t?.Text));
                        if (text == null || !Regex.IsMatch(text.Text, @"[\u3400-\u9fff]")) continue;
                        var original = text.TextHistory switch {
                            FTextHistory.Base entry => entry.SourceString,
                            FTextHistory.StringTableEntry entry => entry.SourceString,
                            _ => null
                        };
                        name = Regex.Replace(text.Text, @"\s+", " ").Trim();
                        english = Regex.Replace(original ?? "", @"\s+", " ").Trim();
                        break;
                    }
                }
                if (!Regex.IsMatch(name, @"[\u3400-\u9fff]")) continue;
                name = Regex.Replace(name, @"\s*等级\s*\d+\s*(?=[（(]炫彩|$)", "").Trim();
                var variant = Regex.Match(name, @"\s*[（(](炫彩[^）)]+)[）)]$");
                var title = name[..(variant.Success ? variant.Index : name.Length)].Trim();
                if (title.Length == 0) continue;
                var colour = variant.Groups[1].Value;
                rows.Add($"{skin.Color}\t{title}\t{colour}\t{pinyin.Terms(title)}\t{pinyin.Terms(colour)}\t{english}");
            }
            if (File.GetLastWriteTimeUtc(source) != stamp) continue;
            var temp = target + ".partial";
            File.WriteAllLines(temp, rows, new UTF8Encoding(false));
            File.SetLastWriteTimeUtc(temp, stamp);
            File.Move(temp, target, true);
            Log.Step("Skin text ready", weapon);
        }
        return 0;
    }

    // Windows ICU runs in the optional reader only. No dictionary or network service is needed.
    sealed class Pinyin : IDisposable {
        [DllImport("icu.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
        [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        static extern IntPtr utrans_openU(string id, int length, int direction, IntPtr rules, int ruleLength, IntPtr parseError, ref int status);
        [DllImport("icu.dll", ExactSpelling = true)]
        [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        static extern unsafe void utrans_transUChars(IntPtr trans, char* text, ref int length, int capacity, int start, ref int limit, ref int status);
        [DllImport("icu.dll", ExactSpelling = true)]
        [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        static extern void utrans_close(IntPtr trans);

        readonly IntPtr handle;
        public Pinyin() {
            const string id = "Han-Latin; Latin-ASCII; Lower";
            int status = 0;
            try {
                handle = utrans_openU(id, id.Length, 0, IntPtr.Zero, 0, IntPtr.Zero, ref status);
            } catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException) {
                Log.Step("Pinyin unavailable", "Windows ICU is not installed");
            }
        }

        public unsafe string Terms(string value) {
            if (handle == IntPtr.Zero || value.Length == 0) return "";
            var buffer = new char[value.Length * 12 + 32];
            value.CopyTo(0, buffer, 0, value.Length);
            int length = value.Length, limit = length, status = 0;
            fixed (char* s = buffer) utrans_transUChars(handle, s, ref length, buffer.Length, 0, ref limit, ref status);
            if (status > 0) return "";
            var words = Regex.Split(new string(buffer, 0, length), "[^a-z0-9]+").Where(x => x.Length > 0).ToArray();
            return string.Concat(words) + " " + string.Concat(words.Select(w => w[0]));
        }

        public void Dispose() {
            if (handle != IntPtr.Zero) utrans_close(handle);
        }
    }
}
