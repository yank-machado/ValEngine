using CUE4Parse.FileProvider;

// The files and folders of the data folder, and how each one is read: the commands of Program and the reading again of Refresh go through here.
// The application has its own list, in src/app/game_data.cpp, and the numbers are in data_versions.txt.
static class DataFiles {
    // A file of its own. Command: what Program calls it, with the file to write; null when the command needs more than that.
    public sealed record Single(string Name, string? Command, Func<DefaultFileProvider, string, int> Read);

    // A folder with a file for each agent or weapon. Part: of the name, null for all; again: also what is already there.
    public sealed record Folder(string Name, Func<DefaultFileProvider, string, string?, bool, int> Read);

    public static readonly Single[] Singles = [
        new("Game.hud", "hud", Hud.Read),
        new("Sky.map", "sky", (p, file) => Done(() => new Map(p, "Ascent").ConvertSky(file))),
        new("Bot.bot", "bot", (p, file) => Done(() => new Weapon(p).Bot(file))),
        new("Spike.spike", "spike", (p, file) => Done(() => new Weapon(p).Spike(file))),
        new("Deathmatch.dm", "deathmatch", (p, file) => Done(() => new Weapon(p).Deathmatch(file))),
        new("Impacts.fx", "impacts", (p, file) => Done(() => new Weapon(p).Impacts(file))),
        new("WeaponStats.txt", "table", Stats.Table),
        .. Weapon.AgentsWithAbilities.Select(a => new Single(a.File, null, (p, file) => Done(() => new Weapon(p).Abilities(a.Agent, file)))),
    ];

    public static readonly Folder[] Folders = [
        new("hands", Weapon.Hands),
        new("agents", Weapon.AgentBodies),
        new("voices", Weapon.Voices),
        new("icons", (p, data, part, _) => Icons.Everything(p, data, part)),
    ];

    static int Done(Action read) {
        read();
        return 0;
    }
}
