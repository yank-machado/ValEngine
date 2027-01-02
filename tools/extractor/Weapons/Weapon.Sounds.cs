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

// Sounds of the montages and of the effects.
sealed partial class Weapon {
    // The montage gives the time of each sound and the interval in which the main magazine vanishes.
    // Ammo notifies: 1 casing ejects, 2 magazine drops, 3 bullets appear or vanish, 4 magazine, 5 second magazine. End: also
    // applies when the action is cut.
    void Notices(BinaryWriter w, string? montage, List<string> sounds, bool follow = false, float pace = 1) {
        var l = new List<(float T, int S)>();
        var muni = new List<(float T, int Type, int Valid, int End)>();
        if (montage != null && game.TryLoadPackage(montage, out var pac) && Montage(pac) is {} mo)
            foreach (var n in mo.GetOrDefault<FStructFallback[]>("Notifies", [])) {
                var t = n.GetOrDefault<float>("LinkValue");
                if (n.GetOrDefault<FPackageIndex>("Notify")?.Load() is {} a && a.TryGetValue<FPackageIndex>(out var ev, "Event")
                    && ev.Name is { Length: > 0 } name) {
                    if (!sounds.Contains(name)) sounds.Add(name);
                    l.Add((t, sounds.IndexOf(name)));
                }
                var state = n.GetOrDefault<FPackageIndex>("NotifyStateClass") is { IsNull: false } q0 ? q0
                    : n.GetOrDefault<FPackageIndex>("Notify");
                if (state?.Load() is not {} ob) continue;
                var until = t + n.GetOrDefault<float>("Duration");
                var cl = ob.ExportType;
                int B(string field, bool lacking) => Stats.Value(Stats.Inheritance(ob), field) is bool v ? v ? 1 : 0 : lacking ? 1
                    : 0;
                if (cl == "EjectShellCasing_C") muni.Add((t, 1, 1, 0));
                else if (cl == "EjectMagazine_C") muni.Add((t, 2, 1, 0));
                else if (cl == "Show-HideBullet_ForDuration_C") {
                    muni.Add((t, 3, B("StartVisibility", false), 0));
                    muni.Add((until, 3, B("EndVisibility", true), 1));
                } else if (cl == "ShowBullet_DoubleSniper_C") muni.Add((t, 3, B("NewVisibility", true), 0));
                else if (cl == "ShowBullet_Equip_C") muni.Add((t, 3, 1, 0));
                else if (cl == "Show-Hide_1PMagazine_State_C") {
                    muni.Add((t, 4, 0, 0));
                    muni.Add((until, 4, 1, 1));
                } else if (cl == "Show-Hide_Secondary1PMagazine_State_C") {
                    muni.Add((t, 5, 0, 0));
                    muni.Add((until, 5, 1, 1));
                } else if (cl == "Show-HideMagazine_C")
                    muni.Add((t, 5, B("Visibility", true), 0));
            }
        // Montage curves that turn off part of the sway while it plays. Type 10: walking and breathing sums; 11: look springs;
        // 12: lowering the weapon when running. Value: thousandths.
        if (montage != null && game.TryLoadPackage(montage, out var pc) && Montage(pc) is {} mc)
            foreach (var c in mc.GetOrDefault<FStructFallback>("RawCurveData")?.GetOrDefault<FStructFallback[]>("FloatCurves", [])
                ?? []) {
                var type = c.GetOrDefault<FName>("CurveName").Text switch { "Additive_DisableCurve" => 10,
                    "Spring_DisableCurve" => 11, "WeaponInaccuracy_DisableCurve" => 12, _ => 0 };
                if (type == 0) continue;
                foreach (var q in c.GetOrDefault<FStructFallback>(
                    "FloatCurve")?.GetOrDefault<CUE4Parse.UE4.Objects.Engine.Curves.FRichCurveKey[]>("Keys", []) ?? [])
                    muni.Add((q.Time, type, (int)MathF.Round(q.Value * 1000), 0));
            }
        // Type 13: how long before its end, in thousandths of a real second, the montage starts to leave (BlendOutTriggerTime). Only
        // when it leaves before it has to: without it, it leaves just in time to be gone at the end.
        if (montage != null && game.TryLoadPackage(montage, out var pt) && Montage(pt) is {} mt
            && mt.GetOrDefault("BlendOutTriggerTime", -1f) is var trigger
            && trigger > (mt.GetOrDefault<FStructFallback>("BlendOut")?.GetOrDefault("BlendTime", .25f) ?? .25f))
            muni.Add((0, 13, (int)MathF.Round(trigger * 1000), 0));
        var parts = new List<(string Name, float T)>();
        if (montage != null && game.TryLoadPackage(montage, out var pm) && Montage(pm) is {} mm)
            foreach (var c in mm.GetOrDefault<FStructFallback[]>("CompositeSections", []))
                parts.Add((c.GetOrDefault<FName>("SectionName").Text, c.GetOrDefault<float>("LinkValue")));
        if (follow && montage != null) {
            var r = PathOf(montage, true);
            var newOnes = new List<(float, int)>();
            var ini = 0f;
            foreach (var (from, until) in r.L) {
                foreach (var (t, s) in l)
                    if (t >= from && t < until) newOnes.Add((ini + t - from, s));
                ini += until - from;
            }
            l = newOnes;
        }
        // Montage blend in and blend out times, in real seconds. Without the field, Unreal uses 0.25.
        float Blend(string field) => montage != null && game.TryLoadPackage(montage, out var pb) && Montage(pb) is {} mb
            ? mb.GetOrDefault<FStructFallback>(field)?.GetOrDefault("BlendTime", .25f) ?? .25f : 0;
        w.Write(Blend("BlendIn"));
        w.Write(Blend("BlendOut"));
        w.Write(parts.Count);
        foreach (var (n, t) in parts) {
            Text(w, n);
            w.Write(t / pace);
        }
        w.Write(muni.Count);
        foreach (var (t, type, valid, end) in muni.OrderBy(x => x.T)) {
            w.Write(t / pace);
            w.Write(type);
            w.Write(valid);
            w.Write(end);
        }
        w.Write(l.Count);
        foreach (var (t, s) in l.OrderBy(x => x.T)) {
            w.Write(t / pace);
            w.Write(s);
        }
    }

    // Rate at which the effect plays the montage (the Operator fires at 0.8). Zero or missing: normal.
    float Pace(string fxc, bool arms) {
        foreach (var o in Stats.Inheritance(Stats.Standard(game, fxc)))
            foreach (var e in o.Owner?.GetExports() ?? [])
                if (e.ExportType.StartsWith("Comp_FXC_PlayAnimation_") && e.ExportType.Contains("ShooterCharacter") == arms
                    && Stats.Value([e], "1P_PlayRate") is {} v)
                    return Convert.ToSingle(v) is > 0 and var r ? r : 1;
        return 1;
    }

    // Sound that starts with the effect and stops with it: the music of the inspections.
    // New skins use EffectAudio: a list of sounds, each with its delay. Those marked PostManually are played by the logic.
    // Tail: cut in the middle, the sound still plays to its end. A sound that hangs from the actor, or that has its own stop event,
    // does not.
    IEnumerable<(string Name, float Lag, bool Tail)> EffectSound(string fxc) {
        var seen = new HashSet<string>();
        foreach (var o in Stats.Inheritance(Stats.Standard(game, fxc)))
            foreach (var e in o.Owner?.GetExports() ?? []) {
                if (e.ExportType.StartsWith("Comp_FXC_Audio"))
                    foreach (var field in new[] { "PlayOnStart1P", "PlayOnStart" })
                        if (e.TryGetValue<FPackageIndex>(out var ev, field) && seen.Add(e.Name + field)
                            && ev.Name is { Length: > 0 } name && name != "None")
                            yield return (name, 0, Tail(e));
                if ((e.ExportType is "AresAudioComponent" or "AkComponent")
                    && Stats.Package(Stats.Value([e], "AkAudioEvent")) is {} placed && seen.Add(e.Name) && Posted(fxc))
                    yield return (Brief(placed), 0, false);
                if (e.ExportType == "EffectAudioComponent" && Stats.Value([e], "AudioEvents") is {} list && seen.Add(e.Name)
                    && !(Stats.Value([e], "PostAudioEventsType")?.ToString() ?? "").Contains("Manually"))
                    foreach (var g in Stats.Groups(list))
                        if (Stats.Package(Stats.Part(g, "AudioEvent")) is {} a)
                            yield return (Brief(a), Stats.Part(g, "InitialDelaySeconds") is {} d ? Convert.ToSingle(d) : 0,
                                !(Stats.Value(Stats.Inheritance(e), "AudioEventsPlaybackType")?.ToString() ?? "").Contains("Looping"));
            }
        // the component's own value, or the one its class declares
        static bool Tail(UObject component) => Stats.Value(Stats.Inheritance(component), "AddTailForSound") is not false;
    }

    // Sound of the knife touching something: the skin's own, when it has one.
    string? HitSound(string? fxc, bool common) {
        const string Common = "/Game/Blueprints/Weapons/FXC_Impact_Melee";
        if (fxc == null && !common) return null;
        foreach (var o in Stats.Inheritance(Stats.Standard(game, fxc ?? Common)))
            foreach (var e in o.Owner?.GetExports() ?? [])
                if (Stats.Package(Stats.Value([e], "ImpactAudioSkinEvent")) is {} ev) return Brief(ev);
        return common ? "Play_Wp_Melee_Knife_Hit" : null;
    }

    // Does the effect's logic play this sound component (Ayakashi inspection music)? Without that it merely exists.
    bool Posted(string fxc) => Stats.Inheritance(Stats.Standard(game, fxc))
        .Any(o => o.Owner?.GetExports().OfType<CUE4Parse.UE4.Objects.UObject.UFunction>()
        .Any(f => f.ChildProperties?.Any(q => q.Name.Text.StartsWith("CallFunc_PostAssociatedAkEvent")
        || q.Name.Text.StartsWith("CallFunc_PostAkEvent")) == true) == true);

    void WriteSounds(BinaryWriter w, List<string> sounds, bool enemy = false) { if (!Check) SaveSounds(game, w, sounds, enemy); }

    static void WriteVoices(BinaryWriter w, List<Sounds.Voice> voices) {
        w.Write(voices.Count);
        foreach (var v in voices) {
            w.Write(MathF.Pow(10, v.Db / 20));
            w.Write(v.Lag);
            w.Write(v.CentMin);
            w.Write(v.CentMax);
            if (v.Recovery > 0) {
                w.Write(-1);
                w.Write(v.Recovery);
                w.Write(v.Crosses);
                w.Write(v.Times);
            }
            w.Write(v.Variants.Count);
            foreach (var x in v.Variants) {
                w.Write(x.Channels);
                w.Write(x.Rate);
                w.Write(x.Pcm.Length);
                foreach (var p in x.Pcm) w.Write(p);
            }
        }
    }

    // layeredFrom: the sounds from this one on are read by layers
    public static void SaveSounds(DefaultFileProvider game, BinaryWriter w, List<string> sounds, bool enemy = false, int layeredFrom = int.MaxValue) {
        w.Write(sounds.Count);
        var soundsReader = sounds.Count > 0 ? new Sounds(game) { Enemy = enemy } : null;
        foreach (var (k, s) in sounds.Index()) {
            Text(w, s);
            var vz = k >= layeredFrom ? soundsReader!.Layers(s, s.Contains("ModelViewer")) : soundsReader!.Voices(s);
            WriteVoices(w, vz);
            if (enemy)
                foreach (var v in vz)
                    foreach (var g in v.Curve) w.Write(g);
        }
    }
}
