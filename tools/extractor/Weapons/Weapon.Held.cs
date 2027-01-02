using System.Numerics;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Animation;
using CUE4Parse.UE4.Assets.Exports.Animation.ACL;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse.UE4.Objects.Core.Math;

// Other weapons a melee skin holds besides the main one: the second dagger, the sword that leaves its sheath, the gloves.
sealed partial class Weapon {
    // Slot: name the effects use to find it. Follows: no animation of its own, it copies the bones of the main weapon.
    sealed class Other {
        public required string Slot, Point;
        public required Pose P;
        public required Model M;
        public string[] Mats = [];
        public string? Graph;
        public bool Follows;
        public List<UObject> Holder = [];
        public string[] ExtraMats = [];
        public List<(string Name, string Montage, float Pace)> Plays = [];
    }

    const string HeldPlayer = "Comp_FXC_PlayAnimation_Equippable_Attachment_Component";
    readonly List<Other> others = [];

    static string[] Paths(object? v) => v is UScriptArray a ? [.. a.Properties.Select(p =>
        (p.GenericValue as FPackageIndex)?.ResolvedObject?.GetPathName() ?? "")] : [];

    // The color declares one list per slot.
    static string[] OfSlot(List<UObject> ofColor, string field, string slot) =>
        (Stats.Value(ofColor, field) as UScriptArray)?.Properties.Select(p => Effects.Inside(p.GenericValue))
        .OfType<FStructFallback>().Where(f => Effects.Name(Effects.Field(f, "Slot")).Equals(slot, StringComparison.OrdinalIgnoreCase))
        .Select(f => Paths(Effects.Field(f, "1PMaterials"))).FirstOrDefault() ?? [];

    void FindOthers(List<UObject> skinPack, List<UObject> ofColor) {
        if (Stats.Package(Stats.Value(skinPack, "Offhand Weapon")) is {} second && game.TryLoadPackage(second, out _)) {
            var twin = second == Stats.Package(Stats.Value(skinPack, "NewMesh"));
            // Melee_Skin_Dual_Base: attached to the left hand's socket, with the pose of the main weapon
            others.Add(new() { Slot = "", Point = "L_WeaponPointSocket", P = Still, M = Open(second), Follows = true,
                Mats = new[] { Paths(Stats.Value(ofColor, "Offhand Overrides")), Paths(Stats.Value(skinPack, "Offhand Overrides")),
                    // a pair of the same model with no list of its own wears the colors of the main one
                    twin ? Paths(Stats.Value(ofColor, "MaterialOverrides")) : [],
                    twin ? Paths(Stats.Value(skinPack, "1p MaterialOverrides")) : [] }.FirstOrDefault(l => l.Length > 0) ?? [] });
        }
        foreach (var (slot, value) in Effects.Map(Stats.Value(skinPack, "Ares Equippable Mesh Attachment Component Map"))) {
            if (Stats.Package(value) is not {} file || !game.TryLoadPackage(file, out _)) continue;
            var c = Stats.Inheritance(Stats.Standard(game, file));
            if (Stats.Package(Stats.Value(c, "1P Mesh")) is not {} mesh || !game.TryLoadPackage(mesh, out _)) continue;
            var g = (Effects.Inside(Stats.Value(c, "Attach point 1p rotation offset")) as FRotator? ?? default).Quaternion();
            var t = Effects.Inside(Stats.Value(c, "Attach point 1P location offset")) as FVector? ?? default;
            var own = OfSlot(ofColor, "Attachment Component Material Overrides", slot);
            others.Add(new() { Slot = slot, Point = Effects.Name(Stats.Value(c, "Attach Point")), Holder = c, M = Open(mesh),
                P = new(new((float)g.X, (float)g.Y, (float)g.Z, (float)g.W), new((float)t.X, (float)t.Y, (float)t.Z),
                    System.Numerics.Vector3.One),
                Graph = Stats.Package(Stats.Value(c, "Anim Instance")),
                Mats = own.Length > 0 ? own : Paths(Stats.Value(c, "1P Material Overrides")),
                ExtraMats = OfSlot(ofColor, "Attachment Component VFX Spawned Mesh Material Override", slot) });
        }
    }

    static readonly Pose Still = new(System.Numerics.Quaternion.Identity, System.Numerics.Vector3.Zero,
        System.Numerics.Vector3.One);

    void PlaysOfOthers(string action, string fxc) {
        if (others.Count == 0) return;
        foreach (var e in Effects.Parts(fxc, game, HeldPlayer)) {
            var c = Stats.Inheritance(e);
            if (Stats.Package(Stats.Value(c, "1P_Animation")) is not {} mo || !game.TryLoadPackage(mo, out _)) continue;
            var slot = Effects.Name(Stats.Value(c, "Attachment Component Slot"));
            if (others.Find(o => o.Slot.Equals(slot, StringComparison.OrdinalIgnoreCase)) is not {} owner) {
                Log.Step("Notice", $"{action}: animation of an absent slot {slot}, {Brief(mo)}");
                continue;
            }
            if (!Fits(mo, owner.M)) {
                Log.Step("Animation of another skeleton", $"{action}: {Brief(mo)} does not play on {owner.M.Name}");
                continue;
            }
            owner.Plays.RemoveAll(p => p.Name == action);
            owner.Plays.Add((action, mo, Stats.Num(c, "1P_PlayRate", 1) is var r && r > 0 ? r : 1));
        }
    }

    // Idle sequence inside a melee animation program.
    UAnimSequence? IdleOf(string? graph) {
        if (graph == null) return null;
        foreach (var f in Uses(graph).Where(x => !x.EndsWith("_Montage")
            && System.Text.RegularExpressions.Regex.IsMatch(Brief(x), "_Id(le|el)")))
            if (game.TryLoadPackage(f, out var p) && p.GetExports().OfType<UAnimSequence>().FirstOrDefault()
                is { CompressedDataStructure: FACLCompressedAnimData or FUECompressedAnimData } a)
                return a;
        return null;
    }

    // The animation program of the knife can also push the whole model to a fixed place in the hand: the fan of Champions 2026
    // goes 11 cm down to the handle.
    Vector3 GraphStep(string? graph) {
        var r = Vector3.Zero;
        if (graph == null) return r;
        foreach (var p in Stats.Standard(game, graph)?.Properties.Where(p => p.Name.Text.Contains("ModifyBone")) ?? []) {
            if ((p.Tag?.GenericValue as FScriptStruct)?.StructType is not FStructFallback f) continue;
            string T(string n) => f.GetOrDefault<FName>(n).Text;
            if (f.GetOrDefault<FStructFallback>("BoneToModify")?.GetOrDefault<FName>("BoneName").Text is not ("Skeleton" or "Root")
                || !T("TranslationMode").EndsWith("Additive") || !T("TranslationSpace").EndsWith("ComponentSpace")) continue;
            var t = f.GetOrDefault<FVector>("Translation");
            r += new Vector3((float)t.X, (float)t.Y, (float)t.Z);
        }
        if (r != Vector3.Zero) Log.Step("Knife moved by its animation program", $"{Brief(graph)}: {r}");
        return r;
    }

    // The animation program of a knife can leave bones out of the branches it animates: those keep the model's own pose. It is
    // what turns the kunai of Kuronami a quarter turn in the hand.
    Pose[][] Masked(Pose[][] q, bool additive, Model m, string? graph) {
        if (graph == null) return q;
        var w = new Graph(game, graph).Weights(m.Bones, m.Parents);
        if (w.All(x => x == 1) || w.All(x => x == 0)) return q;
        var r = q.Select(f => f.Select((p, i) => w[i] > 0 ? p : additive ? new(Quaternion.Identity, Vector3.Zero, Vector3.Zero)
            : m.Base[i]).ToArray()).ToArray();
        if (!additive && q.Length > 0)
            foreach (var i in Enumerable.Range(0, w.Length).Where(i => w[i] <= 0
                && (MathF.Abs(Quaternion.Dot(q[0][i].R, m.Base[i].R)) < .9999f || (q[0][i].T - m.Base[i].T).Length() > .05f)))
                Log.Step("Bone the program does not animate", $"{m.Name}: {m.Bones[i]}");
        return r;
    }

    void WriteOthers(BinaryWriter w) {
        w.Write(others.Count);
        foreach (var o in others) {
            Text(w, o.Slot);
            Text(w, o.Point);
            Write(w, o.P);
            w.Write(o.Follows ? 1 : 0);
            shares = true;
            Write(w, o.M, o.Mats);
            shares = false;
            WritePoints(w, ("", o.M));
            var extras = Extras(o.Holder).Select((x, i) => (x, i)).Where(x => x.x.Mesh != ""
                && game.TryLoadPackage(x.x.Mesh, out _)).ToArray();
            w.Write(extras.Length);
            foreach (var (x, i) in extras) {
                Text(w, x.Point);
                Write(w, x.P);
                WriteMagazine(w, x.Mesh, o.ExtraMats.ElementAtOrDefault(i) is { Length: > 0 } m ? [m] : x.Tint, 900);
            }
            var idle = IdleOf(o.Graph);
            w.Write(o.Plays.Count + (idle != null ? 1 : 0));
            void Anim(string name, Pose[][] q, bool ad, bool local, float dur, float loop, float enters, float exits) {
                Text(w, name);
                foreach (var x in new[] { enters, exits, loop, dur }) w.Write(x);
                w.Write(!ad ? 0 : local ? 2 : 1);
                w.Write(q.Length);
                foreach (var f in q)
                    foreach (var b in f) Write(w, b);
                Log.Step("Animation read", $"{name} {o.Slot}: {q.Length} frames, {dur:0.000} s{(ad ? ", added" : "")}");
            }
            static bool Local(UAnimSequence a) => a.AdditiveAnimType == EAdditiveAnimationType.AAT_LocalSpaceBase;
            if (idle != null) {
                var (q, ad, dur) = Animate(idle, o.M);
                Anim(Names.Idle, Masked(q, ad, o.M, o.Graph), ad, Local(idle), dur, 0, 0, 0);
            }
            foreach (var (name, mo, pace) in o.Plays) {
                var (q, ad, dur, back) = Assemble(mo, o.M, name.StartsWith(Names.Inspect));
                float Blend(string field) => Montage(game.LoadPackage(mo))?.GetOrDefault<FStructFallback>(field)
                    ?.GetOrDefault("BlendTime", .25f) ?? .25f;
                Anim(name, Masked(q, ad, o.M, o.Graph), ad, Sequence(mo) is {} s && Local(s), dur / pace, back < 0 ? back : back / pace, Blend("BlendIn"),
                    Blend("BlendOut"));
            }
            Log.Step("Other weapon", $"{o.Slot} {o.M.Name} at {o.Point}{(o.Follows ? ", follows the main one" : "")}");
        }
    }
}
