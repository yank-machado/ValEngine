using CUE4Parse.UE4.Assets.Exports;
using CUE4Parse.UE4.Assets.Exports.Animation;
using CUE4Parse.UE4.Objects.UObject;
using CUE4Parse.UE4.Objects.Core.Math;

// What is seen and heard of the abilities of an agent. Goes only to the local data folder.
sealed partial class Weapon {
    // "TRJ4"; textures; materials; paints; bones of the arms and of what the ability holds in front of them (names,
    // parents and pose); how many things it holds, each one on the bone "Knife" and its number, and their model; for the hands while they hold something (the first word
    // of the name of its clips), the two springs the camera pulls (strength and damping) and the two sets of poses they blend (change per
    // second and degrees); clips: name,
    // seconds it takes to come in and to go out, times its speed, whether it repeats, on the arms and, if it has one, on what they hold;
    // events, which are the names the rules use (src/game/abilities): clip, sounds that stop, sounds that start and from where, effects it ends; effects,
    // with the action of the event they start with; sounds, each one with the seconds it takes to go, and each voice with how much its
    // volume varies, its volume by distance, the seconds it takes to come in, the cents it bends and its volume while the player looks
    // straight ahead and while turning; what the agent says: the events that bring it, its priority, the seconds before it and the
    // seconds it may wait for its turn, its sound and how much the volume of each voice varies.
    // An effect in the world has "@" and a number after the name, so that two of the same can end apart.
    const int InWorld = 4;
    sealed record AbilityClip(string Name, string Arms, string? Held = null, float Enters = 0, float Leaves = 0, float Rate = 1, bool Repeats = false);
    enum From { Self, Place, Thrown }
    sealed record AbilityEvent(string Name, string Clip = "", string[]? Starts = null, string[]? Stops = null, From From = From.Self,
        string[]? Ends = null);
    // Point: "Camera", "Ground" (the feet), "Held" (where it leaves the hands), "Hand:" and a bone or a socket of the arms.
    // World: where the event says, and Ends turns it off. There, "Viewer" turns to who looks, with how fast the effect goes after it, and
    // "Way" to where it was thrown.
    // Turn: pitch, yaw and roll; Lag: seconds it waits; Enters: the numbers the FXC_ writes to it, by the seconds since it began;
    // Away: how far it is seen from, for the effects with emitters only for who is near or far
    sealed record AbilityEffect(string Action, string File, string Point = "Camera", float Ahead = 0, float Scale = 1, bool World = false,
        double[]? Turn = null, float Lag = 0, Dictionary<string, (float T, float V)[]>? Enters = null, float Away = 0);
    // from the EffectAbilityVOComponent of the ability, or from the voice component of the character
    sealed record AbilityLine(string Sound, string[] Events, int Priority, float Delay = 0, float Patience = 0);
    // Held, Alone and Tracer: null for who holds no thing of its own and throws nothing that leaves a trail
    sealed record AbilitySet(string? Held, string? Alone, int Many, AbilityClip[] Clips, AbilityEvent[] Events, AbilityEffect[] Effects, (string Name, string Equippable)[] Sways, string? Tracer,
        AbilityLine[] Lines);

    // The arms seen in first person, with any weapon and with the spike.
    const string AgentArms = "/Game/Characters/Wushu/S0/1P/Models/FP_Wushu_S0_Skelmesh";
    // The agents that have them, by the name of their files, and the file each one goes to: the one its kit names in the application.
    static readonly (string Agent, string File, Func<AbilitySet> Make)[] AbilitySets = [("Wushu", "Jett.abilities", Jett), ("Vampire", "Reyna.abilities", Reyna)];
    public static IEnumerable<(string Agent, string File)> AgentsWithAbilities => AbilitySets.Select(s => (s.Agent, s.File));

    static AbilitySet Jett() {
        const string root = "/Game/Characters/Wushu/S0/", vfx = root + "VFX/", x = root + "Ability_X/1P/";
        string Fp(string folder, string clip) => $"{root}{folder}/1P/Anims/FP_Wushu_S0_{clip}";
        string S(string name) => "Play_Wushu_" + name;
        AbilityClip Both(string name, string clip, float enters, float leaves, float rate = 1) =>
            new(name, Fp("Ability_X", "X_" + clip), $"{x}Anims/AB_Wushu_S0_X_{clip}", enters, leaves, rate);
        return new(x + "Models/AB_Wushu_S0_X_Skelmesh", x + "Models/AB_Wushu_S0_X_Staticmesh", 5,
        [
            new("smoke", Fp("Ability_4", "4_Smoke_Grenade_Intro")), new("smoke.hold", Fp("Ability_4", "4_Smoke_Loop"), Repeats: true),
            new("smoke.end", Fp("Ability_4", "4_Smoke_Grenade_Outro"), Enters: .2f),
            .. "EWNS".Select(side => new AbilityClip("smoke.aim." + side, Fp("Ability_4", "4_Aim" + side))),
            new("updraft", Fp("Ability_Q", "Q_CycloneBoost_Activate")),
            new("dash.forward", Fp("Ability_E", "E_DashN"), Leaves: .05f), new("dash.right", Fp("Ability_E", "E_DashE"), Leaves: .05f),
            new("dash.reverse", Fp("Ability_E", "E_DashS"), Leaves: .05f, Rate: 1.1f), new("dash.left", Fp("Ability_E", "E_DashW"), Leaves: .05f),
            Both("equip", "Equip", 0, .2f), Both("again", "Quick_Equip", 0, .2f, .75f), Both("back", "Quick_Equip", 0, .2f, 2.5f),
            .. Enumerable.Range(1, 5).Select(k => Both("throw" + k, $"Attack0{k}", k > 1 ? 0 : .05f, .2f)),
            new("burst", Fp("Ability_X", "X_RightClickAttack"), $"{x}Anims/AB_Wushu_S0_X_Attack05", 0, .2f),
            // under everything while they are out: the pose, and what is added to it
            new("held", Fp("Ability_X", "X_IdlePose"), $"{x}Anims/AB_Wushu_S0_X_Idle", Repeats: true),
            new("held.idle", Fp("Ability_X", "X_Idle"), Repeats: true),
            .. new[] { "Run", "Walk", "Jump", "Jumpland" }.Select(k => new AbilityClip("held." + k.ToLowerInvariant(), Fp("Ability_X", "X_" + k),
                $"{x}Anims/AB_Wushu_S0_X_Knives_{k}")),
            // what the spring of the camera blends: "Look" and "Look2" of the knives
            .. new[] { "Aim", "Aim2" }.SelectMany(set => "EWNS".Select(side => new AbilityClip($"held.{set.ToLowerInvariant()}.{side}",
                Fp("Ability_X", "X_" + set + side), $"{x}Anims/AB_Wushu_S0_X_Knives_{set}{side}"))),
        ],
        [
            new("smoke.throw", "smoke", [S("Grenade_Throw")]), new("smoke.letgo", "smoke.end"),
            new("smoke.fly", "", [S("Abil4_Projectile_Loop")], From: From.Thrown),
            new("smoke.open", "", [S("Grenade_PreExplode"), S("Grenade_Explode"), S("Grenade_Loop")], [S("Abil4_Projectile_Loop")], From.Place, ["smoke.fly"]),
            new("smoke.closes", "", [S("Grenade_Explode_Decay")], [S("Grenade_Loop")], From.Place, ["smoke.open"]),
            new("updraft", "updraft", [S("AbilQ_Cast")]),
            new("dash.prime", "", [S("AbilE_Cast_Start")]), new("dash.ready", "", [S("AbilE_Cast_Ready"), S("AbilE_Loop")], [S("AbilE_Cast_Start")], Ends: ["dash.prime"]),
            new("dash.warning", "", [S("AbilE_End_Warning")]), new("dash.over", "", [S("AbilE_End")], [S("AbilE_Loop")], Ends: ["dash.prime", "dash.ready", "dash.bonus"]),
            new("dash.bonus", "", Ends: ["dash.ready"]),
            new("dash.forward", "dash.forward", [S("AbilE_Cast"), S("AbilE_Cast_Forward")], [S("AbilE_Loop"), S("AbilE_End_Warning")], Ends: ["dash.prime", "dash.ready", "dash.bonus"]),
            new("dash.reverse", "dash.reverse", [S("AbilE_Cast"), S("AbilE_Cast_Back")], [S("AbilE_Loop"), S("AbilE_End_Warning")], Ends: ["dash.prime", "dash.ready", "dash.bonus"]),
            new("dash.left", "dash.left", [S("AbilE_Cast"), S("AbilE_Cast_Strafe")], [S("AbilE_Loop"), S("AbilE_End_Warning")], Ends: ["dash.prime", "dash.ready", "dash.bonus"]),
            new("dash.right", "dash.right", [S("AbilE_Cast"), S("AbilE_Cast_Strafe")], [S("AbilE_Loop"), S("AbilE_End_Warning")], Ends: ["dash.prime", "dash.ready", "dash.bonus"]),
            new("dash.arrive", "", [S("AbilE_Arrive")]),
            new("glide.jump", "", [S("AbilP_Jump")]), new("glide.land", "", [S("AbilP_Land")]),
            new("glide.start", "", [S("AbilP_Glide")]), new("glide.end", "", null, [S("AbilP_Glide")], Ends: ["glide.start"]),
            new("knives.first", "equip", [S("AbilX_Equip_Main")]), new("knives.again", "again", [S("AbilX_Equip_FromWeapon")]),
            new("knives.back", "back", [S("AbilX_Equip_FromDash")]), // after a kill they are back with nothing seen or heard: the last throw goes on to its end
            .. Enumerable.Range(1, 5).Select(k => new AbilityEvent("knives.throw" + k, "throw" + k, [S("AbilX_Cast_Dagger")])),
            // the more knives are left, the bigger it sounds
            .. Enumerable.Range(1, 5).Select(k => new AbilityEvent("knives.burst" + k, "burst", [S("AbilX_Cast_Dagger_Multi#" + k)])),
        ],
        [
            new("smoke.fly", vfx + "Ability_C/Wushu_4_SmokeBall_Proj", World: true),
            new("smoke.open", vfx + "Ability_C/Wushu_4_SmokeBall_ALLY", Scale: 1.03f, World: true),
            new("smoke.ends", vfx + "Ability_C/Wushu_4_SmokeBall_Telegraph", Scale: 1.03f, World: true),
            new("smoke.closes", vfx + "Ability_C/Wushu_4_SmokeBall_Outro", Scale: 1.03f, World: true),
            new("updraft", vfx + "Ability_Q/Wushu_Q_1P_PopUpGround", "Ground"),
            new("dash.forward", vfx + "Ability_E/Wushu_E_1P_Forward", Ahead: 150), new("dash.left", vfx + "Ability_E/Wushu_E_1P_Left", Ahead: 150),
            new("dash.right", vfx + "Ability_E/Wushu_E_1P_Right", Ahead: 150), new("dash.reverse", vfx + "Ability_E/Wushu_E_1P_Reverse", Ahead: 150),
            new("dash.prime", ParticleNamed("Proto_HUD_WushuDashCharge1P_VFX")), new("dash.ready", ParticleNamed("Proto_HUD_WushuDashState1P_VFX")),
            new("dash.bonus", ParticleNamed("Proto_HUD_WushuDashEnd1P_VFX")),
            new("glide.start", vfx + "Ability_Passive/HUD_WushuGlide1P_VFX"),
            new("knives.first", vfx + "old/Wushu_X_1P_Equip"),
            .. Enumerable.Range(1, 5).Select(k => new AbilityEffect("knives.throw" + k, ParticleNamed("Wushu_X_1P_DaggerBurst"), "Held")),
            .. Enumerable.Range(1, 5).Select(k => new AbilityEffect("knives.burst" + k, ParticleNamed("Wushu_X_1P_DaggerBurst"), "Held")),
        ], [("held", root + "Ability_X/Ability_Wushu_X_Dagger_Production"), ("smoke", root + "Ability_4/Ability_Wushu_4_Smoke")], root + "Ability_X/Tracer_Wushu_X_Dagger_Production",
        [
            new("Play_VO_Wushu_GrenadeCast", ["smoke.throw"], 3, .1f), new("Play_VO_Wushu_AbilityQCast", ["updraft"], 1, .2f),
            new("Play_VO_Wushu_AbilityECast", ["dash.forward", "dash.reverse", "dash.left", "dash.right"], 1),
            new("Play_VO_Wushu_AbilityXCast", ["knives.first"], 4, .1f),
            // the knives thrown one by one have none
            new("Play_VO_Wushu_AbilityXExert", [.. Enumerable.Range(1, 5).Select(k => "knives.burst" + k)], 3),
            new("Play_VO_Wushu_UltReady", ["ultimate.ready"], 1, 0, 15),
        ]);
    }

    static AbilitySet Reyna() {
        const string root = "/Game/Characters/Vampire/S0/";
        string Fp(string folder, string clip) => $"{root}{folder}/1P/Anims/FP_Vampire_S0_{clip}";
        string S(string name) => "Play_Vampire_" + name;
        string R(string name) => "Play_ResetCarry_" + name;
        // what is on the screen (Comp_FXC_HUD_Particle) is ahead of the eye by the ParticleOffset of each FXC_
        AbilityEffect Screen(string action, string particle, float ahead = 50, float lag = 0, Dictionary<string, (float T, float V)[]>? enters = null) =>
            new(action, ParticleNamed(particle), Ahead: ahead, Lag: lag, Enters: enters);
        AbilityEffect OnHand(string action, string particle, string bone, float scale = 1, float ahead = 0, double[]? turn = null) =>
            new(action, ParticleNamed(particle), "Hand:" + bone, ahead, scale, Turn: turn);
        AbilityEffect There(string action, string particle, double[]? turn = null, string point = "Camera", float away = 0) =>
            new(action, ParticleNamed(particle), point, World: true, Turn: turn, Away: away);
        return new(null, null, 0,
        [
            new("leer", Fp("Ability_4", "4_Equip_Montage")), new("leer.hold", Fp("Ability_4", "4_Idle_Pose"), Repeats: true),
            new("leer.idle", Fp("Ability_4", "4_Idle"), Repeats: true), new("leer.run", Fp("Ability_4", "4_Run"), Repeats: true),
            new("leer.walk", Fp("Ability_4", "4_Walk"), Repeats: true), new("leer.jump", Fp("Ability_4", "4_Jump")),
            new("leer.jumpland", Fp("Ability_4", "4_Jump_Land")),
            .. "EWNS".Select(side => new AbilityClip("leer.aim." + side, Fp("Ability_4", "4_Aim" + side))),
            new("throw", Fp("Ability_4", "4_Cast_Montage")), new("devour", Fp("Ability_Q", "Q_Activate_Montage")),
            new("dismiss", Fp("Ability_E", "E_Escape_Activate_Montage")), new("dismiss.unseen", Fp("Ability_E", "E_Escape_Invisible_Montage")),
            new("dismiss.end", Fp("Ability_E", "E_Escape_End_Montage")), new("empress", Fp("Ability_X", "X_Steroid_Cast_Montage")),
        ],
        [
            new("leer", "leer", [S("Nearsight_Equip")]), new("leer.away", "", null, [S("Nearsight_Equip")], Ends: ["leer"]),
            new("leer.throw", "throw", [S("Nearsight_Cast")], [S("Nearsight_Equip")], Ends: ["leer"]),
            new("leer.fly", "", [S("Nearsight_Projectile")], From: From.Thrown),
            new("leer.form", "", [S("Nearsight_EyeForm_Enhanced")], [S("Nearsight_Projectile")], From.Place, ["leer.fly"]),
            new("leer.gone", "", null, [S("Nearsight_EyeForm_Enhanced")], From.Place, ["leer.form"]),
            new("orb", "", From: From.Place), new("orb.gone", "", From: From.Place, Ends: ["orb", "devour.orb"]),
            new("orb.spent", "", From: From.Place, Ends: ["orb", "devour.orb"]), new("orb.taken", "", From: From.Place, Ends: ["orb"]),
            new("orb.drained", "", From: From.Place, Ends: ["orb.taken"]),
            new("devour.orb", "", From: From.Place, Ends: ["orb"]),
            new("devour", "devour", [R("AbilQ_Cast"), R("AbilQ_ChannelLoop")]),
            new("devour.end", "", [R("AbilQ_End")], [R("AbilQ_ChannelLoop")], Ends: ["devour"]),
            new("dismiss", "dismiss", [R("AbilE_Cast"), R("AbilE_Active")]), new("dismiss.unseen", "dismiss.unseen", [R("AbilE_Cast"), R("AbilE_Active")]),
            new("dismiss.end", "dismiss.end", [R("AbilE_Deactivate")], [R("AbilE_Active")], Ends: ["dismiss", "dismiss.unseen"]),
            new("dismiss.unseen.end", "dismiss.end", [R("AbilE_Deactivate")], [R("AbilE_Active")], Ends: ["dismiss.unseen"]),
            new("empress", "empress", [S("AbilX_Cast")]), new("empress.end", "", [S("AbilX_Fade")], Ends: ["empress"]),
            // the orbs that heal by themselves during the Empress are not seen
            new("empress.heal", "", [R("AssistOrb_1P"), R("AbilQ_ChannelLoop")]), new("empress.healed", "", [R("AbilQ_End")], [R("AbilQ_ChannelLoop")]),
        ],
        [
            OnHand("leer", "Vampire_C_Orb", "L_WeaponPointSocket", .4f), OnHand("leer", "Vampire_C_1P_Birth", "Root"),
            new("leer.throw", ParticleNamed("Vampire_C_Cast")),
            There("leer.fly", "Vampire_C_Orb_Projectile", point: "Way"),
            // without the distance it has no pupil: that one is only for who is more than 100 away, and it stops at 1000
            There("leer.form", "Vampire_C_Orb_Birth", point: "Viewer 1.75", away: 1000), There("leer.gone", "Vampire_C_Orb_Death"),
            There("orb", "Vampire_Corpse_Orb", [0, 180, 180]), Screen("orb", "Vampire_kill"),
            There("orb.gone", "Vampire_Corpse_Orb_Outro"), There("orb.spent", "Vampire_Q_Corpse_Orb_Death"),
            There("orb.taken", "Vampire_E_CorpseOrb_Death"),
            Screen("orb.taken", "Vampire_Q_Hud"),
            There("devour.orb", "Vampire_Q_OrbActivate", [0, 180, 0], "Viewer"),
            Screen("devour", "Vampire_Q_Hud"), OnHand("devour", "Vampire_Q_EnergySpring", "L_Twist1"),
            // the first timeline of each FXC_ of the Dismiss
            Screen("dismiss", "Vampire_E_Blind", enters: new() { ["AlphaDissolve"] = [(0, 1), (1, 0)], ["GlobalKill"] = [(0, 0), (.2f, 1)] }),
            Screen("dismiss", "Vampire_E_Hud"), Screen("dismiss", "Vampire_E_Active_screen", 65, .15f),
            OnHand("dismiss", "Vampire_E_Corpse_Orb", "R_Callus_Pad2"), OnHand("dismiss", "Vampire_E_1P_birth", "Root"),
            OnHand("dismiss", "Vampire_E_WsipOnArm", "R_Hand", ahead: 50), OnHand("dismiss", "Vampire_E_WsipOnArm", "L_Hand", ahead: 50),
            OnHand("dismiss", "Vampire_E_Spark", "R_Hand"), OnHand("dismiss", "Vampire_E_bubble_1P", "L_Elbow"),
            OnHand("dismiss", "Vampire_E_bubble_1P", "R_Elbow", turn: [180, 0, 0]),
            Screen("dismiss.unseen", "Vampire_X+E_screen", enters: new() { ["AlphaDissolve"] = [(0, .6f), (.7f, 0)], ["GlobalKill"] = [(0, 0), (.2f, 1)] }),
            Screen("dismiss.unseen", "Vampire_E+X_Hud"), Screen("dismiss.unseen", "Vampire_E+X_Active_screen", 65, .15f),
            // and the last one: the screen comes back little by little
            Screen("dismiss.end", "Vampire_E_Blind", enters: new() { ["AlphaDissolve"] = [(0, 0), (.8f, .8f)], ["GlobalKill"] = [(0, 1), (.4f, 0)] }),
            Screen("dismiss.unseen.end", "Vampire_X+E_screen", enters: new() { ["AlphaDissolve"] = [(0, 0), (.8f, .8f)], ["GlobalKill"] = [(0, 1), (.4f, 0)] }),
            OnHand("dismiss.unseen", "Vampire_E_Corpse_Orb", "R_Callus_Pad2"), OnHand("dismiss.unseen", "Vampire_E_1P_birth", "Root"),
            Screen("empress", "Vampire_X_Active_Sparks"),
        ], [("leer", root + "Ability_4/Ability_Vampire_4_NearsightAoE")], null,
        [
            // the tables of the game have their names changed: the one of the C is called E. Nothing there asks for the one of the common Dismiss
            new("Play_VO_Vampire_AbilityECast", ["leer.throw"], 1), new("Play_VO_Vampire_AbilityQCast", ["devour"], 1, .1f),
            new("Play_VO_Vampire_ULT_AbilityCCast_Ult", ["dismiss.unseen.end"], 1, .1f),
            new("Play_VO_Vampire_ULT_AbilityXCast", ["empress"], 4, .1f), new("Play_VO_Vampire_UltReady", ["ultimate.ready"], 1, 0, 15),
        ]);
    }
    // written by its name alone: looked for in the effects of the agent
    static string ParticleNamed(string name) => "?" + name;

    const string OnHands = "Hand:";
    // A named place of the arms, on the skeleton all the agents share: its bone, and how it is on it.
    (string Bone, double[] At, double[] Turn) ArmSocket(string name) {
        var socket = game.LoadPackage("/Game/Characters/_Core/1P/Models/FP_Core_Skeleton").GetExports().OfType<USkeleton>().First()
            .GetOrDefault<FPackageIndex[]>("Sockets", []).Select(x => x?.Load()).OfType<UObject>()
            .FirstOrDefault(s => s.GetOrDefault<FName>("SocketName").Text == name) ?? throw new InvalidDataException("no bone nor socket " + name);
        var p = socket.GetOrDefault<FVector>("RelativeLocation");
        var r = socket.GetOrDefault<FRotator>("RelativeRotation");
        return (socket.GetOrDefault<FName>("BoneName").Text, [p.X, p.Y, p.Z], [r.Pitch, r.Yaw, r.Roll]);
    }

    public void Abilities(string agent, string output) {
        mats.Largest = 1024;
        var set = AbilitySets.FirstOrDefault(s => s.Agent == agent).Make?.Invoke() ?? throw new InvalidDataException("no abilities known for " + agent);
        using var body = new MemoryStream();
        using var w = new BinaryWriter(body);
        var arms = Open(AgentArms);
        var held = set.Held == null ? null : Open(set.Held);  // only bones: each thing in the hands is the same model, on its own one
        foreach (var m in new[] { arms, held }) {
            if (m == null) {
                w.Write(1);
                Text(w, "Root");
                w.Write(-1);
                Write(w, new Pose(System.Numerics.Quaternion.Identity, System.Numerics.Vector3.Zero, System.Numerics.Vector3.One));
                continue;
            }
            w.Write(m.Bones.Length);
            for (var i = 0; i < m.Bones.Length; i++) {
                Text(w, m.Bones[i]);
                w.Write(m.Parents[i]);
                Write(w, m.Base[i]);
            }
        }
        w.Write(set.Many);
        WriteMagazine(w, set.Alone, [], 10);
        w.Write(set.Sways.Length);
        foreach (var (name, equippable) in set.Sways) {
            Text(w, name);
            var sway = new Stats(game, equippable).ReadSway();
            foreach (var n in new[] { Names.StatSpring1, Names.StatSpring2, Names.Look1, Names.Look2 }) {
                float[] two = [.. sway.GetValueOrDefault(n, [0, 90]).Take(2)];
                Log.Step("Sway", $"{name}, {n}: {string.Join(" ", two)}");
                foreach (var v in two) w.Write(v);
            }
        }
        w.Write(set.Clips.Length);
        foreach (var c in set.Clips) {
            Text(w, c.Name);
            w.Write(c.Enters);
            w.Write(c.Leaves);
            w.Write(c.Rate);
            w.Write(c.Repeats ? 1 : 0);
            WriteClip(w, SequenceAt(c.Arms), [arms]);
            w.Write(c.Held == null ? 0 : 1);
            if (c.Held != null) WriteClip(w, SequenceAt(c.Held), [held!]);
        }
        var sounds = set.Events.SelectMany(e => (e.Starts ?? []).Concat(e.Stops ?? [])).Distinct().ToArray();
        w.Write(set.Events.Length);
        foreach (var e in set.Events) {
            Text(w, e.Name);
            Text(w, e.Clip);
            w.Write((int)e.From);
            foreach (var l in new[] { e.Stops ?? [], e.Starts ?? [] }) {
                w.Write(l.Length);
                foreach (var s in l) w.Write(Array.IndexOf(sounds, s));
            }
            w.Write(e.Ends?.Length ?? 0);
            foreach (var n in e.Ends ?? []) Text(w, n);
        }

        var part = new Effects(game);
        var vfx = game.Files.Keys.Where(f => f.Contains($"Characters/{agent}/", StringComparison.OrdinalIgnoreCase) && f.EndsWith(".uasset"))
            // a mesh or a material may have the name of an effect
            .GroupBy(f => Path.GetFileNameWithoutExtension(f), StringComparer.OrdinalIgnoreCase).ToDictionary(g => g.Key,
                g => g.OrderBy(f => f.Contains("/Mesh/") || f.Contains("/Materials/") ? 1 : 0).First(), StringComparer.OrdinalIgnoreCase);
        foreach (var e in set.Effects) {
            var file = e.File;
            if (file[0] == '?') {
                if (!vfx.TryGetValue(file[1..], out var found)) {
                    Log.Step("Notice", "effect not found: " + file[1..]);
                    continue;
                }
                file = "/Game/" + found[(found.IndexOf("Content/") + 8)..^7];
            }
            double[] at = [e.Ahead, 0, 0], turn = e.Turn ?? [0, 0, 0, 1];
            var point = e.Point;
            if (point.StartsWith(OnHands) && Array.IndexOf(arms.Bones, point[OnHands.Length..]) < 0) {
                var (bone, where, way) = ArmSocket(point[OnHands.Length..]);
                (point, at, turn) = (OnHands + bone, where, way);
            }
            foreach (var k in Enumerable.Range(0, e.World ? InWorld : 1))
                part.Newer(e.World ? $"{e.Action}@{k}" : e.Action, file, point, at, turn, [e.Scale, e.Scale, e.Scale], 0, e.Lag, enters: e.Enters, away: e.Away);
        }
        if (set.Tracer == null) {
        } else if (Tracers.Read(Stats.Inheritance(Stats.Standard(game, set.Tracer))) is {} tracer) {
            Log.Step("Tracer", tracer.ToString() + " " + string.Join(" ", tracer.Effects));
            part.Trace(Names.Tracer, tracer);
        } else Log.Step("Notice", "tracer without a beam: " + set.Tracer);
        w.Write(0);
        part.Write(w, Text, OfParticle, WriteMesh);
        w.Write(0);
        w.Write(0);

        // reading a sound bank takes long: all of a kind come from the same reader
        Sounds reader = new(game) { Surface = 0, Whole = true };
        var actions = sounds.Concat(sounds.Select(s => "Stop" + s[4..])).ToDictionary(s => s, s => reader.Actions(s.Split('#')[0]));
        string[] numbers = ["one", "two", "three", "four", "five"];
        w.Write(sounds.Length);
        foreach (var name in sounds) {
            var parts = name.Split('#');
            if (parts.Length > 1) reader.Choices[Sounds.KnivesLeft] = Sounds.Hash(numbers[int.Parse(parts[1]) - 1]);
            var voices = reader.Voices(parts[0]).Where(v => v.Variants.Count > 0).ToList();
            var turns = name.EndsWith("AbilP_Glide") ? voices.Count : 0;
            voices.AddRange(voices.Take(turns).Select(Sounds.WhileTurning).ToList());
            var goes = actions.Values.SelectMany(a => a.Stops).Where(p => actions[name].Plays.Contains(p.Key)).Select(p => p.Value).DefaultIfEmpty().Max();
            Text(w, name);
            WriteVoices(w, voices);
            w.Write(goes);
            foreach (var (k, v) in voices.Index()) {
                w.Write(v.Quieter);
                w.Write(v.Louder);
                foreach (var g in v.Curve) w.Write(g);
                w.Write(v.Enters);
                w.Write(v.Bends);
                w.Write(turns > 0 && k >= turns ? 0f : 1f);
                w.Write(turns > 0 && k < turns ? 0f : 1f);
            }
            Log.Step("Sound", $"{name}: {string.Join(", ", voices.Select(v => $"{v.Lag:0.00} s + {v.Variants.Max(x => x.Pcm.Length / (float)(x.Channels * x.Rate)):0.0} s at {v.Db:0.0} dB{(v.Recovery > 0 ? " repeats" : "")}{(v.Enters > 0 ? $" enters in {v.Enters:0.00} s" : "")}{(v.Bends != 0 ? $" bends {v.Bends:0} cents" : "")}"))}, goes in {goes:0.00} s");
        }
        Sounds speech = new(game) { Surface = 0 };
        w.Write(set.Lines.Length);
        foreach (var l in set.Lines) {
            w.Write(l.Events.Length);
            foreach (var e in l.Events) Text(w, e);
            w.Write(l.Priority);
            w.Write(l.Delay);
            w.Write(l.Patience);
            var voices = speech.Voices(l.Sound).Where(v => v.Variants.Count > 0).ToList();
            Text(w, l.Sound);
            WriteVoices(w, voices);
            foreach (var v in voices) {
                w.Write(v.Quieter);
                w.Write(v.Louder);
            }
            Log.Step("Line", $"{l.Sound}: {string.Join(", ", voices.Select(v => $"{v.Variants.Count} ways at {v.Db:0.0} dB"))}");
        }
        var tmp = output + ".partial";
        using (var o = new BinaryWriter(File.Create(tmp))) {
            o.Write("TRJ4"u8);
            Map.WriteMaterials(o, mats.Textures, allReady);
            Paints.Write(o, paints);
            o.Write(body.ToArray());
        }
        File.Move(tmp, output, true);
        foreach (var (k, n) in mats.Notices.Concat(original.Notices)) Log.Step("Notice", $"{k}: {n}");
        Log.Step("Abilities ready", $"{new FileInfo(output).Length / 1048576.0:0.0} MB in {output}");
    }
}
