using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Wwise;
using CUE4Parse.UE4.Wwise;
using CUE4Parse.UE4.Wwise.Objects;
using CUE4Parse.UE4.Wwise.Objects.HIRC;
using CUE4Parse.UE4.Wwise.Objects.HIRC.Containers;
using System.Reflection;

// Finds the sounds (.wem) a game event plays.
sealed partial class Sounds(DefaultFileProvider game) {
    readonly WwiseProvider wwise = new(game, @"C:\Riot Games\VALORANT\live\ShooterGame\Content\WwiseAudio");
    readonly Dictionary<string, string> where = game.Files.Keys.Where(k => k.Contains("/WwiseAudio/Events/")
        && k.EndsWith(".uasset")).GroupBy(k => Path.GetFileNameWithoutExtension(k), StringComparer.OrdinalIgnoreCase)
        .ToDictionary(g => g.Key, g => g.First(), StringComparer.OrdinalIgnoreCase);
    public List<(string Name, byte[] Data)> Event(string name) {
        if (!where.TryGetValue(name, out var c)) {
            Log.Step("Notice", $"event {name} does not exist");
            return [];
        }
        var e = game.LoadPackage(c).GetExports().OfType<UAkAudioEvent>().First();
        return [.. wwise.ExtractAudioEventSounds(e).Select(s => (Path.GetFileName(s.OutputPath), s.GetData()))
            .Where(s => s.Item2.Length > 44)];
    }
    // The game's spectrum meter: level in dB, every 1/60 s, of a frequency band of the action's music.
    readonly Dictionary<string, List<Voice>> loadedOnes = [];
    public float[] Span(IEnumerable<(float T, string Event)> plays, float from, float until, float lasts) {
        var vs = plays.SelectMany(x => (loadedOnes.TryGetValue(x.Event, out var l) ? l : loadedOnes[x.Event] = Voices(x.Event))
            .Where(v => v.Variants.Count > 0).Select(v => (T: x.T + v.Lag, x.Event, V: v,
            D: v.Variants[0].Pcm.Length / (float)Math.Max(1, v.Variants[0].Channels * v.Variants[0].Rate)))).ToList();
        vs.RemoveAll(v => v.V.Db < -90);
        if (vs.Count > 1) {
            var largest = vs.Max(v => v.V.Db);
            vs.RemoveAll(v => v.V.Db < largest - 20);
        }
        var r = new double[(int)(lasts * 60) + 1];
        foreach (var v in vs) {
            var a = v.V.Variants[0];
            double f0 = Math.Sqrt(from * until), w = 2 * Math.PI * f0 / a.Rate, al = Math.Sin(w) * (until - from) / f0 / 2,
                a0 = 1 + al, b0 = al / a0, a1 = -2 * Math.Cos(w) / a0, a2 = (1 - al) / a0;
            var z = new double[8];
            double sum = 0;
            int n = 0, step = a.Rate / 60;
            for (int i = 0, q = (int)(v.T * 60); i < a.Pcm.Length / a.Channels && q < r.Length; i++) {
                double x = 0;
                for (var c = 0; c < a.Channels; c++) x += a.Pcm[i * a.Channels + c];
                x /= 32768.0 * a.Channels;
                for (var k = 0; k < 8; k += 4) {
                    var y = b0 * (x - z[k + 1]) - a1 * z[k + 2] - a2 * z[k + 3];
                    z[k + 1] = z[k];
                    z[k] = x;
                    z[k + 3] = z[k + 2];
                    z[k + 2] = y;
                    x = y;
                }
                sum += x * x;
                if (++n == step) {
                    if (q >= 0) r[q] += sum / n * 2;
                    q++;
                    sum = 0;
                    n = 0;
                }
            }
        }
        Log.Step("Music meter",
            $"{from}-{until} Hz de {string.Join(", ", vs.Select(v => $"{v.Event} aos {v.T:0.00}s"))}: peak {10 * Math.Log10(r.Max() + 1e-9):0.0} dB");
        return [.. r.Select(x => (float)(10 * Math.Log10(x + 1e-9)))];
    }
    // Markers recorded in the audio ("cue " chunk), in seconds: the skins' logic reacts to them.
    public float[] Marks(string evt) {
        var voices = loadedOnes.TryGetValue(evt, out var l0) ? l0 : loadedOnes[evt] = Voices(evt);
        foreach (var (_, d) in Event(evt)) {
            var lag = voices.FirstOrDefault(v => v.Variants.Any(x =>
                Math.Abs(x.Pcm.Length / Math.Max(1, x.Channels) - BitConverter.ToInt32(d, 44)) < x.Rate / 4))?.Lag
                ?? voices.Select(v => v.Lag).DefaultIfEmpty(0).Max();
            var rate = BitConverter.ToInt32(d, 24);
            for (var i = 12; i + 8 <= d.Length;) {
                var n = BitConverter.ToInt32(d, i + 4);
                if (n < 0) break;
                if (d[i] == 'c' && d[i + 1] == 'u' && d[i + 2] == 'e')
                    return [.. Enumerable.Range(0, BitConverter.ToInt32(d, i + 8)).Where(k => i + 12 + k * 24 + 24 <= d.Length)
                        .Select(k => Math.Max(BitConverter.ToUInt32(d, i + 12 + k * 24 + 4),
                        BitConverter.ToUInt32(d, i + 12 + k * 24 + 20)) / (float)rate + lag).Order()];
                i += 8 + n + (n & 1);
            }
        }
        return [];
    }
    public void ListAll(IEnumerable<string> names, string? folder) {
        foreach (var n in names)
            foreach (var (name, d) in Event(n)) {
                Console.WriteLine(
                    $"{n} {name} codec 0x{BitConverter.ToUInt16(d, 20):X4} channels {BitConverter.ToUInt16(d, 22)} rate {BitConverter.ToInt32(d, 24)} bits {BitConverter.ToUInt16(d, 34)} {d.Length} bytes");
                if (folder != null) {
                    Directory.CreateDirectory(folder);
                    File.WriteAllBytes(Path.Combine(folder,
                        $"{n}__{string.Concat(name.Split(Path.GetInvalidFileNameChars()))}.wem"), d);
                }
            }
    }
    public sealed record Variant(short[] Pcm, int Channels, int Rate);
    public sealed record Voice(float Db, float Lag, float CentMin, float CentMax, List<Variant> Variants, float[] Curve) {
        // The sound itself restarts in the game: how often (s), how many times in total (0: until someone stops it) and how much
        // one lap crosses with the next (s).
        public float Recovery, Crosses;
        public int Times = 1;
        public float Quieter, Louder;  // how much the volume of each play varies, in dB
        public float Gap = -1, GapVaries;  // of an ambience: seconds of silence before it is rolled again, and how much more at most; -1: never
        public float Enters;  // seconds it takes to come in
        public float Bends;  // cents at the end of the parameters of the game that change its pitch, and the opposite at the other end
    }
    public bool Enemy;  // reads the sound as if another player, an enemy, had fired
    static readonly uint EnemyThirdPerson = WwiseFnv.GetHash("ThirdPersonEnemy");
    const uint Group1P = 3838734001;
    static readonly uint FirstPerson = WwiseFnv.GetHash("FirstPerson");
    // Sounds that depend on what is under the feet or on what the bullet hit. Null: the choices of the event stay in their default.
    public int? Surface;
    public bool KnowsSurface { get; private set; }  // the last event read chooses by the surface
    // Choices of the lines of the agents: the side of the player and how the match is going.
    public readonly Dictionary<uint, uint> Choices = [];
    // Everything of a sequence, one after the other, and what repeats says so. Without it, only the first of the sequence: what the
    // weapons and the steps were made with.
    public bool Whole;
    // The sounds of a place: all the volumes and distances above each one, what repeats and after how long.
    public bool Ambient;
    readonly Dictionary<uint, Variant> known = [];  // several places share the same audio
    public void Tie(string side, uint state) => (Choices[3156620003], Choices[371136036]) = (WwiseFnv.GetHash(side), state);
    static readonly uint SurfaceGroup = WwiseFnv.GetHash("SurfaceType"), TeamGroup = WwiseFnv.GetHash("Team"), Self = WwiseFnv.GetHash("Self");
    // Two types have another name in the sounds. EtherGlass, the radianite, sounds like glass: its physical material (M_EtherGlass) says so,
    // in AudioSurfaceType.
    static readonly uint[] SurfaceNames = [.. Enumerable.Range(0, 64).Select(i => WwiseFnv.GetHash(Weapon.SurfaceName(i) switch {
        "EtherGlass" => "Glass", "BubbleCage" => "Bubble_Cage", var n => n
    }))];
    const uint HitGroup = 2626885295;
    static readonly uint Shooter = WwiseFnv.GetHash("Shooter");  // hit sound: who fired, who took it or who spectates
    // Property ids in this Wwise version: 0 volume (dB), 2 pitch (cents), 5 bus volume, 6 gain (dB), 59 delay (s).
    object? Datum(uint id) => Node(id).Select(h => (object?)h.Data).FirstOrDefault()
        ?? (Initial() is {} && ofInit.TryGetValue(id, out var d) ? d : null);
    readonly Dictionary<uint, object> ofInit = [];  // the buses are only in the Init bank, which no event loads
    static float Prop(BaseHierarchy b, int id) => b.PropBundle.Props.Where(p => p.Id == id).Select(p => p.Value.f32)
        .FirstOrDefault();
    // What the app moves while the sound of a fall plays, so it stays out of its volume (src/app/ropes.cpp).
    bool falls;
    static readonly uint[] followed = [WwiseFnv.GetHash("Aud_Velocity"), WwiseFnv.GetHash("DistanceToKillPlane")];
    // Volume the game parameters add, at the initial value of each. The dB curve stores gain minus 1; -1 is mute.
    float Parameters(AkRtpc[] l, params int[] whichOnes) {
        float db = 0;
        foreach (var r in l)
            if (!(falls && followed.Contains(r.RtpcId)) && whichOnes.Contains((int)r.ParamId) && r.RtpcType.ToString() == "GameParameter"
                && Initial().TryGetValue(r.RtpcId, out var x) && r.ConversionTable.GraphPoints is { Length: > 0 } g) {
                var k = Array.FindLastIndex(g, p => p.From <= x);
                float y;
                if (k < 0) y = g[0].To;
                else if (k == g.Length - 1) y = g[k].To;
                else {
                    var d = g[k + 1].From - g[k].From;
                    y = d < 1e-6f ? g[k].To : g[k].To + (g[k + 1].To - g[k].To) * Shape(g[k].Interpolation.ToString(),
                        (x - g[k].From) / d);
                }
                db += r.ConversionTable.Scaling.ToString() == "dB" ? 20 * MathF.Log10(Math.Max(1 + y, 1e-4f)) : y;
            }
        return db;
    }
    float Itself(BaseHierarchy b) => Prop(b, 0) + Prop(b, 6) + Parameters(b.RtpcList, 0, 6);
    float Inherited(uint id, uint bus) // adds the volumes of the nodes above and of the buses
        {
        float db = 0;
        for (var n = 0; id != 0 && n < 32; n++) {
            if (Base(Datum(id)) is not {} b) break;
            db += Itself(b);
            if (bus == 0) bus = b.OverrideBusId;
            id = b.DirectParentId;
        }
        for (var n = 0; bus != 0 && n < 32; n++) {
            if (Datum(bus) is not BaseHierarchyBus b) break;
            foreach (var p in b.Props)
                if (p.Id is 0 or 5 or 6) db += p.Value.f32;
            db += Parameters(b.RTPCs, 0, 5, 6);
            bus = b.OverrideBusId;
        }
        return db;
    }
    // The audio of a sound: loose in the Media folder, or inside a bank already loaded.
    readonly Dictionary<string, string> looseParts = game.Files.Keys.Where(k => k.Contains("/WwiseAudio/Media/")
        && k.EndsWith(".wem")).GroupBy(k => Path.GetFileNameWithoutExtension(k))
        .ToDictionary(g => g.Key, g => g.FirstOrDefault(k => k.Contains("/en-US/")) ?? g.First());
    byte[]? Audio(uint id) {
        if (looseParts.TryGetValue(id.ToString(), out var c)) return game.SaveAsset(c);
        var k = id.ToString();
        if (InBanks.Contains(k)) return (byte[]?)InBanks[k]!.GetType().GetMethod("GetData")!.Invoke(InBanks[k], null);
        Log.Step("Notice", $"audio {id} not found");
        return null;
    }
    System.Collections.IDictionary InBanks => (System.Collections.IDictionary)typeof(WwiseProvider).GetField("_wwiseEncodedMedia",
        BindingFlags.NonPublic | BindingFlags.Instance)!.GetValue(wwise)!;
    // A line has the same number in the bank of every language, and only its audio changes. The game installs the banks in English even
    // when the audio is in another language, so what counts is the audio: in English if it is there, or else in the language installed.
    int Language(Hierarchy h) => h.Data is not HierarchySoundSfxVoice s ? 2
        : looseParts.TryGetValue(s.Source.SourceId.ToString(), out var c) ? c.Contains("/en-US/") ? 0 : 1
        : InBanks.Contains(s.Source.SourceId.ToString()) ? 1 : 2;
    // Volume by distance: the first curve of the attenuation tied to the sound (property 70), or to the nearest node above it that has one.
    // Comes out as gain every 250 uu, from 0 to 10000. The game stores gain minus 1 and the shape of each segment.
    public const int CurvePoints = 41;
    static float Shape(string f, float t) => f switch { "Constant" => 0, "Log3" => 1 - MathF.Pow(1 - t, 3),
        "Log1" => t * (3 - t) / 2, "Exp3" => t * t * t, "Exp1" => t * (t + 1) / 2,
        "Sine" => MathF.Sin(t * MathF.PI / 2), "InvSCurve" => t < .5f ? MathF.Sin(t * MathF.PI) / 2 : 1 - MathF.Sin(t * MathF.PI) / 2,
        "SCurve" => (1 - MathF.Cos(t * MathF.PI)) / 2, "SineRecip" => 1 - MathF.Cos(t * MathF.PI / 2), _ => t };
    float[] Distance(BaseHierarchy b) {
        var id = Chain(b).SelectMany(q => q.PropBundle.Props).Where(p => p.Id == 70).Select(p => p.Value.u32).FirstOrDefault(i => i != 0);
        if (id == 0 || Datum(id) is not HierarchyAttenuation a || a.Curves.Length == 0)
            return [.. Enumerable.Repeat(1f, CurvePoints)];
        Log.Step("Distance curve",
            $"{a.Curves[0].Scaling} {string.Join("  ", a.Curves[0].GraphPoints.Select(p => $"{p.From:0}:{p.To:0.###}({p.Interpolation})"))}");
        var g = a.Curves[0].GraphPoints;
        return [.. Enumerable.Range(0, CurvePoints).Select(i => {
            var d = i * 250f;
            var k = Array.FindLastIndex(g, p => p.From <= d);
            if (k < 0) return 1 + g[0].To;
            if (k == g.Length - 1) return 1 + g[k].To;
            var t = (d - g[k].From) / (g[k + 1].From - g[k].From);
            return Math.Clamp(1 + g[k].To + (g[k + 1].To - g[k].To) * Shape(g[k].Interpolation.ToString(), t), 0, 4);
        })];
    }
    // How an enemy sounds from far away and behind walls, for the last event read. Dull: low pass of Wwise, 0 to 100, every 250 uu.
    // Walls: for each half of a unit of Occluders, 0 to 10, the cutoff (Hz) of the low pass, and the frequency (Hz) and the gain (dB)
    // of the high shelf, which are the two bands of the equalizer that this parameter moves.
    public const int WallPoints = 21;
    public (float[] Dull, float[] Low, float[] High, float[] Gain)? Muffled() {
        if (last == null) return null;
        var occluders = WwiseFnv.GetHash("Occluders");
        var far = Chain(last).SelectMany(q => q.PropBundle.Props).Where(p => p.Id == 70 && p.Value.u32 != 0).Select(p => Datum(p.Value.u32))
            .OfType<HierarchyAttenuation>().FirstOrDefault();
        var dull = far?.Curves.Where(c => c.Scaling.ToString() == "None").Select(c => c.GraphPoints).FirstOrDefault();
        // the nearest node with effects of its own wins
        var rules = Chain(last).SelectMany(q => q.FxParams.Effects ?? []).Select(e => Datum(e.FXId)).OfType<BaseHierarchyFx>()
            .Select(f => f.RTPCs.Where(r => r.RtpcId == occluders).ToArray()).FirstOrDefault(l => l.Length > 0);
        if (rules == null) return null;
        float[] Band(int parameter, Func<float, float> unit) {
            var g = rules.First(r => (int)r.ParamId == parameter).ConversionTable.GraphPoints;
            return [.. Enumerable.Range(0, WallPoints).Select(i => unit(At(g, i * .5f)))];
        }
        return ([.. Enumerable.Range(0, CurvePoints).Select(i => dull == null ? 0 : At(dull, i * 250f))], Band(7, y => MathF.Pow(10, y)),
            Band(12, y => MathF.Pow(10, y)), Band(11, y => 20 * MathF.Log10(Math.Max(1 + y, 1e-3f))));
    }
    static float At(AkRtpcGraphPoint[] g, float x) {
        var k = Array.FindLastIndex(g, p => p.From <= x);
        if (k < 0) return g[0].To;
        if (k == g.Length - 1) return g[k].To;
        return g[k].To + (g[k + 1].To - g[k].To) * Shape(g[k].Interpolation.ToString(), (x - g[k].From) / (g[k + 1].From - g[k].From));
    }
    BaseHierarchy? last;  // of the last sound read
    // Game parameters (RTPC): initial value of each, stored in the Init bank.
    Dictionary<uint, float>? initial;
    Dictionary<uint, float> Initial() {
        if (initial != null) return initial;
        initial = [];
        using var ar = new FWwiseArchive("Init", game.SaveAsset(game.Files.Keys.First(k => k.EndsWith("/WwiseAudio/Init.bnk"))));
        var init = new WwiseReader(ar, new WwiseArchiveSource());
        foreach (var r in init.GlobalSettings?.RTPCRampingParams ?? []) initial[r.RtpcId] = r.Value;
        foreach (var h in init.Hierarchies ?? []) ofInit[h.Data.Id] = h.Data;
        Log.Step("Init bank read",
            $"{initial.Count} parameters, {ofInit.Count} objetos: {string.Join(' ', (init.Hierarchies ?? []).GroupBy(h => h.Type).Select(g => $"{g.Key}={g.Count()}"))}");
        return initial;
    }
    // A node and all those above it.
    IEnumerable<BaseHierarchy> Chain(BaseHierarchy b) {
        for (BaseHierarchy? q = b; q != null; q = q.DirectParentId == 0 ? null : Base(Datum(q.DirectParentId))) yield return q;
    }
    static BaseHierarchy? Base(object? d) => d switch { BaseHierarchy x => x, HierarchySoundSfxVoice x => x.BaseParams,
        HierarchySwitchContainer x => x.BaseParams, HierarchyRandomSequenceContainer x => x.BaseParams,
        HierarchyLayerContainer x => x.BaseParams, HierarchyActorMixer x => x.BaseParams, HierarchyMusicTrack x => x.BaseParams,
        BaseHierarchyMusic x => x.ContainerHierarchy, _ => null };
    // Study: everything that affects a sound's volume, from the sound itself to the output.
    public void Volumes(string evt) {
        Event(evt);
        var sheets = new List<uint>();
        void Descend(uint id) {
            foreach (var h in Node(id).Take(1))
                switch (h.Data) {
                    case HierarchyEvent e:
                        foreach (var a in e.EventActionIds) Descend(a);
                        break;
                    case HierarchyEventAction a:
                        Console.WriteLine(
                            $"{evt} ACTION {a.EventActionType} {string.Join(" ", a.PropBundle.Props.Select(p => $"p{p.Id}={p.Value.f32:0.##}/{p.Value.u32}"))}");
                        if (a.EventActionType.ToString().StartsWith("Play")) Descend(a.ReferencedId);
                        break;
                    case HierarchySwitchContainer c:
                        foreach (var x in c.SwitchPackages.Where(x => c.GroupId != HitGroup || x.SwitchId == Shooter))
                            foreach (var y in x.NodeIds ?? []) Descend(y);
                        break;
                    case HierarchyLayerContainer c:
                        foreach (var x in c.ChildIds) Descend(x);
                        break;
                    case BaseHierarchyMusic c:
                        foreach (var x in c.ChildIds) Descend(x);
                        break;
                    case HierarchyRandomSequenceContainer c:
                        if (c.ChildIds.Length > 0) Descend(c.ChildIds[0]);
                        break;
                    default:
                        sheets.Add(id);
                        break;
                }
        }
        Descend(WwiseFnv.GetHash(evt));
        void Rt(AkRtpc[] l) {
            foreach (var r in l)
                Console.WriteLine(
                    $"      rtpc {r.RtpcId} {r.RtpcType} value {(Initial().TryGetValue(r.RtpcId, out var v) ? v : float.NaN)} param {r.ParamId} {r.ConversionTable.Scaling}: {string.Join(" ", r.ConversionTable.GraphPoints.Select(p => $"{p.From:0.##}:{p.To:0.##}:{p.Interpolation}"))}");
        }
        void Es(AkStateGroup[] l) {
            foreach (var g in l)
                Console.WriteLine(
                    $"      state {g.Id}: {string.Join(" ", g.States.Select(x => $"{x.Id}({string.Join(",", x.Properties.Select(p => $"{p.Id}={p.Value:0.#}"))}/{x.StateInstanceId})"))}");
        }
        foreach (var f in sheets) {
            Console.WriteLine($"  LEAF {f}");
            uint bus = 0;
            var id = f;
            while (id != 0 && Base(Datum(id)) is {} b) {
                Console.WriteLine($"    {id} {Datum(id)!.GetType().Name[9..]} {Props(b)}");
                Rt(b.RtpcList);
                Es(b.StateGroups);
                if (bus == 0) bus = b.OverrideBusId;
                id = b.DirectParentId;
            }
            if (id != 0)
                Console.WriteLine(
                    $"    {id} WITHOUT BASE: {Datum(id)?.GetType().Name ?? "missing"} {(Datum(id) is { } dd ? Newtonsoft.Json.JsonConvert.SerializeObject(dd)[..Math.Min(300, Newtonsoft.Json.JsonConvert.SerializeObject(dd).Length)] : "")}");
            while (bus != 0 && Datum(bus) is BaseHierarchyBus b) {
                Console.WriteLine(
                    $"    BUS {bus} {string.Join(" ", b.Props.Select(p => $"p{p.Id}={p.Value.f32:0.##}"))} hdr={b.HdrEnvelopeFlags} fx={JsonFx(b.FxBusParams)} lower=[{string.Join(" ", b.DuckInfo.Select(d => $"{d.BusId}:{d.DuckVolume:0.#}dB {d.FadeOutTime}/{d.FadeInTime} {d.TargetProp}"))}]");
                Rt(b.RTPCs);
                Es(b.StateGroups);
                bus = b.OverrideBusId;
            }
        }
    }
    // Study: the effects a sound goes through, from the nearest node that has any, with what the game parameters move in them.
    public void Effects(string evt) {
        foreach (var v in Voices(evt)) Console.WriteLine($"{evt} {v.Db:0.0} dB {v.Lag:0.00} s, {v.Variants.Count} variants");
        if (last == null) return;
        foreach (var q in Chain(last))
            foreach (var e in q.FxParams.Effects ?? [])
                Console.WriteLine($"  {q.Id} bypass {q.FxParams.BypassAll} {Newtonsoft.Json.JsonConvert.SerializeObject(e)} {Newtonsoft.Json.JsonConvert.SerializeObject(Datum(e.FXId))}");
    }
    public void Where(uint[] ids) {
        var search = ids.Select(BitConverter.GetBytes).ToArray();
        Parallel.ForEach(game.Files.Where(f => f.Key.EndsWith(".bnk")
            && !System.Text.RegularExpressions.Regex.IsMatch(f.Key, "/[a-z]{2,3}-[A-Z]{2}/")), f => {
            byte[] d;
            try { d = f.Value.Read(); } catch { return; }
            for (var i = 0; i < ids.Length; i++)
                for (int o = 0, q; (q = d.AsSpan(o).IndexOf(search[i])) >= 0; o += 4) {
                    o += q;
                    if (o < 5) continue;
                    var t = d[o - 5];
                    if (t is > 0 and < 30 && BitConverter.ToInt32(d, o - 4) is > 4 and < 100000)
                        lock (this) Console.WriteLine($"{ids[i]} type {t} em {f.Key}");
                }
        });
    }
    string JsonFx(AkFxBus o) {
        var t0 = string.Join(" ", (o.FxParams?.Effects ?? []).Select(e => {
            var d = Datum(e.FXId);
            var j = d == null ? "?" : Newtonsoft.Json.JsonConvert.SerializeObject(d);
            return j[..Math.Min(380, j.Length)];
        }));
        if (t0 != "") return t0;
        var t = Newtonsoft.Json.JsonConvert.SerializeObject(o);
        return t[..Math.Min(200, t.Length)];
    }

    static float ActionDelay(HierarchyEventAction a) => a.PropBundle.Props.Where(p => p.Id == 59 || p.Id == 15)
        .Select(p => p.Id == 59 ? p.Value.f32 : p.Value.u32 / 1000f).FirstOrDefault();
    // The nodes an event plays, and the ones it stops with the seconds they take to go.
    public (HashSet<uint> Plays, Dictionary<uint, float> Stops) Actions(string evt) {
        var (plays, stops) = (new HashSet<uint>(), new Dictionary<uint, float>());
        if (!where.ContainsKey(evt)) return (plays, stops);
        Event(evt);
        foreach (var a in Node(WwiseFnv.GetHash(evt)).Take(1).Select(h => h.Data).OfType<HierarchyEvent>().SelectMany(e => e.EventActionIds)
            .SelectMany(x => Node(x).Take(1)).Select(h => h.Data).OfType<HierarchyEventAction>()) {
            if (a.EventActionType.ToString().StartsWith("Play")) plays.Add(a.ReferencedId);
            else if (a.EventActionType.ToString().StartsWith("Stop")) stops[a.ReferencedId] = Fade(a);
        }
        return (plays, stops);
    }
    static float Fade(HierarchyEventAction a) => a.PropBundle.Props.Where(p => p.Id == 16).Select(p => p.Value.u32 / 1000f).FirstOrDefault();
    public List<Voice> Voices(string evt) {
        Event(evt);
        KnowsSurface = false;
        falls = evt.Contains("KillPlaneFalling");
        var r = new List<Voice>();
        float dbAction = 0, actionDelay = 0, enters = 0;
        void Walk(uint id) {
            foreach (var h in Node(id).Take(1))
                switch (h.Data) {
                    case HierarchyEvent e:
                        foreach (var a in e.EventActionIds) Walk(a);
                        break;
                    case HierarchyEventAction a:
                        if (a.EventActionType.ToString().StartsWith("Play")) {
                            float V(int k) => a.PropBundle.Props.Where(p => p.Id == k).Select(p => p.Value.f32).FirstOrDefault();
                            (dbAction, actionDelay, enters) = (V(0) + V(6), ActionDelay(a), Fade(a));
                            Walk(a.ReferencedId);
                            (dbAction, actionDelay, enters) = (0, 0, 0);
                        }
                        break;
                    case HierarchyMusicSegment c:
                        foreach (var x in c.ChildIds) Walk(x);
                        break;
                    case HierarchyMusicRandomSequenceContainer c:
                        if (c.ChildIds.Length > 0) Walk(c.ChildIds[0]);
                        break;
                    case HierarchyMusicTrack t:
                        Track(t);
                        break;
                    case HierarchySwitchContainer c:
                        {
                            var target = c.GroupId == Group1P ? Enemy ? EnemyThirdPerson : FirstPerson : c.GroupId == HitGroup
                                ? Shooter : c.DefaultSwitch;
                            if (Surface is {} s && c.GroupId == SurfaceGroup) {
                                KnowsSurface = true;
                                target = SurfaceNames[s];
                            } else if (Surface != null && c.GroupId == TeamGroup) target = Self;
                            if (Choices.TryGetValue(c.GroupId, out var tied)) target = tied;
                            foreach (var x in c.SwitchPackages.Where(x => x.SwitchId == target))
                                foreach (var y in x.NodeIds ?? []) Walk(y);
                            break;
                        }
                    case HierarchyLayerContainer c:
                        foreach (var x in c.ChildIds) Walk(x);
                        break;
                    case HierarchyRandomSequenceContainer c when Whole && c.TransitionMode.ToString() == "TriggerRate"
                        && c.PlaylistFlags.ToString().Contains("IsContinuous") && c.LoopCount == 1: {
                        var before = actionDelay;
                        foreach (var x in c.ChildIds) {
                            Walk(x);
                            actionDelay += (c.TransitionTime ?? 0) / 1000;
                        }
                        actionDelay = before;
                        break;
                    }
                    case HierarchyRandomSequenceContainer c when c.ChildIds.All(x => Datum(x) is HierarchySoundSfxVoice):
                        Store(c.ChildIds, c.BaseParams, c);
                        break;
                    case HierarchyRandomSequenceContainer c:
                        if (c.ChildIds.Length > 0) Walk(c.ChildIds[0]);
                        break;
                    case HierarchySoundSfxVoice s:
                        Store([id], s.BaseParams);
                        break;
                }
        }
        // Music track: each part enters at its instant, with the ends trimmed (times in ms).
        void Track(HierarchyMusicTrack t) {
            foreach (var p in t.Playlist)
                if (Audio(p.SourceId) is { Length: > 44 } d) {
                    var (pcm, c, rate) = WwiseVorbis.Read(d);
                    int A(double ms) => (int)(ms / 1000 * rate) * c;
                    var i = Math.Clamp(A(p.BeginTrimOffset), 0, pcm.Length);
                    var f = Math.Clamp(pcm.Length + A(p.EndTrimOffset), i, pcm.Length);
                    var db = Itself(t.BaseParams) + Inherited(t.BaseParams.DirectParentId, t.BaseParams.OverrideBusId) + dbAction;
                    r.Add(new(db, actionDelay + (float)Math.Max(0, p.PlayAt + p.BeginTrimOffset) / 1000, 0, 0,
                        [new(pcm[i..f], c, rate)], Enemy ? [.. Enumerable.Repeat(1f, CurvePoints)] : []));
                    Log.Step("Music read", $"{evt}: {db:0.0} dB, starts at {p.PlayAt + p.BeginTrimOffset:0} ms");
                }
        }
        void Store(uint[] ids, BaseHierarchy b, HierarchyRandomSequenceContainer? rep = null) {
            last = b;
            var v = new List<Variant>();
            var circles = false;  // the sound itself repeats without end (property 58, Loop, at zero): music
            foreach (var i in ids)
                if (Node(i).First().Data is HierarchySoundSfxVoice s
                    && (known.TryGetValue(s.Source.SourceId, out var one) ? one : Audio(s.Source.SourceId) is { Length: > 44 } d
                        && WwiseVorbis.Read(d) is var (p, c, t) ? new(p, c, t) : null) is {} variant) {
                    v.Add(variant);
                    if (Ambient) known[s.Source.SourceId] = variant;
                    circles |= s.BaseParams.PropBundle.Props.Any(q => q.Id == 58 && q.Value.u32 == 0);
                }
            if (v.Count == 0) return;
            var af = b.PropBundle.PropRanges.Where(p => p.Id == 2).ToArray();
            var db = Itself(b) + Inherited(b.DirectParentId, b.OverrideBusId) + dbAction;
            if (Surface != null || Ambient) {
                // here the variation, the delay and the distance are written in the nodes above the sounds
                float Sum(int id) => Chain(b).Sum(q => Prop(q, id));
                float Low(int id) => Chain(b).Sum(q => q.PropBundle.PropRanges.Where(p => p.Id == id).Select(p => p.Min.f32).FirstOrDefault());
                float High(int id) => Chain(b).Sum(q => q.PropBundle.PropRanges.Where(p => p.Id == id).Select(p => p.Max.f32).FirstOrDefault());
                var cents = Sum(2);
                r.Add(new(db, Sum(59) + actionDelay, cents + Low(2), cents + High(2), v,
                    Distance(b))
                    { Quieter = Low(0), Louder = High(0) });
                if (Ambient && rep is { LoopCount: not 1 } && rep.PlaylistFlags.ToString().Contains("IsContinuous")) {
                    var pause = (rep.TransitionTime ?? 0) / 1000;
                    var lap = v.Min(x => x.Pcm.Length / (float)Math.Max(1, x.Channels * x.Rate));
                    (r[^1].Gap, r[^1].GapVaries) = (rep.TransitionMode.ToString() == "TriggerRate" ? Math.Max(0, pause - lap) : rep.TransitionMode.ToString() == "Delay" ? pause : 0, High(59));
                }
                if (!Whole && !Ambient) return;
                r[^1].Enters = enters;
                r[^1].Bends = Chain(b).SelectMany(q => q.RtpcList).Where(p => (int)p.ParamId == 2 && p.RtpcType.ToString() == "GameParameter")
                    .Select(p => p.ConversionTable.GraphPoints[^1].To).DefaultIfEmpty().Max();
                if (circles && v.Count == 1) (r[^1].Recovery, r[^1].Times) = (v[0].Pcm.Length / (float)Math.Max(1, v[0].Channels * v[0].Rate), 0);
                return;
            }
            r.Add(new(db, Prop(b, 59) + actionDelay, Prop(b, 2) + (af.Length > 0 ? af[0].Min.f32 : 0),
                Prop(b, 2) + (af.Length > 0 ? af[0].Max.f32 : 0), v, Enemy ? Distance(b) : []));
            if (circles && v.Count == 1 && !Enemy) {
                r[^1].Recovery = v[0].Pcm.Length / (float)Math.Max(1, v[0].Channels * v[0].Rate);
                r[^1].Times = 0;
                Log.Step("Looping sound", $"{evt}: the sound itself, without end");
            } else if (rep is { LoopCount: not 1 } && rep.PlaylistFlags.ToString().Contains("IsContinuous") && !Enemy) {
                var lasts = v.Min(x => x.Pcm.Length / (float)Math.Max(1, x.Channels * x.Rate));
                var tt = (rep.TransitionTime ?? 0) / 1000;
                var mode = rep.TransitionMode.ToString();
                var crosses = mode.StartsWith("CrossFade") ? Math.Min(tt, lasts / 2) : 0;
                var recovery = mode == "TriggerRate" ? tt : mode == "Delay" ? lasts + tt : lasts - crosses;
                if (recovery > .05f) {
                    r[^1].Recovery = recovery;
                    r[^1].Crosses = crosses;
                    r[^1].Times = rep.LoopCount == 0 ? 0 : rep.LoopCount * v.Count;
                    Log.Step("Looping sound",
                        $"{evt}: every {recovery:0.00} s, {(rep.LoopCount == 0 ? "without end" : r[^1].Times + " times")}, crosses {crosses:0.0} s");
                }
            }
            Log.Step("Sound read", $"{evt}: {v.Count} variations, {db:0.0} dB, delay {Prop(b, 59) * 1000:0} ms");
        }
        Walk(WwiseFnv.GetHash(evt));
        return r;
    }

    // The structure of the event: what plays together, what is rolled and at what volume.
    IEnumerable<Hierarchy> Node(uint id) => ((IEnumerable<Hierarchy>)typeof(WwiseProvider).GetMethod("GetHierarchiesById",
        BindingFlags.NonPublic | BindingFlags.Instance)!.Invoke(wwise, [id])!).OrderBy(Language);
    static string Props(BaseHierarchy b) => string.Join(" ",
        b.PropBundle.Props.Select(p => $"p{p.Id}={p.Value.f32:0.##}")
        .Concat(b.PropBundle.PropRanges.Select(p => $"r{p.Id}={p.Min.f32:0.##}..{p.Max.f32:0.##}")))
        + $" bus={b.OverrideBusId} parent={b.DirectParentId} rtpc={b.RtpcList.Length} states={b.StateGroups.Length} max={b.AdvSettingsParams?.MaxNumInstance} {b.AdvSettingsParams?.AdvSettingsFlags}";
    public void Tree(string evt) {
        Event(evt);
        Tree(WwiseFnv.GetHash(evt), 0, []);
    }
    void Tree(uint id, int level, HashSet<uint> seen) {
        var m = new string(' ', level * 2);
        if (!seen.Add(id)) {
            Console.WriteLine($"{m}{id} (repeated)");
            return;
        }
        foreach (var h in Node(id).Take(1))
            switch (h.Data) {
                case HierarchyEvent e:
                    Console.WriteLine($"{m}EVENT {id}");
                    foreach (var a in e.EventActionIds) Tree(a, level + 1, seen);
                    break;
                case HierarchyEventAction a:
                    Console.WriteLine(
                        $"{m}ACTION {a.EventActionType} {string.Join(" ", a.PropBundle.Props.Select(p => $"p{p.Id}={p.Value.f32:0.##}"))} {Newtonsoft.Json.JsonConvert.SerializeObject(a.ActionData)}");
                    Tree(a.ReferencedId, level + 1, seen);
                    break;
                case HierarchySoundSfxVoice s:
                    Console.WriteLine($"{m}SOUND {id} wem {s.Source.SourceId} {Props(s.BaseParams)}");
                    break;
                case HierarchyRandomSequenceContainer c:
                    Console.WriteLine(
                        $"{m}{c.Mode}/{c.RandomMode} {id} laps {c.LoopCount} {c.PlaylistFlags} mode {c.TransitionMode} {c.TransitionTime} evita {c.AvoidRepeatCount} {Props(c.BaseParams)}");
                    foreach (var x in c.ChildIds) Tree(x, level + 1, seen);
                    break;
                case HierarchySwitchContainer c:
                    Console.WriteLine(
                        $"{m}CHOICE {id} {c.GroupType} group {c.GroupId} default {c.DefaultSwitch} {Props(c.BaseParams)}");
                    foreach (var x in c.SwitchPackages) {
                        Console.WriteLine($"{m} [{x.SwitchId}]");
                        foreach (var y in x.NodeIds ?? []) Tree(y, level + 1, seen);
                    }
                    break;
                case HierarchyLayerContainer c:
                    Console.WriteLine($"{m}LAYERS {id} {c.Layers.Length} curves {Props(c.BaseParams)}");
                    foreach (var x in c.ChildIds) Tree(x, level + 1, seen);
                    break;
                default:
                    Console.WriteLine($"{m}{h.Type} {id}");
                    break;
            }
    }
}
