using System.Numerics;
using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Component;
using CUE4Parse.UE4.Assets.Exports.Component.StaticMesh;
using CUE4Parse.UE4.Assets.Exports.StaticMesh;
using CUE4Parse.UE4.Objects.Core.Math;
using CUE4Parse.UE4.Objects.UObject;

// The portals of Bind (Teleporter_C): one way, always on.
sealed partial class Map {
    sealed record Portal(Matrix4x4 Around, Vector3 From, float FromYaw, Vector3 To, float ToYaw, bool Red, Vector3 EnterAt, Vector3 ArriveAt,
        float Delay, float Rests, float Nearer);

    readonly List<Portal> portals = [];
    readonly List<(string Name, Matrix4x4 At)> standing = [];  // the particles that are in the map from the start

    void ReadPortal(UObject actor) {
        if (actor.ExportType == "ParticleSystemComponent" && actor is USceneComponent p
            && actor.GetOrDefault<FPackageIndex?>("Template")?.ResolvedObject?.Name.Text is {} name) standing.Add((name, InWorld(p)));
        if (actor.ExportType != "Teleporter_C") return;
        USceneComponent? Of(string field) => actor.GetOrDefault<FPackageIndex?>(field)?.Load<USceneComponent>();
        if (Of("Mesh") is not UStaticMeshComponent mesh || Of("Arrow") is not {} arrow
            || actor.GetOrDefault<FPackageIndex?>("TeleportTo")?.Load()?.GetOrDefault<FPackageIndex?>("RootComponent")?.Load<USceneComponent>() is not {} to) {
            Log.Step("Notice", "portal without one of its parts: " + actor.Name);
            return;
        }
        var box = mesh.GetStaticMesh().Load<UStaticMesh>()?.RenderData?.Bounds;
        if (box == null) return;
        var (o, e) = (box.Origin, box.BoxExtent);
        var world = Matrix4x4.CreateScale((float)e.X, (float)e.Y, (float)e.Z) * Matrix4x4.CreateTranslation((float)o.X, (float)o.Y, (float)o.Z) * InWorld(mesh);
        if (!Matrix4x4.Invert(world, out var around)) return;
        static float Yaw(Matrix4x4 m) => MathF.Atan2(m.M12, m.M11);
        Vector3 At(string field) {
            var v = actor.GetOrDefault(field, FVector.ZeroVector);
            return new((float)v.X, (float)v.Y, (float)v.Z);
        }
        var (a, t) = (InWorld(arrow), InWorld(to));
        portals.Add(new(around, a.Translation, Yaw(a), t.Translation, Yaw(t), actor.GetOrDefault("RedTeleporter", false), At("TP_VFX_Location"),
            At("TP_VFX_Receiver_Location"), (float)actor.GetOrDefault("CharacterTeleportDelay", .1), (float)actor.GetOrDefault("PostTeleportTimeout", 1.0),
            (float)actor.GetOrDefault("DestinationDistanceCompression", new FVector(.5, .5, .5)).X));
        Log.Step("Portal", $"{actor.Name}: middle {world.Translation}, half {new Vector3(world.M11, world.M12, world.M13).Length():0} x {new Vector3(world.M21, world.M22, world.M23).Length():0} x {new Vector3(world.M31, world.M32, world.M33).Length():0}, goes to {t.Translation}, turns {(Yaw(t) - Yaw(a)) * 57.29578f:0}");
    }

    // How many portals; each: the box that takes whoever touches it; the point and the yaw it counts from, and the ones they become; seconds
    // until it takes, and until it takes the same one again; how much nearer to the point one comes out; where the particles of who
    // goes in and of the room of arrival are, their names, and the ones of who and of what comes out; the particles that stay, with their matrices.
    // Then the sounds: of the player, and of what the player throws when it goes in and where it comes out. Impacts.fx has the particles.
    void SavePortals(BinaryWriter w) {
        void V3(Vector3 v) {
            w.Write(v.X);
            w.Write(v.Y);
            w.Write(v.Z);
        }
        void Text(string s) {
            var b = System.Text.Encoding.UTF8.GetBytes(s);
            w.Write(b.Length);
            w.Write(b);
        }
        w.Write(portals.Count);
        foreach (var p in portals) {
            V3(new(p.Around.M11, p.Around.M21, p.Around.M31));
            V3(new(p.Around.M12, p.Around.M22, p.Around.M32));
            V3(new(p.Around.M13, p.Around.M23, p.Around.M33));
            V3(p.Around.Translation);
            V3(p.From);
            w.Write(p.FromYaw);
            V3(p.To);
            w.Write(p.ToYaw);
            w.Write(p.Delay);
            w.Write(p.Rests);
            w.Write(p.Nearer);
            V3(p.EnterAt);
            V3(p.ArriveAt);
            Text(p.Red ? "Teleporter_Red_Activate" : "Teleporter_Activate");
            Text(p.Red ? "PS_ReceiverRoom_Red" : "PS_ReceiverRoom");
            Text(p.Red ? "PS_ReceiverPlayer_Red_3P" : "PS_ReceiverPlayer_3P");
            Text(p.Red ? "PS_Receiver_Projectile_Red" : "AirBurst_Ray_1P_VFX");
            var near = standing.Where(s => s.Name.StartsWith("Teleporter") && Vector3.Distance(s.At.Translation, p.EnterAt) < 50).ToList();
            if (near.Count == 0) Log.Step("Notice", "portal without its light");
            w.Write(near.Count);
            foreach (var (name, m) in near) {
                Text(name);
                for (var l = 0; l < 4; l++)
                    for (var c = 0; c < 4; c++) w.Write(m[l, c]);
            }
        }
        Weapon.SaveSounds(game, w, portals.Count == 0 ? [] : ["Play_Teleporter_CharacterTeleport_1P", "Play_Object_Enter_Portal_1P",
            "Play_Object_Enter_Portal"], true);
    }
}
