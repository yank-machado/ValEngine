// What only the deathmatch has: where people start on each map, and what is seen and heard of the health a dead one leaves. Goes only to
// the local data folder.
sealed partial class Weapon {
    // "TRD1"; textures; materials; paints; maps: code and starts, each one with its feet, whether the match begins there and the ways it may
    // face; effects; sounds, each voice with how much its volume varies and its volume by distance.
    static readonly string[] DeathmatchMaps = ["Ascent", "Bonsai", "Canyon", "Duality", "Foxtrot", "Infinity", "Jam", "Juliett", "Pitt", "Plummet",
        "Port", "Rook", "Triad"];
    static readonly string[] PackSounds = ["Play_Health_Pack_Creation", "Play_Health_Pack_Loop", "Play_Health_Pack_Pickup"];

    public void Deathmatch(string output) {
        mats.Largest = 1024;
        const string mode = "/Game/GameModes/Deathmatch/";
        using var body = new MemoryStream();
        using var w = new BinaryWriter(body);
        w.Write(DeathmatchMaps.Length);
        foreach (var map in DeathmatchMaps) {
            var starts = new Map(game, map).FreeForAll();
            if (starts.Count(s => s.IsInitial) == 0) throw new InvalidDataException($"no deathmatch starts in {map}");
            Text(w, map);
            w.Write(starts.Count);
            foreach (var s in starts) {
                w.Write(s.Feet.X);
                w.Write(s.Feet.Y);
                w.Write(s.Feet.Z);
                w.Write(s.IsInitial ? 1 : 0);
                w.Write(s.Yaws.Length);
                foreach (var y in s.Yaws) w.Write(y);
            }
            Log.Step("Deathmatch starts", $"{map}: {starts.Count}, {starts.Count(s => s.IsInitial)} of them for the beginning");
        }
        var part = new Effects(game);
        void Add(string action, string from, string name, string point) {
            if (ParticleOf(from, name) is {} file) part.Newer(action, file, point, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1], 0, 0);
            else throw new InvalidDataException($"effect of the health pack not found: {name} in {Brief(from)}");
        }
        Add("pack", mode + "GameObject_HealthPack", "VFX_HealthPack", "Root");
        w.Write(0);
        part.Write(w, Text, OfParticle, WriteMesh);
        w.Write(0);
        w.Write(0);
        w.Write(PackSounds.Length);
        foreach (var name in PackSounds) {
            var voices = new Sounds(game) { Surface = 0 }.Voices(name).Where(v => v.Variants.Count > 0).ToList();
            if (voices.Count == 0) throw new InvalidDataException($"sound not found: {name}");
            Text(w, name);
            WriteVoices(w, voices);
            foreach (var v in voices) {
                w.Write(v.Quieter);
                w.Write(v.Louder);
                foreach (var g in v.Curve) w.Write(g);
            }
            Log.Step("Sound of the health pack", $"{name}: {string.Join(", ", voices.Select(v => $"{v.Variants.Max(x => x.Pcm.Length / (float)(x.Channels * x.Rate)):0.0} s at {v.Db:0.0} dB"))}");
        }
        var tmp = output + ".partial";
        using (var o = new BinaryWriter(File.Create(tmp))) {
            o.Write("TRD1"u8);
            Map.WriteMaterials(o, mats.Textures, allReady);
            Paints.Write(o, paints);
            o.Write(body.ToArray());
        }
        File.Move(tmp, output, true);
        foreach (var (k, n) in mats.Notices.Concat(original.Notices)) Log.Step("Notice", $"{k}: {n}");
        Log.Step("Deathmatch ready", $"{new FileInfo(output).Length / 1048576.0:0.0} MB in {output}");
    }
}
