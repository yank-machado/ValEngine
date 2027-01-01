using System.Numerics;
using System.Runtime.InteropServices;
using System.Text;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Animation;
using CUE4Parse.UE4.Assets.Exports.Animation.ACL;
using CUE4Parse.UE4.Assets.Exports.SkeletalMesh;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.Meshes;

// Conversion of the whole weapon or skin to the .weapon file.
sealed partial class Weapon {
    public static List<string> ConvertSkin(CUE4Parse.FileProvider.DefaultFileProvider game, string output, string chroma,
        string level) {
        var ofLevel = Stats.Inheritance(Stats.Standard(game, level));
        var n = Math.Max(1, Math.Max(Grips(ofLevel).Length, Sides(ofLevel).Length));
        var done = new List<string>();
        if (HasForms(Stats.Inheritance(Stats.Standard(game, level)))) {
            var other = output[..^".weapon".Length] + FormSuffix + ".weapon";
            new Weapon(game, Holder(level)) { SecondForm = true }.ConvertAsset(other, chroma, level);
            done.Add(other);
        }
        for (var i = n - 1; i >= 0; i--) {
            var a = i == 0 ? output : output[..^".weapon".Length] + $"~{i}.weapon";
            new Weapon(game, Holder(level)) { Holds = i }.ConvertAsset(a, chroma, level);
            done.Add(a);
        }
        // options that a previous reading had and this one does not
        for (var i = n; File.Exists(output[..^".weapon".Length] + $"~{i}.weapon"); i++) File.Delete(output[..^".weapon".Length] + $"~{i}.weapon");
        return done;
    }

    // The Popmonz creatures of a color: the list on the color itself, or the skin's one for the standard color.
    public static int[]? Creatures(List<UObject> color, List<UObject> skinPack) =>
        (color.SelectMany(o => o.Properties).FirstOrDefault(x => x.Name.Text.EndsWith(" Index"))?.Tag?.GenericValue
            ?? Stats.Value(skinPack, "Standard Index")) is UScriptArray l
            ? [.. l.Properties.Select(p => Convert.ToInt32(p.GenericValue, System.Globalization.CultureInfo.InvariantCulture))]
            : null;

    // Without skin: complete base weapon. With skin: only what it changes (model, magazine, materials, animations and sounds).
    public void ConvertAsset(string output, string? chroma = null, string? skin = null) {
        var arms = Open(AgentArms);
        string[] mWeapon = [], mMagazine = [], old = [];
        string[][] roll = [];
        var premio = false;
        string? attachment = null, graph = null;
        var skinPack = new List<UObject>();
        var ofColor = new List<UObject>();
        var mesh = Stats.Package(Stats.Value(Stats.Inner(category, "WeaponMesh1P"), "SkeletalMesh"))
            ?? throw new InvalidDataException("weapon without model");
        var magazine = Stats.Package(Stats.Value(Stats.Component(category, "Magazine_1P"), "StaticMesh"));
        var effects = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var variant = 0;
        if (skin != null) {
            var chain = new List<UObject>();
            for (UObject? o = game.LoadPackage(skin).GetExports().First(e => e.Name.StartsWith("Default__")); o != null
                && chain.Count < 10; o = o.Template?.Load())
                chain.Add(o);
            string[] Mats(UObject o, string p) => [.. o.GetOrDefault<FPackageIndex[]>(p,
                []).Select(x => x?.ResolvedObject?.GetPathName() ?? "")];
            // How Weapon_Skin_Base and Weapon_Chroma_Base dress the weapon: each level inherits or replaces the whole list, but
            // the color's list goes on top of it slot by slot (OverrideMaterialIndex), on the magazine too. An empty slot goes
            // back to the model's material.
            static string[] Over(string[] has, string[] m, bool color) => color
                ? [.. Enumerable.Range(0, Math.Max(has.Length, m.Length)).Select(k => k < m.Length ? m[k] : has[k])] : m;
            skinPack.AddRange(chain);
            graph = Stats.Package(Stats.Value(skinPack, "Weapon Cosmetic AnimGraph"));
            chain.Reverse();
            if (chroma != null)
                for (UObject? o = game.LoadPackage(chroma).GetExports().First(e => e.Name.StartsWith("Default__")); o != null;
                    o = null) {
                    chain.Add(o);
                    ofColor.Add(o);
                    pieceColor = o.GetOrDefault<FPackageIndex>("Attachment Material Override")?.ResolvedObject?.GetPathName()
                        ?? "";
                    if (o.TryGetValue<FName>(out var color, "Variant Color") && int.TryParse(color.Text[^1..], out var nv))
                        variant = nv == 5 ? 4 : nv == 4 ? 0 : nv;
                }
            foreach (var o in chain) {
                if (o.TryGetValue<FSoftObjectPath>(out var a, "Weapon 1P") && a.AssetPathName.Text.Contains('/')
                    && game.TryLoadPackage(a.AssetPathName.Text.Split('.')[0], out _))
                    mesh = a.AssetPathName.Text.Split('.')[0];
                foreach (var field in new[] { "NewMesh", "New Mesh" })  // knives
                    if (Stats.Package(o.GetOrDefault<FPackageIndex>(field)) is {} nm && game.TryLoadPackage(nm, out _)) mesh = nm;
                if (o.TryGetValue<int>(out var several, "Combo Number")) combo = several;
                if (o.TryGetValue<FSoftObjectPath>(out var cz, "Weapon 1P Cosmetic") && cz.AssetPathName.Text.Contains('/')
                    && game.TryLoadPackage(cz.AssetPathName.Text.Split('.')[0], out _))
                    attachment = cz.AssetPathName.Text.Split('.')[0];
                if (o.TryGetValue<FSoftObjectPath>(out var b, "Magazine 1P") && b.AssetPathName.Text.Contains('/')
                    && game.TryLoadPackage(b.AssetPathName.Text.Split('.')[0], out _))
                    magazine = b.AssetPathName.Text.Split('.')[0];
                // An empty list recorded at a skin level cancels the swap of the level below: the model's own material applies
                // (Neo Frontier). On the color, empty means it replaces nothing.
                bool Says(string p) => !ofColor.Contains(o) && o.Properties.Any(x => x.Name.Text == p);
                foreach (var p in new[] { "1p MaterialOverrides", "MaterialOverrides" })
                    if (Mats(o, p) is var m && (m.Length > 0 || Says(p))) {
                        old = m;
                        mWeapon = Over(mWeapon, m, ofColor.Contains(o));
                        if (ofColor.Contains(o) && m.Length > 0) mMagazine = Over(mMagazine, m, true);
                    }
                if (Mats(o, "1pMagazine MaterialOverrides") is var mp && (mp.Length > 0 || Says("1pMagazine MaterialOverrides")))
                    mMagazine = ofColor.Contains(o) ? Over(mMagazine, mp, true) : mp.Length > 0 && mp[0] == "" ? [] : mp;
                if (o.TryGetValue<UScriptMap>(out var map, "EffectContainerOverrides", "EffectOverrides"))
                    foreach (var (k, v) in map.Properties)
                        if (v?.GenericValue is FPackageIndex fx && fx.ResolvedObject?.Package?.Name is {} where)
                            effects[Brief((k.GenericValue is FSoftObjectPath fs ? fs.AssetPathName.Text
                                : k.GenericValue?.ToString() ?? "").Split('.')[0])] = where;
            }
        }
        if (Grips(skinPack) is { Length: > 0 } hand && hand[Holds % hand.Length] is var thisOne) {
            if (OfOption(thisOne, "FXCOverride") is UScriptMap swap)
                foreach (var (k, v) in swap.Properties)
                    if (v?.GenericValue is FPackageIndex fx && fx.ResolvedObject?.Package?.Name is {} where)
                        effects[Brief((k.GenericValue is FSoftObjectPath fs ? fs.AssetPathName.Text : k.GenericValue?.ToString()
                            ?? "").Split('.')[0])] = where;
            itsPose = Stats.Package(OfOption(thisOne, "IdlePose"));
            Log.Step("Grip", $"{Holds + 1} de {hand.Length}: {OfOption(thisOne, "Attachment")}, pose {Brief(itsPose ?? "")}");
        }
        var twoForms = primary == Knife && skin != null && HasForms(skinPack);
        if (twoForms) TakeForm(skinPack, ofColor, effects, ref mesh, ref graph);
        // Combat Crafts: each new weapon rolls one of five paints, without repeating the last.
        for (var k = 0; k < 16 && skinPack.Select(o => o.GetOrDefault<FPackageIndex[]>($"Variation {k} 1P", []))
            .FirstOrDefault(l => l.Length > 0) is {} lv; k++)
            roll = [.. roll, [.. lv.Select(x => x?.ResolvedObject?.GetPathName() ?? "")]];
        if (roll.Length > 0) mWeapon = mMagazine = roll[0];
        // Popmonz: the creature inside the capsule. The skin keeps six paints and each color says which three it uses; the
        // weapon is born with a random one and 0.2 s after inspecting another comes (FXC_Gachapon_Inspect_Base). It goes in the
        // slot where the model already has a creature: 6 on the guns, 0 on the knife.
        if (roll.Length == 0 && Stats.Value(skinPack, "Animals Materials") is UScriptArray every
            && Creatures(ofColor, skinPack) is {} whichOnes) {
            var critters = every.Properties.Select(p => (p.GenericValue as FPackageIndex)?.ResolvedObject?.GetPathName() ?? "")
                .ToArray();
            var slot = Open(attachment ?? mesh).Mesh.SkeletalMaterials.Select(m => m.MaterialInterface?.ResolvedObject?
                .GetPathName() ?? "").ToList().FindIndex(m => m.Contains("Gachapon_Animal", StringComparison.OrdinalIgnoreCase));
            if (slot < 0) slot = 6;
            roll = [.. whichOnes.Where(i => i >= 0 && i < critters.Length && critters[i] != "").Select(i => (string[])[.. Enumerable.Repeat("", slot), critters[i]])];
            premio = roll.Length > 0;
            Log.Step("Rolled creature", $"slot {slot}: {string.Join(" ", roll.Select(l => Brief(l[slot]).Split('.')[0]))}");
            if (premio)
                mWeapon = [.. Enumerable.Range(0, Math.Max(slot + 1, mWeapon.Length)).Select(k => k == slot ? roll[0][slot]
                    : mWeapon.ElementAtOrDefault(k) ?? "")];
        }
        foreach (var l in roll)
            for (var k = 0; k < l.Length; k++)
                if (l[k] != "") rolledPlaces.Add(k);
        // Champions 2026: the effects are inside each side's option. Our choice: the training always uses the first, defense.
        var options = skin == null ? [] : Stats.Options(skinPack);
        if (options.Length > 0 && Stats.Part(options[0], "WeaponFXCMap") is UScriptMap ofSide)
            foreach (var (k, v) in ofSide.Properties)
                if (Stats.Package(v?.GenericValue) is {} where)
                    effects[Brief((k.GenericValue is FSoftObjectPath fs ? fs.AssetPathName.Text : k.GenericValue?.ToString()
                        ?? "").Split('.')[0])] = where;
        var weapon = Open(mesh);
        var common = weapon;
        var standardOpen = weapon;
        int Tri(Model x) => x.Mesh.LODModels!.First(l => !l.SkipLod).Sections.Sum(s => s.NumTriangles);
        if (attachment != null && Open(attachment) is var en && Tri(en) > Tri(weapon)) weapon = en;
        var layers = weapon != common;  // high level skins hide the common model and show this other one
        // With an attachments model the game paints both models with its material list, even when the visible one is the common
        // one.
        if (attachment != null && !layers) {
            var its = Open(attachment).Mesh.SkeletalMaterials.Select(m => m.MaterialInterface?.ResolvedObject?.GetPathName()
                ?? "").ToArray();
            mWeapon = [.. Enumerable.Range(0, Math.Max(mWeapon.Length, its.Length)).Select(k => k < mWeapon.Length
                && mWeapon[k] != "" ? mWeapon[k] : its.ElementAtOrDefault(k) ?? "")];
        }
        if (Dress)
            // study: final material of each part, and what the simple rule would give
            {
                string Name(string[] l, int k) => l.ElementAtOrDefault(k) is { Length: > 0 } s ? Brief(s).Split('.')[0]
                    : "=" + (weapon.Mesh.SkeletalMaterials.ElementAtOrDefault(k)?.MaterialInterface?.Name ?? "nothing");
                var used = weapon.Mesh.LODModels!.First(l => !l.SkipLod).Sections.Select(s => (int)s.MaterialIndex).Distinct()
                    .Order().ToArray();
                Console.WriteLine(
                    $"DRESS\t{Brief(chroma ?? "")}\t{weapon.Name}\t{string.Join(" | ", used.Select(k => $"{k}:{Name(mWeapon, k)}" + (Name(old, k) == Name(mWeapon, k) ? "" : $" (before {Name(old, k)})")))}\t{(used.Any(k => k >= weapon.Mesh.SkeletalMaterials.Length) ? "SLOT WITHOUT MATERIAL" : "")}");
                return;
            }
        if (Survey)
            // study: only tells which base material each part of the skin comes from
            {
                var lod = weapon.Mesh.LODModels!.First(l => !l.SkipLod);
                var total = lod.Sections.Sum(q => q.NumTriangles);
                var order = weapon.Mesh.GetOrDefault<FStructFallback[]>("LODInfo",
                    []).ElementAtOrDefault(Array.IndexOf(weapon.Mesh.LODModels!, lod))?.GetOrDefault<int[]>("LODMaterialMap", [])
                    ?? [];
                for (var k = 0; k < lod.Sections.Length; k++) {
                    var i = k < order.Length && order[k] >= 0 ? order[k] : lod.Sections[k].MaterialIndex;
                    var name = weapon.Mesh.SkeletalMaterials[i].MaterialInterface?.ResolvedObject?.GetPathName() ?? "";
                    if (i < mWeapon.Length && mWeapon[i] != "") name = mWeapon[i];
                    if (name == "" || !game.TryLoadPackageObject(name, out var u)) continue;
                    while (u is CUE4Parse.UE4.Assets.Exports.Material.UMaterialInstanceConstant mi
                        && mi.Parent?.Load() is {} parent)
                        u = parent;
                    Console.WriteLine(
                        $"PART\t{u?.GetPathName()}\t{lod.Sections[k].NumTriangles * 100 / Math.Max(1, total)}\t{name}\t{chroma}");
                }
                return;
            }
        var part = new Effects(game, variant) { OnArms = b => arms.Bones.Contains(b) && !weapon.Bones.Contains(b) };
        if (skin != null) part.Variants = Effects.VariantNames(Stats.Inheritance(Stats.Standard(game, skin)));
        using var body = new MemoryStream();
        using var w = new BinaryWriter(body);
        w.Write(skin == null ? 1 : 0);
        if (skin == null) Write(w, arms, null);
        if (!AnimationsOnly) {
            who = 1;
            Write(w, weapon, mWeapon);
            who = 0;
            WriteMagazine(w, magazine, mMagazine);
            if (primary == Knife) w.Write(0);
            else WritePieces(w, skin, chroma, part);
            magazineTint = mMagazine;
            WriteAmmo(w, skinPack, ofColor, magazine);
        }
        var sounds = new List<string>();
        var list = new List<(string Name, int Model, UAnimSequence? A, string? Montage)>();
        var paces = new Dictionary<(string, int), float>();
        var ofEffect = new List<(string Action, int Sound, float Lag, bool Tail)>();
        int[] shots = [-1, -1, -1];
        // Layered skin: the common bones follow the usual weapon and only the branches chosen by its animation program follow the
        // attachments.
        float[] weights = [];
        if (layers) {
            var ofCommon = weapon.Bones.Select(o => Array.IndexOf(common.Bones, o)).ToArray();
            var pose = weapon.Base.Select((b, k) => ofCommon[k] >= 0 ? common.Base[ofCommon[k]] : b).ToArray();
            weights = graph != null ? new Graph(game, graph).Weights(weapon.Bones, weapon.Parents)
                : [.. ofCommon.Select(k => k < 0 ? 1f : 0f)];
            common = new Model { Name = common.Name, Mesh = weapon.Mesh, Bones = weapon.Bones, Parents = weapon.Parents,
                Base = pose };
            Log.Step("Skin layers",
                $"{weights.Count(x => x > 0)} de {weights.Length} bones follow the attachments ({(graph == null ? "without program" : Brief(graph))})");
        }
        w.Write(weights.Length);
        foreach (var x in weights) w.Write(x);
        if (primary == Knife && skin != null) FindOthers(skinPack, ofColor);
        foreach (var (name, fxc) in Actions().Concat(InstantEquip())) {
            var from = effects.GetValueOrDefault(Brief(fxc)) ?? fxc;
            PlaysOfOthers(name, from);
            foreach (var (pre, mod, field) in new[] { ("FP_", 0, "1P_Animation"),
                (primary == Knife ? "EQ_" : "GN_", 1, "1P_Animation"),
                ("GN_", 2, "1P_Cosmetic_Animation") }) {
                if (mod == 2 && !layers) continue;
                var mo = Plays(from, mod == 0, field);
                if (mo == null && mod < 2)
                    mo = Climb(mod == 1 && layers ? fxc : from, x => Brief(x).StartsWith(pre) && x.EndsWith("_Montage"));
                if (mod == 1 && !layers && skin != null && !string.IsNullOrEmpty(mo)
                    && string.IsNullOrEmpty(Plays(from, false, field)) && mo == Plays(from, false, "1P_Cosmetic_Animation")) {
                    // Champions 2026: the effect inherits the Vandal Midas one
                    Log.Step("Charm animation this skin does not have", $"{name}: {Brief(mo)}");
                    continue;
                }
                // What the common weapon already plays stays in its file. The comparison is with the montage itself: the Champions
                // Vandal inspects with one that lives in the common weapon's folder but that the common weapon does not play.
                if (string.IsNullOrEmpty(mo) || (skin != null && mod == 0 && mo == (Plays(fxc, true, field)
                    ?? (primary == Knife ? null : Climb(fxc, x => Brief(x).StartsWith(pre) && x.EndsWith("_Montage"))))))
                    continue;
                if (mod > 0 && !layers && !Fits(mo, weapon)) {
                    Log.Step("Animation of another skeleton", $"{name}: {Brief(mo)} does not play on {weapon.Name}");
                    continue;
                }
                var a = Sequence(mo);
                if (a != null && a.CompressedDataStructure is not (FACLCompressedAnimData or FUECompressedAnimData)) {
                    Log.Step("Notice", $"{a.Name} uses another animation compression; the common weapon animation stays");
                    continue;
                }
                if (a != null) {
                    list.Add((name, mod, a, mo));
                    if (Pace(from, mod == 0) is var ri && ri != 1) {
                        paces[(name, mod)] = ri;
                        Log.Step("Animation pace", $"{name} {mod}: {ri}");
                    }
                }
                if (mod == 0 && twoForms) ReadTurn(name, mo, paces.GetValueOrDefault((name, 0), 1));
                if (mod == 0 && !Montages) ReadNotifies(name, mo, paces.GetValueOrDefault((name, 0), 1));
                if (Montages) ShowMontage(name, mod, mo);
                if (a == null) Log.Step("Notice", $"montage without animation: {mo}");
            }
            if (name == Names.Inspect && primary == Knife)
                foreach (var (x, n) in new Lines(game).Steps(from).Skip(1).Select((x, i) => (x, i + 1))) {
                    var press = $"{name}#{n}";
                    foreach (var (mo, mod) in new[] { (x.Arms, 0), (x.Weapon!, 1) })
                        if (Sequence(mo) is {} a) {
                            list.Add((press, mod, a, mo));
                            if (x.Pace != 1) paces[(press, mod)] = x.Pace;
                        }
                    if (x.Other != null && others.FirstOrDefault() is {} second) second.Plays.Add((press, x.Other, x.Pace));
                    Log.Step("Inspection of the next presses", $"{press}: {Brief(x.Arms)} at {x.Pace}");
                }
            if (name.StartsWith(Names.Shoot) && Climb(from, OfShot) is {} ev && (skin == null || ev != Climb(fxc, OfShot))) {
                shots[name == Names.Shoot ? 0 : name == Names.ShootAiming ? 1 : 2] = sounds.Count;
                sounds.Add(Brief(ev));
            }
            if (skin == null || effects.ContainsKey(Brief(fxc)))
                foreach (var (s, lag, tail) in EffectSound(from))
                    if (!OfShot("/Events_Guns_Firing/" + s) || !name.StartsWith(Names.Shoot)) {
                        if (!sounds.Contains(s)) sounds.Add(s);
                        SoundsOf(name).Add((lag, s));
                        ofEffect.Add((name, sounds.IndexOf(s), lag, tail));
                        Log.Step("Effect sound", $"{name}: {s}{(lag > 0 ? $" after of {lag} s" : "")}{(tail ? "" : ", stops when cut")}");
                    }
        }
        if (primary == Knife && HitSound(effects.GetValueOrDefault("FXC_Impact_Melee"), skin == null) is {} hits) {
            if (!sounds.Contains(hits)) sounds.Add(hits);
            ofEffect.Add((Names.HitSound, sounds.IndexOf(hits), 0, true));
        }
        if (Montages) return;
        void Released(string name, int mod, string? file) {
            if (file == null || !game.TryLoadPackage(file, out var pa)
                || pa.GetExports().OfType<UAnimSequence>().FirstOrDefault() is not {} a)
                return;
            // Riot itself left the arms pose in the weapon's list on some skins (Vandal Cyrax). Movement of another skeleton does
            // not touch the weapon.
            if (mod > 0 && a.Skeleton.Load<USkeleton>()?.Name.StartsWith("FP_") == true) {
                Log.Step("Notice", $"{a.Name} belongs to the arms; the weapon stays still");
                return;
            }
            if (a.CompressedDataStructure is FACLCompressedAnimData or FUECompressedAnimData)
                list.Add((name, mod, a, null));
            else Log.Step("Notice", $"{a.Name} uses another animation compression; does not play");
        }
        // the knife's poses come from the skin or from the color, whichever says
        List<UObject> ofKnife = [.. ofColor, .. skinPack];
        string? KnifePose(string lookupKey) => (altPoses ? Stats.Animation(ofKnife, "AltMode_AnimationOverridesMap", lookupKey) : null)
            ?? Stats.Animation(ofKnife, "AnimationOverridesMap", lookupKey);
        if (arrival != null && Sequence(arrival) is {} comes) list.Add((Names.Arrive, 1, comes, arrival));
        // Poses and movements: the arms have one list per weapon; the skin can replace the arms', the common weapon's and the
        // attachments'.
        foreach (var (name, field, lookupKey) in looseSet)
            Released(name, 0, name == Names.Idle && itsPose != null ? itsPose : skin == null
                ? Stats.Animation(category, field, lookupKey) : primary == Knife ? KnifePose(lookupKey)
                : Stats.Animation(skinPack, field.Contains("Altmode") ? "Character 1P Animation Altmode Overrides Map"
                : "Character 1P AnimationOverridesMap", lookupKey));
        // Look poses: four deviations (one per side) that the camera spring blends; the game uses two sets per weapon.
        foreach (var (name, lookupKey, sight) in new[] { (Names.Look1, "Look", false), (Names.Look2, "Look2", false),
            (Names.Look1Aim, "Look", true), (Names.Look2Aim, "Look2", true) }) {
            var file = skin == null ? Stats.Animation(category, sight ? "CharacterAnimsAltmode1P" : "CharacterAnims1P", lookupKey)
                : primary == Knife ? sight ? null : KnifePose(lookupKey)
                : Stats.Animation(skinPack, sight ? "Character 1P Animation Altmode Overrides Map"
                : "Character 1P AnimationOverridesMap", lookupKey);
            if (file == null || !game.TryLoadPackage(file, out var po)) continue;
            foreach (var g in po.GetExports().SelectMany(o => o.GetOrDefault<FStructFallback[]>("SampleData", []))) {
                var where = g.GetOrDefault<FVector>("SampleValue");
                if (g.GetOrDefault<FPackageIndex>("Animation")?.ResolvedObject?.Package?.Name is not {} which || where.X == 0
                    && where.Y == 0)
                    continue;
                Released(name + (where.X > 0 ? "L" : where.X < 0 ? "O" : where.Y > 0 ? "N" : "S"), 0, which);
            }
        }
        // The cosmetic part at rest: some skins inherit the pose made for another weapon of the collection (the Odin Evori gets the
        // Vandal's, which leaves the creature inside the closed lid). Where the skin has one of its own, that one applies.
        string? OwnIdle(string name, int mod, string? file) {
            static string Folder(string f) => string.Join('/', f.Split('/').Take(7)) + "/";
            if (file == null || mod != 2 || name != Names.Idle || skin == null || !file.Contains("/Guns/")
                || file.StartsWith(Folder(skin)[..(Folder(skin).TrimEnd('/').LastIndexOf('/') + 1)], StringComparison.OrdinalIgnoreCase)) return file;
            var own = game.Files.Keys.Where(k => k.EndsWith("uasset")).Select(k => "/Game" + k["ShooterGame/Content".Length..^7])
                .Where(k => k.StartsWith(Folder(skin), StringComparison.OrdinalIgnoreCase) && k.Contains("/Anims/") && !k.Contains("/3P/")).ToArray();
            var r = own.FirstOrDefault(k => k.EndsWith("_IdleAdd_Cosmetic", StringComparison.OrdinalIgnoreCase))
                ?? own.FirstOrDefault(k => k.EndsWith("_IdleAdd", StringComparison.OrdinalIgnoreCase));
            if (r != null) Log.Step("Own idle", $"{Brief(r)} instead of {Brief(file)}");
            return r ?? file;
        }
        // The weapon's own list applies to what the skin does not replace: it places the Odin and Ares belts, which hang in the
        // model's rest pose without it.
        foreach (var (name, alt, lookupKey) in new[] { (Names.Idle, "", "Idle"), (Names.Run, "", "Run"),
            (Names.Aim, "Altmode ", "Idle") })
            foreach (var (mod, field) in new[] { (1, "Gun 1P Animation "), (2, "Cosmetic Gun 1P Animation ") })
                if (mod == 1 || layers)
                    Released(name, mod, OwnIdle(name, mod, Stats.Animation(skinPack, field + alt + "Overrides Map", lookupKey, "AnimSlotGun1P"))
                        ?? (mod == 1 ? Stats.Animation(category, $"GunAnims{alt.Trim()}1P", lookupKey, "AnimSlotGun1P") : null));
        if (primary == Knife && skin != null && IdleOf(graph) is {} still) list.Add((Names.Idle, 1, still, null));
        // Continuous animation that is not in the lists: an "idle" effect of the skin (Singularity) or a sequence inside its
        // animation program.
        void Continuous(string name, UAnimSequence? a) {
            if (a?.CompressedDataStructure is FACLCompressedAnimData or FUECompressedAnimData)
                list.Add((name, 2, a, null));
        }
        var stopped = effects.GetValueOrDefault("FXC_GunSkin_Idle");
        if (layers && !list.Any(x => x.Name == Names.Idle && x.Model == 2)) {
            if (stopped != null && Plays(stopped, false, "1P_Cosmetic_Animation") is { Length: > 0 } mp)
                // A montage that does not go back to its start plays once when the weapon comes to rest. Repeating it gave the
                // Singularity Sheriff a jolt every 1.4 s.
                Continuous(PathOf(mp, true).Recovery < 0 ? Names.IdleOnce : Names.Idle, Sequence(mp));
            else if (graph != null && Brief(graph) != "GN_Core_Edge_AnimGraph" && new Graph(game, graph) is var gr
                && gr.Show(gr.Nodes.FindIndex(n => n?.Type == "Root")).Contains("Plays[")
                && Uses(graph).FirstOrDefault(x => x.Contains("/Anims/") && x.Contains("Idle")
                && !x.EndsWith("_Montage")) is {} dg)
                Released(Names.Idle, 2, dg);
        }
        // Singularity: the pieces come loose as the magazine empties. The extreme pose is added in proportion to the bullets
        // spent.
        if (layers && Stats.Package(Stats.Value(skinPack, "Translation_Animation")) is {} extreme)
            Released(Names.Unstable, 2, extreme);
        var spins = (layers || primary == Knife) && graph != null ? Spins(graph) : [];
        var looseParts = (layers || primary == Knife) && graph != null ? LooseOnes(graph) : [];
        if (layers && !list.Any(x => x.Name == Names.Idle && x.Model == 1)) list.Add((Names.Idle, 1, null, null));
        if (AnimationsOnly)
            // study: what the skin plays and what is in its folder that nobody plays
            {
                var used = list.Where(x => x.A != null).ToArray();
                foreach (var x in used)
                    Console.WriteLine(
                        $"PLAYS\t{Brief(skin!)}\t{x.Name}\t{x.Model}\t{x.A!.Name}\t{x.A.NumFrames}\t{x.A.SequenceLength:0.00}");
                var roots = new[] { mesh, attachment, skin }.Where(x => x != null)
                    .Select(x => string.Join('/', x!.Split('/').Take(7)) + "/").Where(x => !x.Contains("/S0/")).Distinct()
                    .ToArray();
                foreach (var k in game.Files.Keys.Where(k => k.EndsWith(".uasset") && k.Contains("/Anims/") && !k.Contains("/3P/")
                    && !k.EndsWith("_Montage.uasset")).Select(k => "/Game" + k["ShooterGame/Content".Length..^7])
                    .Where(k => roots.Any(r => k.StartsWith(r, StringComparison.OrdinalIgnoreCase))))
                    if (!used.Any(x => x.A!.Name.Equals(Brief(k), StringComparison.OrdinalIgnoreCase)))
                        Console.WriteLine($"EXTRA\t{Brief(skin!)}\t{Brief(k)}");
                if (attachment != null && !layers)
                    Console.WriteLine($"OUTSIDE\t{Brief(skin!)}\t{Brief(attachment)}\t{Tri(Open(attachment))}\t{Tri(common)}");
                foreach (var o in skinPack.Select(x => x.Owner?.Name).Where(x => x != null && x.Contains("/Guns/")).Distinct())
                    foreach (var q in Uses(o!))
                        if (q.Contains("/FXC") && !effects.Values.Contains(q))
                            Console.WriteLine($"OUTROFX\t{Brief(skin!)}\t{Brief(o!)}\t{Brief(q)}");
                if (graph != null)
                    Console.WriteLine(
                        $"GRAPH\t{Brief(skin!)}\t{graph}\t{string.Join(' ', Uses(graph).Where(q => q.Contains("/Anims/")).Select(Brief))}");
                foreach (var g in spins) Console.WriteLine($"SPIN\t{Brief(skin!)}\t{g.Bone}\t{g.Still}");
                foreach (var (k, v) in effects) Console.WriteLine($"EFFECT\t{Brief(skin!)}\t{k}\t{Brief(v)}");
                return;
            }
        // Effects: the common weapon's stay in its file; the skin only brings those of the actions it replaces.
        foreach (var (name, fxc) in Actions())
            if (skin == null || effects.ContainsKey(Brief(fxc)))
                try {
                    var before = part.Places.Count;
                    var chosen = effects.GetValueOrDefault(Brief(fxc)) ?? fxc;
                    part.Read(name, chosen, name == Names.ShootAiming);
                    // The knife only stops an effect that is interrupted (bStopEffectOnStateInterrupt of Ability_Melee_Base); one
                    // left alone lives its own time.
                    if (primary == Knife)
                        lives.Add((name, Stats.Num(Stats.Inheritance(Stats.Standard(game, chosen)), "InitialLifeSpan", 0)));
                    // without bForceOneShotEffect the game stops it when the weapon leaves the state, not when the
                    // animation ends
                    else if ((name == Names.Equip || name.StartsWith(Names.Reload)) && Stats.Num(Stats.Inheritance(
                        Stats.Standard(game, chosen)), "bForceOneShotEffect", 0) == 0) part.EndWithState(before);
                } catch (Exception e) { Log.Step("Notice", $"effects of {name} not read: {e.Message}"); }
        foreach (var (k, v) in effects)
            if ((k.Contains("WhileEquipped", StringComparison.OrdinalIgnoreCase) && !k.Contains("3P")) || k == "FXC_GunSkin_Idle")
                part.Read(Names.Always, v);
        if (Stats.Package(Stats.Value(category, "EquippedEffect")) is {} fum)
            try { part.Smoke(effects.GetValueOrDefault(Brief(fum)) ?? fum); } catch (Exception e) {
                Log.Step("Notice", "barrel smoke not read: " + e.Message);
            }
        // Tracers: as the other effects, the skin only brings the ones it replaces.
        string? first = null;
        foreach (var (name, state) in new[] { (Names.Tracer, "FiringState"), (Names.TracerAlt, "FiringStateBurst"),
            (Names.TracerAlt, "FiringStateAirBurst"), (Names.TracerAlt, "SecondaryModeFiringState"), (Names.TracerAlt, "BurstFiringState") })
            try {
                if (Tracers.Of(game, Stats.Component(category, state)) is not {} usual || usual == first) continue;
                first ??= usual;
                if (skin != null && !effects.ContainsKey(Brief(usual))) continue;
                if (Tracers.Read(Stats.Inheritance(Stats.Standard(game, effects.GetValueOrDefault(Brief(usual)) ?? usual)))
                    is {} tracer) part.Trace(name, tracer);
                else Log.Step("Notice", "tracer without a beam: " + usual);
            } catch (Exception e) { Log.Step("Notice", "tracer not read: " + e.Message); }
        // Effects the logic spawns on the spot. The class that does it keeps the result in a variable with this name.
        var pscs = new List<string>();
        if (skin != null) {
            var perm = effects.Where(x => x.Key.Contains("WhileEquip", StringComparison.OrdinalIgnoreCase)
                && !x.Key.Contains("3P") || x.Key == "FXC_GunSkin_Idle").Select(x => x.Value).ToArray();
            bool Released1(string f) => Stats.Inheritance(Stats.Standard(game, f))
                .Any(o => o.Owner?.GetExports().OfType<CUE4Parse.UE4.Objects.UObject.UFunction>()
                .Any(x => x.ChildProperties?.Any(p => p.Name.Text.StartsWith("CallFunc_SpawnEmitterAttached_")
                || p.Name.Text.StartsWith("CallFunc_Map_Values_")) == true) == true);
            // the Champions 2024 knife spawns its laser from the skin's own class, not from the permanent effect
            var permLoose = perm.Any(Released1) || Released1(skin);
            sightScripts.RemoveAll(x => !Released1(x.Fxc));
            var ofActions = permLoose || Actions().Any(a => effects.GetValueOrDefault(Brief(a.Fxc)) is {} f && Released1(f));
            var perVariant = 1;
            for (var variant0 = 0; (ofActions || sightScripts.Count > 0) && variant0 < perVariant; variant0++)
                try {
                    var ro0 = new Script(game, skin, chroma, Extras(skinPack).Count, variant0) { Variant = variant, Systems = pscs,
                        HandPiece = itsAttached, NoEnd = part.NoEnd, Marks = e => {
                        if (marks.TryGetValue(e, out var already)) return already;
                        var m = marks[e] = (soundsMeter ??= new Sounds(game)).Marks(Brief(e));
                        Log.Step("Audio markers", $"{Brief(e)}: {string.Join(" ", m.Select(x => $"{x:0.00}"))}");
                        return m;
                    } };
                    Bind(ro0, owners);
                    ro0.Equip(perm);
                    var group = 1000;
                    // ORA: each variant spawns its own; the engine keeps those of the one on the weapon (group -1, -2...)
                    if (ro0.PerKill) perVariant = ro0.States;
                    void Per(string action, Script.Spawned x, int g, int zoom = -1) {
                        if (ro0.PerKill && g == 0) g = -1 - (action == Names.Inspect ? variant0 + 1 : variant0) % ro0.States;
                        part.Newer(action, x.FilePath, (x.Body ? Names.BodyPrefix : "") + x.Point, x.Pos, x.Spin, x.Scale, g, x.T,
                            zoom);
                        Log.Step("Effect spawned by script",
                            $"{action}{(g > 0 ? $" roll {x.Turn}" : "")} aos {x.T:0.00}s: {Brief(x.FilePath)} em {x.Point}");
                    }
                    foreach (var (name, fxc) in sightScripts)
                        // each with its own interpreter: what it leaves listening would answer to the actions below
                        foreach (var x in new Script(game, skin, chroma, Extras(skinPack).Count, variant0) { Variant = variant,
                            Systems = pscs, HandPiece = itsAttached, NoEnd = part.NoEnd }.Spawn(fxc, name, 1, true).L) Per(name, x with { Point = Names.SightPrefix + x.Point }, 0);
                    if (!ofActions) continue;
                    // The permanent effect can be another from some number of kills on: the Champions 2024 laser grows at 12 and 24.
                    List<Script.Spawned> After(int kills) {
                        if (kills == 0) return [.. ro0.Permanent().Where(x => part.NoEnd(x.FilePath))];
                        var ro = new Script(game, skin, chroma, Extras(skinPack).Count, variant0) { Variant = variant, Systems = pscs,
                            HandPiece = itsAttached, NoEnd = part.NoEnd, KillsSoFar = kills };
                        ro.Equip(perm);
                        return [.. ro.Permanent().Where(x => part.NoEnd(x.FilePath))];
                    }
                    static string Label(List<Script.Spawned> l) => string.Join("|", l.Select(x => x.FilePath + x.Point));
                    var stays = After(0);
                    var tiers = new List<(int From, List<Script.Spawned> L)> { (0, stays) };
                    const int Many = 30;
                    if (stays.Count > 0 && !ro0.PerKill && Label(After(Many)) is var full && full != Label(stays))
                        for (var n = 1; n <= Many && Label(tiers[^1].L) != full; n++)
                            if (After(n) is var l && Label(l) != Label(tiers[^1].L)) tiers.Add((n, l));
                    for (var i = 0; i < tiers.Count; i++)
                        foreach (var x in tiers[i].L) {
                            Per(Names.Always, x with { T = 0 }, 0);
                            if (tiers.Count > 1) part.OnlyWithKills(tiers[i].From, i + 1 < tiers.Count ? tiers[i + 1].From : 1000);
                        }
                    foreach (var (name, fxc) in Actions())
                        if (effects.GetValueOrDefault(Brief(fxc)) is {} f && (permLoose || Released1(f))) {
                            var (l, times) = ro0.Spawn(f, name, name == Names.Inspect ? 15 : 7);
                            var bit = name == Names.Equip ? 4 : name == Names.Reload ? 8 : name == Names.Inspect ? 16 : 0;
                            if (bit != 0)
                                foreach (var a in ro0.TurnedOff) {
                                    part.Hide(a, bit | 8192);
                                    Log.Step("Effect turned off during the action", $"{name}: {Brief(a)}");
                                }
                            if (ro0.PerKill) {
                                l = [.. l.Where(x => x.Turn == 0)];
                                times = 1;
                            }
                            if (times == 1)
                                foreach (var x in l) Per(name, x, 0);
                            else
                                for (var i = 0; i < l.Max(x => l.Count(y => y.Turn == x.Turn)); i++) {
                                    group++;
                                    for (var v = 0; v < times; v++)
                                        if (l.Where(x => x.Turn == v).ElementAtOrDefault(i) is {} x)
                                            Per(name, x, group);
                                }
                        }
                    foreach (var a in ro0.VanishWhenAiming()) {
                        part.Hide(a, 32);
                        Log.Step("Effect hidden while aiming", Brief(a));
                    }
                    var ks = ro0.SpawnOnKill(6);
                    if (ks.Any(k => k.Count > 0)) {
                        var only = ro0.SpawnOnKill(1, true).All(k => k.Count == 0);
                        var equal = ks.All(k => k.Select(x => x.FilePath).SequenceEqual(ks[0].Select(x => x.FilePath)));
                        for (var n = 0; n < (equal ? 1 : ks.Count); n++)
                            foreach (var x in ks[n])
                                Per(equal ? Names.Kill : n == ks.Count - 1 ? $"{Names.Kill}{n + 1}+" : $"{Names.Kill}{n + 1}", x,
                                    0, only ? 0 : -1);
                        // The kill that ends the round, when it spawns something else (Champions 2023 Long Ace). One place per
                        // number; the engine uses these instead of the common ones.
                        var fs = ro0.SpawnOnKill(6, false, true);
                        for (var n = 0; n < fs.Count; n++)
                            if (!fs[n].Select(x => (x.FilePath, x.Point, x.T))
                                .SequenceEqual(ks[n].Select(x => (x.FilePath, x.Point, x.T))))
                                foreach (var x in fs[n])
                                    Per($"{Names.Close}{n + 1}{(n == fs.Count - 1 ? "+" : "")}", x, 0, only ? 0 : -1);
                    }
                } catch (Exception e) {
                    Log.Step("Notice", $"effects spawned by the logic not read: {e.Message}");
                }
        }
        if (skin != null)
            try {
                var rn = new Script(game, skin, chroma, Extras(skinPack).Count) { Variant = variant, HandPiece = itsAttached };
                Bind(rn, owners);
                rn.Equip(effects.Where(x => x.Key.Contains("WhileEquip", StringComparison.OrdinalIgnoreCase)
                    && !x.Key.Contains("3P") || x.Key == "FXC_GunSkin_Idle").Select(x => x.Value).ToArray());
                part.Driven = rn.Numbers(Actions().Where(a => a.Name is Names.Equip or Names.Reload or Names.Inspect)
                    .OrderBy(a => a.Name == Names.Equip ? 0 : 1).DistinctBy(a => a.Name)
                    .Select(a => (a.Name, effects.GetValueOrDefault(Brief(a.Fxc)))));
                foreach (var (f, ns) in part.Driven)
                    Log.Step("Number of the effect", $"{Brief(f)}: " + string.Join(", ", ns.Select(n => n.Key + " "
                        + string.Join(" ", n.Value.Select(s => $"{s.Key} {s.Value[0]:0.##}..{s.Value[^1]:0.##} {s.Value.Length * Script.Step:0.0}s")))));
            } catch (Exception e) { Log.Step("Notice", $"numbers of the effects not read: {e.Message}"); }
        WritePoints(w, [("", weapon), ("", standardOpen), .. crosshairs.Select(m => (Names.SightPrefix, m)),
            .. skin == null ? new[] { (Names.BodyPrefix, arms) } : []]);
        part.Write(w, Text, OfParticle, WriteMesh);
        w.Write(effects.Count);
        foreach (var k in effects.Keys)
            Text(w, Actions().FirstOrDefault(x => Brief(x.Fxc).Equals(k, StringComparison.OrdinalIgnoreCase)).Name ?? "");
        using var msExtras = new MemoryStream();
        using var we = new BinaryWriter(msExtras);
        using var msOthers = new MemoryStream();
        using var wo = new BinaryWriter(msOthers);
        if (skin == null) w.Write(0);
        else {
            var extras = Extras(skinPack);
            var its = extras.Count;
            extras.AddRange(ofPieces);
            extraNames = [.. extras.Select(x => Brief(x.Mesh))];
            foreach (var (file, at, mt) in part.Materials) {
                var i = pscs.IndexOf(file);
                if (i < 0) {
                    i = pscs.Count;
                    pscs.Add(file);
                }
                if (!owners.Contains((200 + i, at, mt))) owners.Add((200 + i, at, mt));
            }
            var attachedOnes = ofPieces.Select((x, i) => (x.Point.StartsWith(Names.Piece0Prefix) ? 3 : 4, 10 + its + i)).ToList();
            var ro = new Script(game, skin, chroma, its) { Variant = variant, Systems = pscs, AttachedOnes = attachedOnes,
                HandPiece = itsAttached };
            Bind(ro, owners);
            var always = effects.Where(x => x.Key.Contains("WhileEquip", StringComparison.OrdinalIgnoreCase)
                && !x.Key.Contains("3P") || x.Key == "FXC_GunSkin_Idle").Select(x => x.Value).ToArray();
            ro.Equip(always);
            var good = extras.Select((x, i) => (x, i)).Where(x => x.x.Mesh != "" && game.TryLoadPackage(x.x.Mesh, out _))
                .ToArray();
            // First pass, with another interpreter, only to learn which layers the actions create.
            var looks = new Script(game, skin, chroma, its) { Variant = variant, Systems = pscs, AttachedOnes = attachedOnes,
                HandPiece = itsAttached };
            Bind(looks, owners);
            looks.Equip(always);
            foreach (var (name, fxc) in Actions().OrderBy(a => a.Name == Names.Equip ? 0 : 1))
                if (effects.GetValueOrDefault(Brief(fxc)) is {} tr)
                    try {
                        looks.Play(tr, name == Names.Inspect ? 15 : 7, false, name, notifiesOf.GetValueOrDefault(name));
                    } catch {}
            ro.Layers.AddRange(looks.Layers);
            var fxLayers = looks.Layers.Select((c, i) => (c, i)).Where(x => good.Any(b => b.i == x.c.Who - 10)).ToArray();
            var people = Characters(effects);
            var living = LiveSights(effects);
            we.Write(good.Length + fxLayers.Length + people.Count + living.Count);
            foreach (var v in living) {
                Text(we, Names.SightPrefix + v.Action);
                Write(we, new Pose(Quaternion.Identity, Vector3.Zero, Vector3.One));
                we.Write(0);
                we.Write(v.Dur);
                we.Write(v.Q.Length);
                we.Write(crosshairs[0].Bones.Length);
                foreach (var f in v.Q)
                    foreach (var o in f) Write(we, o);
            }
            foreach (var g in people) WriteCharacter(we, g);
            foreach (var (x, i) in good) {
                Log.Step("Extra part attached to", $"{x.Point} {x.P}");
                Text(we, x.Point);
                Write(we, x.P);
                WriteMagazine(we, x.Mesh, [.. Enumerable.Range(0, 16).Select(k => ro.Swaps.GetValueOrDefault((10 + i, k))
                    ?? (k == 0 ? x.Tint : ""))], 10 + i);
            }
            foreach (var (c, i) in fxLayers) {
                var x = extras[c.Who - 10];
                Log.Step("Action layer", $"{x.Mesh} place {c.Place}: {c.FilePath}");
                Text(we, x.Point);
                Write(we, x.P);
                WriteMagazine(we, x.Mesh, [.. Enumerable.Range(0, 16).Select(k => k == c.Place ? c.FilePath : "")], 100 + i,
                    only: c.Place);
            }
            // Materials an action puts for a while on the weapon itself, on the magazine, the sight, the silencer or the bullet
            // (Evori transformation, Phaseguard camouflage).
            foreach (var (c, i) in looks.Layers.Select((c, i) => (c, i)))
                if (c.Who < 10 && owners.Any(d => d.Who == c.Who && d.Place == c.Place)) {
                    owners.Add((100 + i, c.Place, allReady.Count));
                    Material(c.FilePath);
                    Log.Step("Action material", $"mesh {c.Who} place {c.Place}: {Brief(c.FilePath)}");
                }
            var ns = Math.Max(ro.PerKill ? ro.States : 1, roll.Length);
            // the skin's logic starts with the standard color's creatures
            if (premio)
                for (var k = 0; k < roll[0].Length; k++)
                    if (roll[0][k] != "") ro.Dress(k, roll[0][k]);
            var dressed = new List<(Script Ro, List<(int Who, int Place, int Mat)> D)> {
                (ro, Dressed(ro, Math.Max(ns, ro.States) > 1 ? 0 : -1, false)) };
            for (var s = 1; s < ns; s++) {
                var r2 = new Script(game, skin, chroma, extras.Count, s) { Variant = variant, Systems = pscs,
                    AttachedOnes = attachedOnes, HandPiece = itsAttached };
                r2.Layers.AddRange(looks.Layers);
                Bind(r2, owners);
                r2.Equip(always);
                if (roll.Length > 0)
                    for (var k = 0; k < roll[s].Length; k++)
                        if (roll[s][k] != "") r2.Dress(k, roll[s][k]);
                dressed.Add((r2, Dressed(r2, s, true)));
            }
            if (roll.Length == 0)
                try {
                    var fr = ro.Phrases();
                    var copies = new Dictionary<string, int>();
                    var which = 0;
                    foreach (var f in fr.Where(f => f.Values.All(x => x != ""))) {
                        foreach (var ((q, l), file) in f) {
                            if (!copies.TryGetValue(file, out var c)) {
                                c = copies[file] = allReady.Count;
                                Material(file);
                            }
                            foreach (var m in dressed.SelectMany(v => v.D).Where(d => d.Place == l && (d.Who == q
                                || d.Who is >= 100 and < 200 && looks.Layers[d.Who - 100].Who == q)).Select(d => d.Mat).Distinct())
                                remap.Add((Names.Phrase, which, 0, 0, m, c));
                        }
                        which++;
                    }
                    if (which > 0)
                        Log.Step("Random material on equip and kill", $"{which}: {string.Join(" ", copies.Keys.Select(Brief))}");
                } catch (Exception e) { Log.Step("Notice", $"equip roll not read: {e.Message}"); }
            MoveByCurves(list.Where(x => x.Model == 1 && x.Montage != null).Select(x => (x.Name, x.Montage!)),
                [.. dressed.SelectMany(x => x.D)]);
            // Before the glows are read: a second weapon with its own material also follows the colors every material of the skin
            // shares (the crystal of Dolmir).
            if (primary == Knife) WriteOthers(wo);
            for (var s = 0; s < ns; s++) ReadGlows(dressed[s].Ro, effects, [], dressed[s].D, s > 0, s);
            // Actions that look at the kills of the round (Divergence): the same recordings again for each number that changes them.
            if (ns == 1 && ro.ByKills.Count > 0)
                try {
                    for (var n = 1; n <= 5; n++) {
                        var rk = new Script(game, skin, chroma, its) { Variant = variant, Systems = pscs, AttachedOnes = attachedOnes,
                            HandPiece = itsAttached, Kills = n };
                        rk.Layers.AddRange(looks.Layers);
                        Bind(rk, owners);
                        rk.Equip(always);
                        ReadGlowsWithKills(rk, effects, dressed[0].D, ro.ByKills, n);
                    }
                } catch (Exception e) { Log.Step("Notice", $"actions with kills not read: {e.Message}"); }
            ReadFaces(ro);
            if (ns > 1)
                Log.Step("Skin states", premio ? $"{ns}, another on each inspection" : roll.Length > 0
                    ? $"{ns}, one rolled for each new weapon" : $"{ns}, swapped by the kill that ends the round");
            WriteGlows(w);
            w.Write(ns);
            w.Write(premio ? 2 : roll.Length > 0 ? 1 : 0);
            w.Write(remap.Count);
            foreach (var t in remap) {
                Text(w, t.Action);
                w.Write(t.State);
                w.Write(t.From);
                w.Write(t.Until);
                w.Write(t.Mat);
                w.Write(t.Per);
            }
        }
        var step = primary == Knife ? GraphStep(graph) : Vector3.Zero;
        w.Write(list.Count);
        foreach (var (name, mod, a, mo) in list) {
            var m = mod == 0 ? arms : mod == 1 ? common : weapon;
            var follow = name.StartsWith(Names.Inspect);
            var (q, ad, dur, recovery) = a == null ? ([m.Base], false, 1f, -1f) : mo != null ? Assemble(mo, m, follow)
                : (Animate(a, m) is var s0 ? (s0.Frames, s0.Additive, s0.Dur, -1f) : default);
            if (primary == Knife && mod == 1 && a != null) q = Masked(q, ad, m, graph);
            if (mod == 1 && !ad && step != Vector3.Zero)
                q = [.. q.Select(f => f.Select((o, i) => m.Parents[i] < 0 ? o with { T = o.T + step } : o).ToArray())];
            // Animations made for the common weapon keep its root a couple of millimeters off this model's. The lights that cover the
            // Singularity's cylinder sank into the metal and came back in one frame when the action ended.
            var root = mod == 1 && !ad && primary != Knife && skin != null ? Array.IndexOf(m.Bones, "Root") : -1;
            if (root >= 0 && Vector3.Distance(q[0][root].T, m.Base[root].T) is > .001f and < .5f and var off
                && q.All(f => Vector3.Distance(f[root].T, q[0][root].T) < .001f)) {
                q = [.. q.Select(f => f.Select((o, i) => i == root ? o with { T = m.Base[root].T } : o).ToArray())];
                Log.Step("Root put back at the model's rest", $"{name}: {off:0.00}");
            }
            Text(w, name);
            w.Write(mod);
            var pace = mo == null ? 1 : paces.GetValueOrDefault((name, mod), 1);
            Notices(w, mo, sounds, follow, pace);
            w.Write(recovery < 0 ? recovery : recovery / pace);
            w.Write(!ad ? 0 : a!.AdditiveAnimType == EAdditiveAnimationType.AAT_LocalSpaceBase ? 2 : 1);
            w.Write(dur / pace);
            w.Write(q.Length);
            foreach (var f in q)
                foreach (var o in f) Write(w, o);
            Log.Step("Animation read",
                $"{name} {(mod == 0 ? "arms" : mod == 1 ? "weapon" : "attachments")}: {a?.Name ?? "pose of model"}: {q.Length} frames, {dur:0.000} s{(ad ? ", added to pose current" : "")}{(recovery >= 0 ? $", repeats to split of {recovery:0.00} s" : "")}");
        }
        // Kill banner: one sound per consecutive kill. The skin can bring its own; without any, the game's standard stays.
        int Sound(string n) {
            if (!sounds.Contains(n)) sounds.Add(n);
            return sounds.IndexOf(n);
        }
        List<int> Kills(string? banner) {
            var l = new List<int>();
            if (banner == null || !game.TryLoadPackage(banner, out _)) return l;
            var ca = Stats.Inheritance(Stats.Standard(game, banner));
            foreach (var n in new[] { "Kill", "DoubleKill", "TripleKill", "QuadraKill", "PentaKill", "OverKill" })
                if (Stats.Package(Stats.Begins(ca, "KillBannerData", $"Sound_{n}_")) is {} ev) l.Add(Sound(Brief(ev)));
            Log.Step("Kill sound", $"{Brief(banner)}: {string.Join(' ', l.Select(i => sounds[i]))}");
            return l;
        }
        // Popmonz: a list of banners (the drawing changes, the sound does not)
        var banner = skin == null ? "/Game/UI/InGame/KillBanner/Base/KillBannerData_Base"
            : (chroma == null ? null : Stats.Package(Stats.Value(Stats.Inheritance(Stats.Standard(game, chroma)),
            "KillBannerData"))) ?? Stats.Package(Stats.Value(skinPack, "KillBannerData"))
            ?? (options.Length > 0 ? Stats.Package(Stats.Part(options[0], "KillBannerData")) : null)
            ?? ((Stats.Value(skinPack, "Skin Kill Banner Data") as UScriptArray)?.Properties.Select(p =>
            Stats.Package(p.GenericValue)) ?? []).FirstOrDefault(x => x != null);
        var kills = Kills(banner);
        // Sounds of each state (ORA): own shot, reload, equip and inspection, and the kill banner. Several sounds in the same
        // action: the game rolls one.
        var voiceLines = new List<(int Shot, List<(string Action, int Sound)> Actions, List<int> Kills)>();
        if (options.Length > 1 && options.All(o => Stats.Part(o, "ActionAudioSet") != null))
            foreach (var o in options) {
                var shot = -1;
                var l = new List<(string, int)>();
                foreach (var g in Stats.Groups(Stats.Part(o, "ActionAudioSet"))) {
                    var which = Stats.Part(g, "Action")?.ToString() ?? "";
                    var ac = which.EndsWith("Reloading") ? Names.Reload : which.EndsWith("Equipping") ? Names.Equip
                        : which.EndsWith("Inspecting") ? Names.Inspect : which.EndsWith("Firing") ? "" : null;
                    if (ac == null) continue;
                    foreach (var a in Stats.Groups(Stats.Part(g, "Audio")))
                        if (Stats.Package(Stats.Part(a, "SoundEvent")) is {} ev)
                            if (ac == "") shot = Sound(Brief(ev));
                            else l.Add((ac, Sound(Brief(ev))));
                }
                voiceLines.Add((shot, l, Kills(Stats.Package(Stats.Part(o, "KillBannerData")))));
                Log.Step("State sounds", $"{voiceLines.Count - 1}: shot {(shot < 0 ? "-" : sounds[shot])}, {l.Count} of actions");
            }
        // Skin voice (Protocol): the voice component of the level or the color brings one line per situation. The end of the
        // event name says which.
        var voice = new List<(string When, int Sound)>();
        if (Stats.Package((chroma == null ? null : Stats.Value(Stats.Inheritance(Stats.Standard(game, chroma)), "VO Component"))
            ?? Stats.Value(skinPack, "VO Component")) is {} vo && game.TryLoadPackage(vo, out _)) {
            var cv = Stats.Inheritance(Stats.Standard(game, vo));
            var ev = new List<string>();
            if (Stats.Package(Stats.Value(cv, "WeaponInspectVO")) is {} insp)
                voice.Add((Names.Inspect, Sound(Brief(insp))));
            if (Stats.Value(cv, "Kills") is UScriptMap voLines)
                foreach (var kv in voLines.Properties)
                    if (Stats.Package(kv.Value?.GenericValue) is {} e) ev.Add(Brief(e));
            foreach (var (end, q) in new[] { ("_Kill", Names.Kill), ("_HeadshotKill", Names.Head), ("_TripleKill", "3"),
                ("_QuadraKill", "4"), ("_Pentakill", "5") })
                if (ev.Find(e => e.EndsWith(end, StringComparison.OrdinalIgnoreCase)) is {} found)
                    voice.Add((q, Sound(found)));
            Log.Step("Skin voice", $"{Brief(vo)}: {string.Join(' ', voice.Select(v => v.When + "=" + sounds[v.Sound]))}");
        }
        foreach (var x in shots) w.Write(x);
        w.Write(kills.Count);
        foreach (var x in kills) w.Write(x);
        w.Write(ofEffect.Count);
        foreach (var (ac, s, at, tail) in ofEffect) {
            Text(w, ac);
            w.Write(s);
            w.Write(at);
            if (skin != null) w.Write(tail ? 1 : 0);
        }
        w.Write(voiceLines.Count);
        foreach (var (t, l, ab) in voiceLines) {
            w.Write(t);
            w.Write(l.Count);
            foreach (var (ac, s) in l) {
                Text(w, ac);
                w.Write(s);
            }
            w.Write(ab.Count);
            foreach (var x in ab) w.Write(x);
        }
        w.Write(voice.Count);
        foreach (var (q, s) in voice) {
            Text(w, q);
            w.Write(s);
        }
        WriteSounds(w, sounds);
        if (skin == null) {
            if (primary == Knife) stats.ReadKnife();
            else stats.Read(null);
            // both quick draws are the same animation, which is kept at the pace of the instant one
            if (primary != Knife && From("ReadyingEffects[1]") is {} quick && From("ReadyingEffects[2]") is {} instant)
                stats.Everything[Names.StatQuickEquip][1] = Pace(quick, true) / Pace(instant, true);
            string? From(string effect) => Stats.Effect(Stats.Component(category, "ReadyingState"), effect);
            w.Write(stats.Everything.Count);
            foreach (var (k, v) in stats.Everything) {
                Text(w, k);
                w.Write(v.Length);
                foreach (var x in v) w.Write(x);
            }
            Log.Step("Weapon numbers read", $"{stats.Everything.Count} fields: recoil, spread, damage, fire rate and reload");
        }
        if (skin != null)
            // attachment that appears next to the common weapon (the screens of the Alien skin) and pieces that spin by
            // themselves
            {
                var joined = attachment != null && !layers && Tri(Open(attachment)) > 50 ? Open(attachment) : null;
                w.Write(joined != null ? 1 : 0);
                if (joined != null) {
                    Write(w, joined, null);
                    Log.Step("Weapon attachment", joined.Name);
                }
                w.Write(spins.Count);
                foreach (var g in spins) {
                    Text(w, g.Bone);
                    foreach (var x in new[] { g.Still, g.Start, g.Shooting, g.Rises, g.Loose, g.Descends, g.Recovery })
                        w.Write(x);
                    Log.Step("Spinning part", $"{g.Bone}: {g.Still} degrees per second");
                }
                w.Write(looseParts.Count);
                foreach (var s in looseParts) {
                    Text(w, s.Bone);
                    foreach (var x in new[] { s.Loses, s.Recovery, s.WorldPos, s.WorldSpin, s.Limit, s.Weight })
                        w.Write(x);
                    Log.Step("Loose part", $"{s}");
                }
                we.Flush();
                w.Write(msExtras.ToArray());
                if (primary == Knife) {
                    w.Write(combo);
                    w.Write(msOthers.ToArray());
                    if (primary == Knife) WriteForm(w);
                }
            }
        if (Check) {
            foreach (var (k, n) in mats.Notices.Concat(original.Notices)) Log.Step("Notice", $"{k}: {n}");
            return;
        }
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        var tmp = output + ".parcial";
        using (var f = new BinaryWriter(File.Create(tmp))) {
            f.Write(skin == null ? "TRAm"u8 : "TRAt"u8);
            Map.WriteMaterials(f, mats.Textures, allReady);
            Paints.Write(f, paints);
            // The screen of the Phaseguard weapons shows the agent of who died; the material brings one of them to begin with.
            if (skin != null) f.Write(mats.Find("/Icons/Character/Thumbnails/"));
            if (skin == null) {
                var r = Reflection.IsReady(game, "/Game/Maps/Ascent/Ascent_BuiltData",
                    new(0xAC0AE733, 0x4E00461A, 0xA46D84A4, 0x0C651FAC))
                    ?? (game.TryLoadPackageObject<CUE4Parse.UE4.Assets.Exports.Texture.UTextureCube>(HandReflection, out var cube)
                    ? Reflection.Filter(cube, 180) : null);
                f.Write(r?.Length ?? 0);
                foreach (var q in r ?? []) {
                    f.Write(q.Length);
                    foreach (var z in q) f.Write((Half)z);
                }
            }
            f.Write(body.ToArray());
        }
        File.Move(tmp, output, true);
        foreach (var (k, n) in mats.Notices.Concat(original.Notices)) Log.Step("Notice", $"{k}: {n}");
        Log.Step("Weapon ready", $"{new FileInfo(output).Length / 1048576.0:0.0} MB in {output}");
    }
}
