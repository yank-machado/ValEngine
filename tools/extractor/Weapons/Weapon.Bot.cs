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

// What every bot shares: the hidden bodies that the game animates, their hitboxes, the clips, the weapon in hand and the sounds. The
// look of each agent is in Weapon.Agents.cs.
sealed partial class Weapon {
    // "TRB8"; textures; materials; paints; stand-in model; the weapons, in the order of All (Weapon.BotGuns.cs);
    // skeleton (names, parents); two bodies (base pose of each bone); boxes (bone, region 0 body 1 head 2 leg, a, b, radius); clips (0 whole
    // 1 added in model space 2 added in bone space, duration, frames, bones it moves, and their poses for each body); names of the clips
    // (name, which one: weapons share many); sounds. The clips of a weapon have its name before theirs, and "Zoomed" when it is raised to
    // the eye.
    const string Tp = "/Game/Characters/_Core/3P/Anims/TP_Core_", Death = "/Game/Characters/_Core/Death/3P/Anims/TP_Core_Death_",
        CoreModels = "/Game/Characters/_Core/3P/Models/";

    // Every agent moves one of these two bodies, and its own model copies it bone by bone.
    static readonly string[] Bodies = [CoreModels + "TP_Core_NewBaseMesh_Skelmesh", CoreModels + "TP_Core_NewFemaleBase_Skelmesh"];

    // The clips, by the name they have in the game. LB: legs; UB: from the chest up; Add and Aim: added to the others.
    static IEnumerable<(string Name, string Path)> Clips() {
        string[] ways = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"], sides = ["Front", "Back", "Left", "Right"];
        foreach (var n in new[] { "Idle_LB", "Idle_UB", "CrouchIdle_LB", "Jump_LB", "JumpAdd_UB", "Falling_LB", "JumpLandAdd", "TurnE90_LB",
            "TurnW90_LB", "CrouchTurnE90_LB", "CrouchTurnW90_LB" }) yield return (n, Tp + n);
        foreach (var way in ways) {
            foreach (var pace in new[] { "Run", "Walk", "CrouchWalk" }) {
                yield return ($"{pace}{way}_LB", $"{Tp}{pace}{way}_LB");
                // the game has no crouched one to the east
                var close = pace == "CrouchWalk" && way == "E" ? "NE" : way;
                yield return ($"{pace}Add{way}_UB", $"{Tp}{pace}Add{close}_UB");
            }
            yield return ($"Aim{way}_LB", $"{Tp}Idle_Aim{way}_LB");
            yield return ($"CrouchAim{way}_LB", $"{Tp}CrouchAim{way}_LB");
        }
        foreach (var side in sides) {
            foreach (var part in new[] { "Body", "Head" }) {
                yield return ($"HitReact_{part}_{side}", $"{Tp}HitReact_{part}_{side}_UB");
                yield return ($"Death_{part}_{side}", $"{Death}{part}_{side}_LG");
                yield return ($"Death_{part}_{side}_Small", $"{Death}{part}_{side}_SM");
            }
            yield return ($"HitReact_Leg_{side}", $"{Tp}HitReact_Leg_{side}");
            yield return ($"Death_Leg_{side}", $"{Death}Leg_{side}_LG");
        }
        // the defuser is one more weapon, only held crouched
        const string defuse = "/Game/Equippables/Bomb/S0/3P/Anims/TP_Core_";
        yield return ("DefuserIdlePose_UB", defuse + "Defuser_S0_CrouchPose_UB");
        yield return ("DefuserCrouchPose_UB", defuse + "Defuser_S0_CrouchPose_UB");
        foreach (var way in ways) {
            yield return ($"DefuserAim{way}_UB", $"{defuse}Defuser_S0_CrouchAim{way}_UB");
            yield return ($"DefuserCrouchAim{way}_UB", $"{defuse}Defuser_S0_CrouchAim{way}_UB");
        }
        foreach (var part in new[] { "UB", "LB" })
            foreach (var clip in new[] { "Start", "Loop" }) yield return ($"Defusal{clip}_{part}", $"{defuse}Bomb_S0_Defusal_{clip}_{part}");
    }

    public void Bot(string output) {
        mats.Largest = 1024;  // twenty weapons, always seen from some distance
        var bodies = Bodies.Select(Open).ToArray();
        var m = bodies[0];
        for (var k = 1; k < bodies.Length; k++) bodies[k] = Like(m, bodies[k]);
        var standIn = Open("/Game/Characters/TrainingBot/S0/3P/Models/TP_TrainingBot_S0_Skelmesh");
        var guns = All.Select(x => ReadBotGun(x.Name)).ToArray();
        using var body = new MemoryStream();
        using var w = new BinaryWriter(body);
        Write(w, standIn, null, Used(standIn));
        w.Write(guns.Length);
        foreach (var g in guns) WriteBotGun(w, g);
        w.Write(m.Bones.Length);
        for (var i = 0; i < m.Bones.Length; i++) {
            Text(w, m.Bones[i]);
            w.Write(m.Parents[i]);
        }
        foreach (var b in bodies)
            foreach (var o in b.Base) Write(w, o);
        WriteBoxes(w, m);
        WriteClips(w, bodies, [.. Clips(), .. guns.SelectMany(g => g.Clips)]);
        WriteSounds(w, ["Play_Hit_Confirm_Body", "Play_Hit_Confirm_Head", "Play_UI_KillBanner_Base_1"]);
        // how each weapon sounds when an enemy shoots, with the volume by distance
        foreach (var g in guns) WriteSounds(w, [g.Sound], true);
        var tmp = output + ".parcial";
        using (var f = new BinaryWriter(File.Create(tmp))) {
            f.Write("TRB8"u8);
            Map.WriteMaterials(f, mats.Textures, allReady);
            Paints.Write(f, paints);
            f.Write(body.ToArray());
        }
        File.Move(tmp, output, true);
        foreach (var (k, n) in mats.Notices.Concat(original.Notices)) Log.Step("Notice", $"{k}: {n}");
        Log.Step("Bot ready", $"{new FileInfo(output).Length / 1048576.0:0.0} MB in {output}");
    }

    // The same body with the bones of the other, in the same order. A bone it does not have stays as in the other.
    static Model Like(Model other, Model m) => new() { Name = m.Name, Mesh = m.Mesh, Bones = other.Bones, Parents = other.Parents,
        Base = [.. other.Bones.Select((o, i) => Array.IndexOf(m.Bones, o) is var k and >= 0 ? m.Base[k] : other.Base[i])] };

    // The hitboxes of every agent, on the bones of the shared body.
    void WriteBoxes(BinaryWriter w, Model m) {
        var boxes = new List<(string Bone, int Reg, Vector3 A, Vector3 B, float R)>();
        foreach (var e in game.LoadPackage("/Game/Characters/_Core/3P/Models/Core_HitboxPhysicsAsset2").GetExports()
            .Where(e => e.ExportType == "SkeletalBodySetup")) {
            var bone = e.GetOrDefault<FName>("BoneName").Text;
            var g = e.GetOrDefault<FStructFallback>("AggGeom");
            var reg = bone == "Head" ? 1 : bone.EndsWith("Hip") || bone.EndsWith("Knee") || bone.EndsWith("Foot") ? 2 : 0;
            if (g == null) continue;
            Vector3 Center(FStructFallback f) {
                var c = f.GetOrDefault<FVector>("Center");
                return new((float)c.X, (float)c.Y, (float)c.Z);
            }
            Vector3 Axis(FStructFallback f, float x, float y, float z) {
                var q = f.GetOrDefault<FRotator>("Rotation").Quaternion();
                return Vector3.Transform(new(x, y, z), new Quaternion((float)q.X, (float)q.Y, (float)q.Z, (float)q.W));
            }
            foreach (var s in g.GetOrDefault<FStructFallback[]>("SphereElems", []))
                boxes.Add((bone, reg, Center(s), Center(s), s.GetOrDefault<float>("Radius")));
            foreach (var s in g.GetOrDefault<FStructFallback[]>("SphylElems", [])) {
                var h = Axis(s, 0, 0, s.GetOrDefault<float>("Length") / 2);
                boxes.Add((bone, reg, Center(s) - h, Center(s) + h, s.GetOrDefault<float>("Radius")));
            }
            // A box becomes a capsule on its longest axis, with the average radius of the other two.
            foreach (var s in g.GetOrDefault<FStructFallback[]>("BoxElems", [])) {
                float x = s.GetOrDefault<float>("X"), y = s.GetOrDefault<float>("Y"), z = s.GetOrDefault<float>("Z"),
                    mx = Math.Max(x, Math.Max(y, z)), r = (x + y + z - mx) / 4, l = Math.Max(0, mx / 2 - r);
                var h = Axis(s, mx == x ? l : 0, mx == y && mx != x ? l : 0, mx == z && mx != x && mx != y ? l : 0);
                boxes.Add((bone, reg, Center(s) - h, Center(s) + h, r));
            }
        }
        w.Write(boxes.Count);
        foreach (var c in boxes) {
            w.Write(Array.IndexOf(m.Bones, c.Bone));
            w.Write(c.Reg);
            foreach (var v in new[] { c.A, c.B }) {
                w.Write(v.X);
                w.Write(v.Y);
                w.Write(v.Z);
            }
            w.Write(c.R);
        }
        Log.Step("Hitboxes read",
            $"{boxes.Count}, of them {boxes.Count(c => c.Reg == 1)} on the head; missing bones: {string.Join(' ', boxes.Select(c => c.Bone).Where(o => !m.Bones.Contains(o)))}");
    }

    void WriteClips(BinaryWriter w, Model[] bodies, (string Name, string Path)[] clips) {
        var files = clips.Select(c => c.Path).Distinct().ToArray();
        w.Write(files.Length);
        var total = 0;
        foreach (var path in files) total += WriteClip(w, SequenceAt(path), bodies);
        w.Write(clips.Length);
        foreach (var (name, path) in clips) {
            Text(w, name);
            w.Write(Array.IndexOf(files, path));
        }
        Log.Step("Clips read", $"{clips.Length} from {files.Length} files, {total} frames");
    }

    // A montage of only one clip is the clip.
    UAnimSequence SequenceAt(string path) {
        var p = game.LoadPackage(path);
        if (p.GetExports().OfType<UAnimSequence>().FirstOrDefault() is {} own) return own;
        var slots = Montage(p)?.GetOrDefault<FStructFallback[]>("SlotAnimTracks", []) ?? [];
        var parts = slots.SelectMany(s => s.GetOrDefault<FStructFallback>("AnimTrack")?.GetOrDefault<FStructFallback[]>("AnimSegments", []) ?? [])
            .Select(s => s.GetOrDefault<FPackageIndex>("AnimReference")?.Load<UAnimSequence>()).OfType<UAnimSequence>().ToList();
        if (parts.Count == 0) throw new InvalidDataException("no clip in " + path);
        if (parts.Count > 1) Log.Step("Notice", $"{path} has {parts.Count} clips: {string.Join(", ", parts.Select(a => a.Name))}");
        return parts[0];
    }

    // The same animation on each model; all of them have the same bones.
    static int WriteClip(BinaryWriter w, UAnimSequence a, Model[] models) {
        var read = models.Select(b => Animate(a, b)).ToArray();
        var additive = read[0].Additive;
        var nothing = new Pose(Quaternion.Identity, Vector3.Zero, Vector3.Zero);
        // only the bones that leave the place they have without any animation
        bool Moves(int i) => models.Zip(read).Any(b => {
            var o = additive ? nothing : b.First.Base[i];
            return b.Second.Frames.Any(f => MathF.Abs(Quaternion.Dot(Quaternion.Normalize(f[i].R), Quaternion.Normalize(o.R))) < .999999f
                || (f[i].T - o.T).Length() > 1e-3f || (f[i].S - o.S).Length() > 1e-4f);
        });
        int[] moved = [.. Enumerable.Range(0, models[0].Bones.Length).Where(Moves)];
        w.Write(!additive ? 0 : a.AdditiveAnimType == EAdditiveAnimationType.AAT_LocalSpaceBase ? 2 : 1);
        w.Write(read[0].Dur);
        w.Write(read[0].Frames.Length);
        w.Write(moved.Length);
        foreach (var i in moved) w.Write(i);
        foreach (var (frames, _, _) in read)
            foreach (var f in frames)
                foreach (var i in moved) Write(w, f[i]);
        return read[0].Frames.Length;
    }
}
