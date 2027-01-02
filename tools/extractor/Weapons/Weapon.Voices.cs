using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Assets.Objects.Properties;
using CUE4Parse.UE4.Objects.Core.Misc;
using System.Collections.Concurrent;

// The narration, in English or else in the language installed: the lines of the announcer and those of each agent, by the moment
// the game says them. Each agent has a voice component whose tables tie a moment to a sound; the newest one, which the character
// uses, inherits from the old ones.
// voices/<agent>.voices holds what one hears of one's own agent, <agent>.enemy.voices what one hears of an enemy (almost nothing, as in
// the game), Announcer.voices the announcer: "TVO1"; how many lines; for each one, the moment and then its sound, as in the surfaces.
sealed partial class Weapon {
    const string VoicesVersion = "TVO3";

    static readonly (string Moment, string Event)[] AnnouncerLines = [("last-enemy", "OneEnemyRemaining"), ("last-standing", "LastStanding"),
        ("30-seconds", "ThirtySecLeft"), ("10-seconds", "TenSecLeft"), ("ace", "Ace"), ("clutch", "Clutch"), ("flawless", "Flawless"),
        ("spike-planted", "ObjectivePlanted"),
        ("deathmatch", "ModeDeathmatch"), ("fight", "Fight"), ("one-minute", "TimeRemainingOneMinute"), ("10-kills", "KillsRemaining10"),
        ("5-kills", "KillsRemaining5"), ("1-kill", "KillsRemaining1"), ("spree", "KillingSpree"), ("quick-kills", "QuickMultiKills")];

    // Table of the component, number of its key in the editor, and the moment.
    static readonly (string Table, int Key, string Moment)[] AgentLines = [("KillsVO", 0, "kill"), ("KillsVO", 2, "triple"),
        ("KillsVO", 9, "quadra"), ("KillsVO", 10, "ace"), ("KillsVO", 12, "headshot"), ("KillsVO", 13, "knife"), ("RoundEndVO", 1, "last"),
        ("RoundEndVO", 2, "barely"), ("RoundEndVO", 10, "clutch"), ("RoundEndVO", 12, "flawless"), ("RoundEndVO", 17, "last-knife"),
        ("EffortVO", 0, "pain-fall"), ("EffortVO", 1, "pain-high"), ("EffortVO", 2, "pain-medium"), ("EffortVO", 3, "pain-light"),
        ("EffortVO", 6, "death"), ("BubbleDownVO", 7, "start"),
        ("TacticalVO", 5, "defuse-late"), ("TacticalVO", 42, "spike-planted"), ("TacticalVO", 43, "defuse-resume"), ("RoundEndVO", 0, "defused")];

    // What an agent says when the barriers fall depends on the side and on how the match is going.
    static readonly (string Moment, string Side, uint State)[] Starts = [("start-attack", "Attacker", 2788587059),
        ("start-attack-winning", "Attacker", 4096027421), ("start-attack-losing", "Attacker", 1467577935),
        ("start-defense", "Defender", 2788587059), ("start-defense-winning", "Defender", 4096027421),
        ("start-defense-losing", "Defender", 1467577935)];

    public static int Voices(DefaultFileProvider game, string data, string? first, bool only = false) {
        var folder = Directory.CreateDirectory(Path.Combine(data, "voices")).FullName;
        var all = Agents(game);
        var failed = 0;
        void Try(string who, Action a) {
            try { a(); } catch (Exception x) {
                failed++;
                Log.Step("Notice", $"voice of {who} not read: {x.Message}");
            }
        }
        // what is already there stays: a reading that stopped halfway goes on from where it was
        bool Has(string who) {
            var file = Path.Combine(folder, who + ".voices");
            if (!File.Exists(file)) return false;
            using var f = File.OpenRead(file);
            var tag = new byte[4];
            return f.Read(tag) == 4 && System.Text.Encoding.ASCII.GetString(tag) == VoicesVersion && Versions.IsCurrent(file);
        }
        bool Wanted(string who) => only ? who == first : !Has(who);
        if (Wanted("Announcer"))
            Try("Announcer", () => {
                WriteLines(game, Path.Combine(folder, "Announcer.voices"), false, [.. AnnouncerLines.Select(l => (l.Moment, "Play_VO_Announcer_" + l.Event))]);
                Versions.Done(Path.Combine(folder, "Announcer.voices"));
            });
        Parallel.ForEach(Partitioner.Create(all.Where(a => Wanted(a.File)).OrderBy(a => a.File != first).ToList().AsEnumerable(),
            EnumerablePartitionerOptions.NoBuffering), new ParallelOptions { MaxDegreeOfParallelism = 4 }, a => Try(a.Name, () => {
            var lines = LinesOf(game, a, all);
            WriteLines(game, Path.Combine(folder, a.File + ".enemy.voices"), true, [.. lines.Where(l => l.Moment == "death")]);
            WriteLines(game, Path.Combine(folder, a.File + ".voices"), false, lines);
            Versions.Done(Path.Combine(folder, a.File + ".voices"));
        }));
        Log.Step("Voices ready", $"{failed} failed");
        return failed > 0 ? 1 : 0;
    }

    static List<(string Moment, string Event)> LinesOf(DefaultFileProvider game, Agent a, List<Agent> all) {
        var component = game.LoadPackage(a.Character).GetExports()
            .First(e => e.ExportType.EndsWith("VOComponent_C") && !e.ExportType.Contains("Ult")
                && !e.ExportType.Contains("PostDeath") && e.Name.EndsWith("_GEN_VARIABLE"));
        var category = Stats.Inheritance(component);
        var r = new List<(string, string)>();
        foreach (var (table, key, moment) in AgentLines)
            if (Keyed(category, table).FirstOrDefault(k => k.Key == key).Value is {} v && Stats.Package(v) is {} e) r.Add((moment, Brief(e)));
        if (Keyed(category, "BubbleDownVO").FirstOrDefault(k => k.Key == 0).Value is {} start && Stats.Package(start) is {} s)
            foreach (var q in Starts) r.Add((q.Moment, Brief(s)));
        // lines for one victim in particular: "kill Wushu"
        foreach (var (table, moment) in new[] { ("CharacterSpecificKillVO", "kill"), ("CharacterSpecificRoundEndVO", "last") })
            foreach (var group in Keyed(category, table).Select(k => (k.Value as FScriptStruct)?.StructType).OfType<IPropertyHolder>())
                foreach (var e in Pairs(Stats.Part(group, "RelatedCharacters")).Select(k => Stats.Package(k.Value)).OfType<string>().Select(Brief)) {
                    var who = Letters(e[(e.LastIndexOf('_') + 1)..]);
                    who = OldNames.GetValueOrDefault(who, who);
                    if (all.FirstOrDefault(x => Letters(x.File) == who || Letters(x.Name) == who) is {} victim) r.Add(($"{moment} {victim.File}", e));
                    else Log.Step("Notice", $"{a.Name}: who is {e}?");
                }
        return [.. r.DistinctBy(l => l.Item1)];
    }

    // Agents that some events call by a name from before their release.
    static readonly Dictionary<string, string> OldNames = new() { ["hawk"] = "wushu", ["stealthboi"] = "stealth", ["stealthbo"] = "stealth",
        ["aamir"] = "gumshoe" };

    static string Letters(string s) => string.Concat(s.Where(char.IsLetter)).ToLowerInvariant();

    static IEnumerable<(int Key, object? Value)> Pairs(object? v) {
        if (v is not UScriptMap m) yield break;
        foreach (var (k, x) in m.Properties) {
            var name = k.GenericValue?.ToString() ?? "";
            var digits = string.Concat(name.Reverse().TakeWhile(char.IsDigit).Reverse());
            if (digits != "") yield return (int.Parse(digits), x?.GenericValue);
        }
    }

    // A component keeps only what changed in relation to the one it inherits from.
    static List<(int Key, object? Value)> Keyed(List<UObject> category, string table) => [.. category
        .SelectMany(o => Pairs(o.Properties.FirstOrDefault(p => p.Name.Text == table)?.Tag?.GenericValue)).DistinctBy(k => k.Key)];

    static void WriteLines(DefaultFileProvider game, string output, bool enemy, List<(string Moment, string Event)> lines) {
        var reader = new Sounds(game) { Surface = 0, Enemy = enemy };
        var read = new List<(string Moment, List<Sounds.Voice> Voices)>();
        foreach (var (moment, e) in lines) {
            reader.Choices.Clear();
            // heard by who dies, the game puts the noise of the radio before the groan: what the others hear is only the groan
            reader.Enemy = enemy || moment == "death";
            if (Starts.FirstOrDefault(s => s.Moment == moment) is { Side: not null } start) reader.Tie(start.Side, start.State);
            var voices = reader.Voices(e).Where(v => v.Variants.Count > 0).ToList();
            if (voices.Count > 0) read.Add((moment, voices));
        }
        // of an enemy almost nothing is heard, but someone without a single line is a reading that failed
        if (!enemy && lines.Count > 0 && read.Count == 0) throw new InvalidDataException("none of the lines has its audio in the installed game");
        var tmp = output + ".parcial";
        using (var w = new BinaryWriter(new BufferedStream(File.Create(tmp), 1 << 20))) {
            w.Write(System.Text.Encoding.ASCII.GetBytes(VoicesVersion));
            w.Write(read.Count);
            foreach (var (moment, voices) in read) {
                Text(w, moment);
                WriteVoices(w, voices);
            }
            foreach (var v in read.SelectMany(q => q.Voices)) {
                w.Write(v.Quieter);
                w.Write(v.Louder);
                foreach (var g in v.Curve) w.Write(g);
            }
        }
        File.Move(tmp, output, true);
        Log.Step("Voice read", $"{Path.GetFileName(output)}: {string.Join(", ", read.Select(q => $"{q.Moment} {q.Voices.Sum(v => v.Variants.Count)}"))}");
    }
}
