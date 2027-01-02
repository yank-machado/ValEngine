using System.Numerics;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Component;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.UObject;

// The ropes one climbs or slides along (BP_RopeAscender), and the place where whoever falls into the void starts to hear the wind
// (Aud_KillPlaneFalling).
sealed partial class Map {
    const int RopeSteps = 32;  // points written for each stretch of a rope

    sealed record Rope(List<Vector3> Points, Vector3 Up, Vector3 Plane, float[] Numbers, bool Automatic, Matrix4x4 Around, string Visual);

    readonly List<Rope> ropes = [];
    readonly List<(Matrix4x4 Around, float Floor)> winds = [];
    readonly Dictionary<string, int> pieceOfActor = [];  // by sublevel and actor

    void ReadRope(UObject actor) {
        USceneComponent? Own(string name) => actor.GetOrDefault<FPackageIndex?>(name)?.Load<USceneComponent>();
        if (actor.ExportType == "Aud_KillPlaneFalling_C") {
            if (Own("TrackerVolume") is {} place) winds.Add((Box(place), actor.GetOrDefault("KillPlaneWorldHeight", -6000f)));
            return;
        }
        if (!actor.ExportType.StartsWith("BP_RopeAscender") || Own("Spline") is not {} spline || Own("UsableVolume") is not {} volume
            || Own("MovementThresholdPlane") is not {} plane) return;
        var ends = spline.GetOrDefault<FStructFallback?>("SplineCurves")?.GetOrDefault<FStructFallback?>("Position")
            ?.GetOrDefault<FStructFallback[]>("Points", []) ?? [];
        if (ends.Length < 2) return;
        var world = InWorld(spline);
        Vector3 At(FStructFallback p, string what, bool way) {
            var v = p.GetOrDefault(what, FVector.ZeroVector);
            var q = new Vector3((float)v.X, (float)v.Y, (float)v.Z);
            return way ? Vector3.TransformNormal(q, world) : Vector3.Transform(q, world);
        }
        var points = new List<Vector3>();
        for (var k = 0; k + 1 < ends.Length; k++) {
            var (a, b) = (At(ends[k], "OutVal", false), At(ends[k + 1], "OutVal", false));
            var (leaves, arrives) = (At(ends[k], "LeaveTangent", true), At(ends[k + 1], "ArriveTangent", true));
            for (var i = points.Count == 0 ? 0 : 1; i <= RopeSteps; i++) {
                float t = i / (float)RopeSteps, t2 = t * t, t3 = t2 * t;
                points.Add((2 * t3 - 3 * t2 + 1) * a + (t3 - 2 * t2 + t) * leaves + (t3 - t2) * arrives + (3 * t2 - 2 * t3) * b);
            }
        }
        var own = Stats.Inheritance(actor);
        float N(string name) => Stats.Num(own, name, 0);
        var path = actor.GetOrDefault("RopeVisualActor", default(FSoftObjectPath));
        ropes.Add(new(points, Vector3.Normalize(Vector3.TransformNormal(Vector3.UnitZ, world)),
            UpOf(plane),
            [N("RunSpeed"), N("WalkSpeed"), N("AccelerationForce"), N("BrakingForce"), N("LateralForce"), N("MinimumAttachTime"), N("MinimumDetachTime")],
            actor.GetOrDefault("AutoZipline", false), Box(volume),
            path.AssetPathName.Text.Split('.')[^1] + "." + path.SubPathString.Split('.')[^1]));
    }

    // The turns only: a scale would bend it (GetUpVector).
    static Vector3 UpOf(USceneComponent c) {
        var up = new FVector(0, 0, 1);
        for (USceneComponent? a = c; a != null; a = a.TryGetValue(out FPackageIndex parent, "AttachParent") ? parent.Load<USceneComponent>() : null)
            up = a.GetOrDefault("RelativeRotation", FRotator.ZeroRotator).RotateVector(up);
        return new((float)up.X, (float)up.Y, (float)up.Z);
    }

    // From the world to a box where each side goes from -1 to 1.
    static Matrix4x4 Box(USceneComponent c) {
        var half = c.GetOrDefault("BoxExtent", new FVector(32, 32, 32));
        return Matrix4x4.Invert(Matrix4x4.CreateScale((float)half.X, (float)half.Y, (float)half.Z) * InWorld(c), out var around) ? around : default;
    }

    // How many ropes; each: its points, one stretch every RopeSteps; the up of the line and of the plane that says which way is which;
    // speeds, forces and times; if it goes by itself; the box where one can hold it; its piece. Then where the wind is heard: the box and
    // the height it counts from. Then the sounds of both.
    void SaveRopes(BinaryWriter w) {
        void V3(Vector3 v) {
            w.Write(v.X);
            w.Write(v.Y);
            w.Write(v.Z);
        }
        void Around(Matrix4x4 m) {
            V3(new(m.M11, m.M21, m.M31));
            V3(new(m.M12, m.M22, m.M32));
            V3(new(m.M13, m.M23, m.M33));
            V3(new(m.M41, m.M42, m.M43));
        }
        w.Write(ropes.Count);
        foreach (var r in ropes) {
            w.Write(r.Points.Count);
            foreach (var p in r.Points) V3(p);
            V3(r.Up);
            V3(r.Plane);
            foreach (var x in r.Numbers) w.Write(x);
            w.Write(r.Automatic ? 1 : 0);
            Around(r.Around);
            var piece = pieceOfActor.GetValueOrDefault(r.Visual, -1);
            w.Write(piece);
            if (piece < 0) Log.Step("Notice", $"rope without its model: {r.Visual}");
        }
        w.Write(winds.Count);
        foreach (var (around, floor) in winds) {
            Around(around);
            w.Write(floor);
        }
        var sounds = new List<string>();
        if (ropes.Count > 0) sounds.AddRange(["Play_MVT_Ascender_Attach", "Play_MVT_Ascender_Detach", "Play_MVT_Ascender_Loop_Up", "Play_MVT_Ascender_Loop_Down"]);
        if (winds.Count > 0) sounds.AddRange(["Play_Char_Global_KillPlaneFalling_Lp", "Play_Char_Global_KillPlaneFalling_Death"]);
        Weapon.SaveSounds(game, w, sounds);
        if (ropes.Count + winds.Count > 0) Log.Step("Ropes", $"{ropes.Count}, {winds.Count} places to fall with sound");
    }
}
