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

// Study commands: show what is inside the files.
sealed partial class Weapon {
    // Study: which bone holds each island of the model (points linked to each other), with its size and material.
    public void Weights(string path) {
        var m = Open(path);
        var lod = m.Mesh.LODModels!.First(l => !l.SkipLod);
        var vb = lod.VertexBufferGPUSkin;
        FSkelMeshVertexBase[] v = vb.VertsFloat.Length > 0 ? vb.VertsFloat : vb.VertsHalf;
        var idx = lod.Indices!.Buffer!;
        var joined = Enumerable.Range(0, v.Length).ToArray();
        int Root(int a) {
            while (joined[a] != a) a = joined[a] = joined[joined[a]];
            return a;
        }
        var same = new Dictionary<(float, float, float), int>();
        for (var i = 0; i < v.Length; i++) {
            var k = ((float)v[i].Pos.X, (float)v[i].Pos.Y, (float)v[i].Pos.Z);
            if (same.TryGetValue(k, out var j)) joined[Root(i)] = Root(j);
            else same[k] = i;
        }
        for (var i = 0; i + 2 < idx.Length; i += 3) {
            joined[Root((int)idx[i])] = Root((int)idx[i + 1]);
            joined[Root((int)idx[i + 2])] = Root((int)idx[i + 1]);
        }
        var sec = new int[v.Length];
        for (var s = 0; s < lod.Sections.Length; s++)
            for (var k = 0; k < lod.Sections[s].NumVertices; k++) sec[lod.Sections[s].BaseVertexIndex + k] = s;
        foreach (var g in Enumerable.Range(0, v.Length).GroupBy(Root).OrderByDescending(g => g.Count())) {
            var p = g.Select(i => new Vector3((float)v[i].Pos.X, (float)v[i].Pos.Y, (float)v[i].Pos.Z)).ToArray();
            var a = p.Aggregate(Vector3.Min);
            var b = p.Aggregate(Vector3.Max);
            var os = g.SelectMany(i => Enumerable.Range(0, v[i].Infs!.BoneIndex.Length).Where(k => v[i].Infs!.BoneWeight[k] > 0)
                .Select(k => (O: m.Bones[lod.Sections[sec[i]].BoneMap[v[i].Infs!.BoneIndex[k]]],
                W: (float)v[i].Infs!.BoneWeight[k]))).GroupBy(x => x.O).Select(x => (x.Key, W: x.Sum(y => y.W)))
                .OrderByDescending(x => x.W).ToArray();
            var sum = os.Sum(x => x.W);
            Console.WriteLine(
                $"{g.Count(),6} points part {sec[g.First()]} center {(a + b) / 2:0.0} size {b - a:0.0} bones {string.Join(" ", os.Take(4).Select(x => $"{x.Key}={x.W / sum:0.00}"))}");
        }
    }

    public void Bones(string mesh, IEnumerable<string> anims) {
        var m = Open(mesh);
        var sk = game.LoadPackage(mesh).GetExports().OfType<USkeletalMesh>().First();
        var r = sk.ReferenceSkeleton;
        Console.WriteLine("== " + m.Name + " skeleton " + sk.Skeleton.Name);
        for (var k = 0; k < r.FinalRefBoneInfo.Length; k++)
            Console.WriteLine(
                $"  {r.FinalRefBoneInfo[k].Name} parent {r.FinalRefBoneInfo[k].ParentIndex} {r.FinalRefBonePose[k].Rotation} em {r.FinalRefBonePose[k].Translation}");
        foreach (var a in anims)
            if (game.LoadPackage(a).GetExports().OfType<UAnimSequence>().FirstOrDefault() is {} an) {
                var (q, ad, dur) = Animate(an, m);
                Console.WriteLine($"  {an.Name} {q.Length} frames sum={ad} {dur}s");
                if (Environment.GetEnvironmentVariable("EXTRACTOR_BONE") is {} only) {
                    var k = Array.IndexOf(m.Bones, only);
                    if (k >= 0)
                        for (var f = 0; f < q.Length; f += int.TryParse(Environment.GetEnvironmentVariable("EXTRACTOR_STEP"),
                            out var ps) ? ps : 3)
                            Console.WriteLine(
                                $"    {f / 60.0:0.00}s {only} t {q[f][k].T.X:0.00} {q[f][k].T.Y:0.00} {q[f][k].T.Z:0.00} r {q[f][k].R.X:0.000} {q[f][k].R.Y:0.000} {q[f][k].R.Z:0.000} {q[f][k].R.W:0.000} esc {q[f][k].S.X:0.00} {q[f][k].S.Y:0.00} {q[f][k].S.Z:0.00}");
                    continue;
                }
                if (q.Length > 0)
                    for (var k = 0; k < m.Bones.Length; k++)
                        Console.WriteLine(
                            $"    {m.Bones[k]} {q[0][k]} | {q[^1][k]} rotates until {q.Max(z => 2 * MathF.Acos(Math.Clamp(MathF.Abs(Quaternion.Dot(z[k].R, q[0][k].R)), 0, 1)) * 57.3f):0.0} degrees");
            }
    }

    // Study: what the montage declares (segments, start, speed, blends).
    public bool Montages;

    void ShowMontage(string name, int mod, string file) {
        var m = Montage(game.LoadPackage(file));
        if (m == null) return;
        string T(FStructFallback? f) => f == null ? "-" : string.Join(",",
            f.Properties.Select(p => p.Name.Text + "=" + (p.Tag?.GenericValue is FScriptStruct { StructType: FStructFallback g }
            ? "{" + T(g) + "}" : p.Tag?.GenericValue is FPackageIndex i ? i.Name : p.Tag?.GenericValue)));
        Console.WriteLine(
            $"MONT\t{Brief(category[0].Owner!.Name)}\t{name}\t{mod}\t{Brief(file)}\tescala {m.GetOrDefault("RateScale", 1f)}\tentra {T(m.GetOrDefault<FStructFallback>("BlendIn"))}\tsai {T(m.GetOrDefault<FStructFallback>("BlendOut"))} trigger {m.GetOrDefault("BlendOutTriggerTime", -1f)}");
        foreach (var t in m.GetOrDefault<FStructFallback[]>("SlotAnimTracks", []))
            foreach (var s in t.GetOrDefault<FStructFallback>("AnimTrack")?.GetOrDefault<FStructFallback[]>("AnimSegments", [])
                ?? []) {
                var a = s.GetOrDefault<FPackageIndex>("AnimReference")?.Load<UAnimSequence>();
                Console.WriteLine(
                    $"  SEGMENT {t.GetOrDefault<FName>("SlotName")}\t{T(s)}\tdura {a?.SequenceLength:0.000} scale {a?.RateScale} sum {a?.AdditiveAnimType}");
            }
        foreach (var n in m.GetOrDefault<FStructFallback[]>("Notifies", [])) {
            var no = n.GetOrDefault<FPackageIndex>("NotifyStateClass") is { IsNull: false } e ? e
                : n.GetOrDefault<FPackageIndex>("Notify");
            var ob = no?.Load();
            Console.WriteLine(
                $"  NOTIFY {n.GetOrDefault<float>("LinkValue"):0.000}+{n.GetOrDefault<float>("Duration"):0.000} {ob?.ExportType ?? n.GetOrDefault<FName>("NotifyName").Text} {string.Join(",", ob?.Properties.Select(p => p.Name.Text + "=" + (p.Tag?.GenericValue is FPackageIndex i ? i.Name : p.Tag?.GenericValue)) ?? [])}");
        }
        foreach (var c in m.GetOrDefault<FStructFallback[]>("CompositeSections", []))
            Console.WriteLine(
                $"  PART {c.GetOrDefault<FName>("SectionName")} -> {c.GetOrDefault<FName>("NextSectionName")} em {c.GetOrDefault<float>("LinkValue"):0.000}");
    }

    // Study: bones that the animation program of each weapon moves by itself.
    public static void ShowMoves(DefaultFileProvider game) {
        foreach (var k in game.Files.Keys.Where(k => k.Contains("/Equippables/") && k.EndsWith(".uasset")
            && (k.Contains("AnimBlueprint") || k.Contains("_ABP") || k.Contains("ABP_") || k.Contains("AnimBP"))).Order())
            try {
                foreach (var e in game.LoadPackage(k[..^7]).GetExports().Where(e => e.Name.StartsWith("Default__")))
                    foreach (var p in e.Properties.Where(p => p.Name.Text.Contains("ModifyBone")))
                        Console.WriteLine($"{Brief(k[..^7])} {p.Name.Text}: " + string.Join("; ",
                            ((p.Tag?.GenericValue as FScriptStruct)?.StructType as FStructFallback)?.Properties.Select(x =>
                            $"{x.Name.Text}={(x.Tag?.GenericValue is FScriptStruct { StructType: FStructFallback f } ? string.Join(",", f.Properties.Select(y => y.Tag?.GenericValue)) : x.Tag?.GenericValue)}") ?? []));
            } catch (Exception e) { Console.WriteLine($"{k}: {e.Message}"); }
    }

    // Study: how the first bones of each model whose path has this text are turned at rest.
    public static void ShowRoots(DefaultFileProvider game, string text) {
        foreach (var k in game.Files.Keys.Where(k => k.EndsWith("_Skelmesh.uasset", StringComparison.OrdinalIgnoreCase)
            && k.Contains(text, StringComparison.OrdinalIgnoreCase)).Order())
            try {
                var r = game.LoadPackage(k[..^7]).GetExports().OfType<USkeletalMesh>().First().ReferenceSkeleton;
                Console.WriteLine($"{Brief(k[..^7])}: " + string.Join(" | ", r.FinalRefBoneInfo.Take(3).Select((b, i) => {
                    var q = r.FinalRefBonePose[i];
                    return $"{b.Name.Text} ({q.Rotation.X:0.00},{q.Rotation.Y:0.00},{q.Rotation.Z:0.00},{q.Rotation.W:0.00}) {q.Translation.X:0.0},{q.Translation.Y:0.0},{q.Translation.Z:0.0}";
                })));
            } catch (Exception e) { Console.WriteLine($"{k}: {e.Message}"); }
    }

    // Study: position of some bones, in model space, along the animation.
    public void ShowHeights(string model, string[] files) {
        var m = Open(model);
        foreach (var file in files) {
            var (q, ad, _) = Animate(game.LoadPackage(file).GetExports().OfType<UAnimSequence>().First(), m);
            for (var i = 0; i < m.Bones.Length && Environment.GetEnvironmentVariable("EXTRACTOR_AXES") != null; i++)
                Console.WriteLine($"  {m.Bones[i],-16} of {(m.Parents[i] < 0 ? "-" : m.Bones[m.Parents[i]]),-16} rest {m.Base[i].T:0.00} {m.Base[i].R:0.00} now {q[0][i].T:0.00} {q[0][i].R:0.00} {q[0][i].S:0.00}");
            Console.WriteLine($"{file.Split((char)47)[^1]} sum {ad}: " + string.Join(" ",
                new[] { "Root", "Splitter", "Pelvis", "Spine1", "Neck", "Head", "L_Foot", "R_Foot", "L_Toe",
                "R_Toe" }.Select(o => (o, i: Array.IndexOf(m.Bones, o))).Where(x => x.i >= 0).Select(x => {
                var g = Global(m, q[0], x.i).Translation;
                return $"{x.o}({g.X:0.0},{g.Y:0.0},{g.Z:0.0})";
            })));
        }
    }

    public void ShowBones(string file, bool withArms, params string[] whichOnes) {
        var m = withArms ? Open(AgentArms)
            : Open(Environment.GetEnvironmentVariable("EXTRACTOR_MODEL")
                ?? Stats.Package(Stats.Value(Stats.Inner(category, "WeaponMesh1P"), "SkeletalMesh"))!);
        var a = game.LoadPackage(file).GetExports().OfType<UAnimSequence>().First();
        var sk = a.Skeleton.Load<USkeleton>()!;
        var bones = sk.ReferenceSkeleton.FinalRefBoneInfo;
        var withTrack = a.GetTrackMap().Select(t => bones[t.BoneTreeIndex].Name.Text).ToHashSet();
        var (q, ad, dur) = Animate(a, m);
        Console.WriteLine(
            $"== {a.Name} {q.Length} frames {dur:0.000}s sum {ad} codec {a.CompressedDataStructure?.GetType().Name} skeleton {sk.Name} bones of model {m.Bones.Length}; tracks outside of model: {string.Join(' ', withTrack.Except(m.Bones))}; curves {string.Join(' ', a.CompressedCurveNames?.Select(c => c.ToString()) ?? [])}");
        foreach (var o in whichOnes.Length > 0 ? whichOnes : m.Bones) {
            var i = Array.IndexOf(m.Bones, o);
            if (i < 0) continue;
            var k = Array.FindIndex(bones, b => b.Name.Text == o);
            var parent = m.Parents[i] < 0 ? "-" : m.Bones[m.Parents[i]];
            if (Environment.GetEnvironmentVariable("EXTRACTOR_AXES") != null) {
                for (var t = 0f; t <= dur + .01f; t += float.TryParse(Environment.GetEnvironmentVariable("EXTRACTOR_AXES"),
                    System.Globalization.CultureInfo.InvariantCulture, out var step) && step is > 0 and < 1 ? step : .1f) {
                    var g = Global(m, q[Math.Min(q.Length - 1, (int)MathF.Round(t / dur * (q.Length - 1)))], i);
                    Console.WriteLine(
                        $"  {o} {t:0.000}s pos ({g.M41:0.00},{g.M42:0.00},{g.M43:0.00}) X ({g.M11:0.00},{g.M12:0.00},{g.M13:0.00}) Y ({g.M21:0.00},{g.M22:0.00},{g.M23:0.00}) Z ({g.M31:0.00},{g.M32:0.00},{g.M33:0.00}) own {q[Math.Min(q.Length - 1, (int)MathF.Round(t / dur * (q.Length - 1)))][i].T:0.0}");
                }
                continue;
            }
            Console.WriteLine(
                $"{o,-22} parent {parent,-18} track {(withTrack.Contains(o) ? 1 : 0)} mode {(k >= 0 ? sk.BoneTree[k] : "?")} base {m.Base[i].T:0.0} {m.Base[i].R:0.00} first {q[0][i].R:0.00} skeleton {(k >= 0 ? P(sk.ReferenceSkeleton.FinalRefBonePose[k]).T : default):0.0} | "
                + string.Join(" ", Enumerable.Range(0, 7).Select(x => {
                var g = Global(m, q[(q.Length - 1) * x / 6], i).Translation;
                return $"({g.X:0},{g.Y:0},{g.Z:0})";
            })));
        }
    }

    public void ShowState(string part) {
        foreach (var o in Stats.Component(category, part))
            Console.WriteLine(
                $"STATE\t{Brief(category[0].Owner!.Name)}\t{o.Owner?.Name}\t{Newtonsoft.Json.JsonConvert.SerializeObject(o.Properties)}");
    }
}
