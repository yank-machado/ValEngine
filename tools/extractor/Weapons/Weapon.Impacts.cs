using System.Text;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Material;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Assets.Exports.Texture;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.UObject;

// What appears where the bullet hits: particles and mark by surface type, and the particles on characters (blood or sparks). Goes
// only to the local data folder.
// "TRIA"; textures and materials; paints; effects (action "category.surface" or the hit name); weapons (name, bullet category,
// range inside the wall, strength after it); resistance of each surface; damage left by how much of the range was spent; mark
// table; what each skin adds; the knives with marks of their own (color, first of their four categories); swing scale.
sealed partial class Weapon {
    // The first wall, by the size of the bullet; the first wall when it stops there; the next walls; the one where it stops; the
    // way out of any.
    static readonly string[] BulletClasses = ["FXC_Impact_Gun", "FXC_Impact_Gun_Heavy", "FXC_Impact_Gun_Light",
        "FXC_Impact_Gun_NoPen", "FXC_Impact_Gun_Reentry", "FXC_Impact_Gun_Rentry_Terminating", "FXC_Impact_Gun_Exit"];

    static float[] PointsOfCurve(object? v) {
        return v is FPackageIndex { IsNull: false } p && p.Load() is {} o ? PointsOf(Stats.Value(Stats.Inheritance(o), "FloatCurve.Keys")) : [];
    }

    static float[] PointsOf(object? keys) {
        if (keys is not UScriptArray a) return [];
        return [.. a.Properties.Select(q => (q.GenericValue as FScriptStruct)?.StructType)
            .OfType<CUE4Parse.UE4.Objects.Engine.Curves.FRichCurveKey>().SelectMany(q => new[] { q.Time, q.Value })];
    }

    // The game's common files bring the hits without blood, only sparks. The blood is in the mature version (L10N/Mature), which
    // the game puts in their place under the same path.
    string Mature(string file) {
        var m = file.Replace("/Game/", "/Game/L10N/Mature/");
        if (game.TryLoadPackage(m, out _)) return m;
        Log.Step("Notice", $"no version with blood: {file}");
        return file;
    }

    // What a skin adds to the hit of its bullets, over the common hole. Surface: -1 any. Mark: the fields of the component of
    // the skin, the ones it changes first. Colors: one for each color the skin rolls.
    sealed record SkinImpact(string Skin, int Category, string Action, int Surface, List<UObject>? Mark, UTexture2D? Texture,
        FLinearColor[] Colors);

    const string Darts = "/Game/Equippables/Guns/_Core/Ejectables/Bullets/URF/";

    // The dart, triangle by triangle: position, normal and place in the texture.
    float[] Dart() {
        var lod = game.LoadPackage(Darts + "Models/Bullet_URF_556_StaticMesh").GetExports().OfType<UStaticMesh>().First().RenderData!.LODs![0];
        var r = new List<float>();
        for (var k = 0; k < lod.IndexBuffer!.Buffer!.Length; k++) {
            var i = (int)lod.IndexBuffer.Buffer[k];
            var (p, v) = (lod.PositionVertexBuffer!.Verts[i], lod.VertexBuffer!.UV[i]);
            var n = (FVector)v.Normal[2];
            r.AddRange([(float)p.X, (float)p.Y, (float)p.Z, (float)n.X, (float)n.Y, (float)n.Z, v.UV[0].U, v.UV[0].V]);
        }
        return [.. r];
    }

    static object? Mark1(List<UObject>? mark, string field) => mark == null ? null : Stats.Value(mark, "BulletDecalData." + field);

    // Which impact effects of the game a color or a level of a skin replaces with its own.
    Dictionary<string, string> SwappedImpacts(string package, string prefix, Dictionary<string, Dictionary<string, string>> known) {
        if (known.TryGetValue(package, out var r)) return r;
        known[package] = r = [];
        var chain = Stats.Inheritance(Stats.Standard(game, package));
        chain.Reverse();
        foreach (var o in chain)
            foreach (var (k, v) in Effects.Map(Stats.Value([o], "EffectContainerOverrides") ?? Stats.Value([o], "EffectOverrides")))
                if (Brief(k.Split('.')[0]) is var name && name.StartsWith(prefix) && Stats.Package(v) is {} to) r[name] = to;
        return r;
    }

    List<SkinImpact> SkinImpacts(Effects part) {
        var all = new List<SkinImpact>();
        var known = new Dictionary<string, Dictionary<string, string>>();
        Dictionary<string, string> Swapped(string package) => SwappedImpacts(package, "FXC_Impact_Gun", known);
        var surfaces = game.MappingsForGame!.Enums["EAresSurfaceType"].ToDictionary(k => k.Value, k => (int)k.Key);
        var actions = new HashSet<string>();
        foreach (var a in All)
            foreach (var (name, color, level) in new Weapon(game, a.Name).Skins()) {
                var swaps = new Dictionary<string, string>(Swapped(level));
                foreach (var (k, v) in Swapped(color)) swaps[k] = v;
                foreach (var (from, to) in swaps) {
                    var category = Array.IndexOf(BulletClasses, from);
                    if (category < 0) continue;
                    var fxc = Stats.Inheritance(Stats.Standard(game, to));
                    var chroma = Stats.Inheritance(Stats.Standard(game, color));
                    var skin = Brief(color);
                    if (fxc.SelectMany(o => o.Owner!.GetExports()).FirstOrDefault(e => e.Name.EndsWith("ImpactEffect_Component_GEN_VARIABLE"))
                        is not {} component) continue;
                    if (component.Name.Contains("URF")) {
                        // BlastX: the foam dart stays stuck in the wall (the model and the 5 s are written in the logic)
                        var paint = game.LoadPackageObject<UMaterialInstanceConstant>((Stats.Value(chroma, "Bullet Material") as FPackageIndex)
                            ?.ResolvedObject?.GetPathName() ?? Darts + "Materials/Bullets_URF_MI.Bullets_URF_MI");
                        all.Add(new(skin, category, "dart", -1, null, paint.TextureParameterValues.First(t => t.Name == "Albedo")
                            .ParameterValue?.Load() as UTexture2D, []));
                        continue;
                    }
                    var mark = Stats.Inheritance(component);
                    if ((Mark1(mark, "DecalMaterial") as FPackageIndex)?.Load() is UMaterialInterface material) {
                        // RGX: a hole that glows with the color of the lights. Commando: tendrils of energy, whose material is
                        // distortion and color table; here its shape is painted with the color of the hit's own particles.
                        var glows = material is UMaterial;
                        var texture = glows ? Referenced(material).FirstOrDefault() : Referenced(material)
                            .FirstOrDefault(t => t.Name.Contains("Dissolve"));
                        FLinearColor[] colors = glows ? [.. chroma.SelectMany(o => o.Properties).Where(p => p.Name.Text.Contains("LEDColors"))
                            .Select(p => p.Tag?.GenericValue as UScriptArray).FirstOrDefault(q => q != null)?.Properties
                            .Select(q => (q.GenericValue as FScriptStruct)?.StructType).OfType<FColor>()
                            .Select(q => new FLinearColor(Effects.Straight(q.R) * 10, Effects.Straight(q.G) * 10, Effects.Straight(q.B) * 10, 1)) ?? []]
                            : [new(Effects.Straight(0x55) * 2, Effects.Straight(0xE5) * 2, Effects.Straight(0xE8) * 2, 1)];
                        if (texture == null || colors.Length == 0) Log.Step("Notice", $"{skin}: mark without texture or color");
                        else all.Add(new(skin, category, "", -1, mark, texture, colors));
                    }
                    foreach (var (s, v) in Effects.Map(Stats.Value([fxc[0]], "ImpactParticleMap")))
                        if (Stats.Package(Effects.Field(Effects.Inside(v) as FStructFallback ?? new(), "ParticleSystem")) is {} file) {
                            var action = "hit." + Brief(file);
                            if (actions.Add(action)) part.Newer(action, file, "", [0, 0, 0], [0, 0, 0, 1], [1, 1, 1], 0, 0);
                            all.Add(new(skin, category, action, surfaces[s.Split(':')[^1]], null, null, []));
                        }
                }
            }
        foreach (var g in all.GroupBy(x => x.Skin))
            Console.WriteLine($"   {g.Key}: {string.Join(", ", g.Select(x => $"{x.Category} {(x.Mark != null ? "mark " + x.Colors.Length : x.Action)}"))}");
        return all;
    }

    static UTexture2D[] Referenced(UMaterialInterface m) {
        var up = m;
        while (up is UMaterialInstanceConstant i && i.Parent?.Load() is UMaterialInterface p) up = p;
        return up is UMaterial o ? [.. o.ReferencedTextures.Select(t => t?.Load()).OfType<UTexture2D>()] : [];
    }

    public void Impacts(string output) {
        using var body = new MemoryStream();
        using var w = new BinaryWriter(body);
        var part = new Effects(game);
        var surfaces = game.MappingsForGame!.Enums["EAresSurfaceType"].ToDictionary(k => k.Value, k => k.Key);
        object? C(object? v, string n) => Effects.Field(Effects.Inside(v) as FStructFallback ?? new(), n);
        float N(object? v, string n, float lacking = 0) => C(v, n) is {} x and (float or double or int) ? Convert.ToSingle(x)
            : lacking;
        void Curve(object? v) {
            var c = PointsOfCurve(C(v, "ScaleDistance"));
            w.Write(c.Length / 2);
            foreach (var f in c) w.Write(f);
        }
        var lines = new List<(int Category, int Sup, object? Part, object? Mark)>();
        for (var k = 0; k < BulletClasses.Length; k++) {
            var l = Stats.Inheritance(Stats.Standard(game, "/Game/Blueprints/Weapons/" + BulletClasses[k]));
            Dictionary<int, object?> Read(string field) => Effects.Map(Stats.Value(l, field))
                .ToDictionary(q => (int)surfaces[q.Item1.Split(':')[^1]], q => q.Item2);
            var pa = Read("ImpactParticleMap");
            var ma = Read("ImpactDecalMap");
            foreach (var s in pa.Keys.Union(ma.Keys).Order())
                lines.Add((k, s, pa.GetValueOrDefault(s), ma.GetValueOrDefault(s)));
        }
        foreach (var x in lines)
            if (Stats.Package(C(x.Part, "ParticleSystem")) is {} file)
                part.Newer($"{x.Category}.{x.Sup}", file, "", [0, 0, 0], [0, 0, 0, 1], [1, 1, 1], 0, 0);
        // Knife: each swing has its own table; in the game all surfaces use the same particles and marks. It becomes "category"
        // 10 onwards, and "surface" is which of the marks was rolled.
        var knives = new List<(int Category, int Turn, UMaterialInstanceConstant Mark, float Spin)>();
        var ofSwing = new[] { (0, ""), (1, "_2"), (2, "_3"), (3, "_Alt") };
        void Swing(int k, string of) {
            var l = Stats.Inheritance(Stats.Standard(game, of));
            object? Concrete(string field) => Effects.Map(Stats.Value(l, field)).Where(q => q.Item1.EndsWith("::Concrete"))
                .Select(q => (object?)q.Item2).FirstOrDefault();
            if (Stats.Package(C(Concrete("ImpactParticle"), "ParticleSystem")) is {} file)
                part.Newer($"{10 + k}.1", file, "", [0, 0, 0], [0, 0, 0, 1], [1, 1, 1], 0, 0);
            else Log.Step("Notice", "knife swing without particle: " + k);
            var turn = 1;
            if ((C(Concrete("ImpactDecal"), "Mat") as UScriptArray)?.Properties is {} ms)
                foreach (var m in ms)
                    if (m.GenericValue is FPackageIndex { IsNull: false } im && im.Load() is UMaterialInstanceConstant mi)
                        knives.Add((10 + k, turn++, mi, Stats.Num(l, "DecalRotation", 0)));
            if (turn == 1) Log.Step("Notice", "knife swing without mark: " + k);
        }
        foreach (var (k, end) in ofSwing) Swing(k, "/Game/Blueprints/Weapons/FXC_Impact_Melee" + end);
        // Skins with their own hits (the Cryostasis hammer dent): the same four, from "category" 100 on, ten for each set of effects.
        var ofKnives = new List<(string Skin, int Start)>();
        var sets = new Dictionary<string, int>();
        var known = new Dictionary<string, Dictionary<string, string>>();
        foreach (var (name, color, level) in new Weapon(game, "Knife").Skins()) {
            var swaps = new Dictionary<string, string>(SwappedImpacts(level, "FXC_Impact_Melee", known));
            foreach (var (k, v) in SwappedImpacts(color, "FXC_Impact_Melee", known)) swaps[k] = v;
            var files = ofSwing.Select(q => swaps.GetValueOrDefault("FXC_Impact_Melee" + q.Item2)
                ?? "/Game/Blueprints/Weapons/FXC_Impact_Melee" + q.Item2).ToArray();
            if (files.All(x => x.StartsWith("/Game/Blueprints/Weapons/"))) continue;
            var set = string.Join("|", files);
            if (!sets.TryGetValue(set, out var start)) {
                sets[set] = start = 100 + sets.Count * 10;
                for (var k = 0; k < files.Length; k++) Swing(start - 10 + k, files[k]);
                Console.WriteLine($"   {name}: hits of its own, {string.Join(", ", knives.Where(x => x.Category >= start).Select(x => x.Mark.Name).Distinct())}");
            }
            ofKnives.Add((Brief(color), start));
        }
        var swings = new List<(string Name, object? Datum)>();
        var fxc = Stats.Inheritance(Stats.Standard(game, "/Game/Characters/_Core/FXC_CharacterImpact_Base"));
        foreach (var (group, field) in new[] { (Names.Blood, "Shooter Particles"), ("faisca", "Non Blood Particles") })
            foreach (var (swing, name) in new[] { ("HeadDamage", Names.Head), ("BodyDamage", Names.Body),
                ("LegDamage", Names.Leg), ("HeadKill", "cabecamata"), ("BodyKill", "corpomata"), ("LegKill", "pernamata") })
                if (C(Stats.Value(fxc, field), swing) is {} d && Stats.Package(C(d, "ParticleSystem")) is {} file) {
                    if (group == Names.Blood) file = Mature(file);
                    swings.Add(($"{group}.{name}", d));
                    part.Newer($"{group}.{name}", file, "", [0, 0, 0], [0, 0, 0, 1], [1, 1, 1], 0, 0);
                } else Log.Step("Notice", $"hit without effect: {group}.{swing}");
        // what breaks in the maps, by the name of its particles (Map.Parts)
        foreach (var file in (string[])["VFX/ParticleSystems/P_Ascent_BreakableGlass", "VFX/ParticleSystems/Temp_MetalPanel_Destroy_VFX",
            "VFX/ParticleSystems/Temp_WoodPanel_Destroy_VFX", "VFX/ParticleSystems/MetalRollPanel_Destroy_VFX", "VFX/ParticleSystems/Lotus_Door_Destroy_VFX",
            "Environment/Triad/VFX/BreakableDoor/P_Triad_BreakablePlate", "VFX/ParticleSystems/Amb_DestroyedSwitch_VFX_Burst",
            "VFX/ParticleSystems/Amb_DestroyedSwitch_VFX_Loop",
            // the portals (Map.Portals)
            "Equippables/Guns/Shotguns/PumpShotgun/Raygun/VFX/AirBurst_Ray_1P_VFX",
            .. new[] { "Teleporter", "Teleporter_Edge", "Teleporter_Activate", "Receiver/PS_ReceiverRoom" }.SelectMany(s => new[] { s, s switch {
                "Teleporter_Edge" => "Teleporter_Red_Edge", "Teleporter_Activate" => "Teleporter_Red_Activate", _ => s + "_Red" } })
                .Concat(["Receiver/PS_ReceiverPlayer_3P", "Receiver/PS_ReceiverPlayer_Red_3P", "Receiver/PS_Receiver_Projectile_Red"]).Select(s => "Environment/Duality/VFX/Teleporter/" + s)])
            part.Newer("part." + Path.GetFileName(file), "/Game/" + file, "", [0, 0, 0], [0, 0, 0, 1], [1, 1, 1], 0, 0);
        var ofSkins = SkinImpacts(part);
        w.Write(0);
        part.Write(w, Text, OfParticle, WriteMesh);
        w.Write(0);
        w.Write(0);
        w.Write(All.Length);
        foreach (var a in All) {
            var bullet = Stats.Package(Stats.Value(Stats.Component([.. new Stats(game, Weapons + a.Primary).Category],
                "FiringState"), "ProjectileTuning.ProjectileFired"));
            var wall = bullet == null ? [] : Stats.Component(Stats.Inheritance(Stats.Standard(game, bullet)),
                "WallPenetrationComponent");
            var category = Array.IndexOf(BulletClasses, Brief(Stats.Package(Stats.Value(wall, "ImpactEffects.ImpactEffects"))
                ?? ""));
            var range = Stats.Num(wall, "StoppingDistanceMultiplier", 1);
            if (category < 0) {
                Log.Step("Notice", $"{a.Name}: impact table not found");
                category = 0;
            }
            Text(w, a.Name);
            w.Write(category);
            w.Write(range);
            w.Write(Stats.Num(wall, "PenetrationPowerMultiplier", 1));
            Console.WriteLine($"   {a.Name}: {BulletClasses[category]}, wall range x{range}");
        }
        var globals = Stats.Inheritance(Stats.Standard(game, "/Game/Globals/WallPenGlobals"));
        w.Write(surfaces.Count);
        foreach (var s in surfaces.Values.Order())
            w.Write(Stats.Package(Stats.Value(globals, s == 0 ? "WallPenetrationType" : $"WallPenetrationType[{s}]")) is {} type
                ? Stats.Num(Stats.Inheritance(Stats.Standard(game, type)), "EnergyReductionMultiplier", 1) : 1f);
        var left = PointsOf(Stats.Value(globals, "GlobalPenetrationCurve.EditorCurveData.Keys"));
        if (left.Length == 0) Log.Step("Notice", "damage behind walls not found");
        w.Write(left.Length / 2);
        foreach (var f in left) w.Write(f);
        (int Tex, int Sum, float[] Tone) Mark(object? v) {
            var tex = -1;
            var sum = 0;
            float[] tone = [0, 0, 1];
            if ((v as UMaterialInstanceConstant ?? (v is FPackageIndex { IsNull: false } im
                ? im.Load() as UMaterialInstanceConstant : null)) is not {} mi)
                return (tex, sum, tone);
            // The hole at the end of the bullet's way: black, seen through the red of its alpha texture. Its first texture is only white.
            if (mi.Parent?.Name == "0_DecalAlpha_MAT") {
                var hole = mi.TextureParameterValues.FirstOrDefault(q => q.Name == "Alpha_Base")?.ParameterValue.Load<UTexture2D>();
                if (hole == null) Log.Step("Notice", $"mark without texture: {mi.Name}");
                return (hole == null ? -1 : mats.Tex(hole), 1 | 4,
                    [mi.ScalarParameterValues.FirstOrDefault(q => q.Name == "Alpha_ColorMult")?.ParameterValue ?? 1, 0, 1]);
            }
            // The dent of the hammers and gloves: light and dark only inside a circle whose edge the texture eats away. The texture
            // is the material's own, and its three numbers go in the place of the tones.
            UMaterialInterface own = mi;
            var chain = new List<UMaterialInstanceConstant>();
            for (; own is UMaterialInstanceConstant above && above.Parent?.Load() is UMaterialInterface next; own = next) chain.Add(above);
            if (own.Name == "M_Permafrost_Impact_Decal") {
                float Of(string name, float standard) => chain.SelectMany(o => o.ScalarParameterValues).FirstOrDefault(q => q.Name == name)
                    ?.ParameterValue ?? standard;
                return (mats.Tex(Referenced(own).FirstOrDefault(q => q.Name.EndsWith("_A"))), 8 | (Of("Flip", 0) > 0 ? 2 : 0),
                    [Of("CircleMask_Threshold", .32f), Of("CircleMask_Smoothness", 1), Of("AlphaLerp_TextureInfluence", .4f)]);
            }
            // A light and dark mark (texture around gray) multiplies the background; the others use the texture's transparency.
            var t = mi.TextureParameterValues.FirstOrDefault(q =>
                q.ParameterValue is { IsNull: false })?.ParameterValue.Load<UTexture2D>();
            if (t != null) tex = mats.Tex(t);
            sum = Effects.Name(Effects.Field(mi.GetOrDefault<FStructFallback>("BasePropertyOverrides") ?? new(), "BlendMode"))
                .Contains("Modulate2x") ? 0 : 1;
            if (sum == 0 && mi.Parent?.Name == "00_Base_Impact_Decal_Mod2x")
                tone = [.. new[] { ("Contrast", 0f), ("Dark Minimum", .035f),
                    ("Light_Maximum", 1f) }.Select(q => mi.ScalarParameterValues.FirstOrDefault(v => v.Name
                    == q.Item1)?.ParameterValue ?? q.Item2)];
            if (tex < 0) Log.Step("Notice", $"mark without texture: {mi.Name}");
            if (mi.ScalarParameterValues.Any(q => q.Name == "XScale" && q.ParameterValue < 0)) sum |= 2;
            return (tex, sum, tone);  // 2: the drawing comes out mirrored; 8: dent
        }
        w.Write(lines.Count + knives.Count);
        foreach (var x in knives) {
            // size and times written in the logic of FXC_ImpactMelee_Base
            var (tex, sum, tone) = Mark(x.Mark);
            Log.Step("Knife mark", $"{x.Category}.{x.Turn}: {x.Mark.Name}, spin {x.Spin}, type {sum}");
            w.Write(x.Category);
            w.Write(x.Turn);
            w.Write(0);
            w.Write(tex);
            w.Write(sum);
            foreach (var f in new[] { 30, 4, 10, 0, 1, x.Spin, 0 }) w.Write(f);
            foreach (var f in tone) w.Write(f);
            w.Write(0);
            w.Write(0);
        }
        foreach (var x in lines) {
            w.Write(x.Category);
            w.Write(x.Sup);
            Curve(x.Part);
            var (tex, sum, tone) = Mark(C(x.Mark, "DecalMaterial"));
            w.Write(tex);
            w.Write(sum);
            foreach (var (n, f) in new[] { ("DecalSize", 15f), ("DecalHeight", 1), ("LifeSpan", 10), ("FadeInTime", 0),
                ("FadeOutTime", 1), ("RandomRotationAngleBase", 0), ("RandomRotationAngleRange", 180) })
                w.Write(N(x.Mark, n, f));
            foreach (var f in tone) w.Write(f);
            Curve(x.Mark);
            // whether the particles follow the bullet instead of leaving the wall
            w.Write(Effects.Name(C(x.Part, "Orientation")).EndsWith("Direction") ? 1 : 0);
        }
        var dart = Dart();
        w.Write(dart.Length / 8);
        foreach (var f in dart) w.Write(f);
        w.Write(ofSkins.Count);
        foreach (var x in ofSkins) {
            Text(w, x.Skin);
            w.Write(x.Category);
            Text(w, x.Action);
            w.Write(x.Surface);
            w.Write(mats.Tex(x.Texture));
            foreach (var (n, f) in new[] { ("DecalSize", 15f), ("DecalHeight", 1), ("LifeSpan", 0), ("FadeOutTime", 0) })
                w.Write(Mark1(x.Mark, n) is {} v and (float or double or int) ? Convert.ToSingle(v) : f);
            var c = PointsOfCurve(Mark1(x.Mark, "ScaleDistance"));
            w.Write(c.Length / 2);
            foreach (var f in c) w.Write(f);
            w.Write(x.Mark != null && x.Texture!.Name.Contains("Dissolve") ? 1f : 0);  // fades towards the edge
            w.Write(x.Colors.Length);
            foreach (var q in x.Colors) foreach (var f in new[] { q.R, q.G, q.B }) w.Write(f);
        }
        w.Write(ofKnives.Count);
        foreach (var (skin, start) in ofKnives) {
            Text(w, skin);
            w.Write(start);
        }
        w.Write(swings.Count);
        foreach (var (name, d) in swings) {
            Text(w, name);
            Curve(d);
        }
        // Size by damage falloff: 1 at full damage distance, down to half when the weapon loses damage.
        foreach (var field in new[] { "ParticleScaleByNormalizedDamage", "HeadshotParticleScaleByNormalizedDamage" }) {
            var c = Stats.Value(fxc, field + ".Curve.ExternalCurve") is {} q ? PointsOfCurve(q) : [];
            w.Write(c.Length / 2);
            foreach (var f in c) w.Write(f);
        }
        var tmp = output + ".parcial";
        using (var f = new BinaryWriter(File.Create(tmp))) {
            f.Write("TRIA"u8);
            Map.WriteMaterials(f, mats.Textures, allReady);
            Paints.Write(f, paints);
            f.Write(body.ToArray());
        }
        File.Move(tmp, output, true);
        foreach (var (k, n) in mats.Notices.Concat(original.Notices)) Log.Step("Notice", $"{k}: {n}");
        Log.Step("Impacts ready",
            $"{lines.Count} surface cases, {swings.Count} swings, {new FileInfo(output).Length / 1048576.0:0.0} MB in {output}");
    }
}
