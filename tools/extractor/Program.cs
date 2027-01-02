// Command line of the extractor. It only reads the game files installed on this computer.
if (args.Length < 1) {
    Console.Error.WriteLine("""
        usage: extractor <command> [arguments]
          setup <data folder>                            map, bot, weapons and knife: what the game needs to open
          all <data folder> [part of the name]           every weapon and skin
          refresh <data folder> <file>...                files that are already there, again
          weapons <data folder> <weapon>...              weapons and their skin lists
          skin <output.weapon> <chroma> <level>          one skin
          skins <output.skins> <weapon>                  skin list of a weapon
          skin-text <data folder> <first weapon>         optional local Chinese labels and pinyin
          table <output.txt>                             stats of the weapons
          hands <data folder> [part of the name]         first person arms of the agents
          agents <data folder> [part of the name]        whole body of the agents, for the bots
          surfaces <data folder>                         steps of the agents and bullets, by surface
          voices <data folder> [agent to read first]     narration: the lines of the announcer and of the agents
          impacts <output.fx>                            marks and blood
          hud <output.hud>                               drawings and fonts of the HUD
          icons <data folder> [part of the name]         pictures of the skins, for the Collection
          bot <output.bot>                               the bot
          spike <output.spike>                           the spike and its defuser
          deathmatch <output.dm>                         where people start in it, and the health packs
          abilities <agent> <output.abilities>           what is seen and heard of the abilities of an agent
          map <map code> <output.map>                    a map
          sky <output.map>                               the sky of Ascent and what is seen far away
          air <map code> <output.map>                    only the light in the air of a map
          kill-banners <data folder> [part of the name]  kill banners
          banner-list <data folder> | skull <data folder>
        The other commands only study the game files: see StudyCommands.cs.
        """);
    return 2;
}
CUE4Parse.FileProvider.DefaultFileProvider p;
try {
    p = Game.Open();
} catch (SettingsException e) {
    Log.Step("Check the .env file", e.Message);
    return 3;
}
if (args[0] == "all")
    return Extract.Everything(p, args[1], args.ElementAtOrDefault(2));  // all skins at once: all <data folder> [part of the name]
if (args[0] == "worker") return Extract.Worker(p, args[1], int.Parse(args[2]), int.Parse(args[3]), int.Parse(args[4]));
if (args[0] == "setup") {
    var folder = Directory.CreateDirectory(args[1]).FullName;
    new Map(p, "Ascent").ConvertAsset(Path.Combine(folder, "Ascent.map"));
    new Map(p, "Ascent").ConvertSky(Path.Combine(folder, "Sky.map"));
    new Weapon(p).Bot(Path.Combine(folder, "Bot.bot"));
    foreach (var f in new[] { "Ascent.map", "Sky.map", "Bot.bot" }) Versions.Done(Path.Combine(folder, f));
    ReadWeapons(folder, Weapon.All.Select(a => a.Name).Append("Knife"));
    return 0;
}
if (args[0] == "refresh") return Refresh.Files(p, args[1], args.Skip(2));
if (args[0] == "air") new Map(p, args[1]).ConvertAir(args[2]);
if (DataFiles.Singles.FirstOrDefault(s => s.Command == args[0]) is {} single) return Keep(args[1], single.Read(p, args[1]));
if (DataFiles.Folders.FirstOrDefault(f => f.Name == args[0]) is {} many) return many.Read(p, args[1], args.ElementAtOrDefault(2), false);
if (args[0] == "map") {
    new Map(p, args[1]).ConvertAsset(args[2]);
    return Keep(args[2]);
}
if (args[0] == "banner-list") {
    // only the list of which skin uses which banner
    KillBanners.List(p, args[1]);
    return 0;
}
if (args[0] == "kill-banners")
    // kill banners of all collections: kill-banners <data folder> [part of the name]
    return args.Length > 2 ? KillBanners.Everything(p, args[1], args[2])
        : Keep(Path.Combine(args[1], "banners", "list.txt"), KillBanners.Everything(p, args[1], null));
if (args[0] == "surfaces") return Keep(Path.Combine(args[1], "surfaces", "list.txt"), Weapon.Surfaces(p, args[1]));
if (args[0] == "skull")
    return KillBanners.Skull(p, args[1]);  // only the uncensored drawings of the kill banner: skull <data folder>
if (args[0] == "weapon") new Weapon(p, args.ElementAtOrDefault(2) ?? "Vandal").ConvertAsset(args[1]);
if (args[0] == "weapons") ReadWeapons(args[1], args.Skip(2));
if (args[0] == "abilities") {
    new Weapon(p).Abilities(args[1], args[2]);
    return Keep(args[2]);
}
if (args[0] == "skin-text") return Weapon.SkinText(p, args[1], args[2]);
if (args[0] == "skins") new Weapon(p, args.ElementAtOrDefault(2) ?? "Vandal").Catalog(args[1]);
if (args[0] == "skin") {
    Weapon.ConvertSkin(p, args[1], args[2], args[3]);
    return Keep(args[1]);
}
return StudyCommands.Run(p, args);

void ReadWeapons(string folder, IEnumerable<string> names) {
    foreach (var a in names) {
        new Weapon(p, a).ConvertAsset(Path.Combine(folder, a + ".weapon"));
        new Weapon(p, a).Catalog(Path.Combine(folder, a + ".skins"));
        Versions.Done(Path.Combine(folder, a + ".weapon"));
    }
}

// The file was read whole: from now on it has the version of data_versions.txt.
int Keep(string file, int result = 0) {
    if (result == 0) Versions.Done(file);
    return result;
}
