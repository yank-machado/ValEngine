using System.Numerics;
using System.Text;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Animation;
using CUE4Parse.UE4.Assets.Exports.Component;
using CUE4Parse.UE4.Assets.Exports.SkeletalMesh;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.UObject;

// What moves or breaks in a map: doors with their switches, glass and plates. In the files they are closed and whole.
sealed partial class Map {
    sealed class Part {
        public required string Name;
        public Vector3 Opens;  // from closed to open; zero: it only breaks
        public float OpenTime, CloseTime, Life, Wait;  // Wait: seconds until the switch works again
        public bool Touch;  // breaks when somebody goes through it
        public readonly List<Handle> Switches = [];
        // Of a door that turns: how much at each use, in radians, and around where
        public float Turns;
        public Vector3 Hinge;
        public float[] Way = [];  // how much of its movement was made, at equal pieces of its time
        public string ClosedBy = "";  // the actor that, when it breaks, makes it fall
        public bool Crushes;
        public bool Door;
        // Of a door that opens by itself: where somebody has to be (from the map to a cube of two units), what it hangs from, its actor, seconds open with
        // nobody near, seconds until it opens again and seconds its movement really takes
        public Matrix4x4? Near;
        public Matrix4x4 Frame = Matrix4x4.Identity;
        public string Group = "";
        public float Stays, Rests, Curve;
        public Matrix4x4 At = Matrix4x4.Identity;  // where its particles come out, closed
        public string Effect = "", Breaks = "", Starts = "", Ends = "", Closes = "", Closed = "";  // particles and sounds
        public readonly List<Vector3> Faces = [];
        public readonly List<(byte Who, byte Surface)> Who = [];  // of each triangle, as in the collision of the map
    }

    sealed class Handle {
        public required string Name;
        public Matrix4x4 At;  // where it is and how it is turned
        public int Lamp = -1, Lever = -1;  // pieces
        public Vector3 Pivot, Axis;  // of the lever, in the world
        public float Angle, LeverTime, Reach = 200;  // Reach: UsableTunings, PC
        public bool Counts = true, Gem;  // Counts: says how long it still takes to work; Gem: its lamp has its own color while it works
    }

    readonly List<Part> parts = [];
    readonly Dictionary<string, int> partIndex = [];

    // The piece that blocks the way of a door is an actor of its own, hanging from it.
    static UObject? Whole(UObject? actor) {
        while (actor?.GetOrDefault<FPackageIndex?>("ParentComponent") is { IsNull: false } up) actor = up.Load()?.Outer?.Load();
        return actor;
    }

    int PartOf(USceneComponent c) {
        if (Whole(c.Outer?.Load()) is not {} actor) return -1;
        if (actor.ExportType == "TimedDoorEvac_C") return LeafOf(actor, c);
        if (actor.ExportType is "Drawbridge_C" or "DescentBox_v5_C") return SlabOf(actor);
        var door = actor.ExportType == "WindowShield_C";
        if (!door && actor.ExportType is not ("RespawningDestructible_C" or "RespawningWallPlate_C" or "RespawningPlummetShootable_C")) return -1;
        if (partIndex.TryGetValue(actor.Name, out var i)) return i;
        var opens = door ? actor.GetOrDefault("DoorOpen", FVector.ZeroVector) : FVector.ZeroVector;
        var part = new Part { Name = actor.Name, Opens = new((float)opens.X, (float)opens.Y, (float)opens.Z),
            OpenTime = (float)actor.GetOrDefault("DoorOpenTime", 3.0), CloseTime = (float)actor.GetOrDefault("DoorCloseTime", 3.0),
            // the life of the doors is in a component their logic creates
            Life = door ? 500 : actor.GetOrDefault<FPackageIndex?>("HealthSection")?.Load()?.GetOrDefault("Life", 0f) ?? 0,
            Touch = !door && actor.GetOrDefault("ShouldBreakOnOverlap", false), Effect = actor.GetOrDefault<FPackageIndex?>("DeathVFX")?.Name ?? "",
            // the sounds of the doors are in the effects WindowShield calls
            Breaks = door ? "Play_HFX_Wood_Shutter_Crash_Debris" : actor.GetOrDefault<FPackageIndex?>("Ak Event Destruction")?.Name ?? "",
            Starts = door ? "Play_HFX_GarageDoor_Open_Start" : "", Ends = door ? "Play_HFX_GarageDoor_Open_End" : "" };
        (part.Closes, part.Closed) = (part.Starts, part.Ends);
        part.Door = door;
        // the doors and the plates have a component just to say where they burst; the glass does it half its height above its own place
        if ((actor.GetOrDefault<FPackageIndex?>(door ? "DeathFXTransform" : "ExplosionAnchor")
            ?? actor.GetOrDefault<FPackageIndex?>("RootComponent"))?.Load<USceneComponent>() is {} from) part.At = Upright(InWorld(from));
        parts.Add(part);
        return partIndex[actor.Name] = parts.Count - 1;
    }

    // TimedDoorEvac: two leaves that slide away from each other when somebody gets near. Each one is a part, and the first brings the sounds.
    int LeafOf(UObject actor, USceneComponent c) {
        if (c.Name is not ("Door1" or "Door2")) return -1;
        var key = $"{actor.Name}.{c.Name}";
        if (partIndex.TryGetValue(key, out var i)) return i;
        if (actor.GetOrDefault<FPackageIndex?>("TheScene")?.Load<USceneComponent>() is not {} root
            && (root = actor.GetOrDefault<FPackageIndex?>("RootComponent")?.Load<USceneComponent>()!) == null) return -1;
        static Vector3 V(FVector v) => new((float)v.X, (float)v.Y, (float)v.Z);
        var first = c.Name == "Door1";
        var frame = InWorld(root);
        var until = V(actor.GetOrDefault("DoorOpen", new FVector(0, -200, 0))) * (first ? -1 : 1);
        string Sound(string name) => first ? actor.GetOrDefault<FPackageIndex?>(name)?.Name ?? "" : "";
        var keys = actor.GetOrDefault<FPackageIndex?>("DoorDriverCurve")?.Load()?.GetOrDefault<FStructFallback?>("FloatCurve")?.GetOrDefault<CUE4Parse.UE4.Objects.Engine.Curves.FRichCurveKey[]>("Keys", []) ?? [];
        var part = new Part { Name = key, Door = true, Group = actor.Name, Frame = frame, At = Upright(frame),
            Opens = Vector3.TransformNormal(until - V(c.GetOrDefault("RelativeLocation", FVector.ZeroVector)), frame),
            OpenTime = (float)actor.GetOrDefault("DoorOpenTime", .3f), CloseTime = (float)actor.GetOrDefault("DoorCloseTime", .3f),
            Stays = (float)actor.GetOrDefault("DelayBeforeClosing", 3.0), Rests = (float)actor.GetOrDefault("DoorOpenCooldown", .5),
            Curve = keys.Length == 2 && keys[1].Value == 1 ? keys[1].Time : 0, Starts = Sound("DoorOpenStartSound"), Ends = Sound("DoorOpenEndSound"),
            Closes = Sound("DoorCloseStartSound"), Closed = Sound("DoorCloseEndSound") };
        if (actor.GetOrDefault<FPackageIndex?>("Trigger")?.Load<USceneComponent>() is {} trigger)
            part.Near = ToCube(Vector3.Zero, V(actor.GetOrDefault("TriggerSize", new FVector(16, 32, 16))), InWorld(trigger));
        parts.Add(part);
        return partIndex[key] = parts.Count - 1;
    }

    // Where the logic of an actor puts a piece when the round begins, when it is not where the file says: the slabs of Lotus are kept far below, where
    // their light was made.
    static FVector? Started(USceneComponent c) =>
        c.Name == "DoorPiece1" && c.Outer?.Load()?.ExportType == "Drawbridge_C" ? new FVector(0, 0, 100) : null;

    // The covers of the doors of Summit have a sequence that only shows some of their pieces at its end, with the door already down.
    static bool StartsHidden(UObject? owner, USceneComponent c) {
        if (owner?.GetOrDefault<FPackageIndex?>("ActorSequence")?.Load()?.GetOrDefault<FPackageIndex?>("Sequence")?.Load()
            ?.GetOrDefault<FPackageIndex?>("MovieScene")?.Load() is not {} scene) return false;
        return scene.GetOrDefault<FStructFallback[]>("ObjectBindings", []).Where(b => b.GetOrDefault("BindingName", "") == c.Name)
            .SelectMany(b => b.GetOrDefault<FPackageIndex[]>("Tracks", [])).Select(t => t.Load()).Where(t => t?.ExportType == "MovieSceneVisibilityTrack")
            .SelectMany(t => t!.GetOrDefault<FPackageIndex[]>("Sections", [])).Select(s => s.Load()?.GetOrDefault<FStructFallback?>("BoolCurve"))
            .Any(q => q?.GetOrDefault<bool[]>("Values", []) is [false, ..]);
    }

    // Drawbridge: a slab of stone that turns half a lap at each use. DescentBox: one that falls when its trigger is shot.
    int SlabOf(UObject actor) {
        if (partIndex.TryGetValue(actor.Name, out var i)) return i;
        if (actor.GetOrDefault<FPackageIndex?>("RootComponent")?.Load<USceneComponent>() is not {} root) return -1;
        var world = InWorld(root);
        var part = new Part { Name = actor.Name, Door = true, At = Upright(world) };
        if (actor.ExportType == "Drawbridge_C") {
            part.Turns = -(float)actor.GetOrDefault("DoorOpen", new FRotator(0, -180, 0)).Yaw * MathF.PI / 180;
            part.Hinge = world.Translation;
            (part.OpenTime, part.CloseTime) = ((float)actor.GetOrDefault("DoorOpenTime", 10.0), (float)actor.GetOrDefault("DoorCloseTime", 10.0));
            part.Way = Sampled((actor.Class?.Load()?.Owner?.GetExports() ?? []).FirstOrDefault(e => e.ExportType == "CurveFloat"));
            (part.Starts, part.Ends) = ("Play_Jam_StoneDoor_Start_Rotate", "Play_Jam_StoneDoor_End");  // FXC_Drawbridge_DoorMoveLoop and _DoorFinishedMove
            (part.Closes, part.Closed) = (part.Starts, part.Ends);
        } else {
            var falls = actor.GetOrDefault("FallingOffset", new FVector(0, 0, -300));
            part.Opens = -new Vector3((float)falls.X, (float)falls.Y, (float)falls.Z);
            part.OpenTime = part.CloseTime = (float)actor.GetOrDefault("DoorCloseTime", 1.75);
            part.Way = Sampled(actor.GetOrDefault<FPackageIndex?>("DoorMovementCurve")?.Load());
            part.ClosedBy = actor.GetOrDefault<FPackageIndex?>("PlummetShootable")?.Name ?? "";
            part.Crushes = true;
            (part.Closes, part.Closed) = ("Play_Plummet_FireDoor_Start", "Play_Plummet_FireDoor_Slam");  // FXC_DescentBox_Movement
        }
        parts.Add(part);
        return partIndex[actor.Name] = parts.Count - 1;
    }

    // A curve of the game between 0 and 1, at equal pieces of its time.
    static float[] Sampled(UObject? curve) {
        const int pieces = 64;
        var keys = curve?.GetOrDefault<FStructFallback?>("FloatCurve")?.GetOrDefault<CUE4Parse.UE4.Objects.Engine.Curves.FRichCurveKey[]>("Keys", []) ?? [];
        if (keys.Length < 2) return [];
        var r = new float[pieces + 1];
        for (var k = 0; k <= pieces; k++) {
            var t = k / (float)pieces;
            var i = Math.Clamp(Array.FindLastIndex(keys, q => q.Time <= t), 0, keys.Length - 2);
            var (a, b) = (keys[i], keys[i + 1]);
            var (wide, x) = (b.Time - a.Time, Math.Clamp((t - a.Time) / (b.Time - a.Time), 0, 1));
            r[k] = a.InterpMode == CUE4Parse.UE4.Objects.Engine.Curves.ERichCurveInterpMode.RCIM_Linear ? a.Value + (b.Value - a.Value) * x
                : (2 * x * x * x - 3 * x * x + 1) * a.Value + (x * x * x - 2 * x * x + x) * wide * a.LeaveTangent + (3 * x * x - 2 * x * x * x) * b.Value + (x * x * x - x * x) * wide * b.ArriveTangent;
        }
        return r;
    }

    // From the map to the cube of two units that this box becomes.
    static Matrix4x4? ToCube(Vector3 center, Vector3 half, Matrix4x4 at) =>
        Matrix4x4.Invert(Matrix4x4.CreateScale(half) * Matrix4x4.CreateTranslation(center) * at, out var r) ? r : null;

    // Between the closed leaves: who stands there does not let them close.
    Matrix4x4? Doorway(Part p) {
        if (!Matrix4x4.Invert(p.Frame, out var back)) return null;
        var all = parts.Where(q => q.Group == p.Group).SelectMany(q => q.Faces).Select(v => Vector3.Transform(v, back)).ToArray();
        if (all.Length == 0) return null;
        var (lo, hi) = (all.Aggregate(Vector3.Min), all.Aggregate(Vector3.Max));
        return ToCube((lo + hi) / 2, (hi - lo) / 2, p.Frame);
    }

    // Without the size: particles do not grow with what bursts.
    static Matrix4x4 Upright(Matrix4x4 m) {
        for (var i = 0; i < 3; i++) {
            var row = Vector3.Normalize(new Vector3(m[i, 0], m[i, 1], m[i, 2]));
            (m[i, 0], m[i, 1], m[i, 2]) = (row.X, row.Y, row.Z);
        }
        return m;
    }

    // How a piece follows the life of its part. Glows: the door that rolls and the plates (Emissive Mult of their materials). Paints: with the numbers
    // the logic gives its program. Stays: it is still there when the part is broken.
    [Flags]
    enum Life { None, Glows = 1, Stays = 2, Paints = 4 }

    static Life LifeOf(USceneComponent c) => c.Outer?.Load()?.ExportType switch {
        "WindowShield_C" => c.Name == "DoorPiece1" ? Life.Glows : Life.None,
        "RespawningWallPlate_C" => c.Name == "GameObjectMesh" ? Life.Glows : Life.None,
        "RespawningPlummetShootable_C" => c.Name == "GameObjectMesh" ? Life.Stays | Life.Paints : Life.None,  // only its cover goes away
        _ => Life.None,
    };

    // The wires from the trigger to the door of Summit are actors apart, that do not stop anything nor take its life.
    readonly Dictionary<string, int> wires = [];
    UObject? lifeColor;  // DamageColorCurve

    void ReadWires(List<UObject> level) {
        foreach (var o in level.Where(o => o.ExportType == "RespawningPlummetShootable_C"))
            if (o.GetOrDefault<FPackageIndex?>("RootComponent")?.Load<USceneComponent>() is {} root && PartOf(root) is var part and >= 0) {
                foreach (var w in o.GetOrDefault<FPackageIndex[]>("Wires", [])) wires[w.Name] = part;
                lifeColor ??= (o.Class?.Load() as CUE4Parse.UE4.Objects.Engine.UBlueprintGeneratedClass)?.ClassDefaultObject.Load()?.GetOrDefault<FPackageIndex?>("DamageColorCurve")?.Load();
                if (lifeColor == null) Ignore("color of a life that was not read");
            }
    }

    int Of(USceneComponent c, out Life life) {
        life = LifeOf(c);
        if (c.Outer?.Load() is not {} actor || !wires.TryGetValue(actor.Name, out var part)) return PartOf(c);
        life = Life.Stays | Life.Paints;
        return part;
    }

    FLinearColor LifeColor(float life) {
        float At(int i) => lifeColor?.Properties.FirstOrDefault(q => q.Name.Text == "FloatCurves" && q.ArrayIndex == i) is {} c
            ? Lines.Curve(Lines.Keys(c.Tag?.GenericValue), life) : 0;
        return new(At(0), At(1), At(2), 1);
    }

    // Each piece with numbers of its own, or with those of a life, has its own copy of the material.
    void OwnPrograms(List<Material> allReady) {
        const int steps = 40;
        for (var i = 0; i < pieces.Count; i++) {
            var p = pieces[i];
            for (var k = 0; k < p.Materials.Length; k++) {
                if (programs[p.Materials[k]] is not {} program) continue;
                var paints = p.Life.HasFlag(Life.Paints);
                if (!paints && (program.Own < 0 || p.Own == null)) continue;
                float[] Numbers(float life) {
                    var r = (float[])program.Numbers.Clone();
                    var color = LifeColor(life);
                    if (paints && program.Own < 0)
                        program.Rebuild!(new() { ["Active"] = 1, ["Health"] = life }, new() { ["Emissive Mult"] = life > 0 ? color : new(0, 0, 0, 1) }).CopyTo(r, 0);
                    if (program.Own < 0) return r;
                    for (var n = 0; n < Math.Min(12, p.Own?.Length ?? 0); n++) r[program.Own + n] = p.Own![n];
                    if (paints)  // UpdateWiresState
                        foreach (var (n, x) in new[] { (0, -1f), (1, color.R), (2, color.G), (3, color.B), (5, life), (9, 1f) }) r[program.Own + n] = x;
                    return r;
                }
                materials.Add(materials[p.Materials[k]]);
                allReady.Add(allReady[p.Materials[k]]);
                programs.Add(program with { Numbers = Numbers(1), Since = paints ? program.Own : -1,
                    Lives = paints ? [.. Enumerable.Range(0, steps + 1).Select(s => Numbers(s / (float)steps))] : [] });
                p.Materials[k] = materials.Count - 1;
            }
        }
    }

    // The lamp of a switch is in its box, and the lever is a model with one bone.
    void SwitchPiece(USceneComponent c, int piece) {
        if (c.Outer?.Load() is not {} actor || !IsSwitch(actor)) return;
        ReadSwitch(actor);
        foreach (var s in parts.SelectMany(p => p.Switches).Where(s => s.Name == actor.Name)) s.Lamp = piece;
    }

    void ReadLever(USceneComponent c) {
        if (c.Outer?.Load() is not {} actor || !IsSwitch(actor)
            || c.GetOrDefault<FPackageIndex?>("SkeletalMesh")?.Load<USkeletalMesh>() is not {} mesh
            || c.GetOrDefault<FStructFallback?>("AnimationData")?.GetOrDefault<FPackageIndex?>("AnimToPlay")?.Load<UAnimSequence>() is not {} turn
            || Weapon.TurningProp(game, mesh, turn) is not {} prop) return;
        ReadSwitch(actor);
        var name = mesh.GetPathName();
        if (!meshIndex.TryGetValue(name, out var i)) {
            meshes.Add(new Mesh { Name = name, Pos = prop.Pos, Nor = prop.Nor, Uv = prop.Uv, LightUv = new Vector2[prop.Uv.Length], Colors = -1,
                Idx = prop.Idx, Sections = [.. prop.Sections.Select(s => new Section(s.Material, s.Start, s.Total))], Materials = prop.Materials });
            meshIndex[name] = i = meshes.Count - 1;
        }
        var world = InWorld(c);
        foreach (var s in parts.SelectMany(p => p.Switches).Where(s => s.Name == actor.Name)) {
            s.Lever = pieces.Count;
            s.Pivot = Vector3.Transform(prop.Pivot, world);
            s.Axis = Vector3.Normalize(Vector3.TransformNormal(prop.Axis, world));
            s.Angle = prop.Angle;
            s.LeverTime = prop.Seconds;
        }
        pieces.Add(new Piece(i, world, [.. prop.Materials.Select(Material)], -1, null, Vector4.Zero, new Vector4[4], null, new byte[prop.Materials.Length]));
    }

    static bool IsSwitch(UObject actor) => actor.ExportType.StartsWith("Switch_BlackMarket") || actor.ExportType == "Switch_HiddenTemple_C";

    // The switches point to the doors they open.
    void ReadSwitch(UObject actor) {
        if (!IsSwitch(actor) || parts.Any(p => p.Switches.Any(s => s.Name == actor.Name))) return;
        var temple = actor.ExportType == "Switch_HiddenTemple_C";
        foreach (var target in actor.GetOrDefault<FPackageIndex[]>("InteractableObjects", []))
            if (target.Load() is {} door && door.GetOrDefault<FPackageIndex?>("RootComponent")?.Load<USceneComponent>() is {} root && PartOf(root) is var i and >= 0
                && actor.GetOrDefault<FPackageIndex?>("RootComponent")?.Load<USceneComponent>() is {} place) {
                parts[i].Switches.Add(new() { Name = actor.Name, At = InWorld(place), Reach = temple ? 135 : 200, Counts = !temple, Gem = temple });
                parts[i].Wait = (float)actor.GetOrDefault("TimeBetweenPresses", temple ? 10.1 : 5.0);
            }
    }

    // How many; each: name, movement, times, life, breaks on touch, if it is a door, its switches (the place, the pieces of the lamp and of the lever, how the lever
    // turns, its reach, whether it counts and has a gem), how much it turns and around where, its way, the part that closes it, whether it crushes, where its particles come out, effect and sounds by name, whether it opens by itself (then where somebody has to be, its doorway and times), its pieces (and
    // how each follows its life), its triangles with who they stop and their surface. Then the sounds, as in the weapons, each voice with its volume by distance.
    void SaveParts(BinaryWriter w) {
        void Text(string s) {
            var b = Encoding.UTF8.GetBytes(s);
            w.Write(b.Length);
            w.Write(b);
        }
        void V3(Vector3 v) {
            w.Write(v.X);
            w.Write(v.Y);
            w.Write(v.Z);
        }
        void M(Matrix4x4 m) {
            for (var l = 0; l < 4; l++)
                for (var c = 0; c < 4; c++) w.Write(m[l, c]);
        }
        w.Write(parts.Count);
        for (var i = 0; i < parts.Count; i++) {
            var p = parts[i];
            Text(p.Name);
            V3(p.Opens);
            foreach (var x in new[] { p.OpenTime, p.CloseTime, p.Wait, p.Life }) w.Write(x);
            w.Write(p.Touch ? 1 : 0);
            w.Write(p.Door ? 1 : 0);
            w.Write(p.Switches.Count);
            foreach (var s in p.Switches) {
                M(s.At);
                w.Write(s.Lamp);
                w.Write(s.Lever);
                V3(s.Pivot);
                V3(s.Axis);
                w.Write(s.Angle);
                w.Write(s.LeverTime);
                w.Write(s.Reach);
                w.Write(s.Counts ? 1 : 0);
                w.Write(s.Gem ? 1 : 0);
            }
            w.Write(p.Turns);
            V3(p.Hinge);
            w.Write(p.Way.Length);
            foreach (var x in p.Way) w.Write(x);
            w.Write(p.ClosedBy != "" ? parts.FindIndex(q => q.Name == p.ClosedBy) : -1);
            w.Write(p.Crushes ? 1 : 0);
            M(p.At);
            foreach (var s in new[] { p.Effect, p.Breaks, p.Starts, p.Ends, p.Closes, p.Closed }) Text(s);
            var doorway = p.Near == null ? null : Doorway(p);
            w.Write(doorway == null ? 0 : 1);
            if (doorway is {} between) {
                foreach (var z in new[] { p.Near!.Value, between }) {
                    for (var k = 0; k < 3; k++) V3(new(z[0, k], z[1, k], z[2, k]));
                    V3(z.Translation);
                }
                foreach (var x in new[] { p.Stays, p.Rests, p.Curve }) w.Write(x);
            }
            var own = Enumerable.Range(0, pieces.Count).Where(k => pieces[k].Part == i).ToArray();
            w.Write(own.Length);
            foreach (var k in own) {
                w.Write(k);
                w.Write((int)pieces[k].Life);
            }
            w.Write(p.Who.Count);
            foreach (var v in p.Faces) V3(v);
            foreach (var (who, surface) in p.Who) {
                w.Write(who);
                w.Write(surface);
            }
        }
        Weapon.SaveSounds(game, w, [.. parts.SelectMany(p => new[] { p.Breaks, p.Starts, p.Ends, p.Closes, p.Closed }).Where(s => s != "").Distinct()], true);
    }
}
