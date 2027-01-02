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

// Converts weapon + first person arms to the engine's .weapon format.
// "TRAm" (weapon) or "TRAt" (skin); textures; materials; paints; portrait texture (skin only); hand reflection (base weapon only); models (arms only in the
// base weapon, weapon, magazine); animations with the local pose of each bone per frame,
// sounds with the time of each one and the interval in which the magazine falls; sound events already decoded.
sealed partial class Weapon {
    // Menu name, main file and list of mandatory pieces. Everything else (model, magazine, animations, sounds and stats) comes
    // from the main file.
    public static readonly (string Name, string Primary, string List)[] All =
        [("Classic", "Sidearms/BasePistol/BasePistol", "BasePistolPrimaryAsset"),
        ("Shorty", "Sidearms/Slim/SawedOffShotgun", "SlimPrimaryAsset"),
        ("Frenzy", "Sidearms/AutoPistol/AutomaticPistol", "AutoPistolPrimaryAsset"),
        ("Ghost", "Sidearms/Luger/LugerPistol", "LugerPrimaryAsset"),
        ("Bandit", "Sidearms/Compact/CompactPistol", "Compact_PrimaryAsset"),
        ("Sheriff", "Sidearms/Revolver/RevolverPistol", "RevolverPrimaryAsset"),
        ("Stinger", "SubMachineGuns/Vector/Vector", "VectorPrimaryAsset"),
        ("Spectre", "SubMachineGuns/MP5/SubMachineGun_MP5", "MP5PrimaryAsset"),
        ("Bucky", "Shotguns/PumpShotgun/PumpShotgun", "PumpShotgunPrimaryAsset"),
        ("Judge", "Shotguns/AutoShotgun/AutomaticShotgun", "AutoShotgunPrimaryAsset"),
        ("Bulldog", "Rifles/Burst/AssaultRifle_Burst", "BurstPrimaryAsset"),
        ("Guardian", "SniperRifles/DMR/DMR", "DMRPrimaryAsset"),
        ("Phantom", "Rifles/Carbine/AssaultRifle_ACR", "CarbinePrimaryAsset"),
        ("Vandal", "Rifles/AK/AssaultRifle_AK", "AKPrimaryAsset"),
        ("Warden", "Rifles/BattleRifle/BattleRifle", "BattleRifle_PrimaryAsset"),
        ("Marshal", "SniperRifles/Leversniper/LeverSniperRifle", "LeverSniperPrimaryAsset"),
        ("Outlaw", "SniperRifles/Doublesniper/DS_Gun", "DS_Gun_PrimaryAsset"),
        ("Operator", "SniperRifles/Boltsniper/BoltSniper", "BoltSniperPrimaryAsset"),
        ("Ares", "HvyMachineGuns/LMG/LightMachineGun", "LMGPrimaryAsset"),
        ("Odin", "HvyMachineGuns/HMG/HeavyMachineGun", "HMGPrimaryAsset")];
    // 180 degree rotation: that of the game's reflection point
    const string Weapons = "/Game/Equippables/Guns/", HandReflection =
        "/Game/Blueprints/LightStudio/HDRI/Weapon/Ares_HDRI_FirstPerson.Ares_HDRI_FirstPerson";
    public const string Knife = "/Game/Equippables/Melee/Ability_Melee_Base";
    // The knife is not in the weapon list: it is not bought and its logic is different. Its skins swap the effects of this common
    // knife, each kind of knife (karambit, fan, axe) with its own.
    const string KnifeFx = "/Game/Equippables/Melee/_Archetypes/Tactical/FXC/FXC_Melee_Tactical_";
    readonly DefaultFileProvider game;
    readonly Materials mats;
    readonly List<Material> allReady = [];
    readonly List<Paint?> paints = [];
    readonly Paints original;
    readonly string primary, list, folder;
    readonly Stats stats;
    readonly List<UObject> category;

    // How the panels of the game show it: names and icons.
    public List<UObject> Interface() => Stats.Package(Stats.Value(Stats.Inheritance(Stats.Standard(game, list)), "UIData")) is {} ui
        ? Stats.Inheritance(Stats.Standard(game, ui)) : [];
    public static IEnumerable<(string File, string Feed, string Icon)> Faces(DefaultFileProvider game) =>
        Agents(game).Select(a => (a.File, a.Face, a.Icon));
    public Weapon(DefaultFileProvider game, string name = "Vandal", bool ofPerson = false) {
        this.game = game;
        mats = new(game) { OfWeapon = true };
        original = new(game, mats) { OfPerson = ofPerson };
        if (name == "Knife") {
            primary = Knife;
            folder = "";
            list = "";
            stats = new(game, primary);
            category = [.. stats.Category];
            return;
        }
        var a = All.FirstOrDefault(x => x.Name.Equals(name, StringComparison.OrdinalIgnoreCase));
        if (a.Name == null) throw new ArgumentException("unknown weapon: " + name);
        primary = Weapons + a.Primary;
        folder = a.Primary[..(a.Primary.LastIndexOf('/') + 1)];
        list = Weapons + folder + a.List;
        stats = new(game, primary);
        category = [.. stats.Category];
    }

    // Which weapon this skin belongs to, by the folder it lives in.
    public static string Holder(string path) => path.Contains("/Equippables/Melee/", StringComparison.OrdinalIgnoreCase) ? "Knife"
        : All.First(x =>
        path.Contains("/Guns/" + x.Primary[..(x.Primary.LastIndexOf('/') + 1)], StringComparison.OrdinalIgnoreCase)).Name;
    [DllImport("CUE4Parse-Natives")] static extern unsafe void nReadACLData(IntPtr tracks, FTransform* refPose,
        FTrackToSkeletonMap* map, FTransform* output);
    sealed record Pose(Quaternion R, Vector3 T, Vector3 S);
    static Pose P(FTransform t) => new(new((float)t.Rotation.X, (float)t.Rotation.Y, (float)t.Rotation.Z, (float)t.Rotation.W),
        new((float)t.Translation.X, (float)t.Translation.Y, (float)t.Translation.Z),
        new((float)t.Scale3D.X, (float)t.Scale3D.Y, (float)t.Scale3D.Z));
    static Matrix4x4 M(Pose p) => Matrix4x4.CreateScale(p.S) * Matrix4x4.CreateFromQuaternion(Quaternion.Normalize(p.R))
        * Matrix4x4.CreateTranslation(p.T);

    sealed class Model {
        public required string Name;
        public required string[] Bones;
        public required int[] Parents;
        public required Pose[] Base;
        public Pose[]? Rest;  // where the bones stay when no animation moves them, if it is not the base pose
        public required USkeletalMesh Mesh;
    }

    Model Open(string path) {
        var finds = game.LoadPackage(path).GetExports().OfType<USkeletalMesh>().ToArray();
        var s = finds.FirstOrDefault(m => path.EndsWith(m.Name, StringComparison.OrdinalIgnoreCase)) ?? finds.FirstOrDefault()
            ?? throw new InvalidDataException("no skinned model: " + path);
        var r = s.ReferenceSkeleton;
        return new Model { Name = s.Name, Mesh = s, Bones = [.. r.FinalRefBoneInfo.Select(b => b.Name.Text)],
            Parents = [.. r.FinalRefBoneInfo.Select(b => b.ParentIndex)], Base = [.. r.FinalRefBonePose.Select(P)] };
    }

    static object? First(List<UObject> c, params string[] fields) {
        foreach (var n in fields)
            if (Stats.Value(c, n) is {} v && v is not FPackageIndex { IsNull: true }) return v;
        return null;
    }

    static void Write(BinaryWriter w, Pose p) {
        w.Write(p.R.X);
        w.Write(p.R.Y);
        w.Write(p.R.Z);
        w.Write(p.R.W);
        w.Write(p.T.X);
        w.Write(p.T.Y);
        w.Write(p.T.Z);
        w.Write(p.S.X);
        w.Write(p.S.Y);
        w.Write(p.S.Z);
    }

    public static void Text(BinaryWriter w, string s) {
        var b = Encoding.UTF8.GetBytes(s);
        w.Write(b.Length);
        w.Write(b);
    }

    int combo = 3;  // knife swings before the sequence starts over

    // The effect of each action, declared in the parts of the main file.
    IEnumerable<(string Name, string Fxc)> Actions() {
        if (primary == Knife) {
            foreach (var (n, f) in new[] { (Names.Equip, "Equip"), (Names.FastEquip, "FastEquip"), (Names.Attack1, "Attack"),
                (Names.AttackAlt, "Attack_Alt"), (Names.Inspect, "Inspect") })
                yield return (n, KnifeFx + f);
            for (var i = 2; i <= combo; i++) yield return (Names.AttackPrefix + i, $"{KnifeFx}Attack_{i}");
            yield break;
        }
        string? From(string part, string field = "StateEffects") => Stats.Effect(Stats.Component(category, part), field);
        // Aiming, the Odin points to the same effect as from the hip, and its arms swing would shake the sight at each shot.
        string? OwnAiming() => From("ZoomedFiringState") is {} aiming && aiming != From("FiringState") ? aiming : null;
        foreach (var (name, fxc) in new[] { (Names.Equip, From("ReadyingState", "ReadyingEffects[0]")),
            (Names.Shoot, From("FiringState")), (Names.Reload, From("ReloadState")),
            (Names.Inspect, Stats.Package(Stats.Value(category, "Weapon Inspect"))),
            (Names.ReloadEmpty, From("ReloadStateEmpty")), (Names.ShootAiming, OwnAiming()),
            (Names.ShootAlt, From("FiringStateBurst") ?? From("FiringStateAirBurst")) })
            if (fxc != null) yield return (name, fxc);
    }

    // The draw of a gun that comes back by itself after the spike: only its animations and sounds. The knife has it among its actions.
    IEnumerable<(string Name, string Fxc)> InstantEquip() =>
        primary != Knife && Stats.Effect(Stats.Component(category, "ReadyingState"), "ReadyingEffects[2]") is {} fxc
            ? [(Names.FastEquip, fxc)] : [];

    static readonly (string Name, string Field, string LookupKey)[] looseSet = [(Names.Idle, "CharacterAnims1P", "IdleBase"),
        (Names.Breathe, "CharacterAnims1P", "IdleAdditive"), (Names.Run, "CharacterAnims1P", "Run"),
        (Names.Walk, "CharacterAnims1P", "Walk"), (Names.Jump, "CharacterAnims1P", "Jump"),
        (Names.Land, "CharacterAnims1P", "JumpLand"), (Names.Aim, "CharacterAnimsAltmode1P", "IdleBase"),
        (Names.AimRunning, "CharacterAnimsAltmode1P", "Run")];
    IEnumerable<string> Uses(string package) => game.TryLoadPackage(package, out var p)
        && p is IoPackage io ? io.ImportedPackages.Value.Where(q => q != null).Select(q => q!.Name) : [];
    static string Brief(string c) => c[(c.LastIndexOf('/') + 1)..];

    // Climbs from the skin's effect to the parent effect until it finds what it is looking for.
    string? Climb(string? fxc, Func<string, bool> suits) {
        if (fxc == null) return null;
        foreach (var o in Stats.Inheritance(Stats.Standard(game, fxc)))
            if (o.Owner?.Name is {} n && Uses(n).FirstOrDefault(suits) is {} r) return r;
        return null;
    }

    // Montage the effect plays on the arms or on the weapon. 1P_Animation is the common weapon's; 1P_Cosmetic_Animation, the
    // skin's attachments'. Whoever is closest to the skin decides; empty means "does not play".
    string? Plays(string fxc, bool arms, string field) {
        // Naru-Kami: the inspection's program always puts its second pair of montages, the one that changes the form.
        if (primary == Knife && Stats.Package(Stats.Value(Stats.Inheritance(Stats.Standard(game, fxc)),
            arms ? "Character1PAnimationChange" : "Melee1PAnimationChange")) is {} change) return change;
        foreach (var o in Stats.Inheritance(Stats.Standard(game, fxc)))
            foreach (var e in o.Owner?.GetExports() ?? [])
                if (e.ExportType.StartsWith("Comp_FXC_PlayAnimation_") && !e.ExportType.StartsWith(HeldPlayer)
                    && e.ExportType.Contains("ShooterCharacter") == arms
                    && e.TryGetValue<FPackageIndex>(out var m, field))
                    return Stats.Package(m) ?? "";
        return null;
    }

    // The game refuses a montage made for another skeleton (UAnimInstance::Montage_Play): the hammers inherit the swing of a weapon
    // with other bones, and playing it threw them out of the hands.
    bool Fits(string montage, Model m) {
        if (Montage(game.LoadPackage(montage))?.GetOrDefault<FPackageIndex>("Skeleton")?.ResolvedObject?.GetPathName() is not {} own
            || m.Mesh.Skeleton?.ResolvedObject?.GetPathName() is not {} its || own == its) return true;
        return m.Mesh.Skeleton.Load()?.GetOrDefault<FPackageIndex[]>("CompatibleSkeletons", [])
            .Any(s => s.ResolvedObject?.GetPathName() == own) ?? false;
    }

    // The file can bring leftovers of another montage, without animation: the one with the file's name applies.
    static UObject? Montage(IPackage p) => p.GetExports().Where(e => e.ExportType == "AnimMontage")
        .OrderBy(e => e.Name.Equals(Brief(p.Name), StringComparison.OrdinalIgnoreCase) ? 0 : 1).FirstOrDefault();

    // List of skins with names, for the app's menu: name, color (chroma) and highest level.
    public void Catalog(string output) {
        var lines = Skins().Select(s => $"{s.Name}\t{s.Color}\t{s.Level}").ToList();
        lines.Sort(StringComparer.OrdinalIgnoreCase);
        File.WriteAllLines(output + ".parcial", lines, new UTF8Encoding(false));
        File.Move(output + ".parcial", output, true);
        Log.Step("Skin list ready", $"{lines.Count} options");
    }

    // For the pictures of the Collection: the interface data of the common look, and the color and the level of each skin.
    public (string? Standard, List<(string Color, string Level)> Skins) Looks() {
        var place = primary == Knife ? "/Equippables/Melee/" : "/Guns/" + folder;
        var standard = game.Files.Keys.FirstOrDefault(k => k.Contains(place.TrimEnd('/') + "/Standard/", StringComparison.OrdinalIgnoreCase)
            && (k.Contains("/Chromas/", StringComparison.OrdinalIgnoreCase) || Path.GetFileName(k).Contains("_Standard_Standard_"))
            && k.EndsWith("_UIData.uasset", StringComparison.OrdinalIgnoreCase));
        return (standard == null ? null : "/Game" + standard["ShooterGame/Content".Length..^".uasset".Length], [.. Skins().Select(s => (s.Color, s.Level))]);
    }

    // Every skin and alternate color of the weapon, with its highest level.
    List<(string Name, string Color, string Level)> Skins() {
        string Game(string k) => "/Game" + k["ShooterGame/Content".Length..^".uasset".Length];
        var place = primary == Knife ? "/Equippables/Melee/" : "/Guns/" + folder;
        string Folder(string k) => k[(k.IndexOf(place, StringComparison.OrdinalIgnoreCase) + place.Length)..].Split('/')[0];
        var files = game.Files.Keys.Where(k => k.Contains(place, StringComparison.OrdinalIgnoreCase)
            && k.EndsWith(".uasset")).ToArray();
        var levels = files.Where(k => k.EndsWith("_Skin.uasset")).OrderBy(k => System.Text.RegularExpressions.Regex.Match(k,
            @"Lv(\d+)_Skin") is { Success: true } m ? int.Parse(m.Groups[1].Value) : 0).ToArray();
        var largest = levels.GroupBy(Folder, StringComparer.OrdinalIgnoreCase)
            .ToDictionary(g => g.Key, g => g.Last(), StringComparer.OrdinalIgnoreCase);
        var lines = new List<(string, string, string)>();
        foreach (var c in files.Where(k => k.EndsWith("_Chroma.uasset") && !Path.GetFileName(k).StartsWith("FXC")
            && !k.Contains("/VFX/") && Folder(k) != "Random" && !(primary == Knife && Folder(k) == "Standard")))
            // Random is the draw among favorites, not a skin; the knife's Standard is the common knife
            {
                if (!largest.TryGetValue(Folder(c), out var skin)) continue;
                // A folder can hold a skin for each team (the VCT Classics): the levels next to the color are its own, and the
                // ones of the folder are only the base they inherit from.
                var its = c.IndexOf("/Chromas/", StringComparison.OrdinalIgnoreCase);
                if (its > 0) skin = levels.LastOrDefault(k => k.StartsWith(c[..(its + 1)], StringComparison.OrdinalIgnoreCase)) ?? skin;
                string? name = null;
                var ui = c.Replace("_Chroma.uasset", "_UIData.uasset");
                if (game.Files.ContainsKey(ui))
                    name = game.LoadPackage(Game(ui)).GetExports()
                        .Select(e => e.GetOrDefault<CUE4Parse.UE4.Objects.Core.i18N.FText?>("DisplayName")?.Text)
                        .FirstOrDefault(x => !string.IsNullOrWhiteSpace(x));
                name = System.Text.RegularExpressions.Regex.Replace(name ?? Brief(Game(c)).Replace("_Chroma", ""),
                    @"\s*Level \d+|\s+", m => m.Value.Contains("Level") ? "" : " ").Trim();
                if (name == "Standard") name = Folder(c) + " (no name in the game)";
                lines.Add((name, Game(c), Game(skin)));
            }
        return lines;
    }

    public bool Survey, AnimationsOnly, Dress, Check;
    // Phaseguard: when born (on purchase), the weapon rolls a grip, which brings a piece, the holding pose and its own
    // animations. Each option becomes a file: name.weapon, name~1.weapon, name~2.weapon.
    public int Holds;
    string? itsPose;
    int itsAttached = -1;
    // The color and the ones it inherits from: a Recon color of another weapon takes the pieces of the Phantom's.
    List<UObject> pieceColors = [];
    static object? OfOption(FStructFallback f, string n) =>
        f.Properties.FirstOrDefault(p => p.Name.Text.StartsWith(n + "_"))?.Tag?.GenericValue;
    static FStructFallback[] Grips(List<UObject> skinPack) => Options(skinPack, "Bottom Attachment Options");
    // Recon rolls what goes on the side too: laser, flashlight or rail cover. They are two rolls in a row of the same
    // stream, all options alike, so any grip goes with any side piece. It is only a piece, so all of them go in the file of each grip.
    static FStructFallback[] Sides(List<UObject> skinPack) => Options(skinPack, "Side Attachment Options");
    static FStructFallback[] Options(List<UObject> skinPack, string field) => Stats.Value(skinPack, field) is UScriptArray l
        ? [.. l.Properties.Select(p => (p.GenericValue as FScriptStruct)?.StructType).OfType<FStructFallback>()
        .Where(f => OfOption(f, "Mesh") is FPackageIndex { IsNull: false })] : [];
}
