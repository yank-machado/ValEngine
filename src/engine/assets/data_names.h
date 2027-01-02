// Names stored inside the data files (.weapon, .banner, WeaponStats.txt). They are part of the file format: the extractor
// writes them and the engine compares against them, so the values stay as they are and the code only uses these constants.
#pragma once
#include <string>
#include <utility>

namespace names {
    inline constexpr const char* kIdle = "parado";
    inline constexpr const char* kIdleOnce = "paradouma";
    inline constexpr const char* kEquip = "equipar";
    inline constexpr const char* kFastEquip = "equiparrapido";
    inline constexpr const char* kStatInstantEquip = "equipar.instantaneo";
    inline constexpr const char* kStatQuickEquip = "equipar.rapido";
    inline constexpr const char* kInspect = "inspecionar";
    inline constexpr const char* kArrive = "chegar";
    inline constexpr const char* kShoot = "atirar";
    inline constexpr const char* kShootAdditive = "atirar+";
    inline constexpr const char* kShootAiming = "atirarmirar";
    inline constexpr const char* kReload = "recarregar";
    inline constexpr const char* kAim = "mirar";
    inline constexpr const char* kWalk = "andar";
    inline constexpr const char* kJump = "pular";
    inline constexpr const char* kLand = "cair";
    inline constexpr const char* kKill = "abate";
    inline constexpr const char* kFinalKill = "abate!";
    inline constexpr const char* kClose = "fecha";
    inline constexpr const char* kAlways = "sempre";
    inline constexpr const char* kSmoke = "fumaca";
    inline constexpr const char *kOfHands = "maos", *kHandsPrefix = "maos>";  // the agent's own, with any weapon
    inline constexpr const char* kTracer = "tracer";
    inline constexpr const char* kTracerAlt = "tracer2";
    inline constexpr const char* kPhrase = "frase";
    inline constexpr const char* kVariantSwap = "troca";
    inline constexpr const char* kLoop = "laco";
    inline constexpr const char* kBurst = "rajada";
    inline constexpr const char* kKillCount = "abates";
    inline constexpr const char* kCrown = "coroa";
    inline constexpr const char* kKillPulse = "mata";
    inline constexpr const char* kKillPulseLeading = "mata+l";
    inline constexpr const char* kPendulum = "pende";
    inline constexpr const char* kPendulumY = "pendey";
    inline constexpr const char* kShotError = "erro";
    inline constexpr const char* kRunning = "corre";
    inline constexpr const char* kPlayerPrefix = "jogador:";
    inline constexpr const char* kSightPrefix = "mira>";
    inline constexpr const char* kCharacterPrefix = "personagem>";
    inline constexpr const char* kBodyPrefix = "corpo>";
    inline constexpr const char* kOtherPrefix = "outra.";
    inline constexpr const char* kBarrelPrefix = "cano>";
    inline constexpr const char* kEnterPrefix = "#entra ";
    inline constexpr const char* kHead = "cabeca";
    inline constexpr const char* kLeg = "perna";
    inline constexpr const char* kBody = "corpo";
    inline constexpr const char* kBloodPrefix = "sangue.";
    inline constexpr const char* kBlood = "sangue";
    inline constexpr const char* kPiece = "peca";
    inline constexpr const char* kPiece0Prefix = "peca0:";
    inline constexpr const char* kOptionPrefix = "option>";  // option>1/3>Socket: the second of three pieces, and only one shows
    inline constexpr const char* kPiece1Prefix = "peca1:";
    inline constexpr const char* kSight = "mira";
    inline constexpr const char* kSightOpen = "miraabre";
    inline constexpr const char* kSightClose = "mirafecha";
    inline constexpr const char* kEmitterName = "NomeDoEmissor";
    inline constexpr const char* kDoesNotDraw = "NaoDesenha";
    inline constexpr const char* kBallEdge = "BallEdge";
    inline constexpr const char* kCrouched = "agachado";
    inline constexpr const char* kDeathHeadFront = "morteCabecaF";
    inline constexpr const char* kDeathHeadBack = "morteCabecaT";
    inline constexpr const char* kDeathBodyFront = "morteCorpoF";
    inline constexpr const char* kDeathBodyBack = "morteCorpoT";
    inline constexpr const char* kDeathLeg = "mortePerna";
    inline constexpr const char* kState = "estado";
    inline constexpr const char* kHitSound = "acertar";
    inline constexpr const char* kKilledSound = "abatido";
    inline constexpr const char* kStatFalloff = "queda";
    inline constexpr const char* kStatError = "erro";
    inline constexpr const char* kStatMovement = "movimento";
    inline constexpr const char* kStatMovementDescent = "movimento.descida";
    inline constexpr const char* kStatMovementDescentSum = "movimento.descidaSoma";
    inline constexpr const char* kStatMovementClimb = "movimento.subida";
    inline constexpr const char* kStatStateSuffix = ".estado";
    inline constexpr const char* kStatAimSuffix = ".mira";
    inline constexpr const char* kStatAimSumSuffix = ".miraSoma";
    inline constexpr const char* kStatDescentSuffix = ".descida";
    inline constexpr const char* kStatDescentSumSuffix = ".descidaSoma";
    inline constexpr const char* kStatClimbSuffix = ".subida";
    inline constexpr const char* kStatBlendSuffix = ".mistura";
    inline constexpr const char* kStatReturn = "volta";
    inline constexpr const char* kStatFixedReturn = "voltaFixa";
    inline constexpr const char* kStatPower = "potencia";
    inline constexpr const char* kStatSwitchChance = "troca.chance";
    inline constexpr const char* kStatSwitchBullets = "troca.balas";
    inline constexpr const char* kStatSwitchTime = "troca.tempo";
    inline constexpr const char* kStatSwitchState = "troca.estado";
    inline constexpr const char* kStatTap = "toque";
    inline constexpr const char* kStatShotDiscount = "descontoTiro";
    inline constexpr const char* kStatShape = "jeito";
    inline constexpr const char* kStatFireRate = "cadencia";
    inline constexpr const char* kStatPellets = "projeteis";
    inline constexpr const char* kStatAmmoPerShot = "gasta";
    inline constexpr const char* kStatRange = "alcance";
    inline constexpr const char* kStatDamage = "dano";
    inline constexpr const char* kStatRegions = "regioes";
    inline constexpr const char* kStatAimPrefix = "mira.";
    inline constexpr const char* kStatReload = "recarga";
    inline constexpr const char* kStatReloadEmpty = "vazia";
    inline constexpr const char* kStatAutomatic = "automatica";
    inline constexpr const char* kStatAltBursts = "alt.explode";
    inline constexpr const char* kStatMagazine = "pente";
    inline constexpr const char* kStatReserve = "reserva";
    inline constexpr const char* kStatSpeed = "velocidade";
    inline constexpr const char* kStatKnife = "faca";
    inline constexpr const char* kStatKnifePrefix = "faca.";
    inline constexpr const char* kStatKnife1 = "faca.1";
    inline constexpr const char* kStatKnife2 = "faca.2";
    inline constexpr const char* kStatKnife3 = "faca.3";
    inline constexpr const char* kStatKnife4 = "faca.4";
    inline constexpr const char* kStatKnife5 = "faca.5";
    inline constexpr const char* kStatKnifeAlt = "faca.alt";
    inline constexpr const char* kStatKick = "tranco";
    inline constexpr const char* kStatKickVertical = "tranco.vertical";
    inline constexpr const char* kStatKickLateral = "tranco.lateral";
    inline constexpr const char* kStatSightKick = "tranco.mira";
    inline constexpr const char* kStatSightKickCurve = "tranco.mira.curva";
    inline constexpr const char* kStatOpacity = "opacidade";
    inline constexpr const char* kStatFollow = "acompanha";
    inline constexpr const char* kStatZoomTime = "zoom.tempo";
    inline constexpr const char* kStatZoomInCurve = "zoom.entra";
    inline constexpr const char* kStatZoomOutCurve = "zoom.sai";
    inline constexpr const char* kStatZoomSpeed = "zoom.velocidade";
    inline constexpr const char* kStatZoomDistance = "zoom.distancia";
    inline constexpr const char* kStatZoomFireRate = "zoom.cadencia";
    inline constexpr const char* kStatSpring1 = "mola1";
    inline constexpr const char* kStatSpring2 = "mola2";
    inline constexpr const char* kLook1 = "olhar1";
    inline constexpr const char* kLook2 = "olhar2";
    inline constexpr const char* kLook1Aim = "olhar1m";
    inline constexpr const char* kLook2Aim = "olhar2m";
    inline constexpr const char* kLook1E = "olhar1L";
    inline constexpr const char* kLook1W = "olhar1O";
    inline constexpr const char* kLook1N = "olhar1N";
    inline constexpr const char* kLook1S = "olhar1S";
    inline constexpr const char* kLook1AimE = "olhar1mL";
    inline constexpr const char* kLook1AimW = "olhar1mO";
    inline constexpr const char* kLook1AimN = "olhar1mN";
    inline constexpr const char* kLook1AimS = "olhar1mS";
    inline constexpr const char* kLook2E = "olhar2L";
    inline constexpr const char* kLook2W = "olhar2O";
    inline constexpr const char* kLook2N = "olhar2N";
    inline constexpr const char* kLook2S = "olhar2S";
    inline constexpr const char* kLook2AimE = "olhar2mL";
    inline constexpr const char* kLook2AimW = "olhar2mO";
    inline constexpr const char* kLook2AimN = "olhar2mN";
    inline constexpr const char* kLook2AimS = "olhar2mS";
    inline constexpr const char* kBreathe = "respirar";
    inline constexpr const char* kRun = "correr";
    inline constexpr const char* kRunN = "correrN";
    inline constexpr const char* kRunS = "correrS";
    inline constexpr const char* kRunE = "correrE";
    inline constexpr const char* kRunW = "correrW";
    inline constexpr const char* kAttack1 = "atacar1";
    inline constexpr const char* kAttack2 = "atacar2";
    inline constexpr const char* kAttack3 = "atacar3";
    inline constexpr const char* kAttack4 = "atacar4";
    inline constexpr const char* kAttack5 = "atacar5";
    inline constexpr const char* kAttackAlt = "atacaralt";
    inline constexpr const char* kShootAlt = "atiraralt";
    inline constexpr const char* kReloadEmpty = "recarregarvazia";
    inline constexpr const char* kAimRunning = "mirarcorrer";
    inline constexpr const char* kAimIdle = "miraparada";
    inline constexpr const char* kUnstable = "instavel";
    inline constexpr const char* kSparkPrefix = "faisca.";
    inline constexpr const char* kKillSoft = "abatesuave";
    inline constexpr const char* kShootRelease = "atirarsolta";
    inline constexpr const char* kShootAndEquip = "atirarepuxar";

    // English name of an action, as typed in the test options, to the name in the files. Others pass unchanged.
    inline std::string fromEnglish(const std::string& name) {
        static constexpr std::pair<const char*, const char*> kEnglish[] = {
            {"idle", kIdle},
            {"equip", kEquip},
            {"inspect", kInspect},
            {"shoot", kShoot},
            {"shootaiming", kShootAiming},
            {"reload", kReload},
            {"aim", kAim},
            {"walk", kWalk},
            {"jump", kJump},
            {"land", kLand},
            {"kill", kKill},
            {"finalkill", kFinalKill},
            {"head", kHead},
            {"crouched", kCrouched},
            {"attack1", kAttack1},
            {"attack2", kAttack2},
            {"attack3", kAttack3},
            {"attack4", kAttack4},
            {"attack5", kAttack5},
            {"attackalt", kAttackAlt},
            {"shootalt", kShootAlt},
            {"reloadempty", kReloadEmpty},
            {"killsoft", kKillSoft},
            {"shootrelease", kShootRelease},
            {"shootandequip", kShootAndEquip},
        };
        for (const auto& [english, inFile] : kEnglish)
            if (name == english) return inFile;
        return name;
    }
}
