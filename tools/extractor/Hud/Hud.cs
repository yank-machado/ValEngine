using System.Text;
using CUE4Parse.FileProvider;
using CUE4Parse.UE4.Assets.Exports.Engine.Font;
using CUE4Parse.UE4.Assets.Exports.Texture;

// The drawings, fonts and countdown of the game's own HUD, in one file. The places, sizes, colors and animations of each panel are in the
// application (src/app/game_hud), next to what they show; the command "widget" prints them from the game.
// "TRUl"; images: name, whether it holds linear numbers, format, width, height, mips; fonts: name, file;
// the sounds: the last three seconds before a round, a round won, a round lost and a new line in the chat, and those of the menus.
static class Hud {
    const string Panels = "/Game/UI/InGame/HUD/", Shared = Panels + "Shared/Textures/", Feed = Panels
        + "KillCallout/KillFeed_Assists/Textures/", Vfx = "/Game/VFX/Textures/",
        Charges = Shared + "AbilityCharges/TX_UI_AbilityCharge", Abilities = Panels + "Abilities/assets/NormalNew/TX_Hud_", Shipping = Panels + "Abilities/assets/ShippingIcons/", Keys = Panels + "AbiltyContainer/Prototype/assets/", Modes = "/Game/UI/Textures/GameModes/TX_UI_GameMode_",
        FreeForAll = Panels + "GameInfoHUD/FFA/Assets/TX_FFA";
    static readonly (string Name, string File)[] Drawings = [
        ("hit_side", Shared + "TX_ScreenHit_sides"), ("hit_bottom", Shared + "TX_ScreenHit_topBottom"),
        ("damage", Shared + "TX_HUD_DmgIndicator2"), ("threat", Shared + "TX_HUD_ThreatIndicator"),
        ("backing", Shared + "TX_hud_bottom_backing"), ("low", Shared + "TX_hud_bottom_lowStateBg"),
        ("outline", Shared + "TX_bottomhud_outline"), ("ornament", Shared + "TX_UI_WeaponWheelOrnament"),
        ("ammo", Panels + "assets/TX_icon_ammo"),
        ("shield", "/Game/UI/Screens/Shared/Icons/Armor/TX_UI_HUD_Shield_ChannelPack"),
        ("top_line", Shared + "TX_top_ornamate_TRGA"), ("top_score", Shared + "TX_character_container_socrebg"),
        ("top_end", Shared + "TX_character_container_endpoint_top"), ("top_clock", Shared + "TX_ammo_health_container"),
        ("top_life", Shared + "TX_Healthbar"),
        ("attackers", Panels + "GameInfoHUD/assets/TX_Symbol_Attackers_2"), ("defenders", Panels + "GameInfoHUD/assets/TX_Symbol_Defenders_2"),
        ("armor", "/Game/UI/Screens/Shared/Icons/Armor/TX_Armor_Icons_ArmorLight"),
        ("feed_point", Feed + "TX_Killfeed_Point"),
        ("feed_me", Feed + "KillfeedIcons/TX_Killfeed_MeBorder"), ("feed_head", Feed + "KillfeedIcons/TX_Kilfeed_Headshot"),
        ("feed_wall", Feed + "KillfeedIcons/TX_Kilfeed_WallPen"),
        ("feed_line", "/Game/UI/Screens/OutOfGame/Pregame/CharacterSelectV2/assets/tx_LtoR_Gradient"),
        ("fire_flames", Vfx + "Flipbook/Sarge_FireFB_C_optimized"), ("fire_smoke", Vfx + "Flipbook/Smoke-3x4"),
        ("fire_noise", Vfx + "NoiseDissolve/tex_tile_01_Grayscale"), ("fire_shape", Vfx + "Mask/tex_flameGradient_01"),
        ("caps", Shared + "TX_AnnouncementEndCaps"), ("glitch", Shared + "TX_GlitchTexture"), ("banner", Shared + "TX_Grad_Backing"),
        ("key", Keys + "TX_Icon_Keyboard_Prompt_Fill"), ("mouse", Keys + "TX_Icon_Mouse_Prompt_FullWhite"),
        ("mouse_left", Keys + "TX_Icon_Mouse_Prompt_M1"), ("mouse_right", Keys + "TX_Icon_Mouse_Prompt_M2"),
        ("mouse_wheel", Keys + "TX_Icon_Mouse_Prompt_M3"),
        ("charge:1_1", Charges + "1_1"), ("charge:2_1", Charges + "2_1"), ("charge:2_2", Charges + "2_2"),
        ("charge_base", Shared + "AbilityCharges/TX_UI_ChargeBaseOrnament"), ("ability_split", Shared + "TX_bottomhud_seperator"),
        ("ultimate", "/Game/UI/InGame/HUD/GameInfoHUD/assets/TX_Icon_gradiantNav"),
        ("ability_kill", "/Game/UI/Screens/Shared/Icons/MatchOutcomes/TX_Icon_HUD_KillCircle"),
        // of each agent that has them here, in the order of their keys
        ("ability:Wushu:0", Shipping + "Wushu/TX_Wushu_Smoke"), ("ability:Wushu:1", Shipping + "Wushu/TX_Wushu_Boost"),
        ("ability:Wushu:2", Shipping + "Wushu/TX_Wushu_Dash"), ("ability:Wushu:3", Shipping + "Wushu/TX_Wushu_Daggers"),
        ("ability:Vampire:0", Shipping + "Vampire/TX_Reyna_C_Leer"), ("ability:Vampire:1", Shipping + "Vampire/TX_Reyna_Q_Devour"),
        ("ability:Vampire:2", Shipping + "Vampire/TX_Reyna_E_Dismiss"), ("ability:Vampire:3", Shipping + "Vampire/TX_Reyna_X_Empress"),
        ("prompt_crown", Panels + "Abilities/assets/TargetingTextures/TX_Button_Prompt_Crown"), ("prompt_sides", Panels + "Abilities/assets/TargetingTextures/TX_Button_Prompt_Base"),
        ("prompt_base", Panels + "Abilities/assets/TargetingTextures/TX_2ButtonPrompt_Base"),
        ("ability_back", "/Game/UI/Screens/Shared/Magic/Ether_Smoke_Anim"), ("ability_front", "/Game/UI/Screens/Shared/Magic/Ether_Spark_Anim"),
        // what each of the two buttons of the mouse does with one of them in the hands
        ("prompt:Wushu:3:0", Abilities + "Wushu_X_Dagger"), ("prompt:Wushu:3:1", Abilities + "Icons_Abilities_WushuULT"),
        ("kill:Jett:X", Abilities + "Wushu_X_Dagger"),
        ("chat_arrow", "/Game/UI/OutOfGame/MainMenu/Social/assets/TX_icon_chatNotPinned"),
        ("spike", "/Game/UI/Screens/Shared/Icons/Weapons/TX_Icon_Bomb_v2"),
        ("spike_planted", "/Game/UI/Screens/Shared/Icons/Weapons/TX_Icon_Bomb_v2_flipped"),
        // the top of a deathmatch, and its announcements
        ("ffa_card", FreeForAll + "PC_BG"), ("ffa_back", FreeForAll + "_AnnouncmentBGAlpha"),
        ("ffa_color", FreeForAll + "_Announcment_PlayerColor"), ("ffa_border", FreeForAll + "_AnnouncmentBorder"),
        ("ffa_band", Panels + "KillCallout/assets/TX_HUD_CombatReport_BarGradiant"),
        ("mode:Deathmatch", Modes + "Cover_Deathmatch"),
        ("shop_frame", "/Game/UI/InGame/Shop/Assets/Textures/TX_UI_InGameShop_ScreenFrameOrnaments"),
        ("shop_side", "/Game/UI/InGame/Shop/Assets/Textures/TX_UI_Shop_ItemDetailOrnament"),
        ("shop_doll", "/Game/GameModes/_Core/StageLoadouts/Textures/TX_UI_WeaponDetailDoll"),
        ("shop_doll_ring", "/Game/GameModes/_Core/StageLoadouts/Textures/TX_UI_WeaponDetailDollOrnament"),
        // of each place of the main menu, by the name of its map; loading: while it opens
        ("loading:Menu", "/Game/UI/OutOfGame/MainMenu/Backgrounds/UI_HomepageFallback"),
        ("loading:Skins", "/Game/UI/OutOfGame/Transitions/Assets/Loading_Range"),
        ("mode:Rhythm", Modes + "AROS"),
        ("mode:Skins", Modes + "Range")];
    static readonly (string Name, string File)[] Fonts = [("Regular", "DINNext_Regular"), ("Medium", "DINNext_Medium"), ("Bold", "DINNext_Bold"),
        ("Light", "DINNext_Light"), ("Title", "Tungsten-Bold")];

    public static int Read(DefaultFileProvider game, string output) {
        var images = Drawings.ToList();
        foreach (var (file, name, loading) in MapList.All) {
            images.Add(("mode:" + file, $"/Game/UI/Textures/MapBackgrounds/TX_UI_Background_Map_{name}_Lobby"));
            if (loading != null) images.Add(("loading:" + file, "/Game/UI/OutOfGame/Transitions/Assets/" + loading));
        }
        foreach (var (name, _, _) in Weapon.All) {
            // what the inventory and the killfeed show is on the data of the weapon's interface
            var ui = new Weapon(game, name).Interface();
            if (Stats.Package(Stats.Value(ui, "DisplayIcon")) is {} icon) images.Add(("gun:" + name, icon));
            if (Stats.Package(Stats.Value(ui, "KillStreamIcon")) is {} kill) images.Add(("kill:" + name, kill));
        }
        images.Add(("gun:Knife", "/Game/UI/Screens/Shared/Icons/Weapons/icons/TX_Hud_Knife_Standard"));
        images.Add(("kill:Knife", Panels + "KillCallout/assets/TX_Hud_Knife_Standard_S"));
        // the icon of DmgType_FallDamage
        images.Add(("kill:Fall", Stats.Package(Stats.Value(Stats.Inheritance(Stats.Standard(game, "/Game/DamageTypesShared/DmgType_FallDamage")), "KillIcon.Texture"))!));
        foreach (var (file, feed, icon) in Weapon.Faces(game)) {
            images.Add(("agent:" + file, feed));
            images.Add(("face:" + file, icon));
        }

        using var body = new MemoryStream();
        var good = 0;
        using (var w = new BinaryWriter(body, Encoding.UTF8, true))
            foreach (var (name, file) in images)
                try {
                    var t = new Materials(game) { OfWeapon = true };
                    if (t.Tex(game.LoadPackageObject<UTexture2D>(file)) < 0) throw new InvalidDataException("format not read");
                    var x = t.Textures[0];
                    Weapon.Text(w, name);
                    w.Write(x.Srgb ? 0 : 1);
                    w.Write((int)x.Format);
                    w.Write(x.W);
                    w.Write(x.H);
                    w.Write(x.Mips.Length);
                    foreach (var m in x.Mips) {
                        w.Write(m.Length);
                        w.Write(m);
                    }
                    good++;
                    if (Environment.GetEnvironmentVariable("EXTRACTOR_LOGIC") != null)
                        Console.WriteLine($"{name}\t{x.Format}\t{x.W}x{x.H}\t{(x.Srgb ? "srgb" : "linear")}");
                } catch (Exception e) {
                    Log.Step("Notice", $"{name} not read: {e.Message} ({file})");
                }
        using (var s = new BinaryWriter(File.Create(output + ".partial"))) {
            s.Write("TRUl"u8);
            s.Write(good);
            s.Write(body.ToArray());
            s.Write(Fonts.Length);
            foreach (var (name, f) in Fonts) {
                var data = game.LoadPackageObject<UFontFace>("/Game/UI/Fonts/FinalFonts/" + f).FontFaceData?.Data
                    ?? game.SaveAsset("ShooterGame/Content/UI/Fonts/FinalFonts/" + f + ".ufont");
                Weapon.Text(s, name);
                s.Write(data.Length);
                s.Write(data);
            }
            Weapon.SaveSounds(game, s, ["Play_Ares_Mode_Bomb_BarrierCountdown", "Play_sfx_UI_RoundWon", "Play_sfx_UI_RoundLost", "Play_UI_MainLobby_ChatTick",
                "Play_UI_MainLobby_ButtonHover", "Play_UI_MainLobby_NavBarClick", "Play_UI_Collection_SubNav_Hover",
                "Play_UI_Collection_GunHover", "Play_UI_Collection_GunSelect", "Play_UI_Collection_SkinEquip",
                "Play_UI_CharacterSelect_ChooseHover", "Play_UI_CharacterSelect_Choose",
                "Play_UI_Shop_Open", "Play_UI_Shop_Close", "Play_UI_Shop_Mouseover", "Play_UI_Shop_Item_Buy", "Play_UI_MainLobby_MenuDropDown",
                "Play_UI_MainLobby_ExitPanel_Open", "Play_UI_MainLobby_ExitPanel_Close",
                "UI_ModelViewer_Skins_Pressed", "Play_UI_MatchFound_Sweetener"], layeredFrom: 4);
        }
        File.Move(output + ".partial", output, true);
        Log.Step("HUD of the game ready", $"{good} drawings of {images.Count}, {Fonts.Length} fonts");
        return good == images.Count ? 0 : 1;
    }
}
