using System.Numerics;
using CUE4Parse.UE4.Assets.Exports.Component;
using CUE4Parse.UE4.Assets.Objects;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.UObject;

// Where people start in the deathmatch of this map.
sealed partial class Map {
    public sealed record FreeStart(Vector3 Feet, float[] Yaws, bool IsInitial);

    // The level of the mode of each map, which two of them name in the plural. Comp_SpawnPoint_Generator_FFAMapPointSpawns takes the starts
    // that are of nobody, of a match without teams, or of anybody.
    public List<FreeStart> FreeForAll() {
        var level = $"/Game/Maps/{code}/{code}_Mode" + (code is "Infinity" or "Juliett" ? "s" : "") + "_FFA";
        var r = new List<FreeStart>();
        foreach (var o in game.LoadPackage(level).GetExports()) {
            if (!o.ExportType.Contains("TeamStart") || o.GetOrDefault("bDisabledSpawn", false)) continue;
            if (o.GetOrDefault<FPackageIndex?>("RootComponent")?.Load<USceneComponent>() is not {} root) continue;
            var role = o.GetOrDefault<FPackageIndex?>("RoleComponent")?.Load()?.GetOrDefault<FName>("TeamRole").Text ?? "";
            role = role[(role.LastIndexOf(':') + 1)..];
            if (role is "Attacker" or "Defender") continue;
            var m = InWorld(root);
            var yaws = new List<float> { MathF.Atan2(m.M12, m.M11) };
            yaws.AddRange(o.GetOrDefault<float[]>("AdditionalSpawnRotations", []).Select(d => d * MathF.PI / 180));
            r.Add(new(m.Translation - new Vector3(0, 0, 98), [.. yaws], o.GetOrDefault("bUseForInitialSpawn", false)));
        }
        return r;
    }
}
