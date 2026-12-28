// sonicmania-mobile: test aids for the boss zoom latch (Scene.cpp). Only in a build with SM_TEST_AIDS (never a release); driven by environment
// variables, next to the engine's own (SM_TestStart):
//   SMT_WARP=x1,y1,x2,y2  once the title card is over, player 1 is put at x1,y1, flies to x2,y2 and is let go there (level pixels)
//   SMT_BEAT=n            n steps after that the boss gets a hit, then every 80 steps (0: it is left alone)
//   SMT_BACK=1            flies back to x1,y1 instead of the fight; SMT_WARP2=x1,y1,x2,y2 a second flight after the fight (a mid-level boss)
//   SMT_DIE=n             dies n steps after the arrival, with the checkpoint nearest to the boss set
//   SMT_CHAR=n SMT_ENCORE=1  the character (1 Sonic, 2 Tails, 4 Knuckles ...), Encore mode
//   SMT_TOGGLE=1          turns "zoom in boss fights" on and off again during the fight; SMT_NEXT=n steps in the next scene
//   SMT_MAX=n             gives up after n steps
//   SMT_POCKET=letters    the pocket (the mode is SMT_POCKETMODE): one letter every 60 steps: b w f l a box with the blue, bubble, fire,
//                         lightning shield; u the host's pocket button; h hit; d die; U the pocket under water; I invincible; n the next
//                         scene; . nothing. After each one the shield, the pocket and what the host is told go to the log ("SMP")
// After the fight a small bot walks to the capsule and jumps on (or under) it. Steps, positions and sizes go to the log ("SMT").

#include "Game.h"

#if SM_TEST_AIDS
#include <stdlib.h>

enum { AID_WAIT, AID_FLY, AID_FIGHT, AID_AFTER, AID_NEXT };
static int32 aidPhase, aidStep, aidTimer, aidStage = -1, aidShot, aidLeg, aidHits, aidDied, aidScenes;
static int32 aidWarp[4], aidWarp2[4], aidBeat, aidBack, aidDie, aidMax = 20000, aidEncore, aidChar;
static bool32 aidHasWarp, aidHasWarp2, aidOpened, aidResults;
static bool32 aidLeft, aidRight, aidJump, aidJumpPress;

static int32 TestAids_Int(const char *name, int32 def)
{
    const char *value = getenv(name);
    return value ? atoi(value) : def;
}
void TestAids_InitGlobals(GlobalVariables *vars)
{
    aidEncore = TestAids_Int("SMT_ENCORE", 0);
    aidChar   = TestAids_Int("SMT_CHAR", ID_SONIC);
    aidBeat   = TestAids_Int("SMT_BEAT", 300);
    aidBack   = TestAids_Int("SMT_BACK", 0);
    aidDie    = TestAids_Int("SMT_DIE", 0);
    aidMax    = TestAids_Int("SMT_MAX", aidMax);
    if (getenv("SMT_WARP"))
        aidHasWarp = sscanf(getenv("SMT_WARP"), "%d,%d,%d,%d", &aidWarp[0], &aidWarp[1], &aidWarp[2], &aidWarp[3]) == 4;
    if (getenv("SMT_WARP2"))
        aidHasWarp2 = sscanf(getenv("SMT_WARP2"), "%d,%d,%d,%d", &aidWarp2[0], &aidWarp2[1], &aidWarp2[2], &aidWarp2[3]) == 4;
    if (!getenv("SMT_SCENE"))
        return;
    vars->playerID = aidChar;
    vars->gameMode = aidEncore ? MODE_ENCORE : MODE_MANIA;
    if (aidEncore) // the save the zone object takes them from is empty
        vars->characterFlags = ID_NONE;
}
static void TestAids_Shot(const char *what)
{
    ++aidShot;
    LogHelpers_Print("SMT shot %d: %s", aidShot, what);
    RSDK.SetVideoSetting(0x5C70, aidShot);
}
static void TestAids_Status(const char *what)
{
    EntityPlayer *player = RSDK_GET_ENTITY(SLOT_PLAYER1, Player);
    LogHelpers_Print("SMT %d %s: player %d,%d view %d,%d %dx%d bounds L%d R%d T%d B%d player L%d%s R%d%s time %d", aidStep, what, player->position.x >> 16,
                     player->position.y >> 16, ScreenInfo->position.x, ScreenInfo->position.y, ScreenInfo->size.x, ScreenInfo->size.y,
                     Zone->cameraBoundsL[0], Zone->cameraBoundsR[0], Zone->cameraBoundsT[0], Zone->cameraBoundsB[0], Zone->playerBoundsL[0] >> 16,
                     Zone->playerBoundActiveL[0] ? "!" : "", Zone->playerBoundsR[0] >> 16, Zone->playerBoundActiveR[0] ? "!" : "",
                     SceneInfo->timeEnabled);
    foreach_all(EggPrison, prison)
    {
        if (prison->active != ACTIVE_NEVER && prison->type <= EGGPRISON_FLYING && abs(prison->position.x - player->position.x) < TO_FIXED(1500))
            LogHelpers_Print("SMT   capsule type %d at %d,%d%s", prison->type, prison->position.x >> 16, prison->position.y >> 16,
                             prison->state == EggPrison_State_Idle ? "" : " (not idle)");
    }
}
static void TestAids_Signs(void)
{
    if (HotaruHiWatt) {
        foreach_all(HotaruHiWatt, boss)
        {
            LogHelpers_Print("SMT   HotaruHiWatt type %d at %d,%d active %d timer %d health %d in range %d", boss->type, boss->position.x >> 16,
                             boss->position.y >> 16, boss->active, boss->timer, boss->health, boss->inRange);
        }
    }
    foreach_all(SignPost, sign)
    {
        LogHelpers_Print("SMT   sign at %d,%d active %d%s", sign->position.x >> 16, sign->position.y >> 16, sign->active,
                         sign->state == SignPost_State_Falling ? " falling" : "");
    }
}
static void TestAids_Input(void)
{
    RSDK_THIS(Player);
    self->up = self->down = false;
    self->left            = aidLeft;
    self->right           = aidRight;
    self->jumpPress       = aidJumpPress;
    self->jumpHold        = aidJump;
}
#define AID_HIT(object, target, func)                                                                                                                \
    {                                                                                                                                                \
        SceneInfo->entity     = (void *)target;                                                                                                      \
        SceneInfo->entitySlot = RSDK.GetEntitySlot(target);                                                                                          \
        LogHelpers_Print("SMT %d hit " #object, aidStep);                                                                                            \
        func;                                                                                                                                        \
        ++aidHits;                                                                                                                                   \
    }
#define AID_BOSS(object, ready, func)                                                                                                                \
    if (object) {                                                                                                                                    \
        foreach_all(object, boss)                                                                                                                    \
        {                                                                                                                                            \
            if (((boss->active != ACTIVE_BOUNDS && boss->active != ACTIVE_XBOUNDS) || aidTimer > 2200) && (ready))                                    \
                AID_HIT(object, boss, func)                                                                                                          \
        }                                                                                                                                            \
    }
static void TestAids_BeatBoss(void)
{
    Entity *entity = SceneInfo->entity;
    int32 slot     = SceneInfo->entitySlot;

    if (GHZSetup) {
        AID_BOSS(DDWrecker, (boss->type == DDWRECKER_BALL1 || boss->type == DDWRECKER_BALL2) && boss->health > 0 && boss->state != DDWrecker_State_Die,
                 boss->health = 1;
                 DDWrecker_Hit())
        AID_BOSS(DERobot, boss->aniID == DEROBOT_BODY && boss->health > 0 && boss->arms[1], boss->health = 1; DERobot_Hit())
    }
    AID_BOSS(AmoebaDroid, !boss->type && boss->health > 0, boss->health = 1; AmoebaDroid_Hit())
    if (CPZSetup && CPZBoss) {
        foreach_all(CPZBoss, boss)
        {
            if (boss->type && boss->state == CPZBoss_State_HandleMatch_Eggman)
                AID_HIT(CPZBoss, boss, PuyoBean_DestroyPuyoBeans(); boss->timer = 0; boss->state = CPZBoss_State_PlayerWin)
        }
    }
    if (SPZ1Setup) {
        AID_BOSS(HeavyGunner, boss->type == HEAVYGUNNER_HELI && (boss->state == HeavyGunner_StateHeli_HandleAttacks || aidTimer > 2400) && !aidHits,
                 boss->timer            = 0;
                 SceneInfo->timeEnabled = false;
                 boss->state            = HeavyGunner_StateHeli_Exploding)
    }
    AID_BOSS(WeatherMobile, boss->health > 0 && !boss->type, boss->health = 1; WeatherMobile_Hit())
    AID_BOSS(BigSqueeze, boss->type == BIGSQUEEZE_BOSS && boss->timer > 0, boss->timer = 1; BigSqueeze_Hit())
    AID_BOSS(SpiderMobile, boss->health > 0, boss->health = 1; SpiderMobile_Hit())
    if (Shiversaw && Shiversaw->health > 0) {
        AID_BOSS(Shiversaw, true, Shiversaw->health = 1; Shiversaw_Hit())
    }
    if (HeavyShinobi && HeavyShinobi->health > 0) {
        AID_BOSS(HeavyShinobi, !boss->type, HeavyShinobi->health = 1; HeavyShinobi_Hit())
    }
    if (SSZ1Setup) {
        AID_BOSS(HotaruHiWatt, boss->health > 0 && !boss->type, boss->health = 1; HotaruHiWatt_Hit())
    }
    if (MetalSonic) {
        foreach_all(MetalSonic, boss)
        {
            if (!aidHits)
                AID_HIT(MetalSonic, boss, boss->velocity.x = 0; boss->velocity.y = 0; SceneInfo->timeEnabled = false; // straight to the end
                        boss->state = MetalSonic_State_Defeated)
        }
    }
    AID_BOSS(GigaMetal, boss->active == ACTIVE_NORMAL && boss->health > 0 && boss->cover && boss->state != GigaMetal_StateBody_AwaitPlayer, boss->health = 1; GigaMetal_Hit())
    AID_BOSS(DiveEggman, boss->health > 0, boss->health = 1; DiveEggman_Hit())
    if (LaundroMobile && LaundroMobile->health > 0) {
        AID_BOSS(LaundroMobile, !boss->type && boss->state != LaundroMobile_StateBoss_Destroyed_Phase1,
                 if (boss->position.x < TO_FIXED(24704)) {
                     LaundroMobile->health = 13; // the first round is over: the level goes on to the second one
                     boss->timer           = 60;
                     boss->state           = LaundroMobile_StateBoss_Destroyed_Phase1;
                 } else {
                     LaundroMobile->health             = 0;
                     SceneInfo->timeEnabled            = false;
                     LaundroMobile->invincibilityTimer = 60;
                     boss->state                       = LaundroMobile_StateBoss_Destroyed_Phase2;
                     boss->whirlpool                   = NULL;
                 })
    }
    AID_BOSS(HeavyMystic, boss->type == MYSTIC_BOSS && boss->health > 0 && boss->state != HeavyMystic_StateBoss_SetupArena, boss->health = 1;
             HeavyMystic_Hit())
    AID_BOSS(UberCaterkiller, boss->health > 0, boss->health = 1; UberCaterkiller_Hit())
    if (DBTower) {
        foreach_all(DBTower, boss)
        {
            if (boss->health > 0 && boss->active == ACTIVE_NORMAL)
                AID_HIT(DBTower, boss, boss->health = 0; SceneInfo->timeEnabled = false; boss->timer = 120; boss->state = DBTower_State_Destroyed)
        }
    }
    AID_BOSS(MeterDroid, boss->health > 0, boss->health = 1; MeterDroid_Hit())
    AID_BOSS(MegaOctus, boss->type == MEGAOCTUS_BODY && boss->health > 0, boss->health = 1; MegaOctus_Hit())
    AID_BOSS(Drillerdroid, boss->type == DRILLERDROID_MAIN && boss->health > 0, boss->health = 1; Drillerdroid_Hit())
    if (HeavyRider && HeavyRider->health > 0) {
        AID_BOSS(HeavyRider, boss->type == HEAVYRIDER_RIDER, HeavyRider->health = 1; HeavyRider_Hit())
    }
    AID_BOSS(HeavyKing, boss->health > 0, boss->health = 1; HeavyKing_Hit())
    if (EggPistonsMKII && EggPistonsMKII->health > 0) {
        AID_BOSS(EggPistonsMKII, boss->type == EGGPISTON_CONTROL && boss->state != EggPistonsMKII_State_SetupArena,
                 if (EggPistonsMKII->isPhase2) {
                     EggPistonsMKII->health = 1;
                     EggPistonsMKII_Hit();
                     boss->state = EggPistonsMKII_State_Destroyed;
                 } else {
                     boss->timer = 1;
                     boss->state = EggPistonsMKII_State_StartPinchMode;
                 })
    }
    AID_BOSS(Gachapandora, boss->type == GACHAPANDORA_MAIN && aidHits < 1, boss->invincibilityTimer = 25; boss->velocity.y = 0;
             boss->state = Gachapandora_StateBoss_Defeated)
    if (CrimsonEye && CrimsonEye->health > 0) {
        AID_BOSS(CrimsonEye, boss->type == CRIMSONEYE_CORE, CrimsonEye->health = 1; CrimsonEye_Hit())
    }
    AID_BOSS(PhantomEgg, boss->health > 0 && !boss->type, boss->health = 1; PhantomEgg_Hit())
    AID_BOSS(KleptoMobile, boss->health > 0 && !boss->type, boss->health = 1; KleptoMobile_Hit())
    AID_BOSS(PhantomKing, boss->health > 0 && !boss->type, boss->health = 1; PhantomKing_Hit())

    SceneInfo->entity     = entity;
    SceneInfo->entitySlot = slot;
}
static void TestAids_Bot(EntityPlayer *player)
{
    aidLeft = aidRight = aidJumpPress = false;
    if (RSDK_GET_ENTITY(SLOT_ACTCLEAR, ActClear)->classID == ActClear->classID) {
        if (!aidResults) {
            aidResults = true;
            TestAids_Status("results");
            TestAids_Shot("results");
        }
        aidJump = false;
        return;
    }
    EntityEggPrison *target = NULL;
    foreach_all(EggPrison, prison)
    {
        if (prison->type <= EGGPRISON_FLYING && prison->type != EGGPRISON_SPRING && abs(prison->position.x - player->position.x) < TO_FIXED(1500))
            target = prison;
    }
    if (target && target->state != EggPrison_State_Idle && target->state != EggPrison_State_Init) {
        if (!aidOpened) {
            aidOpened = true;
            TestAids_Status("capsule opened");
            TestAids_Shot("capsule opened");
        }
        aidJump = false;
        return;
    }
    if (!target) { // a sign comes down by itself; else what comes next is to the right
        aidRight = aidTimer > 700;
        aidJump  = aidRight && (aidStep % 90) < 25;
        aidJumpPress = aidRight && (aidStep % 90) == 0;
        return;
    }
    int32 dx = (target->position.x - player->position.x) >> 16;
    if (target->type == EGGPRISON_FLYING) {
        aidRight = dx > 6;
        aidLeft  = dx < -6;
        if (player->onGround && abs(dx) < 40 && !(aidStep % 4)) {
            aidJumpPress = true;
            aidJump      = true;
        }
    }
    else {
        aidRight = dx > 3;
        aidLeft  = dx < -3;
        if (player->onGround && ((abs(dx) < 90 && abs(dx) > 40) || (aidStep % 200) == 0)) {
            aidJumpPress = true;
            aidJump      = true;
        }
    }
    if (player->onGround && !aidJumpPress)
        aidJump = false;
}
// the bounds of the level are not there yet: do not fall out of it
static void TestAids_OpenBounds(int32 y)
{
    if (Zone->cameraBoundsB[0] < y + 120)
        Zone->cameraBoundsB[0] = y + 120;
    if (Zone->deathBoundary[0] < TO_FIXED(y + 400))
        Zone->deathBoundary[0] = TO_FIXED(y + 400);
    if (Zone->playerBoundsB[0] < TO_FIXED(y + 120))
        Zone->playerBoundsB[0] = TO_FIXED(y + 120);
}
static void TestAids_Exit(const char *why)
{
    TestAids_Status(why);
    TestAids_Shot(why);
    TestAids_Signs();
    LogHelpers_Print("SMT END %s", why);
    exit(0);
}
// a real box is put on the player and broken; the button goes the host's way (0x5C71)
static void TestAids_Pocket(EntityPlayer *player)
{
    static int32 step = 0, at = 0, stage = -1;
    static char last = '-';
    const char *script = getenv("SMT_POCKET");
    if (Zone->timer < 200 || player->state == Player_State_Death) // the title card; a new scene or a restart after a death
        return;
    if (stage != SceneInfo->listPos) {
        stage = SceneInfo->listPos;
        LogHelpers_Print("SMP scene %d zone %d: shield %d pocket %d", stage, Zone_GetZoneID(), player->shield, globals->pocketShield);
    }
    player->rings = MAX(player->rings, 20);
    if (++step % 60 == 50) {
        EntityShield *shield = RSDK_GET_ENTITY(Player->playerCount, Shield);
        LogHelpers_Print("SMP %c shield %d pocket %d entity %d", last, player->shield, globals->pocketShield,
                         shield->classID == Shield->classID ? shield->type : 0);
        RSDK.SetVideoSetting(0x5C70, 100 + at);
    }
    if (step % 60)
        return;
    last = script[at];
    if (!last) {
        LogHelpers_Print("SMP END");
        exit(0);
    }
    ++at;
    const char *kinds = "bwfl", *kind = strchr(kinds, last);
    if (kind) {
        EntityItemBox *box = CREATE_ENTITY(ItemBox, INT_TO_VOID(ITEMBOX_BLUESHIELD + (kind - kinds)), player->position.x, player->position.y);
        box->type          = ITEMBOX_BLUESHIELD + (int32)(kind - kinds);
        ItemBox_Break(box, player);
    }
    switch (last) {
        case 'u': RSDK.SetVideoSetting(0x5C71, 1); break;
        case 'h':
            player->blinkTimer = 0;
            Player_Hurt(player, player);
            break;
        case 'd':
            player->blinkTimer = 0;
            player->deathType  = PLAYER_DEATH_DIE_USESFX;
            break;
        case 'U': // the game sets the flag every frame, so it only holds here
            player->underwater = true;
            LogHelpers_Print("SMP under water: %s", Player_UsePocket(player) ? "swapped" : "refused");
            player->underwater = false;
            break;
        case 'I': player->invincibleTimer = 100; break;
        case 'n':
            ++SceneInfo->listPos;
            RSDK.LoadScene();
            break;
        default: break;
    }
}
void TestAids_Tick(void)
{
    if (getenv("SMT_POCKET")) {
        EntityPlayer *lead = RSDK_GET_ENTITY(SLOT_PLAYER1, Player);
        if (Player && lead->classID == Player->classID)
            TestAids_Pocket(lead);
        return;
    }
    EntityPlayer *player = RSDK_GET_ENTITY(SLOT_PLAYER1, Player);
    if (!Player || player->classID != Player->classID || (!aidHasWarp && !getenv("SMT_WATCH")))
        return;

    ++aidStep;
    ++aidTimer;
    if (aidStage != SceneInfo->listPos || Zone->timer < 1) { // Zone_StageLoad cleared the timer: a new scene
        ++aidScenes;
        LogHelpers_Print("SMT %d scene %d filter %d loaded", aidStep, SceneInfo->listPos, SceneInfo->filter);
        if (aidPhase == AID_NEXT || (aidStage != -1 && aidStage != SceneInfo->listPos)) {
            aidPhase = AID_NEXT;
            TestAids_Status("next scene");
        }
        else {
            aidPhase = AID_WAIT;
        }
        aidStage = SceneInfo->listPos;
        aidTimer = 0;
    }
    if (player->state == Player_State_Death && !(aidStep % 30))
        LogHelpers_Print("SMT %d the player died", aidStep);
    if (aidScenes > 3 && aidPhase != AID_NEXT)
        TestAids_Exit("died over and over");
    if (aidStep > aidMax)
        TestAids_Exit("gave up");
    if (!(aidStep % 480))
        TestAids_Status(aidPhase == AID_FIGHT ? "fight" : aidPhase == AID_AFTER ? "after" : aidPhase == AID_FLY ? "flight" : "wait");

    if (player->deathType == PLAYER_DEATH_NONE && player->state != Player_State_Death && !(aidPhase == AID_FIGHT && aidDie && !aidDied && aidTimer >= aidDie)) {
        player->blinkTimer = 120;
        player->rings      = MAX(player->rings, 20);
        player->drownTimer = 0;
    }
    if (player->stateInput == Player_Input_P1 && aidPhase >= AID_FIGHT)
        player->stateInput = TestAids_Input;

    if (aidPhase == AID_FLY || (aidPhase == AID_FIGHT && aidTimer < 30))
        TestAids_OpenBounds(player->position.y >> 16);

    int32 *warp = aidLeg ? aidWarp2 : aidWarp;
    switch (aidPhase) {
        case AID_WAIT:
            if (aidDied) { // back at the checkpoint
                if (aidTimer == 200)
                    TestAids_Exit("respawned");
                break;
            }
            if (aidTimer < 150)
                break;
            if (aidTimer == 150)
                TestAids_Shot("start");
            TestAids_Status("before the flight");
            player->position.x = TO_FIXED(warp[0]);
            player->position.y = TO_FIXED(warp[1]);
            TestAids_OpenBounds(warp[1]);
            if (player->camera) {
                player->camera->position = player->position;
            }
            aidPhase = AID_FLY;
            aidTimer = 0;
            break;

        case AID_FLY: {
            int32 *to = &warp[aidBack == 2 ? 0 : 2];
            if (player->position.x == TO_FIXED(to[0]) && player->position.y == TO_FIXED(to[1])) {
                TestAids_Status("arrived");
                TestAids_Shot("arrived");
                if (aidBack == 2 || aidLeg)
                    TestAids_Exit("flight done");
                if (aidBack) {
                    aidBack = 2;
                    break;
                }
                player->tileCollisions = TILECOLLISION_DOWN;
                player->state          = Player_State_Air;
                player->interaction    = true;
                player->velocity.x     = 0;
                player->velocity.y     = 0;
                aidPhase               = AID_FIGHT;
                aidTimer               = 0;
                break;
            }
            int32 speed = TO_FIXED(7);
            player->position.x += CLAMP(TO_FIXED(to[0]) - player->position.x, -speed, speed);
            player->position.y += CLAMP(TO_FIXED(to[1]) - player->position.y, -speed, speed);
            player->state          = Player_State_Static;
            player->tileCollisions = TILECOLLISION_NONE;
            player->interaction    = false;
            player->onGround       = false;
            player->velocity.x     = 0;
            player->velocity.y     = 0;
            player->groundVel      = 0;
            break;
        }

        case AID_FIGHT:
            if (aidTimer == 200) {
                TestAids_Status("in the arena");
                TestAids_Shot("in the arena");
            }
            if (aidDie && aidTimer == aidDie) {
                EntityStarPost *best = NULL;
                foreach_all(StarPost, post)
                {
                    if (!best || abs(post->position.x - player->position.x) + abs(post->position.y - player->position.y)
                                     < abs(best->position.x - player->position.x) + abs(best->position.y - player->position.y))
                        best = post;
                }
                if (best) {
                    StarPost->postIDs[0]         = RSDK.GetEntitySlot(best);
                    StarPost->playerPositions[0] = best->position;
                    LogHelpers_Print("SMT checkpoint at %d,%d", best->position.x >> 16, best->position.y >> 16);
                }
                aidDied            = true;
                player->blinkTimer = 0;
                player->deathType  = PLAYER_DEATH_DIE_USESFX;
                break;
            }
            if (getenv("SMT_TOGGLE") && (aidTimer == 300 || aidTimer == 420)) // the setting on, then off
                RSDK.SetVideoSetting(0x5C70, aidTimer == 300 ? -2 : -1);
            if (getenv("SMT_TOGGLE") && (aidTimer == 360 || aidTimer == 480))
                TestAids_Status(aidTimer == 360 ? "setting on" : "setting off");
            aidLeft = aidRight = aidJump = aidJumpPress = false;
            if (MetalSonic && aidHits) // on to the chase
                aidRight = true;
            if (Shiversaw) { // walk in from the right, like the level does
                foreach_all(Shiversaw, saw) { aidLeft = player->onGround && saw->state == Shiversaw_State_Entry; }
            }
            if (MegaOctus && MegaOctus->classID && !MeterDroid && !aidDie) { // no safe ground here
                player->position.x = TO_FIXED(aidWarp[2]);
                player->position.y = TO_FIXED(aidWarp[3]);
                player->velocity.y = 0;
            }
            if (LaundroMobile && aidTimer == 1 && player->position.x > TO_FIXED(26000))
                LaundroMobile->health = 13;
            if (!aidDie && aidBeat && aidTimer >= aidBeat && !(aidTimer % 80))
                TestAids_BeatBoss();
            if (aidHits && !SceneInfo->timeEnabled) {
                TestAids_Status("beaten");
                aidPhase = AID_AFTER;
                aidTimer = 0;
            }
            else if (aidHasWarp2 && !aidLeg && aidTimer > TestAids_Int("SMT_STAY", 2600)) {
                aidLeg   = 1;
                aidPhase = AID_WAIT;
                aidTimer = 149;
            }
            break;

        case AID_AFTER:
            if (aidTimer == 60 || aidTimer == 500)
                TestAids_Shot("after the fight");
            TestAids_Bot(player);
            if (HotaruHiWatt) { // hit while its lights were out: it would go on
                foreach_all(HotaruHiWatt, boss)
                {
                    if (!boss->type && boss->health <= 0 && boss->timer > 95 && boss->state != HotaruHiWatt_StateBoss_Finished) {
                        boss->timer = 0;
                        boss->state = HotaruHiWatt_StateBoss_Destroyed;
                    }
                }
            }
            if (MegaOctus && !MeterDroid && aidTimer < 500) { // over the oil until the capsule's platform is open
                player->position.x = TO_FIXED(aidTimer < 400 ? aidWarp[2] : 15800);
                player->position.y = TO_FIXED(1640);
                player->velocity.y = 0;
            }
            if (!(aidTimer % 80) && SceneInfo->timeEnabled) // a second fight in the same scene
                TestAids_BeatBoss();
            break;

        case AID_NEXT:
            aidLeft = aidRight = aidJump = aidJumpPress = false;
            if (aidTimer == 5 || aidTimer == 60)
                TestAids_Shot("next scene");
            if (aidTimer == 300)
                TestAids_Signs();
            if (aidTimer == TestAids_Int("SMT_NEXT", 300))
                TestAids_Exit("next scene reached");
            break;
    }
}
#endif
