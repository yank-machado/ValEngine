using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Material;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Assets.Objects.Properties;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.UObject;

// Where and when an effect appears. Zoom: 0 not aiming, 1 aiming. Error: range of shot inaccuracy where it applies. Vanishes:
// weapon states in which it is hidden.
// Group: only one of each group appears at a time, by roll. Delay: seconds until it starts.
sealed record Place(string Action, int System, string Point, float[] Pos, float[] Spin, float[] Scale, int Zoom, float MinError,
    float MaxError, int Error, int Vanishes, bool InCamera, int Order, int Group = 0, float Lag = 0);

// What the skin replaces in a particle: the material of one of the named parts, or only its numbers, colors and textures.
sealed record Swap(string? Material, SortedDictionary<string, float> Stats, SortedDictionary<string, FLinearColor> Colors,
    SortedDictionary<string, string> Textures) {
    public string LookupKey =>
        $"{Material}|{string.Join(";", Stats)}|{string.Join(";", Colors.Select(c => $"{c.Key}={c.Value.R},{c.Value.G},{c.Value.B},{c.Value.A}"))}|{string.Join(";", Textures)}";
    public bool Empty => Stats.Count + Colors.Count + Textures.Count == 0;
}

// Particle effects of weapons and skins.
sealed class Effects(DefaultFileProvider game, int variant = 0) {
    readonly Dictionary<string, int> index = new(StringComparer.OrdinalIgnoreCase);
    readonly List<(string FilePath, int Color, Dictionary<string, Swap> Swaps, Dictionary<string,
        (float T, float V)[]> Enters, float Away)> systems = [];
    public readonly List<Place> Places = [];
    // Materials that paint everything within a ball, whose radius is the first number of the particle. The program of the game that
    // does it reads the image already drawn, so the app has its own; the number is how sharp the edge is, read from the material.
    static readonly Dictionary<string, float> BallDecals = new() { ["X_Bomb_Decal"] = 33.333366f, ["X_Bomb_domeglow"] = 15.384616f };
    int groups;
    // The same effect is added once for each set of swaps and for each alternate color requested.
    int System(string p, object? color = null, object? swaps = null, Dictionary<string, (float T, float V)[]>? enters = null,
        bool ofList = false, float away = 0) {
        var t = new Dictionary<string, Swap>(StringComparer.OrdinalIgnoreCase);
        foreach (var f in Items(swaps)) {
            var n = new SortedDictionary<string, float>(StringComparer.Ordinal);
            var c = new SortedDictionary<string, FLinearColor>(StringComparer.Ordinal);
            var x = new SortedDictionary<string, string>(StringComparer.Ordinal);
            foreach (var (k, v) in Map(Field(f, "ScalarOverride"))) n[k] = Convert.ToSingle(v ?? 0f);
            foreach (var (k, v) in Map(Field(f, "ColorOverride")))
                c[k] = Inside(v) switch { FLinearColor q => q,
                    FColor q => new FLinearColor(Straight(q.R), Straight(q.G), Straight(q.B), q.A / 255f),
                    _ => new FLinearColor(1, 1, 1, 1) };
            foreach (var (k, v) in Map(Field(f, "TextureOverride")))
                if (Stats.Package(v) is {} q) x[k] = q;
            if (variant > 0)
                // the game's list has "none", "base", "variant 1"..., and it subtracts 1: the game writes the skin's alternate
                // color into every swapped material
                n["LUT_Variant"] = variant;
            if (Name(Field(f, "MaterialOverrideName")) is { Length: > 0 } name)
                t[name] = new(Stats.Package(Field(f, "MaterialOverride")), n, c, x);
        }
        var which = Name(color) is { Length: > 0 } s && s.EndsWith("Color") && char.IsDigit(s[^6]) ? s[^6] - '0' : 0;
        if (variant > 0 && ofList)
            which = variant;  // here the skin's alternate color beats the one written in the list (Override Variant Colors)
        var lookupKey = p + "#" + which + string.Concat(t.OrderBy(q => q.Key).Select(q => q.Key + ":" + q.Value.LookupKey))
            + (enters is { Count: > 0 } ? Names.EnterPrefix + string.Join(";",
            enters.Select(q => q.Key + "=" + string.Join(",", q.Value.Select(k => $"{k.T}:{k.V}")))) : "")
            + (away > 0 ? "#away " + away : "");
        if (!index.TryGetValue(lookupKey, out var i)) {
            index[lookupKey] = i = systems.Count;
            systems.Add((p, which, t, enters ?? [], away));
        }
        return i;
    }
    public static float Straight(byte b) {
        var x = b / 255f;
        return x <= .04045f ? x / 12.92f : MathF.Pow((x + .055f) / 1.055f, 2.4f);
    }
    public static IEnumerable<(string, object?)> Map(object? v) => v is UScriptMap m
        ? m.Properties.Select(q => (Name(q.Key.GenericValue), q.Value?.GenericValue)).Where(q => q.Item1 is not ("" or "None"))
        : [];

    // Blueprint parts have names with a random suffix; the beginning is what counts.
    public static object? Field(FStructFallback f, string name) => f.Properties.FirstOrDefault(p => p.Name.Text == name
        || p.Name.Text.StartsWith(name + "_") && char.IsDigit(p.Name.Text[name.Length + 1]))?.Tag?.GenericValue;
    public static object? Inside(object? v) => v is FScriptStruct s ? Inside(s.StructType) : v is FInstancedStruct i
        ? Inside(i.NonConstStruct) : v;
    static float[] V3(object? v, float lacking) => Inside(v) switch { FVector x => [(float)x.X, (float)x.Y, (float)x.Z],
        _ => [lacking, lacking, lacking] };
    static float[] Quat(object? v) {
        var q = Inside(v) switch { FQuat x => x, FRotator r => r.Quaternion(), _ => FQuat.Identity };
        return [(float)q.X, (float)q.Y, (float)q.Z, (float)q.W];
    }
    static (float[] P, float[] R, float[] S) Local(object? v) =>
        Inside(v) switch { FTransform t => (V3(t.Translation, 0), Quat(t.Rotation), V3(t.Scale3D, 1)),
        FStructFallback f => (V3(Field(f, "Translation"), 0), Quat(Field(f, "Rotation")), V3(Field(f, "Scale3D"), 1)),
        _ => ([0, 0, 0], [0, 0, 0, 1], [1, 1, 1]) };
    static IEnumerable<FStructFallback> Items(object? v) => v is UScriptArray a ? a.Properties.Select(p => Inside(p.GenericValue))
        .OfType<FStructFallback>() : [];
    static bool Yes(object? v) => v is true;
    public static string Name(object? v) => v?.ToString() ?? "";
    // States in which an effect vanishes. The game's separate idle and firing, aiming or not: 64, 128, 256 and 512.
    static readonly (string Name, int Bit)[] states = [("::Idle", 64), ("::Firing", 128), ("::ADS_Idle", 256),
        ("::ADS_Firing", 512), ("::Equipping", 4), ("::Reloading", 8), ("::Inspecting", 16)];
    static readonly (string Name, int Bit)[] together = [("IdleStateBehavior", 64), ("FiringStateBehavior", 128),
        ("ADSIdleStateBehavior", 256), ("ADSFireStateBehavior", 512), ("EquippingStateBehavior", 4), ("ReloadStateBehavior", 8),
        ("InspectStateBehavior", 16)];

    // Names of the skin's variants, in the order of the states (ORA: Lawyer, Watch...). Empty in the other skins.
    public string[] Variants = [];
    public static string[] VariantNames(List<UObject> skin) => [.. Items(Stats.Value(skin, "State Options"))
        .Select(x => Stats.Package(Field(x, "KillBannerData")) is {} k ? k[(k.LastIndexOf('_') + 1)..] : "")];

    // Items of an effect component, climbing to the parent while the skin does not declare its own. An effect can have more than
    // one component of the same kind.
    List<FStructFallback> List(string fxc, string component, string field) {
        foreach (var o in Stats.Inheritance(Stats.Standard(game, fxc))) {
            var l = (o.Owner?.GetExports() ?? []).Where(e => e.ExportType.StartsWith(component))
                .Select(e => e.Properties.FirstOrDefault(p => p.Name.Text == field)?.Tag?.GenericValue).Where(v => v != null)
                .ToArray();
            if (l.Length > 0) return [.. l.SelectMany(Items)];
        }
        return [];
    }
    // Effect attached to the weapon (empty prefix), to the sight ("mira>") or to the arms ("corpo>").
    void Um(string action, FStructFallback f, string pre, int group = 0, float lag = 0) {
        if (Stats.Package(Field(f, "Particle")) is not {} p) return;
        if (pre == "" && Yes(Field(f, "IsAresEquippableAttachmentComponent")))
            pre = $"{Names.OtherPrefix}{Name(Field(f, "AresEquippableAttachmentComponentSlot"))}>";
        // The "HideOn..." marks of these entries are left alone: no component of the game reads them, so the effect never stops.
        // Assumption: the Aperture and the Doombringer sight panels come with 90 degrees on the wrong axis (Pitch; the other
        // sights use Roll) and, read literally, lie down out of view. Here they stand upright, as in the others (215 of 230 use
        // Roll 90 on the same bone, with the same panel format; see "extractor panels").
        var spin = Quat(Field(f, "ParticleSpawnRotationOffset"));
        if (p.Contains("ADS_Camera_ProjectionPannel_VFX") || p.Contains("Cyberknight_RedDot_Frame_VFX"))
            spin = Quat(new FRotator(0, 0, 90));
        Places.Add(new(action, System(p, Field(f, "Variant"), Field(f, "ParticleOverrides")),
            pre + Name(Field(f, "VFXAttachPoint")), V3(Field(f, "ParticleSpawnLocationOffset"), 0), spin, [1, 1, 1], -1, 0, 360,
            0, 0, Yes(Field(f, "AttachToVFX_Camera")), Convert.ToInt32(Field(f, "SortPriority") ?? 0), group, lag));
    }
    // Effect the skin's logic spawns by itself. spin: quaternion (4) or angles (3).
    // away: how far from the eye it is seen, which chooses the level of each emitter; 0: the first, of what is on the screen or in the hands
    public int Newer(string action, string file, string point, double[] pos, double[] spin, double[] scale, int group, float lag,
        int zoom = -1, Dictionary<string, (float T, float V)[]>? enters = null, float away = 0) {
        static float[] F(double[] v) => [.. v.Select(x => (float)x)];
        var s = System(file, enters: enters, away: away);
        Places.Add(new(action, s, point, F(pos), spin.Length == 4 ? F(spin)
            : Quat(new FRotator((float)spin[0], (float)spin[1], (float)spin[2])), F(scale), zoom, 0, 360, 0, 0, false, 0, group,
            lag));
        return s;
    }
    public bool NoEnd(string file) => game.TryLoadPackage(file, out var p)
        && p.GetExports().Any(e => e.ExportType == "ParticleModuleRequired" && e.GetOrDefault("EmitterLoops", 0) == 0
            // a particle with no lifetime stays for good, even when it is only emitted once
            || e.ExportType == "ParticleModuleLifetime" && e.GetOrDefault<FStructFallback>("Lifetime")
                ?.GetOrDefault<FStructFallback>("Table")?.GetOrDefault<float[]>("Values", []) is { Length: > 0 } v
                && v.All(x => x == 0));
    // The last effect added only stays on from one number of kills to another.
    public void OnlyWithKills(int from, int until) => Places[^1] = Places[^1] with { MinError = from, MaxError = until, Error = 3 };
    public void EndWithState(int from) {
        for (var i = from; i < Places.Count; i++) Places[i] = Places[i] with { Vanishes = Places[i].Vanishes | 16384 };
    }
    public void Hide(string file, int bit) {
        for (var i = 0; i < Places.Count; i++)
            if (Places[i].Action == Names.Always && systems[Places[i].System].FilePath.Equals(file,
                StringComparison.OrdinalIgnoreCase))
                Places[i] = Places[i] with { Vanishes = Places[i].Vanishes | bit };
    }
    // material of each emitter, by its order in the effect: that is how the logic finds it
    public readonly List<(string FilePath, int Emitter, int Mat)> Materials = [];
    // Parts of an effect, from the skin to the parent; whoever is closest to the skin decides each one by name.
    public static List<UObject> Parts(string fxc, DefaultFileProvider game, string type) {
        var l = new List<UObject>();
        var seen = new HashSet<string>();
        foreach (var o in Stats.Inheritance(Stats.Standard(game, fxc)))
            foreach (var e in o.Owner?.GetExports() ?? [])
                if (e.ExportType.StartsWith(type) && seen.Add(e.Name)) l.Add(e);
        return l;
    }
    // Bone that only the arms have: an effect that names one, without saying which piece holds it, is on the arms (the camera
    // bone of the Champions 2026 slashes).
    public Func<string, bool> OnArms = _ => false;

    // What a weapon effect shows: action glows, muzzle flash and permanent glows.
    public void Read(string action, string fxc, bool aiming = false) {
        foreach (var f in List(fxc, "PlayerGun_Particle_Component", "Weapon Particle Info")) Um(action, f, "");
        foreach (var f in List(fxc, "PlayerGun_Particle_Component", "Character Particle Info"))
            Um(action, f, Names.BodyPrefix);
        // the inspection that changes with each press brings one list for each of the next ones
        for (var n = 1; action == Names.Inspect; n++) {
            var its = Items(Stats.Value(Stats.Inheritance(Stats.Standard(game, fxc)), $"Character Particle Info_{n}")).ToList();
            if (its.Count == 0) break;
            foreach (var f in its) Um($"{action}#{n}", f, Names.BodyPrefix);
        }
        // Melee: trail of the swings. Each component by itself, since a skin can change one and inherit the others.
        foreach (var e in Parts(fxc, game, "PlayerMelee")) {
            var parents = Stats.Inheritance(e);
            var second = e.ExportType.Contains("_Offhand") ? Names.OtherPrefix + ">" : "";
            // 5 Years: the swing's program writes the first item of the arms' list, which comes empty in the file. The other
            // sequence of swings (longCombo) never comes up: only a fourth swing turns it on, and the knife has three.
            if (Stats.Package(Stats.Value(Stats.Inheritance(Stats.Standard(game, fxc)), "shortCombo")) is {} ofSwing
                && Items(Stats.Value(parents, "Character Particle Info")).FirstOrDefault() is {} empty
                && Stats.Package(Field(empty, "Particle")) == null)
                Places.Add(new(action, System(ofSwing, Field(empty, "Variant")), Names.BodyPrefix + "Root", [0, 0, 0], [0, 0, 0, 1], [1, 1, 1],
                    -1, 0, 360, 0, 0, false, 0, 0, Stats.Num(parents, "globalDelay", 0)));
            foreach (var (field, where) in new[] { ("Weapon Particle Info", second), ("Character Particle Info",
                Names.BodyPrefix) })
                foreach (var f in Items(Stats.Value(parents, field)))
                    Um(action, f, where, 0, Stats.Num(parents, "globalDelay", 0));
        }
        foreach (var e in Parts(fxc, game, "Melee_Particle_Random_Component")) {
            groups++;
            foreach (var f in Items(Stats.Value(Stats.Inheritance(e), "Weapon Particle Info"))) Um(action, f, "", groups);
        }
        foreach (var f in List(fxc, "Reflex_Particle_Component", "Weapon Particle Info"))
            Um(action, f, Names.SightPrefix);
        if (List(fxc, "Gun_Particle_Random_Component", "Weapon Particle Info") is { Count: > 0 } luck) {
            groups++;
            foreach (var f in luck) Um(action, f, "", groups);
        }
        foreach (var e in Parts(fxc, game, "Gun_Particle_Component_Delay")) {
            var parents = Stats.Inheritance(e);
            if (Inside(Stats.Value(parents, "Weapon Particle Info")) is FStructFallback f)
                Um(action, f, "", 0, Stats.Num(parents, "Delay", 0));
        }
        foreach (var e in Parts(fxc, game, "EffectParticlesComponent")) {
            var parents = Stats.Inheritance(e);
            // the skin color usually changes only one field; the rest comes from the original component
            object? V(string n) => parents.Select(o => o.Properties.FirstOrDefault(p => p.Name.Text == n)?.Tag?.GenericValue)
                .FirstOrDefault(x => x != null);
            if (Stats.Package(V("Template1P")) is not {} p || Inside(V("Attach1P")) is not FStructFallback a) continue;
            // the left hand leaves it as it is, and does not mirror it
            var vanishes = V("IgnoreLeftHandedModeMirroring") is {} side && Name(side).EndsWith("::YAxis") ? 32768 : 0;
            foreach (var x in Items(V("AddOns")))
                foreach (var (n, b) in together)
                    if (Name(Field(x, n)) is var how && (how.EndsWith("::Hidden") || how.EndsWith("::Inactive")
                        || how.EndsWith("::Destroy"))) {
                        // Inactive: stops emitting and what is in the air finishes; starts over in the next state
                        vanishes |= b;
                        if (!how.EndsWith("::Hidden")) vanishes |= 8192;
                    }
            var (t, r, s) = Local(Field(a, "RelativeTransform"));
            // Numbers the effect component writes to the particle while it enters, in seconds (the "Dissolve" of the Champions
            // 2026 sight: without it the sight stayed off).
            var enters = new Dictionary<string, (float T, float V)[]>(StringComparer.OrdinalIgnoreCase);
            foreach (var (k, x) in Map(V("IntroParticleSystemScalarParameters")))
                if (Inside(x) is FStructFallback fc && fc.GetOrDefault<FStructFallback>(
                    "EditorCurveData")?.GetOrDefault<CUE4Parse.UE4.Objects.Engine.Curves.FRichCurveKey[]>("Keys",
                    []) is { Length: > 0 } rc)
                    enters[k] = [.. rc.Select(q => (q.Time, q.Value))];
            Places.Add(new(action, System(p, Items(V("AddOns")).Select(x => Field(x, "VariantColor"))
                .FirstOrDefault(x => x != null), null, enters),
                (Yes(Field(a, "bUseAttachmentMesh")) ? Name(Field(a, "Attachment")).EndsWith("Reflex") ? Names.SightPrefix
                : Names.BarrelPrefix : Field(a, "Attachment") == null && OnArms(Name(Field(a, "Bone"))) ? Names.BodyPrefix : "")
                + Name(Field(a, "Bone")), t, r, s, -1, 0, 360, 0, vanishes, false,
                Convert.ToInt32(V("TranslucentSortPriority") ?? 0), 0, Convert.ToSingle(V("DelayBeforeAutoStart") ?? 0f)));
        }
        var zoom = List(fxc, "Comp_FXC_Gun_Firing_VFX", "FXs1PZoomed").ToArray();
        var loose = List(fxc, "Comp_FXC_Gun_Firing_VFX", "FXs1P").ToArray();
        if (aiming && zoom.Length == 0) zoom = loose;
        if (aiming) loose = [];
        else if (loose.Length == 0)
            loose = zoom;
        // ORA: one flash for each variant, in fields of the shot effect that its logic hands to the component.
        List<(FStructFallback[] L, int Z, int Group)> shots = [(loose, 0, 0), (zoom, 1, 0)];
        var all = Variants.Length == 0 ? [] : Stats.Inheritance(Stats.Standard(game, fxc)).ToList();
        foreach (var (field, z) in new[] { ("FXs1P_", 0), ("FXs1PZoomed_", 1) }) {
            if (aiming && z == 0) continue;
            var its = Variants.Select((n, i) => (Items(Stats.Value(all, field + n)).ToArray(), z, -1 - i)).ToArray();
            if (its.Any(x => x.Item1.Length > 0)) shots = [.. shots.Where(x => x.Z != z || x.Group < 0), .. its];
        }
        foreach (var (l, z, group) in shots)
            foreach (var f in l) {
                if (Stats.Package(Field(f, "FX")) is not {} p) continue;
                var (t, r, s) = Local(Field(f, "SpawnTransform"));
                float min = 0, max = 360;
                if (Inside(Field(f, "StabilityRange")) is FStructFallback span) {
                    float B(string n, float lacking) => Inside(Field(span, n)) is FStructFallback b
                        ? Convert.ToSingle(Field(b, "Value") ?? 0f) : lacking;
                    min = B("LowerBound", 0);
                    max = B("UpperBound", 360);
                } else if (Inside(Field(f, "StabilityRange")) is {} other && !notified) {
                    notified = true;
                    Log.Step("Notice", "shot error range in another format: " + other.GetType().Name);
                }
                Places.Add(new(action, System(p, Field(f, "VariantColor"), Field(f, "ParticleOverrides"), ofList: true),
                    Name(Field(f, "AttachPointName")), t, r, s, z, min, max, Name(Field(f, "ErrorType")).EndsWith('2') ? 2
                    : Name(Field(f, "ErrorType")).EndsWith('1') ? 1 : 0, 0, Yes(Field(f, "AttachToVFX_Camera")), 0, group));
            }
        foreach (var f in List(fxc, "Comp_FXC_Equippable_Particle", "ParticleInfo")) {
            if (Stats.Package(Field(f, "Particle")) is not {} p) continue;
            var (t, r, s) = Local(Field(f, "SpawnTransform"));
            var vanishes = 0;
            if (Field(f, "ActiveStates") is {} v && (v is UScriptArray a ? a.Properties.Select(x => Name(x.GenericValue))
                : v is UScriptSet c ? c.Properties.Select(x => Name(x.GenericValue)) : []).ToArray() is { Length: > 0 } active)
                foreach (var (n, b) in states)
                    if (!active.Any(x => x.EndsWith(n))) vanishes |= b;
            // The game normally only hides it (SetVisibility) and the effect keeps running. In type 1 it turns off and starts over
            // (SetActive).
            if (vanishes != 0 && Name(Field(f, "StateChangeToggleType")).EndsWith("1")) vanishes |= 8192;
            Places.Add(new(action, System(p, Field(f, "VariantColor"), Field(f, "ParticleOverrides"), ofList: true),
                (Yes(Field(f, "IsCharacterAttachment")) ? Names.BodyPrefix
                : Yes(Field(f, "IsAresEquippableAttachmentComponent"))
                ? $"{Names.OtherPrefix}{Name(Field(f, "AresEquippableAttachmentComponentSlot"))}>" : "") + Name(Field(f, "AttachPoint")), t, r, s, -1, 0,
                360, 0, vanishes, false, Convert.ToInt32(Field(f, "TranslucentSortPriority") ?? 0)));
        }
    }
    bool notified;
    // Smoke leaving the barrel after a burst (FXC_Gun_WhileEquipped_1P_Base): appears when the game counts more shots than the
    // limit and goes on for some time after the last one.
    // Goes as a common place, with the shot limit in MinError and the time in MaxError.
    public void Smoke(string fxc) {
        var l = Stats.Inheritance(Stats.Standard(game, fxc)).ToList();
        if (Stats.Package(Stats.Value(l, "SmokeEffect")) is not {} p) return;
        Places.Add(new(Names.Smoke, System(p), Name(Stats.Value(l, "AttachPoint")), [0, 0, 0], [0, 0, 0, 1], [1, 1, 1], -1,
            Stats.Num(l, "Stability Threshold", 0), Stats.Num(l, "StopDelay", 0), 0, 0,
            Stats.Num(l, "Attach To VFX_Camera", 0) > 0, 0));
    }

    // Goes as a common place for each color of the skin: the distance ahead of the muzzle in the position; speed, length (0: the
    // whole path) and seconds after the bullet arrives in the scale.
    public void Trace(string action, Tracer t) {
        foreach (var e in t.Effects) {
            var s = System(e);
            cycles[s] = t.Cycle;
            Places.Add(new(action, s, "MuzzlePoint", [t.Forward, 0, 0], [0, 0, 0, 1], [t.Speed, t.Detached ? t.Length : 0, t.Life],
                -1, 0, 360, 0, 0, false, 0));
        }
    }
    readonly Dictionary<int, float[]> cycles = [];
    static float[] cycle = [];

    // The game keeps almost every distribution already as a table. One with bCanBeBaked off has an empty table, and the value is
    // in its object: without this the life of the EX.O shells (0.85 s) reads as zero, which is "forever", and nothing that
    // changes over life moves.
    // Same order as the game's table: operation (1 value, 2 roll between two, 3 one of the two), entries, entry size, size of
    // each part, scale and start of time, locked axes, values.
    static float[]? Bake(UObject d) {
        float F(string n, float lacking = 0) => d.TryGetValue<float>(out var v, n) ? v : lacking;
        float[] V(string n) => d.TryGetValue<FVector>(out var v, n) ? V3(v, 0) : [0, 0, 0];
        float Lock() => Name(Field2("LockedAxes")) switch { var x when x.EndsWith("XYZ") => 4, var x when x.EndsWith("XY") => 1,
            var x when x.EndsWith("XZ") => 2, var x when x.EndsWith("YZ") => 3, _ => 0 };
        object? Field2(string n) => d.Properties.FirstOrDefault(p => p.Name.Text == n)?.Tag?.GenericValue;
        var picks = d.GetOrDefault("bUseExtremes", false) ? 3f : 2f;
        var t = d.ExportType;
        if (t is "DistributionFloatConstant" or "DistributionFloatParticleParameter")
            return [1, 1, 1, 0, 0, 0, 0, F("Constant")];
        if (t == "DistributionFloatUniform") return [2, 1, 2, 1, 0, 0, 0, F("Min"), F("Max")];
        if (t is "DistributionVectorConstant" or "DistributionVectorParticleParameter") {
            var c = V("Constant");
            var tr = Lock();
            if (tr is 1 or 4) c[1] = c[0];
            if (tr is 2 or 4) c[2] = c[0];
            if (tr == 3) c[2] = c[1];
            return [1, 1, 3, 0, 0, 0, 0, .. c];
        }
        if (t == "DistributionVectorUniform") return [picks, 1, 6, 3, 0, 0, Lock(), .. V("Min"), .. V("Max")];
        if (t.EndsWith("Curve") && Inside(Field2("ConstantCurve")) is FStructFallback c0
            && Inside(c0.Properties.FirstOrDefault(p => p.Name.Text == "Points")?.Tag?.GenericValue) is UScriptArray pts) {
            float[] Ns(object? x) => Inside(x) switch { float f => [f], double f => [(float)f], FVector v => V3(v, 0),
                FVector2D v => [(float)v.X, (float)v.Y], FStructFallback s =>
                [.. s.Properties.SelectMany(p => Ns(p.Tag?.GenericValue))], _ => [] };
            var ks = pts.Properties.Select(x => Inside(x.GenericValue)).OfType<FStructFallback>().Select(x => {
                object? C(string n) => x.Properties.FirstOrDefault(p => p.Name.Text == n)?.Tag?.GenericValue;
                return (T: Ns(C("InVal")).FirstOrDefault(), V: Ns(C("OutVal")), From: Ns(C("ArriveTangent")),
                    Until: Ns(C("LeaveTangent")), M: Name(C("InterpMode")));
            }).ToArray();
            var tam = ks.Select(k => k.V.Length).DefaultIfEmpty(0).Max();
            if (tam == 0) {
                Log.Step("Notice", "distribution without points: " + t);
                return null;
            }
            float[] At(float x) {
                var i = Array.FindLastIndex(ks, k => k.T <= x);
                if (i < 0) return Full(ks[0].V);
                if (i + 1 >= ks.Length) return Full(ks[^1].V);
                var (a, b) = (ks[i], ks[i + 1]);
                var dt = b.T - a.T;
                var u = dt > 0 ? (x - a.T) / dt : 0;
                if (a.M.EndsWith("Constant")) return Full(a.V);
                float G(float[] v, int k) => k < v.Length ? v[k] : 0;
                return [.. Enumerable.Range(0, tam).Select(k => a.M.EndsWith("Linear")
                    || a.M == "" ? G(a.V, k) + (G(b.V, k) - G(a.V, k)) * u : (2 * u * u * u - 3 * u * u + 1) * G(a.V, k)
                    + (u * u * u - 2 * u * u + u) * G(a.Until, k) * dt + (u * u * u - u * u) * G(b.From, k) * dt
                    + (3 * u * u - 2 * u * u * u) * G(b.V, k))];
            }
            float[] Full(float[] v) => [.. Enumerable.Range(0, tam).Select(k => k < v.Length ? v[k] : 0)];
            var (t0, t1) = (ks[0].T, ks[^1].T);
            var n = t1 > t0 ? 65 : 1;
            var vs = Enumerable.Range(0, n).SelectMany(i => At(n > 1 ? t0 + (t1 - t0) * i / (n - 1) : t0)).ToArray();
            var two = t.Contains("Uniform");
            return [two ? picks : 1, n, tam, two ? tam / 2 : 0, n > 1 ? (n - 1) / (t1 - t0) : 0, t0, two ? 0 : Lock(), .. vs];
        }
        Log.Step("Notice", "distribution not readable: " + t);
        return null;
    }

    // Properties of a module flattened: number(s), table of values over life or text.
    static Dictionary<string, (float T, float V)[]> entry = [];
    // Effect, number and state: what the logic writes on the effect while in use (Script.Numbers).
    public Dictionary<string, Dictionary<string, Dictionary<string, float[]>>> Driven = [];
    static Dictionary<string, Dictionary<string, float[]>> driven = [];

    // What the emitter makes of the number the effect received.
    static float FromNumber(UObject dp, float x) => dp.GetOrDefault<FName>("ParamMode").Text?.EndsWith("Direct") != false
        && !dp.TryGetValue(out float _, "MaxInput") ? x : dp.GetOrDefault("MinOutput", 0f)
        + (Math.Clamp(x, dp.GetOrDefault("MinInput", 0f), dp.GetOrDefault("MaxInput", 1f))
        - dp.GetOrDefault("MinInput", 0f)) / Math.Max(1e-6f,
        dp.GetOrDefault("MaxInput", 1f) - dp.GetOrDefault("MinInput", 0f))
        * (dp.GetOrDefault("MaxOutput", 1f) - dp.GetOrDefault("MinOutput", 0f));
    static void Flatten(string name, object? v, List<(string Name, int Type, float[] N, string T)> l) {
        switch (Inside(v)) {
            case bool b:
                l.Add((name, 0, [b ? 1 : 0], ""));
                break;
            case float f:
                l.Add((name, 0, [f], ""));
                break;
            case double d:
                l.Add((name, 0, [(float)d], ""));
                break;
            case int i:
                l.Add((name, 0, [i], ""));
                break;
            case byte y:
                l.Add((name, 0, [y], ""));
                break;
            case uint u:
                l.Add((name, 0, [u], ""));
                break;
            case FVector x:
                l.Add((name, 0, V3(x, 0), ""));
                break;
            case FVector2D x:
                l.Add((name, 0, [(float)x.X, (float)x.Y], ""));
                break;
            case FRotator x:
                l.Add((name, 0, [(float)x.Pitch, (float)x.Yaw, (float)x.Roll], ""));
                break;
            case FLinearColor x:
                l.Add((name, 0, [x.R, x.G, x.B, x.A], ""));
                break;
            case FName x:
                l.Add((name, 2, [], x.Text[(x.Text.LastIndexOf(':') + 1)..]));
                break;
            case string x:
                l.Add((name, 2, [], x));
                break;
            case FStructFallback f when Inside(f.Properties.FirstOrDefault(p => p.Name.Text
                == "Table")?.Tag?.GenericValue) is FStructFallback q:
                float N(string n) => q.Properties.FirstOrDefault(p => p.Name.Text == n)?.Tag?.GenericValue is {} z
                    ? Convert.ToSingle(z) : 0;
                if (driven.Count > 0 && (f.Properties.FirstOrDefault(p => p.Name.Text
                    == "Distribution")?.Tag?.GenericValue as FPackageIndex)?.Load() is {
                    ExportType: "DistributionFloatParticleParameter" } dn
                    && driven.TryGetValue(dn.GetOrDefault<FName>("ParameterName").Text, out var states)) {
                    if (name.StartsWith("DynamicParams[") && name.EndsWith("].ParamValue"))
                        foreach (var (state, v1) in states)
                            l.Add((name + "@" + state, 0, [.. v1.Select(x => FromNumber(dn, x))], ""));
                    else Log.Step("Notice", "number of the effect not followed: " + name);
                }
                if (entry.Count > 0 && (f.Properties.FirstOrDefault(p => p.Name.Text
                    == "Distribution")?.Tag?.GenericValue as FPackageIndex)?.Load() is {
                    ExportType: "DistributionFloatParticleParameter" } dp
                    && entry.TryGetValue(dp.GetOrDefault<FName>("ParameterName").Text, out var cv)) {
                    var (c0, c1) = (cv[0].T, cv[^1].T);
                    var nc = c1 > c0 ? 33 : 1;
                    float E(float x) {
                        var ic = Array.FindLastIndex(cv, q => q.T <= x);
                        x = ic < 0 ? cv[0].V : ic + 1 >= cv.Length ? cv[^1].V : cv[ic].V + (cv[ic + 1].V - cv[ic].V)
                            * (x - cv[ic].T) / Math.Max(1e-6f, cv[ic + 1].T - cv[ic].T);
                        return FromNumber(dp, x);
                    }
                    var perTime = name.EndsWith("].ParamValue") ? l.FindIndex(x => x.Name == name[..^10] + "bUseEmitterTime")
                        : -1;
                    if (perTime < 0) (c0, nc) = (c1, 1);
                    else
                        // outside the material's parameters the time is not the effect's: the final number applies
                        l[perTime] = (l[perTime].Name, 0, [1], "");
                    l.Add((name, 1, [1, nc, 1, 0, nc > 1 ? (nc - 1) / (c1 - c0) : 0, c0, 0,
                        .. Enumerable.Range(0, nc).Select(i => E(nc > 1 ? c0 + (c1 - c0) * i / (nc - 1) : c0))], ""));
                    if (Environment.GetEnvironmentVariable("EXTRACTOR_LOGIC") == "3")
                        Console.WriteLine($"   entry {name} by time {perTime >= 0}: {string.Join(" ", l[^1].N)}");
                    break;
                }
                // a color given to the effect: its three parts, in order
                if (entry.Count > 0 && (f.Properties.FirstOrDefault(p => p.Name.Text
                    == "Distribution")?.Tag?.GenericValue as FPackageIndex)?.Load() is {
                    ExportType: "DistributionVectorParticleParameter" } dc
                    && entry.TryGetValue(dc.GetOrDefault<FName>("ParameterName").Text, out var rgb) && rgb.Length == 3) {
                    l.Add((name, 1, [1, 1, 3, 0, 0, 0, 0, .. rgb.Select(x => x.V)], ""));
                    break;
                }
                if (cycle.Length > 0 && (f.Properties.FirstOrDefault(p => p.Name.Text
                    == "Distribution")?.Tag?.GenericValue as FPackageIndex)?.Load() is {
                    ExportType: "DistributionFloatParticleParameter" } ds
                    && ds.GetOrDefault<FName>("ParameterName").Text == "TracerAlpha") {
                    // operation 4: one value for each shot of the burst
                    l.Add((name, 1, [4, cycle.Length, 1, 0, 0, 0, 0, .. cycle.Select(x => FromNumber(ds, x))], ""));
                    break;
                }
                if (N("Op") == 0 && (f.Properties.FirstOrDefault(p => p.Name.Text
                    == "Distribution")?.Tag?.GenericValue as FPackageIndex)?.Load() is {} di && Bake(di) is {} done) {
                    l.Add((name, 1, done, ""));
                    break;
                }
                l.Add((name, 1, [N("Op"), N("EntryCount"), N("EntryStride"), N("SubEntryStride"), N("TimeScale"), N("TimeBias"),
                    N("LockFlag"), .. q.GetOrDefault<float[]>("Values", [])], ""));
                break;
            case FStructFallback f:
                foreach (var p in f.Properties) Flatten(name + "." + p.Name.Text, p.Tag?.GenericValue, l);
                break;
            case UScriptArray a:
                l.Add((name + ".n", 0, [a.Properties.Count], ""));
                for (var i = 0; i < a.Properties.Count; i++) Flatten($"{name}[{i}]", a.Properties[i].GenericValue, l);
                break;
        }
    }

    // Wait of the whole system before starting (684 game effects). Negative: born already ahead (WarmupTime).
    readonly List<float> waits = [];
    // Systems, emitters and modules in the order the game runs them. Drawing them is up to the engine.
    public void Write(BinaryWriter w, Action<BinaryWriter, string> text, Func<string, ulong, Swap?, int> material,
        Action<BinaryWriter, UStaticMesh, Func<int, string, int>> mesh) {
        using var body = new MemoryStream();
        using var b = new BinaryWriter(body);
        var types = new SortedDictionary<string, int>();
        var models = new Dictionary<string, (int I, List<string> Mats)>();
        using var mm = new MemoryStream();
        using var bm = new BinaryWriter(mm);
        var nm = 0;
        var emitters = 0;
        var order = -1;
        foreach (var (s, itsColor, itsSwaps, itsEntry, itsAway) in systems) {
            entry = itsEntry;
            driven = Driven.GetValueOrDefault(s) ?? [];
            cycle = cycles.GetValueOrDefault(waits.Count) ?? [];
            text(b, s[(s.LastIndexOf('/') + 1)..]);
            var ps = game.TryLoadPackage(s, out var pac) ? pac.GetExports().FirstOrDefault(e => e.ExportType == "ParticleSystem")
                : null;
            waits.Add((ps?.GetOrDefault("Delay", 0f) ?? 0) - (ps?.GetOrDefault("WarmupTime", 0f) ?? 0));
            var allReady = new List<byte[]>();
            var withName = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (var q in ps?.GetOrDefault<FStructFallback[]>("NamedMaterialSlots", []) ?? [])
                withName.TryAdd(q.GetOrDefault<FName>("Name").Text,
                    q.GetOrDefault<FPackageIndex>("Material")?.ResolvedObject?.GetPathName() ?? "");
            if (ps == null) Log.Step("Notice", "effect not read: " + s);
            order = -1;
            var level = Math.Max(0, (ps?.GetOrDefault<float[]>("LODDistances", []) ?? []).TakeWhile(d => d <= itsAway).Count() - 1);
            foreach (var at in ps?.GetOrDefault<FPackageIndex[]>("Emitters", []).Select(x => x?.Load()).OfType<UObject>() ?? []) {
                order++;  // The game chooses emitters by level of detail. "Detail Quality" on Low is level 0.
                if (at.Properties.FirstOrDefault(p => p.Name.Text == "DetailModeBitmask")?.Tag?.GenericValue is {} detail
                    && (Convert.ToInt32(detail) & 1) == 0) {
                    types["from another level of detail"] = types.GetValueOrDefault("from another level of detail") + 1;
                    continue;
                }
                var levels = at.GetOrDefault<FPackageIndex[]>("LODLevels", []);
                var lod = levels.ElementAtOrDefault(Math.Min(level, levels.Length - 1))?.Load();
                if (lod == null || !lod.GetOrDefault("bEnabled", true)) continue;
                UObject? M(string n) => lod.GetOrDefault<FPackageIndex>(n)?.Load();
                if (M("RequiredModule") is not {} req || M("SpawnModule") is not {} spawn) continue;
                var dice = M("TypeDataModule");
                var type = dice?.ExportType ?? "";
                // the game draws a beam with the same kind of material as a ribbon
                var ribbon = type is "ParticleModuleTypeDataRibbon" or "ParticleModuleTypeDataBeam2";
                if (type != "" && !ribbon && type != "ParticleModuleTypeDataMesh") {
                    types[type] = types.GetValueOrDefault(type) + 1;
                    continue;
                }
                var mods = new List<UObject> { req, spawn };
                if (dice != null) mods.Add(dice);
                mods.AddRange(lod.GetOrDefault<FPackageIndex[]>("Modules", []).Select(x => x?.Load()).OfType<UObject>()
                    .Where(m => m.GetOrDefault("bEnabled", true) && m != req && m != spawn && m != dice));
                // Parameters module turned off: the game still keeps its place in the particle, zeroed, and the material receives
                // zeros instead of ones (Glitchpop sign).
                var zeroed = mods.Any(m => m.ExportType == "ParticleModuleParameterDynamic") ? null
                    : lod.GetOrDefault<FPackageIndex[]>("Modules", []).Select(x => x?.Load()).OfType<UObject>()
                    .FirstOrDefault(m => m.ExportType == "ParticleModuleParameterDynamic");
                if (zeroed != null) mods.Add(zeroed);
                var mat = req.GetOrDefault<FPackageIndex>("Material")?.ResolvedObject?.GetPathName() ?? "";
                var swaps = mods.FirstOrDefault(m => m.ExportType == "ParticleModuleMeshMaterial")?.GetOrDefault<FPackageIndex[]>(
                    "MeshMaterials", []).Select(x => x?.ResolvedObject?.GetPathName() ?? "").ToArray() ?? [];
                var namedParts = req.GetOrDefault<FName[]>("NamedMaterialOverrides", []).Select(q => q.Text).ToArray();
                // A named part uses the material from the effect's list, and it is by name that the skin replaces material, color
                // and texture.
                // The variant color module does not paint the particle: it writes the material's "Variant Color" parameter, which
                // there chooses between the colors V0 to V3 (black, red, green, blue) or is the color itself. Painting the
                // particle gave black rings on the Kuronami and the same color on every Mystbloom variant.
                Swap? ofVariant = null;
                if (mods.FirstOrDefault(m => m.ExportType == "AresParticleModuleVariantColor") is {} mv) {
                    /* the module makes the material dynamic, and on every dynamic material the game writes the variant's color row: without this the Blackthorn dropped red petals on every variant */
                    mods.Remove(mv);
                    if ((itsColor > 0 && mv.TryGetValue<FLinearColor>(out var cv, $"Variant{itsColor}Color"))
                        || mv.TryGetValue(out cv, "BaseColor"))
                        ofVariant = new(null, variant > 0 ? new(StringComparer.Ordinal) { ["LUT_Variant"] = variant }
                            : new(StringComparer.Ordinal), new(StringComparer.Ordinal) { ["Variant Color"] = cv },
                            new(StringComparer.Ordinal));
                    else if (variant > 0)
                        ofVariant = new(null, new(StringComparer.Ordinal) { ["LUT_Variant"] = variant },
                            new(StringComparer.Ordinal), new(StringComparer.Ordinal));
                }
                // Our choice: the glow that wraps the Evori weapons on equip starts behind them and, in the file, ends there in a
                // hard cut, which reads as a block stuck to the back of the weapon. Here that end fades like the other one.
                if (mat.Contains("Starpower_Galaxy", StringComparison.OrdinalIgnoreCase)) {
                    ofVariant ??= new(null, new(StringComparer.Ordinal), new(StringComparer.Ordinal), new(StringComparer.Ordinal));
                    ofVariant.Colors["EdgeFadeU"] = new(.08f, .3f, 0, .5f);
                }
                (string, Swap?) Choose(int k, string standard) {
                    if (k >= namedParts.Length || !withName.TryGetValue(namedParts[k], out var m))
                        return (standard, ofVariant);
                    if (m == "") m = standard;
                    if (!itsSwaps.TryGetValue(namedParts[k], out var t)) return (m, ofVariant);
                    if (ofVariant != null) t = t with { Colors = new(t.Colors, StringComparer.Ordinal) };
                    if (ofVariant != null && ofVariant.Colors.TryGetValue("Variant Color", out var vcor))
                        t.Colors.TryAdd("Variant Color", vcor);
                    return (t.Material ?? m, t.Empty ? null : t);
                }
                using var me = new MemoryStream();
                using var e = new BinaryWriter(me);
                var parts = new List<int>();
                var model = -1;
                if (dice != null && !ribbon) {
                    if (dice.GetOrDefault<FPackageIndex>("Mesh")?.Load() is not UStaticMesh sm) {
                        types["without model"] = types.GetValueOrDefault("without model") + 1;
                        continue;
                    }
                    if (!models.TryGetValue(sm.GetPathName(), out var q)) {
                        q = (nm++, []);
                        mesh(bm, sm, (_, name) => {
                            q.Mats.Add(name);
                            return q.Mats.Count - 1;
                        });
                        models[sm.GetPathName()] = q;
                    }
                    model = q.I;
                    var all = dice.GetOrDefault("bOverrideMaterial", false);
                    for (var k = 0; k < q.Mats.Count; k++) {
                        var (qm, qt) = Choose(k, k < swaps.Length && swaps[k] != "" ? swaps[k] : all ? mat : q.Mats[k]);
                        parts.Add(material(qm, Paints.FromMesh, qt));
                    }
                } else {
                    var (qm, qt) = Choose(0, mat);
                    parts.Add(material(qm, ribbon ? Paints.OfRibbon : Paints.OfSheet, qt));
                }
                if (parts.Count > 0) Materials.Add((s, order, parts[0]));
                e.Write(model);
                e.Write(parts.Count);
                foreach (var x in parts) e.Write(x);
                e.Write(mods.Count);
                foreach (var m in mods) {
                    var l = new List<(string Name, int Type, float[] N, string T)>();
                    if (m != zeroed)
                        foreach (var p in m.Properties) Flatten(p.Name.Text, p.Tag?.GenericValue, l);
                    var decal = dice != null && dice.GetOrDefault("bIsDecal", false);
                    var ball = decal ? BallDecals.FirstOrDefault(d => mat.EndsWith("." + d.Key)) : default;
                    if (m == dice && ball.Key != null) l.Add((Names.BallEdge, 0, [ball.Value], ""));
                    // any other decal would show as the box it is painted with
                    if (m == req && decal && ball.Key == null) l.Add((Names.DoesNotDraw, 0, [1], ""));
                    if (m == req) {
                        l.Add((Names.EmitterName, 2, [], at.GetOrDefault<FName>("EmitterName").Text ?? ""));
                        // Point and Cross are only marks for the editor: the emitter exists for the others to follow
                        if (at.GetOrDefault<FName>("EmitterRenderMode").Text is {} mode && mode.Contains("ERM_")
                            && !mode.EndsWith("ERM_Normal"))
                            l.Add((Names.DoesNotDraw, 0, [1], ""));
                    }
                    text(e, m.ExportType);
                    e.Write(l.Count);
                    foreach (var x in l) {
                        text(e, x.Name);
                        e.Write(x.Type);
                        if (x.Type == 2) text(e, x.T);
                        else {
                            e.Write(x.N.Length);
                            foreach (var f in x.N) e.Write(f);
                        }
                    }
                }
                e.Flush();
                allReady.Add(me.ToArray());
                emitters++;
            }
            b.Write(allReady.Count);
            foreach (var x in allReady) b.Write(x);
        }
        b.Flush();
        bm.Flush();
        w.Write(nm);
        w.Write(mm.ToArray());
        w.Write(systems.Count);
        w.Write(body.ToArray());
        w.Write(Places.Count);
        foreach (var x in Places) {
            text(w, x.Action);
            w.Write(x.System);
            text(w, x.Point);
            foreach (var f in x.Pos.Concat(x.Spin).Concat(x.Scale)) w.Write(f);
            w.Write(x.Zoom);
            w.Write(x.MinError);
            w.Write(x.MaxError);
            w.Write(x.Error);
            w.Write(x.Vanishes);
            w.Write(x.InCamera ? 1 : 0);
            w.Write(x.Order);
            w.Write(x.Group);
            w.Write(x.Lag + waits[x.System]);
        }
        if (Environment.GetEnvironmentVariable("EXTRACTOR_LOGIC") == "3")
            foreach (var x in Places)
                Console.WriteLine(
                    $"   place {x.Action} {systems[x.System].FilePath} color {systems[x.System].Color} swaps {string.Join(" ", systems[x.System].Swaps.Select(q => q.Key + ":" + q.Value.LookupKey))} em {x.Point} pos {string.Join(";", x.Pos)} spin {string.Join(";", x.Spin)} esc {string.Join(";", x.Scale)} order {x.Order} zoom {x.Zoom} error {x.Error} {x.MinError}..{x.MaxError} some {x.Vanishes} camera {x.InCamera}");
        Log.Step("Effects read",
            $"{Places.Count} places, {systems.Count} effects, {emitters} emitters, {nm} models{(types.Count > 0 ? "; of outside: " + string.Join(", ", types.Select(t => t.Value + " " + t.Key)) : "")}");
    }

    // Study: which systems the weapons use (the old one, Cascade, or Niagara) and which modules.
    public void Count() {
        var files = game.Files.Keys.Where(k => k.Contains("Equippables/Guns/", StringComparison.OrdinalIgnoreCase)
            && k.EndsWith(".uasset") && k.Contains("VFX", StringComparison.OrdinalIgnoreCase) && !k.Contains("_MI")
            && !k.Contains("_TEX") && !k.Contains("_SM.") && !k.Contains("_MAT")).ToArray();
        var sis = new System.Collections.Concurrent.ConcurrentDictionary<string, int>();
        var mod = new System.Collections.Concurrent.ConcurrentDictionary<string, int>();
        Parallel.ForEach(files, new ParallelOptions { MaxDegreeOfParallelism = 6 }, a => {
            try {
                if (!game.TryLoadPackage(a[..^7], out var p)) return;
                var t = p.GetExports().Select(e => e.ExportType).ToArray();
                var s = t.FirstOrDefault(x => x is "ParticleSystem" or "NiagaraSystem");
                if (s == null) return;
                var fp = !a.Contains("3P", StringComparison.OrdinalIgnoreCase);
                // Each option the emitters change, with its value when it is a choice: serves to check what the engine does not
                // handle yet.
                if (fp)
                    foreach (var e in p.GetExports().Where(e =>
                        e.ExportType is "ParticleSpriteEmitter" or "ParticleSystem" or "ParticleLODLevel" or "SpawnComponent"
                        || e.ExportType.StartsWith("ParticleModule")))
                        foreach (var q in e.Properties.DistinctBy(q => q.Name.Text))
                            if (q.Tag?.GenericValue is bool or CUE4Parse.UE4.Objects.UObject.FName
                                || q.Name.Text is "DetailModeBitmask" or "EmitterDurationLow" or "EmitterDelayLow" or "Delay" or "DelayLow" or "WarmupTime" or "WarmupTickRate" or "DetailMode")
                                mod.AddOrUpdate("  " + e.ExportType + "." + q.Name.Text + "="
                                    + (q.Tag.GenericValue is CUE4Parse.UE4.Objects.UObject.FName n && !n.Text.Contains("::")
                                    ? "name" : q.Tag.GenericValue is float ? "n" : q.Tag.GenericValue), 1, (_, k) => k + 1);
                sis.AddOrUpdate(s + (fp ? " 1P" : " 3P"), 1, (_, n) => n + 1);
                if (fp)
                    foreach (var x in t.Distinct().Where(x => x.Contains("Module")))
                        mod.AddOrUpdate(x, 1, (_, n) => n + 1);
            } catch { sis.AddOrUpdate("FAIL", 1, (_, n) => n + 1); }
        });
        Console.WriteLine(files.Length + " files");
        foreach (var (k, v) in sis.Concat(mod.OrderByDescending(x => x.Value))) Console.WriteLine($"{v}\t{k}");
    }
    // Study: for which kinds of mesh each material has a program.
    public void Meshes(IEnumerable<string> l) {
        game.ReadShaderMaps = true;
        foreach (var n in l)
            for (var x = game.LoadPackageObject<UMaterialInterface>(n); x != null;
                x = (x as UMaterialInstance)?.Parent?.Load<UMaterialInterface>()) {
                Console.WriteLine($"== {x.Name} {x.GetType().Name} {(x as UMaterial)?.BlendMode}");
                foreach (var r in x.LoadedMaterialResources ?? [])
                    if (r.LoadedShaderMap is {} sm) {
                        Console.WriteLine($"  {sm.ShaderMapId.FeatureLevel} {sm.ShaderMapId.QualityLevel}");
                        if (sm.Content is FMaterialShaderMapContent c)
                            foreach (var m in c.OrderedMeshShaderMaps)
                                Console.WriteLine(
                                    $"    {m.VertexFactoryTypeName.Hash:X16} {string.Join(" ", m.ShaderTypes.Select(t => t.Hash.ToString("X16")))}");
                    }
            }
    }
}
