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

// Extra pieces of the skins and sights.
sealed partial class Weapon {
    // the same extra pieces, but of the sight and the silencer: attached to a bone of theirs
    readonly List<(string Mesh, string Point, Pose P, string[] Tint)> ofPieces = [];

    // Tint: the materials that replace the ones of the piece, slot by slot; empty keeps the piece's own.
    List<(string Mesh, string Point, Pose P, string[] Tint)> Extras(List<UObject> skinPack) {
        var r = new List<(string, string, Pose, string[])>();
        void Hand() {
            if (Grips(skinPack) is { Length: > 0 } hand && hand[Holds % hand.Length] is var thisOne) {
                itsAttached = r.Count;
                Put(Stats.Package(OfOption(thisOne, "Mesh")), (OfOption(thisOne, "Socket") as FName?)?.Text ?? Socket("Bottom Socket"),
                    Painted(Grips(pieceColors), Holds % hand.Length));
            }
            // every side piece goes in the file, and the game picks one
            var side = Sides(skinPack);
            for (var i = 0; i < side.Length; i++)
                Put(Stats.Package(OfOption(side[i], "Mesh")), $"{Names.OptionPrefix}{i}/{side.Length}>{Socket("SideSocket")}",
                    // the first option is the laser, and its beam has a color of its own
                    [.. Painted(Sides(pieceColors), i), "", i == 0 ? OfColor("Laser Color") : ""]);
            Put(Stats.Package(Stats.Value(skinPack, "Rear Sight")), Socket("RearSightSocket"), ["", OfColor("Tritium Override")]);
            Put(Stats.Package(Stats.Value(skinPack, "Front Sight")), Socket("FrontSightSocket"), ["", OfColor("Tritium Override")]);
        }
        string Socket(string field) => (Stats.Value(skinPack, field) as FName?)?.Text ?? "None";
        string OfColor(string field) => (Stats.Value(pieceColors, field) as FPackageIndex)?.ResolvedObject?.GetPathName() ?? "";
        // The color repeats the list of options of the skin, in the same order, with the material of each piece (Recon). Others have
        // a single material for every option (Phaseguard).
        string[] Painted(FStructFallback[] options, int chosen) => [options.Length == 0 ? OfColor("Attachment Material Override")
            : (OfOption(options.ElementAtOrDefault(chosen) ?? new(), "MaterialOverride") as FPackageIndex)?.ResolvedObject?.GetPathName()
            ?? ""];
        void Put(string? mesh, string socket, string[] tint) {
            if (mesh != null) r.Add((mesh, socket, new(Quaternion.Identity, Vector3.Zero, Vector3.One), tint));
        }
        if (Stats.Value(skinPack, "VFX Meshes") is not UScriptArray l) {
            Hand();
            return r;
        }
        foreach (var f in l.Properties.Select(p => (p.GenericValue as FScriptStruct)?.StructType).OfType<FStructFallback>()) {
            object? V(string n) => f.Properties.FirstOrDefault(p => p.Name.Text.StartsWith(n + "_"))?.Tag?.GenericValue is {} v
                ? v is FScriptStruct s ? s.StructType : v : null;
            var o = V("Offset") as FVector? ?? default;
            var g = (V("Rotation") as FRotator? ?? default).Quaternion();
            var e = V("Scale") as FVector? ?? FVector.OneVector;
            r.Add((Stats.Package(V("Mesh")) ?? "", (V("AttachSocket") as FName?)?.Text ?? "None",
                new(new((float)g.X, (float)g.Y, (float)g.Z, (float)g.W), new((float)o.X, (float)o.Y, (float)o.Z),
                new((float)e.X, (float)e.Y, (float)e.Z)), [(V("Material") as FPackageIndex)?.ResolvedObject?.GetPathName() ?? ""]));
        }
        Hand();
        return r;
    }

    // Character that only appears during an action, with its own bones and montage (the Evori creature on inspect and reload).
    List<(string Action, Model M, Pose P, string[] Tint, string Montage)> Characters(Dictionary<string, string> effects) {
        var r = new List<(string, Model, Pose, string[], string)>();
        foreach (var (name, fxc) in Actions())
            if (effects.GetValueOrDefault(Brief(fxc)) is {} mine) {
                var owner = Stats.Inheritance(Stats.Standard(game, mine));
                var solo = owner.SelectMany(o => o.Owner?.GetExports() ?? [])
                    .FirstOrDefault(e => e.ExportType == "Comp_FXC_PlayAnimation_Self_C" && e.Name.EndsWith("_GEN_VARIABLE"));
                if ((Stats.Package(Stats.Value(owner, "Montage to Play"))
                    ?? (solo == null ? null : Stats.Package(Stats.Value(Stats.Inheritance(solo), "Montage")))) is not {} mo)
                    continue;
                var seen = new HashSet<string>();
                foreach (var e in owner.SelectMany(o => o.Owner?.GetExports() ?? []))
                    if (e.ExportType == "SkeletalMeshComponent" && e.Name.EndsWith("_GEN_VARIABLE") && seen.Add(e.Name)) {
                        var c = Stats.Inheritance(e);
                        if (Stats.Package(Stats.Value(c, "SkeletalMesh") ?? Stats.Value(c, "SkinnedAsset")) is not {} mesh)
                            continue;
                        // comes wrapped: read directly, the rotation is lost and the Evori creature appears upside down and
                        // away from the weapon
                        object? Datum(string n) => (Stats.Value(c, n) as FScriptStruct)?.StructType;
                        var g = (Datum("RelativeRotation") as FRotator? ?? default).Quaternion();
                        var s = Datum("RelativeScale3D") as FVector? ?? FVector.OneVector;
                        var tint = Stats.Value(c, "OverrideMaterials") is UScriptArray a
                            ? a.Properties.Select(p => p.GenericValue is FPackageIndex { IsNull: false } i
                            ? i.ResolvedObject?.GetPathName() ?? "" : "").ToArray() : [];
                        r.Add((name, Open(mesh), new(new((float)g.X, (float)g.Y, (float)g.Z, (float)g.W), Vector3.Zero,
                            new((float)s.X, (float)s.Y, (float)s.Z)), tint, mo));
                    }
            }
        return r;
    }

    // Pieces fitted to the weapon: sight or scope (0) and silencer (1). The skin can replace the model or only the paint.
    readonly List<Model> crosshairs = [];
    readonly List<(string Action, string Fxc)> sightScripts = [];  // sight effects without a list: maybe the logic spawns them

    void WritePieces(BinaryWriter w, string? skin, string? chroma, Effects part) {
        // The skin, the level and the color declare swaps, in that order. The color can replace the original piece or the one the
        // skin had already replaced.
        var swaps = new List<Dictionary<string, string>>();
        string Folder(string c) => c[..(c.LastIndexOf('/') + 1)];
        if (skin != null) {
            var p = skin.IndexOf("/Guns/" + folder, StringComparison.OrdinalIgnoreCase) + 6 + folder.Length;
            var root = skin[..(skin.IndexOf('/', p) + 1)];
            foreach (var (where, name) in new[] { (root, ""), (Folder(skin), Brief(skin).Replace("_Skin", "")),
                (chroma == null ? "" : Folder(chroma), "") }) {
                if (where == "") continue;
                var dir = "ShooterGame/Content" + where["/Game".Length..];
                foreach (var k in game.Files.Keys.Where(k => k.StartsWith(dir, StringComparison.OrdinalIgnoreCase)
                    && k.EndsWith("_PrimaryAsset.uasset", StringComparison.OrdinalIgnoreCase) && k.IndexOf('/', dir.Length) < 0
                    && (name == "" || Path.GetFileName(k).StartsWith(name + "_", StringComparison.OrdinalIgnoreCase))).Order())
                    if (Stats.Value([Stats.Standard(game, "/Game" + k["ShooterGame/Content".Length..^".uasset".Length])],
                        "AttachmentOverrides") is UScriptMap map) {
                        var t = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                        foreach (var (a, b) in map.Properties)
                            if (Stats.Package(a.GenericValue) is {} x && Stats.Package(b?.GenericValue) is {} y)
                                t.TryAdd(x, y);
                        swaps.Add(t);
                    }
            }
        }
        var skins = skin == null ? [] : Stats.Inheritance(Stats.Standard(game, skin)).Select(o => o.Owner?.Name ?? "").ToHashSet();
        var l = new List<(int Type, string Socket, float Scale, string Mesh, string[] Mats, List<UObject> Holder)>();
        foreach (var piece in Stats.Packages(Stats.Value([Stats.Standard(game, list)], "ForcedAttachments"))) {
            if (piece == "") continue;
            if (Stats.Package(Stats.Value(Stats.Inheritance(Stats.Standard(game, piece)), "Attachment")) is not {} holder)
                continue;
            var original = holder;
            foreach (var t in swaps)
                holder = t.TryGetValue(original, out var o1) ? o1 : t.TryGetValue(holder, out var o2) ? o2 : holder;
            // The silencer uses different field names from the sight's. The "Lv3" fields apply to the skin at its highest level,
            // which is the one we show.
            var c = Stats.Inheritance(Stats.Standard(game, holder));
            var sight = Stats.Package(First(c, "1p Reflex Mesh LV3", "Lv3 1p Reflex Mesh", "1p Reflex Mesh_Override",
                "1p Scope Mesh", "1pReflexMesh"));
            var mesh = sight ?? Script.ForSkin(game, holder, skins).GetValueOrDefault("1p Mesh")
                ?? Stats.Package(First(c, "Lv3 1p Mesh", "1p Mesh"))
                ?? c.Select(o => o.Owner?.Name).Where(n => n != null).SelectMany(n => Uses(n!))
                .FirstOrDefault(x => x.Contains("/1P/") && x.EndsWith("_Skelmesh", StringComparison.OrdinalIgnoreCase));
            if (mesh == null) {
                Log.Step("Notice", $"piece without model: {holder}");
                continue;
            }
            string[] tint = sight != null ? [.. Stats.Packages(First(c, "1p Material Overrides LV3", "Lv3 Material Overrides",
                "MaterialOverrides"))] : folder.Contains("Luger")
                && Stats.Package(Stats.Value(c, "Luger 1p Material")) is {} onlyLuger ? [onlyLuger]
                : [.. Stats.Packages(First(c, "1p MaterialOverrides", "Base Mat Attachment", "MaterialOverrides"))];
            foreach (var (slot, field, file) in Script.MaterialsForSkin(game, holder, skins)) {
                if ((file != "" ? file : (Stats.Value(c, field) as FPackageIndex)?.ResolvedObject?.GetPathName()) is not {} mt)
                    continue;
                if (tint.Length <= slot) tint = [.. tint, .. Enumerable.Repeat("", slot + 1 - tint.Length)];
                tint[slot] = mt;
                Log.Step("Part material for this skin", $"{Brief(holder)}: slot {slot}: {mt.Split('.')[^1]}");
            }
            // The game scales the silencer according to the weapon (1.25 on the Phantom, 1.1 on the Spectre): the blueprint
            // replaces Scale with one of these fields.
            float Times(string field, float lacking) => (Stats.Value(c, field) as FScriptStruct)?.StructType is FVector v
                ? (float)v.X : lacking;
            var scale = Times(folder.Contains("MP5") ? "MP5 Scale" : folder.Contains("Carbine") ? "Carbine Scale" : "Scale",
                Times("Scale", 1));
            ofPieces.AddRange(Extras(c).Select(e => e with { Point = (sight != null ? Names.Piece0Prefix : Names.Piece1Prefix)
                + e.Point, Tint = Stats.Value(c, "VFX Material Override") is FPackageIndex { IsNull: false } vm
                && vm.ResolvedObject?.GetPathName() is {} all ? [all] : e.Tint }));
            l.Add((sight != null ? 0 : 1, (Stats.Value(c, "SocketName") as FName?)?.Text ?? (sight != null ? "Reflex" : "Barrel"),
                sight != null ? 1 : scale, mesh, tint, c));
        }
        w.Write(l.Count);
        foreach (var x in l) {
            var m = Open(x.Mesh);
            if (x.Type == 0) crosshairs.Add(m);
            w.Write(x.Type);
            Text(w, x.Socket);
            w.Write(x.Scale);
            who = x.Type == 0 ? 3 : 4;
            Write(w, m, x.Mats);
            who = 0;
            // Animations of the sight itself: the one played when opening, when closing and the one that loops while open.
            var movements = new UAnimSequence?[3];
            string? Da(string field) => x.Type != 0 ? null : Stats.Package(First(x.Holder,
                field switch { "Red Dot VFX" => ["Lv3_Red_Dot_VFX", "Red Dot VFX_Override", field],
                "Red Dot Idle VFX" => ["Lv3_Red_Dot_Idle_VFX", field],
                "Red Dot Open" => ["Lv3_Red_Dot_Open", "Red Dot Open_Override", field],
                "Red Dot Close" => ["LV3_Red_Dot_Close", "Red Dot Close_Override", field],
                "Idle Sequence" => ["Idle Sequence_0", field], "AnimBlueprint" => ["Lv3_AnimBlueprint", "Anim Blueprint_Override",
                field], "OverlayMesh" => ["Lv3 Overlay Mesh", field], _ => [field] }));
            if (x.Type == 0) {
                foreach (var (k, field) in new[] { (0, "Red Dot Open"), (1, "Red Dot Close") })
                    if (Da(field) is {} fx && Stats.Package(Stats.Value(Stats.Inheritance(Stats.Standard(game, fx)),
                        "RedDot_Montage")) is {} mo && game.TryLoadPackage(mo, out _))
                        movements[k] = Sequence(mo);
                var released = Da("Idle Sequence") ?? (Da("AnimBlueprint") is {} abp
                    ? Uses(abp).FirstOrDefault(q => q.Contains("/Anims/") && q.Contains("Idle") && !q.EndsWith("_Montage"))
                    : null) ?? (x.Mesh.Contains("/RedDot/S0/")
                    ? "/Game/Equippables/Guns/Attachments/RedDot/S0/Anims/Export/GN_RedDot_S0_Open_Idle" : null);
                if (released != null && game.TryLoadPackage(released, out var pa))
                    movements[2] = pa.GetExports().OfType<UAnimSequence>().FirstOrDefault();
                if (x.Mesh.Contains("/RedDot/S0/"))
                    foreach (var (k, file) in new[] { (0, "Open"), (1, "Close") })
                        if (movements[k] == null && game.TryLoadPackage(
                            "/Game/Equippables/Guns/Attachments/RedDot/S0/Anims/Export/GN_RedDot_S0_" + file, out var ps))
                            movements[k] = ps.GetExports().OfType<UAnimSequence>().FirstOrDefault();
            }
            // An animation made for another kind of skeleton does not play: the Operator scope inherits the common sight's, and
            // with it the pieces came apart.
            for (var k = 0; k < 3; k++)
                if (movements[k]?.Skeleton.Load<USkeleton>() is {} es && es.ReferenceSkeleton.FinalRefBoneInfo[0].Name.Text
                    != m.Bones[0]) {
                    Log.Step("Notice", $"{movements[k]!.Name} is from another skeleton ({es.Name}); {m.Name} stays still");
                    movements[k] = null;
                }
            foreach (var an in movements) {
                var ok = an?.CompressedDataStructure is FACLCompressedAnimData or FUECompressedAnimData;
                var (q, ad, dur) = ok ? Animate(an!, m) : ([], false, 0f);
                if (ad) q = [];
                // The sight glass only opens and closes: when the animation was made on a skeleton with the Lens bone turned
                // (RGX), the model's rotation applies, in which the projected drawing stands upright.
                if (x.Type == 0 && Array.IndexOf(m.Bones, "Lens") is var reads && reads >= 0)
                    foreach (var frame in q)
                        if (Math.Abs(Quaternion.Dot(frame[reads].R, m.Base[reads].R)) < .87f)
                            frame[reads] = frame[reads] with { R = m.Base[reads].R };
                if (Environment.GetEnvironmentVariable("EXTRACTOR_LOGIC") == "3" && x.Type == 0)
                    foreach (var o in new[] { "Root", "Lens", "ScopeTarget" })
                        if (Array.IndexOf(m.Bones, o) is var oi && oi >= 0) {
                            string G(Pose[] p) {
                                var g = Global(m, p, oi);
                                return $"pos ({g.M41:0.0},{g.M42:0.0},{g.M43:0.0}) X ({g.M11:0.00},{g.M12:0.00},{g.M13:0.00}) Z ({g.M31:0.00},{g.M32:0.00},{g.M33:0.00})";
                            }
                            Console.WriteLine(
                                $"   giromira {o} {an?.Name} sum {ad} base {G(m.Base)} {(q.Length > 0 ? "ini " + G(q[0]) + " end " + G(q[^1]) : "")}");
                        }
                w.Write(q.Length);
                w.Write(dur);
                foreach (var pose in q)
                    foreach (var o in pose) Write(w, o);
            }
            // Scope: the border that surrounds the lens at full zoom and the reticle drawing, both chosen by the skin.
            var scopeFrame = Da("OverlayMesh");
            WriteMagazine(w, scopeFrame, scopeFrame == null ? []
                : [.. Stats.Packages(First(x.Holder, "Lv3 Overlay Material Overrides", "OverlayMaterialOverrides"))], 0,
                "OverlayDistortion");
            var trace = scopeFrame == null ? null : Da("Zoomed Crosshair")
                ?? (folder.Contains("BattleRifle") ? "/Game/UI/InGame/HUD/Crosshairs/BattleRifle/BattleRifle_Crosshair_Dot"
                : "/Game/UI/InGame/HUD/Crosshairs/SniperCrosshair/Sniper_Crosshair_Dot");
            var traces = new List<(int Mat, float L, float A)>();
            if (trace != null && Stats.Value(Stats.Inheritance(Stats.Standard(game, trace)),
                "SniperCrosshairMaterialsToDraw") is UScriptArray items)
                foreach (var f in items.Properties.Select(p => (p.GenericValue as FScriptStruct)?.StructType)
                    .OfType<FStructFallback>()) {
                    object? V(string n) => f.Properties.FirstOrDefault(p => p.Name.Text.StartsWith(n))?.Tag?.GenericValue;
                    var name = f.Properties.Select(p => p.Tag?.GenericValue).OfType<FPackageIndex>()
                        .FirstOrDefault(p => !p.IsNull)?.ResolvedObject?.GetPathName();
                    if (name == null) continue;
                    var tam = (V("DrawExtents") as FScriptStruct)?.StructType is FVector2D d ? d : new FVector2D(1188, 1188);
                    traces.Add((allReady.Count, (float)tam.X, (float)tam.Y));
                    Material(name, Paints.ScreenSpace);
                }
            w.Write(traces.Count);
            foreach (var (mt, la, al) in traces) {
                w.Write(mt);
                w.Write(la);
                w.Write(al);
            }
            if (trace != null)
                Log.Step("Reticle read",
                    $"{Brief(trace)}: {traces.Count} desenhos, {traces.Count(q => paints[q.Mat] != null)} with the game's paint");
            foreach (var (action, field) in new[] { (Names.Sight, "Red Dot VFX"), (Names.AimIdle, "Red Dot Idle VFX"),
                (Names.SightOpen, "Red Dot Open"), (Names.SightClose, "Red Dot Close") })
                if (Da(field) is {} fx)
                    try {
                        var before = part.Places.Count;
                        part.Read(action, fx);
                        if (part.Places.Count == before) sightScripts.Add((action, fx));
                        Log.Step("Sight effect", $"{action}: {Brief(fx)}, {part.Places.Count - before} places");
                    } catch (Exception e) {
                        Log.Step("Notice", $"sight effect not read, {Brief(fx)}: {e.Message}");
                    }
            if (Environment.GetEnvironmentVariable("EXTRACTOR_LOGIC") == "3")
                Console.WriteLine("   piece bones " + string.Join(" ", m.Bones));
            Log.Step("Part read", $"{m.Name} attached to {x.Socket}, scale {x.Scale}");
        }
    }
}
