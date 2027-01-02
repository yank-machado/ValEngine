using System.Numerics;
using System.Text.RegularExpressions;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Component;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.PhysicsEngine;
using CUE4Parse.UE4.Objects.UObject;

// What a map sounds like with nobody in it: the tone of each room and what sounds in one place, like water, wind and machines.
sealed partial class Map {
    sealed record Room(string Event, float Priority, List<Vector4> Sides);  // a point is inside when it is behind all of them
    // Reach: AttenuationScalingFactor. Rounds: the only ones of a match it sounds in; none: it sounds the whole time. Delay: seconds after the round begins
    sealed record Emitter(string Event, float Reach, List<Vector3> Places, float Delay = 0, int[]? Rounds = null);
    readonly List<Room> rooms = [];
    readonly List<Emitter> emitters = [];

    void ReadAmbience() {
        var levels = new Regex($"/Maps/{code}/{code}_(Audio|Audio_Spatial|Sound)\\.umap$", RegexOptions.IgnoreCase);
        foreach (var file in game.Files.Keys.Where(k => levels.IsMatch(k)).Order().ToList())
            foreach (var o in game.LoadPackage("/Game" + file[(file.IndexOf("/Content/") + 8)..^5]).GetExports()) {
                static string Event(UObject o, string field) => Stats.Package(Stats.Value(Stats.Inheritance(o), field)) is {} p
                    ? p[(p.LastIndexOf('/') + 1)..].Split('.')[0] : "";
                if (o.ExportType == "AkRoomComponent") {
                    if (Event(o, "AkAudioEvent") is { Length: > 0 } tone && o.GetOrDefault("AutoPost", false)
                        && o.GetOrDefault<FPackageIndex?>("AttachParent")?.Load<USceneComponent>() is {} brush) {
                        var sides = Sides(brush);
                        if (sides.Count > 0) rooms.Add(new(tone, o.GetOrDefault("Priority", 0f), sides));
                    }
                } else if (o.ExportType == "AkComponent" && o.Outer?.Load()?.ExportType == "AkAmbientSound" && o is USceneComponent c) {
                    if (Event(o, "AkAudioEvent") is { Length: > 0 } e)
                        emitters.Add(new(e, o.GetOrDefault("AttenuationScalingFactor", 1f), [InWorld(c).Translation]));
                } else if (o.ExportType == "AmbientMultiPositionSplineActor_C") {
                    var places = o.GetOrDefault<FStructFallback[]>("Positions", []).Select(p => p.GetOrDefault("Translation", FVector.ZeroVector))
                        .Concat(o.GetOrDefault<FTransform[]>("Positions", []).Select(p => p.Translation))
                        .Select(p => new Vector3((float)p.X, (float)p.Y, (float)p.Z)).ToList();
                    if (Event(o, "AudioEvent") is { Length: > 0 } e && places.Count > 0) emitters.Add(new(e, 1, places));
                } else if (o.ExportType.StartsWith("Ambient") && !o.ExportType.Contains("_Position_")) {
                    // AmbientAudio, IsValidAmbTrigger: with no list, every round. Those of the buy phase have no place here
                    var all = Stats.Inheritance(o);
                    int[] rounds = Stats.Value(all, "RoundNumbers") switch {
                        UScriptArray q => [.. q.Properties.Select(x => Convert.ToInt32(x.GenericValue))], Array q => [.. q.Cast<object>().Select(Convert.ToInt32)], _ => [] };
                    if (rounds.Length == 0) rounds = [.. Enumerable.Range(1, 24)];
                    if (Stats.Value(all, "BuyPhaseOnly") is not true && o.ExportType.StartsWith("AmbientAudio_") && !o.ExportType.Contains("MultiPosition") && !o.ExportType.Contains("Spline")
                        && Event(o, "AudioEvent") is { Length: > 0 } e && o.GetOrDefault<FPackageIndex?>("RootComponent")?.Load<USceneComponent>() is {} root)
                        emitters.Add(new(e, 1, [InWorld(root).Translation], Convert.ToSingle(Stats.Value(all, "Delay") ?? 0f), rounds));
                    else Ignore("sound of the buy phase or that moves along a line");
                }
            }
    }

    static List<Vector4> Sides(USceneComponent brush) {
        var l = new List<Vector4>();
        if (brush.GetOrDefault<FPackageIndex?>("BrushBodySetup")?.Load() is not UBodySetup { AggGeom: {} g }) return l;
        var world = InWorld(brush);
        if (g.ConvexElems.FirstOrDefault() is not {} x) return l;
        var m = (x.Transform.Scale3D.X == 0 ? Matrix4x4.Identity : Matrix(x.Transform)) * world;
        var v = x.VertexData.Select(p => Vector3.Transform(new Vector3((float)p.X, (float)p.Y, (float)p.Z), m)).ToArray();
        var middle = v.Aggregate(Vector3.Zero, (a, b) => a + b) / Math.Max(1, v.Length);
        for (var i = 0; i + 2 < x.IndexData.Length; i += 3) {
            var (a, b, c) = (v[x.IndexData[i]], v[x.IndexData[i + 1]], v[x.IndexData[i + 2]]);
            var n = Vector3.Cross(b - a, c - a);
            if (n.LengthSquared() < 1e-3f) continue;
            n = Vector3.Normalize(n);
            if (Vector3.Dot(n, middle - a) > 0) n = -n;
            var side = new Vector4(n, Vector3.Dot(n, a));
            if (!l.Any(s => Vector4.DistanceSquared(s, side) < .01f)) l.Add(side);
        }
        return l;
    }

    // Next to the map, in a file of its own: the waves, each one once; the sounds, with their voices; the rooms; the places.
    public void SaveAmbience(string map) {
        ReadAmbience();
        var names = rooms.Select(r => r.Event).Concat(emitters.Select(e => e.Event)).Distinct().ToList();
        var reader = new Sounds(game) { Enemy = true, Ambient = true };
        var voices = names.Select(n => reader.Voices(n).Where(v => v.Db > -60).ToList()).ToList();
        var waves = voices.SelectMany(l => l).SelectMany(v => v.Variants).Distinct(ReferenceEqualityComparer.Instance).Cast<Sounds.Variant>().ToList();
        var packed = waves.AsParallel().AsOrdered().Select(v => Adpcm.Pack(v.Pcm, v.Channels, v.Rate)).ToList();
        var output = Path.ChangeExtension(map, ".amb");
        using (var w = new BinaryWriter(new BufferedStream(File.Create(output + ".partial")))) {
            w.Write("TRN2"u8);
            w.Write(packed.Count);
            foreach (var (v, data) in waves.Zip(packed)) {
                w.Write(v.Channels);
                w.Write(Adpcm.Rate);
                w.Write(data.Length);
                w.Write(data);
            }
            w.Write(voices.Count);
            foreach (var l in voices) {
                w.Write(l.Count);
                foreach (var v in l) {
                    w.Write(MathF.Pow(10, v.Db / 20));
                    w.Write(v.CentMin);
                    w.Write(v.CentMax);
                    w.Write(v.Lag);
                    w.Write(v.Times == 0 && v.Recovery > 0 ? 1 : v.Gap >= 0 ? 2 : 0);  // around without end, again after a pause, or once
                    w.Write(Math.Max(0, v.Gap));
                    w.Write(Math.Max(0, v.Gap) + v.GapVaries);
                    w.Write(v.Variants.Count);
                    foreach (var x in v.Variants) w.Write(waves.FindIndex(q => ReferenceEquals(q, x)));
                    foreach (var g in v.Curve) w.Write(g);
                }
            }
            w.Write(rooms.Count);
            foreach (var r in rooms) {
                w.Write(names.IndexOf(r.Event));
                w.Write(r.Priority);
                w.Write(r.Sides.Count);
                foreach (var s in r.Sides) foreach (var n in new[] { s.X, s.Y, s.Z, s.W }) w.Write(n);
            }
            w.Write(emitters.Count);
            foreach (var e in emitters) {
                w.Write(names.IndexOf(e.Event));
                w.Write(e.Reach);
                w.Write(e.Delay);
                w.Write(e.Rounds?.Length ?? 0);
                foreach (var n in e.Rounds ?? []) w.Write(n);
                w.Write(e.Places.Count);
                foreach (var p in e.Places) foreach (var n in new[] { p.X, p.Y, p.Z }) w.Write(n);
            }
        }
        File.Move(output + ".partial", output, true);
        Versions.Done(output);
        Log.Step("Ambience", $"{rooms.Count} rooms, {emitters.Count} places, {names.Count} sounds, {waves.Count} waves, {new FileInfo(output).Length / 1e6:0.0} MB; without sound: {string.Join(' ', names.Where((_, i) => voices[i].Count == 0))}");
    }
}
