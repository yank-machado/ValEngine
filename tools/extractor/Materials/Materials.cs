using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Material;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Objects.Engine;
using CUE4Parse.UE4.Objects.UObject;

enum Mode : byte { Hidden, Opaque, Cutout, Transparent, Sky, Effect }
sealed record Texture(string Name, byte Format, bool Srgb, int W, int H, byte[][] Mips);  // Format: 1 BC1, 3 BC3, 5 BC5, 7 BC7

sealed record Material(string Name, Mode Mode, int Color, int Normal, int Mra, float R, float G, float B) {
    // Layer B (blend by vertex colors), occlusion tone and options: 1 vertex color, 2 two layers, 4 vertex opacity, 8 alpha as
    // glow, 16 inverted texture alpha.
    public int Color2 = -1, Normal2 = -1, Mra2 = -1, Options;
    public float R2 = 1, G2 = 1, B2 = 1, OnR, OnG, OnB, Power = 1, Glow = 1;
    // Map only: numbers and switches of the scenery's base material, in the order of WriteExtras in Map.
    public float[] X = [1, 10, 1, 1, 1, 1, .6f, .17f, 1, .1f, .75f, 1, 1, .1f, .75f, 0, 1, 1, 1, 0];
}

// Resolves each material climbing the parent chain; the value closest to the instance wins.
sealed class Materials(DefaultFileProvider game) {
    Paints? paints;
    public int Largest = int.MaxValue;  // side of the largest texture: the bigger mips of the others stay out
    public bool OfWeapon;  // weapon materials follow their own glow rules
    public readonly List<Texture> Textures = [];
    readonly Dictionary<string, int> index = [];
    public readonly SortedDictionary<string, int> Notices = [];
    void Notify(string m) => Notices[m] = Notices.GetValueOrDefault(m) + 1;

    // Reflection cube: half precision color, the six faces of each level in sequence, from 256 down.
    int Cube(UTextureCube t) {
        var name = t.GetPathName();
        if (index.TryGetValue(name, out var i)) return i;
        var packed = t.Format.ToString() == "PF_BC6H" && !OfWeapon;
        if (t.Format.ToString() != "PF_FloatRGBA" && !packed) {
            Notify("cube format not read: " + t.Format);
            return index[name] = -1;
        }
        var mips = new List<byte[]>();
        var l = 0;
        foreach (var m in t.PlatformData.Mips) {
            var d = m.BulkData?.Data;
            var n = packed ? (m.SizeX + 3) / 4 * ((m.SizeX + 3) / 4) * 96 : m.SizeX * m.SizeX * 48;
            if (d == null || d.Length < n) {
                if (mips.Count > 0) break;
                continue;
            }
            if (mips.Count == 0 && m.SizeX > 256) continue;
            if (mips.Count == 0) l = m.SizeX;
            mips.Add(d[..n]);
        }
        if (mips.Count == 0) {
            Notify("cube without data: " + t.Name);
            return index[name] = -1;
        }
        Textures.Add(new Texture(name, packed ? (byte)106 : (byte)110, false, l, l, [.. mips]));
        return index[name] = Textures.Count - 1;
    }
    public int AnyTex(UTexture? t) => t is UTextureCube c ? Cube(c) : Tex(t as UTexture2D);

    // place of the texture with this in its path, or -1
    public int Find(string part) => index.Where(x => x.Value >= 0 && x.Key.Contains(part)).Select(x => x.Value).DefaultIfEmpty(-1).First();

    public int Tex(UTexture2D? t) {
        if (t == null) return -1;
        var name = t.GetPathName();
        if (index.TryGetValue(name, out var i)) return i;
        byte f = t.Format.ToString() switch { "PF_DXT1" => 1, "PF_DXT5" => 3, "PF_BC5" => 5, "PF_BC7" => 7, "PF_BC4" => 4,
            "PF_G8" => 61, "PF_B8G8R8A8" => 87, "PF_BC6H" when OfWeapon => 6, "PF_FloatRGBA" when OfWeapon => 10, _ => 0 };
        if (f == 0) {
            Notify("texture format not read: " + t.Format);
            return index[name] = -1;
        }
        var pd = t.PlatformData;
        var mips = new List<byte[]>();
        int w = 0, h = 0;
        foreach (var m in pd.Mips) {
            if (mips.Count == 0 && Math.Max(m.SizeX, m.SizeY) > Largest && m != pd.Mips[^1]) continue;
            var d = m.BulkData?.Data;
            if (d == null || d.Length == 0) {
                if (mips.Count > 0) break;
                continue;
            }
            if (mips.Count == 0) {
                w = m.SizeX;
                h = m.SizeY;
            }
            int mw = Math.Max(1, w >> mips.Count), mh = Math.Max(1, h >> mips.Count), lacking = f == 61 ? mw * mh : f == 87
                ? mw * mh * 4 : f == 10 ? mw * mh * 8 : (mw + 3) / 4 * ((mh + 3) / 4) * (f is 1 or 4 ? 8 : 16);
            if (d.Length < lacking) break;
            mips.Add(d.Length == lacking ? d : d[..lacking]);
        }
        if (mips.Count == 0 || (f is not (61 or 87 or 10) && (w % 4 != 0 || h % 4 != 0))) {
            Notify($"texture without usable data: {t.Name} {w}x{h}");
            return index[name] = -1;
        }
        Textures.Add(new Texture(name, f, t.SRGB, w, h, [.. mips]));
        return index[name] = Textures.Count - 1;
    }

    // Scene effects, with the math read from each one's shader. Options: type in the low 4 bits, switches from 16 to 128 and
    // 4096, non-repeating edge at 256 << texture.
    Material? Effect(string name, UMaterial root, Dictionary<string, UTexture2D?> tx, Dictionary<string,
        CUE4Parse.UE4.Objects.Core.Math.FLinearColor> colors, SortedDictionary<string, bool> keys, SortedDictionary<string,
        float> stats) {
        float N(string s, float standard) => stats.GetValueOrDefault(s, standard);
        int Ch(string s, bool standard, int bit) => (keys.TryGetValue(s, out var q) ? q : standard) ? bit : 0;
        float Inv(string s, float standard) => 1 / Math.Max(N(s, standard), 1e-5f);
        UTexture2D? R(string end) => root.ReferencedTextures.Select(t => t?.Load()).OfType<UTexture2D>()
            .FirstOrDefault(t => t.Name == end);
        UTexture2D? T(string p, string pinned) => tx.GetValueOrDefault(p) ?? R(pinned);
        int op;
        float[] x;
        UTexture2D?[] t;
        var colorName = "Color";
        var (pr, pg, pb) = (1f, 1f, 1f);
        switch (root.Name) {
            case "0_GeoLightShaft":
                op = 1 | Ch("Alpha_DepthFade_aToggle", true, 16) | Ch("Rim_aToggle", true, 32) | Ch("Flip_V", true, 64)
                    | Ch("Emissive_Use Lut as Base", false, 128) | Ch("Apply VertexAlpha", false, 4096);
                colorName = "Emissive_ColorMult";
                x = [N("Alpha_ScaleU", 1), N("Alpha_ScaleV", 1), N("Alpha_OffsetU", 0), N("Alpha_OffsetV", 0),
                    N("Alpha_Base_Power", 1), N("Alpha_ColorMult", 1), N("Rim_ReverseFresnel", 1), N("Rim_ReversePower", 3),
                    N("Rim_Multiply", 1), Inv("Alpha_DepthFade_Power", 40), N("Emissive_Base_Power", 1),
                    N("VertexAlpha_Power", 1)];
                t = [T("Alpha_Base", "GradientVertB_TEX"), T("Emissive_Base", "LUT_Light_Orange")];
                break;
            case "0_Sprite_GlowLight":
                op = 2 | Ch("CamDepthFade", false, 16);
                x = [N("Sprite Size", 50), N("Cam Offset", 0), N("Power", 1), N("Alpha", 1), Inv("Fade Distance", 15),
                    N("CDF_Length", 300), N("CDF_Offset", 150)];
                t = [R("GlowA01_DIFF")];
                break;
            case "0_VentSmoke_Duo":
                op = 3 | Ch("Use DepthFade", false, 16) | Ch("Front Facing Mesh", false, 32);
                x = [N("Alpha1_Power", 1.3f), N("Disolve_U_Speed", -.2f), N("Disolve_V_Speed", .4f), N("DisolveHigh", .1f),
                    N("Disolve_U_Scale", .95f), N("Disolve_V_Scale", .8f), N("Opacity (Main)", 1),
                    N("Opacity Ratio(Secondary)", .5f), N("Speed ", .5f), N("Rotation Angle", 0), Inv("DepthFade Distance", 10)];
                t = [R("SmokeGradient_TFX"), R("VentSmoke_Mask"), R("Wraith_Dissolve")];
                break;
            case "0_Waterfall_Base1":
            case "0_Waterfall_Vista1":
                var nearby = root.Name.EndsWith("Base1");
                op = nearby ? 4 : 5;
                (pr, pg, pb) = (.18f, .26f, .31f);
                x = [N("DisolveLow", nearby ? -3 : -.5f), N("Alpha", 1), N("Scale", 1), N("Speed", .18f)];
                t = nearby ? [R("Waterfall_Wave_TFX"), R("Waterfall_Ripples_TFX"), R("Waterfall_Disolve_Blur_TFX"),
                    R("Waterfall_BaseMask_TFX")] : [R("Waterfall_Wave_TFX"), R("Waterfall_Highlight_TFX"),
                    R("wraith_dissolve_good_blur"), R("wraith_ribbon_pan_dissolve")];
                break;
            case "Vista_1_Water_MI":
                op = 6 | 16;
                x = [];
                t = [R("shared_paint_stroke_blend_01_mk")];
                break;
            case "Mat_bomb_marking_A":
                op = 7;
                colorName = "color";
                // three materials of this name, each with its own way to lay the picture. On Low nothing reads the speed
                var made = root.GetPathName();
                x = [N("x", 0), N("y", 0), 1, 1, 0, 0];
                if (made.Contains("/Port/")) (x[2], x[3]) = (N("AlphaUtile", 1), N("AlphaVtile", 1));
                if (made.Contains("/FoxTrot/")) (x[2], x[3], x[5]) = (Inv("AlphaUtile", 1), Inv("AlphaVtile", 1), 1);
                if (!made.Contains("/Bonsai/")) x[4] = Inv("Depth Fade Alpha_Fade Distance", 100);
                t = [T("texture", "Gradient_M1_NoiseA_DF")];
                break;
            case "Mat_BombMarking_Glow":
                op = 8;
                (pr, pg, pb) = (.639f, 1, .863f);
                x = [N("Opacity", .25f), N("Fresnel Expo", .64f), N("Panner Speed", .257f)];
                t = [R("Gradient_MI_WaveA")];
                break;
            case "TileScroll_Mat":
                // a picture in big dots that goes down a wall, and adds to what is behind it
                op = 10;
                var low10 = LowNumbers(root);
                float D(string s) => N(s, low10.GetValueOrDefault(s));
                var turn = D("Rotation") * 2 * MathF.PI;
                x = [D("Scroll_U"), D("Scroll_V"), MathF.Cos(turn), MathF.Sin(turn), Math.Max(D("Pixels"), 1e-5f), D("Add"), D("Mult")];
                t = [T("Texture", root.ReferencedTextures.Select(q => q?.Load()).OfType<UTexture2D>().FirstOrDefault()?.Name ?? "")];
                break;
            case "M_Juliett_Market_SignGlows" or "M_Juliett_RG_SignGlows" when tx.ContainsKey("Texture"):
                op = 11;
                x = [N("Glow Intensity", 1)];
                t = [T("Texture", "")];
                break;
            case "Rift_Bombsite_plane_Mat":
                Notify("Astra ability mark, only appears in use");
                return new Material(name, Mode.Hidden, -1, -1, -1, 1, 1, 1);
            case "M_Foxtrot_Water_Pyramid":
                // on Low: two flat colors, lit and in the shade, and a picture over the whole model that says where the sun gets
                op = 9;
                var low = LowColors(root);
                FLinearColor C(string s) => colors.TryGetValue(s, out var q) ? q : low.GetValueOrDefault(s);
                var (lit, shade) = (C("Water Color and Opacity Sunlight"), C("Water Color and Opacity Shade"));
                (pr, pg, pb) = (lit.R, lit.G, lit.B);
                x = [0, 0, 1, 1, shade.R, shade.G, shade.B, shade.A, lit.A];  // the first four: the size of the model, in Map
                t = [R("T_Foxtrot_Water_Pyramid_LightingMask")];
                break;
            case "Candle_0_M0_AFlame_M":
                op = 6;
                x = [];
                t = [];
                break;
            default:
                return null;
        }
        if (t.Any(q => q == null)) {
            Notify("effect missing one of its textures: " + root.Name);
            return new Material(name, Mode.Hidden, -1, -1, -1, 1, 1, 1);
        }
        for (var i = 0; i < t.Length; i++)
            if (t[i]!.GetOrDefault<CUE4Parse.UE4.Objects.UObject.FName>("AddressY").Text.EndsWith("TA_Clamp"))
                op |= 256 << i;
        var id = Enumerable.Range(0, 4).Select(i => i < t.Length ? Tex(t[i]) : -1).ToArray();
        if (colors.TryGetValue(colorName, out var k)) (pr, pg, pb) = (k.R, k.G, k.B);
        return new Material(name, Mode.Effect, id[0], id[1], id[2], pr, pg, pb) { Color2 = id[3], Options = op,
            X = [.. x, .. new float[20 - x.Length]] };
    }

    static Dictionary<string, FLinearColor> LowColors(UMaterialInterface m) {
        var r = new Dictionary<string, FLinearColor>(StringComparer.OrdinalIgnoreCase);
        if (Paints.ForLow(m) is {} sm)
            foreach (var q in ((FMaterialShaderMapContent)sm.Content).MaterialCompilationOutput.UniformExpressionSet.UniformNumericParameters)
                if (q.Value is FLinearColor v) r.TryAdd(q.ParameterInfo.Name.ToString()!, v);
        return r;
    }

    // The sea (EnvOcean_MAT): its textures are masks that mix three colors, and none of them is its color.
    Material? Sea(string name, UMaterial root, Dictionary<string, FLinearColor> colors, SortedDictionary<string, float> stats, UMaterialInterface own) {
        var (numbers, low) = (LowNumbers(own), LowColors(root));
        float N(string s) => stats.TryGetValue(s, out var q) ? q : numbers.GetValueOrDefault(s);
        FLinearColor C(string s) => colors.TryGetValue(s, out var q) ? q : low.GetValueOrDefault(s);
        int T(string end) => Tex(root.ReferencedTextures.Select(t => t?.Load()).OfType<UTexture2D>().FirstOrDefault(t => t.Name == end));
        var (noise, foam, bars) = (T("Gradient_M1_NoiseE"), T("Gradient_M1_CausticA_DF"), T("Gradient_M1_BarA"));
        if (noise < 0 || foam < 0 || bars < 0) return null;
        var (deep, shallow, white, shade, least) = (C("ocean deep color"), C("ocean shallow color"), C("ocean white water"), C("AO color"),
            C("Min Light Brightness Color"));
        return new Material(name, Mode.Opaque, noise, foam, bars, deep.R, deep.G, deep.B) { Options = 1 << 23, R2 = shallow.R, G2 = shallow.G, B2 = shallow.B,
            OnR = shade.R, OnG = shade.G, OnB = shade.B, X = [N("white water distort"), N("uv tile v"), N("Mask Blend Power"),
                N("white water mask Blend Power"), 1, 0, 0, 1, white.R, white.G, white.B, 0, 0, 0, 0, N("Min Light Brightness"),
                least.R, least.G, least.B, 0] };
    }

    // The numbers of the version the game draws on Low, with the value each one has when the material says nothing.
    static Dictionary<string, float> LowNumbers(UMaterialInterface? m) {
        var r = new Dictionary<string, float>(StringComparer.OrdinalIgnoreCase);
        for (; m != null; m = (m as UMaterialInstance)?.Parent?.Load<UMaterialInterface>())
            if (Paints.ForLow(m) is {} sm) {
                foreach (var q in ((FMaterialShaderMapContent)sm.Content).MaterialCompilationOutput.UniformExpressionSet
                    .UniformNumericParameters)
                    if (q.Value is float v) r.TryAdd(q.ParameterInfo.Name.ToString()!, v);
                break;
            }
        return r;
    }

    public Material Read(string name) {
        if (name == "") {
            Notify("surface without material, invisible");
            return new Material(name, Mode.Hidden, -1, -1, -1, 1, 1, 1);
        }
        if (!game.TryLoadPackageObject(name, out var o)) {
            Notify("material did not open");
            return new Material(name, Mode.Opaque, -1, -1, -1, .5f, .5f, .5f);
        }
        var tx = new Dictionary<string, UTexture2D?>(StringComparer.OrdinalIgnoreCase);
        var colors = new Dictionary<string, CUE4Parse.UE4.Objects.Core.Math.FLinearColor>(StringComparer.OrdinalIgnoreCase);
        var keys = new SortedDictionary<string, bool>();
        var stats = new SortedDictionary<string, float>();
        EBlendMode? blend = null;
        bool? unlit = null, bothSides = null;
        var u = o;
        for (var n = 0; u is UMaterialInstanceConstant mi && n < 20; n++) {
            foreach (var t in mi.TextureParameterValues)
                if (!tx.ContainsKey(t.Name)) tx[t.Name] = t.ParameterValue?.Load() as UTexture2D;
            foreach (var v in mi.VectorParameterValues)
                if (v.ParameterValue is {} c) colors.TryAdd(v.Name, c);
            foreach (var s in mi.StaticParameters?.StaticSwitchParameters ?? [])
                if (s.bOverride) keys.TryAdd(s.Name, s.Value);
            foreach (var s in mi.ScalarParameterValues) stats.TryAdd(s.Name, s.ParameterValue);
            if (blend == null && mi.BasePropertyOverrides is { bOverride_BlendMode: true } b) blend = b.BlendMode;
            if (mi.GetOrDefault<FStructFallback?>("BasePropertyOverrides") is {} changed && changed.GetOrDefault("bOverride_ShadingModel", false))
                unlit ??= changed.GetOrDefault<FName>("ShadingModel").Text.EndsWith("MSM_Unlit");
            if (mi.GetOrDefault<FStructFallback?>("BasePropertyOverrides") is {} sides && sides.GetOrDefault("bOverride_TwoSided", false))
                bothSides ??= sides.GetOrDefault("TwoSided", false);
            u = mi.Parent?.Load();
        }
        if (u is UMaterial m) {
            blend ??= m.BlendMode;
            bothSides ??= m.GetOrDefault("TwoSided", false);
        }
        if (!OfWeapon && u is UMaterial ef && Effect(name, ef, tx, colors, keys, stats) is {} isReady) return isReady;
        if (!OfWeapon && u is UMaterial { Name: "EnvOcean_MAT" } sea && Sea(name, sea, colors, stats, (UMaterialInterface)o) is {} water) return water;
        int P(params string[] ns) {
            foreach (var n in ns)
                if (tx.TryGetValue(n, out var t) && t != null) return Tex(t);
            return -1;
        }
        // Some materials have a texture of their own for Low.
        bool Alternative(string layer) => !OfWeapon && keys.TryGetValue($"Use Alternative Diffuse {layer}on Low", out var q) && q;
        int color = Alternative("") || Alternative("A ") ? P("Diffuse Low", "Diffuse A Low") : -1;
        if (color < 0) color = P("Diffuse", "Diffuse A", "Albedo", "Texture", "Texture A");
        if (color < 0 && !OfWeapon) color = P("RGBA", "None");
        // The scenery on Low has no relief and no roughness.
        int nor = OfWeapon ? P("Normal", "Texture A Normal") : -1, mra = OfWeapon ? P("MRA", "MRA A", "MRS") : -1;
        if (color < 0 && u is UMaterial root)
            // no parameter of its own: uses the base material's fixed textures
            {
                // The list also has the ones that were tried and left out: only what the compiled program reads counts.
                var read = !OfWeapon && Paints.ForLow(root) is {} sm ? ((FMaterialShaderMapContent)sm.Content).MaterialCompilationOutput
                    .UniformExpressionSet.UniformTextureParameters.SelectMany(q => q).Select(q => q.TextureIndex).ToHashSet() : null;
                int R(params string[] ends) => Tex(root.ReferencedTextures.Where((_, i) => read == null || read.Contains(i))
                    .Select(t => t?.Load()).OfType<UTexture2D>().FirstOrDefault(t =>
                        ends.Any(f => t.Name.Contains(f, StringComparison.OrdinalIgnoreCase))));
                if (o == u)
                    Notify($"material base direct {u.Name}: {string.Join(' ', root.ReferencedTextures.Select(t => t?.Name))}");
                color = R("_DF", "_D_", "Sky", "Diffuse");
                if (nor < 0 && OfWeapon) nor = R("_NM");
                if (mra < 0 && OfWeapon) mra = R("_MRA");
            }
        if (u?.Name is "WorldGridMaterial" or "Callout_Volume_Material") {
            Notify("invisible test volume");
            return new Material(name, Mode.Hidden, -1, -1, -1, 1, 1, 1);
        }
        // A cutout without any color is an ability area (e.g. Omen's ultimate, Rift), it only appears during use.
        if (blend == EBlendMode.BLEND_Masked && color < 0 && !tx.ContainsKey("Texture RGB")) {
            Notify("ability area, only appears in use");
            return new Material(name, Mode.Hidden, -1, -1, -1, 1, 1, 1);
        }
        if (name.Contains("/M_Sky_"))
            return new Material(name, color < 0 ? Mode.Hidden : Mode.Sky, color, -1, -1, 1, 1, 1);
        if (Environment.GetEnvironmentVariable("VAL_DEBUG") != null)
            Console.WriteLine(
                $"MAT {name.Split('.')[^1]} base={u?.Name} mist={blend} color={(color >= 0 ? Textures[color].Name.Split('.')[^1] : "-")} source={string.Join(",", tx.Where(k => k.Value != null).Select(k => k.Key + ":" + k.Value!.Name))} vet={string.Join(",", colors.Select(k => $"{k.Key}:{k.Value.R:F2}/{k.Value.G:F2}/{k.Value.B:F2}"))} keys={string.Join(",", keys.Select(k => k.Key + ":" + k.Value))} num={string.Join(",", stats.Select(k => $"{k.Key}:{k.Value:F2}"))}");
        var mode = blend switch { EBlendMode.BLEND_Masked => Mode.Cutout, null or EBlendMode.BLEND_Opaque => Mode.Opaque,
            _ => color >= 0 ? Mode.Transparent : Mode.Hidden };
        if (mode == Mode.Hidden) Notify("transparent effect without base color, not drawn yet");
        if (mode == Mode.Opaque && color < 0)
            Notify($"opaque without color: {name[(name.LastIndexOf('.') + 1)..]} base={u?.Name} [{string.Join(',', tx.Keys)}]");
        var (r, g, bl) = colors.TryGetValue("DiffuseColor", out var k) || colors.TryGetValue("Layer A Tint", out k)
            || (!OfWeapon && (colors.TryGetValue("Color Mult", out k) || colors.TryGetValue("Color Tint A", out k) || colors.TryGetValue("Diffuse A Tint", out k)
                || colors.TryGetValue("Salt Color Tint", out k))) ? (k.R, k.G, k.B) : tx.ContainsKey("Texture RGB")
            ? (.2f, .11f, .07f) : color >= 0 ? (1f, 1f, 1f) : (.35f, .35f, .35f);
        // The mud of Split: nothing to choose in it, and how dark it is comes written in its program.
        if (!OfWeapon && mode == Mode.Opaque && color >= 0 && o == u && u is UMaterial alone && (paints ??= new(game, this)).WrittenTint(alone) is {} fixedTint) {
            (r, g, bl) = (fixedTint.R, fixedTint.G, fixedTint.B);
            Log.Step("Written color", $"{alone.Name}: {r:0.###} {g:0.###} {bl:0.###}");
        }
        // The far waters of Lotus and Summit have a program of their own; of it there is only the color, without what they reflect.
        if (!OfWeapon && mode == Mode.Opaque && color < 0 && u is UMaterial flat && flat.Name.Contains("Water")) {
            var low = LowColors(flat);
            if (low.TryGetValue("Flat Water Color", out k) || low.TryGetValue("Color and Opacity", out k)) (r, g, bl) = (k.R, k.G, k.B);
        }
        bool TurnsOn(string s) => keys.TryGetValue(s, out var q) && q;
        var end = new Material(name, mode, color, nor, mra, r, g, bl);
        end.Options = (TurnsOn("Use Vertex Color") ? 1 : 0) | (TurnsOn("Use Vertex Alpha") ? 4 : 0)
            | (TurnsOn("Use Alpha As Emissive") ? 8 : 0) | (TurnsOn("Invert Alpha (Texture)") ? 16 : 0);
        if (!OfWeapon) {
            // Formulas checked in the game's shader. When the switch or number does not appear in the chain, the base material's
            // default applies.
            bool Ch(string s, bool standard) => keys.TryGetValue(s, out var q) ? q : standard;
            float N(string s, float standard) => stats.GetValueOrDefault(s, standard);
            // Only the materials whose Low version has the number use it.
            var low = LowNumbers(o as UMaterialInterface);
            float L(string s, float without) => low.TryGetValue(s, out var q) ? N(s, q) : without;
            var mixed = u?.Name.Contains("_Blend_") == true;
            end.Options |= (Ch("Flat Normal B", false) ? 128 : 0) | (Ch("Use 2 Normal Maps", true) ? 256 : 0)
                | (Ch("Use 2 Diffuse Maps", false) ? 512 : 0) | (Ch("Blend To Flat", false) ? 1024 : 0)
                | (Ch("Use Diffuse B Alpha", false) ? 2048 : 0) | (Ch("Blend Roughness", false) ? 4096 : 0)
                | (Ch("BaseColor as Roughness", false) ? 8192 : 0) | (Ch("BaseColor A as Roughness A", false) ? 16384 : 0)
                | (Ch("BaseColor B as Roughness B", false) ? 32768 : 0) | (Ch("Blend To Flat MRA", false) ? 65536 : 0)
                | (Ch("Blend AO", false) ? 131072 : 0) | (u?.Name.Contains("Unlit") == true ? 262144 : 0);
            var itself = Ch("Separate Normal Mask Blend Power", false);
            var pot = N("Mask Blend Power", 10);
            var mul = N("Mask Multiply", 1);
            var general = Ch("BaseColor as Roughness", false);
            var ml = colors.TryGetValue("Min Light Brightness Color", out var mc) && TurnsOn("Use Min Light Brightness Color")
                ? (mc.R, mc.G, mc.B) : (1f, 1f, 1f);
            end.X = [mul, itself ? N("Normal Mask Blend Power", 10) : pot, itself ? N("Normal Mask Blend Mult", 1) : mul,
                Ch("Scale Diffuse B UVs", false) ? N("UV Scale", 1) : 1, L("Low Brightness", 1), L("Metallic", 0), N("Roughness", .6f),
                L("AO", 1), general ? 1 : mixed ? N("Roughness A Mult", 1) : N("Roughness Mult", 1),
                general ? N("Roughness Min", .1f) : N("Roughness A Min", .1f), general ? N("Roughness Max", .75f)
                : N("Roughness A Max", .75f), N("Specular Lighting Mult", 1), N("Roughness B Mult", 1), N("Roughness B Min", .1f),
                N("Roughness B Max", .75f), N("Min Light Brightness", 0), ml.Item1, ml.Item2, ml.Item3, N("AO B", 0)];
            // a face is only drawn from its front
            if (bothSides != true && (!OfWeapon || mode == Mode.Transparent)) end.Options |= 1 << 22;
            if (mode == Mode.Transparent) {
                // the opacity is min((alpha * the one of the color)^power, 1), as in the program of the game
                if (u?.Name == "BaseEnv_MAT_V4" && Ch("Use Alpha Power", true)) {
                    end.Options |= 1 << 21;
                    end.X[0] = colors.TryGetValue("DiffuseColor", out var whole) ? whole.A : 1;
                }
                if (u?.Name == "HorizontalParallax") end.X[0] = N("Opacity", 1);
                if (u?.Name == "BaseEnvVertexAlpha_MAT") end.Options |= 4;
                // the color comes from the vertices, and the texture only has the shape, in the blue
                if (u?.Name == "BaseOpacity_RGB_Env_MAT") end.Options |= 1 | 4 | 524288;
            }
        }
        if (u?.Name.Contains("_Blend_") == true) {
            end.Options |= 2;
            // "Blend Tint Only": layer B is the texture of layer A with its own tint
            var sameTexture = TurnsOn("Blend Tint Only");
            end.Color2 = sameTexture ? color : Alternative("B ") && P("Diffuse B Low") is var forLow and >= 0 ? forLow : P("Diffuse B");
            if (sameTexture) end.X[3] = 1;
            if (OfWeapon) (end.Normal2, end.Mra2) = (P("Texture B Normal"), P("MRA B"));
            if (colors.TryGetValue("Layer B Tint", out k)) (end.R2, end.G2, end.B2) = (k.R, k.G, k.B);
        }
        if (tx.ContainsKey("MRS") || tx.ContainsKey("AEM")) {
            // weapon material: MRS = metal, roughness, specular; AEM = occlusion, glow, mask
            end.Options |= 32;
            end.Color2 = P("AEM");
        }
        if (color < 0 && OfWeapon)
            // glowing part without a color texture: uses the material's own glow color
            {
                var br = colors.Where(c => c.Key.Contains("Emissive", StringComparison.OrdinalIgnoreCase)
                    || c.Key.Contains("Color", StringComparison.OrdinalIgnoreCase)).OrderBy(c => u?.Name.Contains("_Gem_") == true
                    && c.Key == "Background Color" ? -1 : c.Key.Contains("Emissive", StringComparison.OrdinalIgnoreCase) ? 0 : 1)
                    .ThenBy(c => c.Key, StringComparer.Ordinal).Select(c => c.Value).FirstOrDefault();
                var mx = Math.Max(br.R, Math.Max(br.G, br.B));
                if (mx > 0) {
                    mx = Math.Max(mx, 1);
                    end = new Material(name, mode == Mode.Hidden ? Mode.Hidden : mode, color, nor, mra, br.R / mx, br.G / mx,
                        br.B / mx) { Options = 32 | 64 };
                }
                if (Environment.GetEnvironmentVariable("VAL_DEBUG") != null)
                    Console.WriteLine($"GLOW {name.Split('.')[^1]} base={u?.Name} " + string.Join(" ",
                        colors.Select(c => $"{c.Key}=({c.Value.R:0.00},{c.Value.G:0.00},{c.Value.B:0.00})")));
            }
        if (colors.TryGetValue("AO color", out k)) (end.OnR, end.OnG, end.OnB) = (k.R, k.G, k.B);
        if (u is UMaterial { Name: "BasaltEnv_MAT" } basalt) {
            // stones with the edges of another picture, one over the whole model, and what is hidden between them glows
            end.Color2 = Tex(basalt.ReferencedTextures.Select(t => t?.Load()).OfType<UTexture2D>().FirstOrDefault(t => t.Name.Contains("Edging")));
            end.Options |= 1 << 24;
            (end.X[2], end.X[3]) = (stats.GetValueOrDefault("AO Mask Power", 1), stats.GetValueOrDefault("UVTiling A", 1));
        }
        end.Power = stats.GetValueOrDefault("Mask Blend Power", OfWeapon ? 1 : 10);
        end.Glow = stats.GetValueOrDefault("Emissive Mult", 1);
        if (!OfWeapon && (end.Options & 10) == 8) {
            // scenery that glows: its color times min((alpha * opacity)^power, 1), and nothing else when it has no light
            var c = colors.TryGetValue("Emissive Mult", out k) ? k : new(1, 1, 1, 1);
            (end.R2, end.G2, end.B2) = (c.R, c.G, c.B);
            end.Glow = colors.TryGetValue("DiffuseColor", out k) ? k.A : 1;
            if (unlit == true) end.Options |= 1 << 20;
            Notify("glows by its alpha" + (unlit == true ? ", without light" : ""));
        } else if (!OfWeapon && (end.Options & 10) == 10) Notify("two layers that glow");
        return end;
    }
}
