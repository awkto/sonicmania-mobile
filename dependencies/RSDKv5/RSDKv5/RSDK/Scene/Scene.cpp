#include "RSDK/Core/RetroEngine.hpp"

using namespace RSDK;

#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
void WebMap_SetLayerName(int32 layer, const char *name);
#endif

#if RETRO_REV0U
#include "Legacy/SceneLegacy.cpp"
#endif

uint8 RSDK::tilesetPixels[TILESET_SIZE * 4];

ScanlineInfo *RSDK::scanlines = NULL;
TileLayer RSDK::tileLayers[LAYER_COUNT];
CollisionMask RSDK::collisionMasks[CPATH_COUNT][TILE_COUNT * 4];
TileInfo RSDK::tileInfo[CPATH_COUNT][TILE_COUNT * 4];

#if RETRO_REV02
bool32 RSDK::forceHardReset = false;
#endif
char RSDK::currentSceneFolder[0x10];
char RSDK::currentSceneID[0x10];

SceneInfo RSDK::sceneInfo;

// sonicmania-mobile: zoom (taller screen) only in actual levels; menus, cutscenes and the
// special/bonus stages are laid out for 240 lines and keep the original size.
// sonicmania-mobile: zoom (lines of level shown) can change at any time; menus stay at 240.
static int32 smZoomLines = 0;       // requested level height (0 = take it from the device init)
static volatile int32 smZoomPending = 0; // set from the UI thread / JS, applied on the engine thread
static int32 smBaseW = 0;           // screen width at 240 lines (keeps the aspect)
void RSDK::SM_SetZoom(int32 lines)
{
    lines &= ~15;
    if (lines < SCREEN_YSIZE) lines = SCREEN_YSIZE;
    if (lines > SCREEN_YMAX) lines = SCREEN_YMAX;
    smZoomPending = lines;
}
int32 RSDK::smDeskZoom = 0;
int32 RSDK::smDeskWide = 1;
int32 RSDK::smLooseCamera = 0; // read by the game camera through GetVideoSetting(0x5C01)
void RSDK::SM_SetLooseCamera(int32 on) { smLooseCamera = on ? 1 : 0; }
int32 RSDK::smNoFlightAssist = -1;
int32 RSDK::smFlightCancel = 0;
int32 RSDK::smPocket      = 0;
int32 RSDK::smPocketHeld  = 0;
static volatile int32 smPocketPending = 0; // the host pressed its pocket button
static int32 smPocketPress            = 0; // the press, for this frame
void RSDK::SM_SetPocket(int32 mode) { smPocket = mode < 0 || mode > 2 ? 0 : mode; }
void RSDK::SM_UsePocket() { smPocketPending = 1; }
int32 RSDK::SM_TakePocketPress()
{
    int32 press   = smPocketPress;
    smPocketPress = 0;
    return press;
}
int32 RSDK::smSwapStyle    = -1;
int32 RSDK::smEmeralds       = 0;
void RSDK::SM_SetNoFlightAssist(int32 on) { smNoFlightAssist = on ? 1 : 0; }
void RSDK::SM_SetFlightCancel(int32 on) { smFlightCancel = on ? 1 : 0; }
static volatile int32 smAspectPending = 0; // new screen width at 240 lines (aspect change)
void RSDK::SM_SetAspect(int32 baseW) { smAspectPending = (baseW + 3) & ~3; }
static volatile int32 smMenuPending = 0; // set when SM_SetMenuScreen changed the values below
static int32 smMenuW = 0, smMenuH = 0;    // portrait menu screen (0 = menus keep the game size)
static int32 smMenuWinW = 0, smMenuWinH = 0, smGameWinW = 0, smGameWinH = 0;
int32 RSDK::smMenuActive = 0;
int32 RSDK::smHostPause  = 0;
void RSDK::SM_SetHostPause(int32 on) { smHostPause = on ? 1 : 0; }
// The zoom in boss fights. A boss arena and what comes after it (a flying capsule, the sign) are laid out by the size of the screen, so the
// view goes back to 240 lines BEFORE the player reaches a boss and stays there: the latch goes on when the player or a camera comes within
// reach of a boss placed in the scene, and nothing in the level takes it off again but the end of the scene. Only the bosses the level goes
// on after ("mid") give the zoom back, once they are over and the player has left. The boss music (SetVideoSetting 0x5C06) is a fallback
// for a boss that is not in the table: it can only put the latch on.
#define SM_BOSS_ZOOM_LINES (352) // the largest zoom the hosts offer; the reach is worked out for it, so the zoom of now does not change it
#define SM_BOSS_MARGIN     (64)
enum { SM_LATCH_OFF, SM_LATCH_MID, SM_LATCH_LEVEL };
struct SMBossClass {
    const char *name;
    bool32 mid;  // the level goes on after it
    int32 minX;  // placed left of this it is no boss
    int32 border; // not 0: only the parts that wake up within this border count, the others wake up earlier and just wait for those
    RETRO_HASH_MD5(hash);
};
struct SMBossAnchor {
    int32 bossClass;
    uint16 slot;
    uint16 classID;
    Vector2 pos;
    bool32 updated;
};
// Every object that runs a boss or its arena, act by act (the scenes place them all; the rest of a fight is created by these).
static SMBossClass smBossClasses[] = {
    { "DDWrecker" },      { "DERobot" },                             // GHZ
    { "AmoebaDroid" },    { "CPZBoss" },                             // CPZ
    { "HeavyGunner" },    { "WeatherMobile" }, { "EggJanken" },      // SPZ
    { "BigSqueeze", false, 0, 0x80 }, { "SpiderMobile" },            // FBZ (the Big Squeeze and its walls wake up 2048 px away and wait for its
                                                                     //      manager, 128 px; act 1's paths pass close by the arena before it)
    { "Shiversaw" },      { "HeavyShinobi" },                        // PSZ
    { "HotaruHiWatt" },   { "MetalSonic" },    { "MSFactory" },      // SSZ
    { "GigaMetal" },                                                 //
    { "DCEvent", true },  { "ScrewMobile" },   { "DiveEggman" },     // HCZ (DCEvent: the mines at the lift, the act goes on)
    { "LaundroMobile" },                                             //
    { "HeavyMystic", false, 1024 }, { "DBTower" },                   // MSZ (the Heavy Mystic at the start of act 1 is only an entrance)
    { "MeterDroid" },     { "MegaOctus" },                           // OOZ
    { "RockDrill", true }, { "Drillerdroid" }, { "DrillerdroidO" },  // LRZ (RockDrill: the camera is locked for a moment, the act goes on)
    { "HeavyRider" },     { "HeavyKing" },                           //
    { "EggPistonsMKII" }, { "Gachapandora" },                        // MMZ
    { "CrimsonEye" },     { "PhantomEgg" },                          // TMZ
    { "KleptoMobile" },   { "PhantomKing" },   { "ERZKing" },        // ERZ
};
static SMBossAnchor smAnchors[128];
static int32 smAnchorCount            = 0;
static int32 smBossLatch              = SM_LATCH_OFF;
static bool32 smBossMusic             = false; // the game's boss music is on (only for the log and the fallback)
static volatile int32 smBossZoomAllowed = 1;   // 0: the level shows at 240 lines while the latch is on
static volatile int32 smBossPending     = 0;   // looked at again between two frames (the setting changed, or the fallback set the latch)
#if SM_TEST_AIDS
static bool32 smTestNoLatch = false; // the behaviour before the latch: the boss music alone holds the zoom
#endif

static bool32 SM_InLevel()
{
    if (sceneInfo.activeCategory >= sceneInfo.categoryCount)
        return false;
    const char *cat = sceneInfo.listCategory[sceneInfo.activeCategory].name;
    return !strcmp(cat, "Mania Mode") || !strcmp(cat, "Encore Mode");
}
void RSDK::SM_SetBossZoom(int32 allow)
{
    smBossZoomAllowed = allow ? 1 : 0;
    smBossPending     = 1;
}
int32 RSDK::SM_BossZoomAllowed() { return smBossZoomAllowed; }
int32 RSDK::SM_BossZoomHeld()
{
#if SM_TEST_AIDS
    if (smTestNoLatch)
        return smBossMusic && !smBossZoomAllowed;
#endif
    return smBossLatch && !smBossZoomAllowed;
}
static void SM_SetBossLatch(int32 latch, const char *why, int32 distX, int32 distY)
{
    if (latch == smBossLatch)
        return;
    bool32 off  = latch == SM_LATCH_OFF;
    smBossLatch = latch;
    PrintLog(PRINT_NORMAL, "boss zoom: %s, %s (%d, %d px away)%s", off ? "released" : latch == SM_LATCH_MID ? "held for a mid-level boss" : "held until the level ends",
             why, distX, distY, smBossZoomAllowed ? " [zoom is allowed in boss fights: not applied]" : "");
}
void RSDK::SM_ReportBoss(int32 active)
{
#if SM_TEST_AIDS
    if (smTestNoLatch && (active != 0) != smBossMusic)
        smBossPending = 1;
#endif
    smBossMusic = active != 0;
    if (smBossMusic && !smBossLatch && SM_InLevel()) {
        SM_SetBossLatch(SM_LATCH_LEVEL, "the boss music started", 0, 0);
        smBossPending = 1; // not resized from inside an object update: SM_PollZoom does it between frames
    }
}
// the scene is loaded, nothing of it has run yet: where are its bosses?
void RSDK::SM_FindBosses()
{
    smAnchorCount = 0;
    if (!SM_InLevel())
        return;
    for (SMBossClass &boss : smBossClasses) {
        GEN_HASH_MD5(boss.name, boss.hash);
        for (int32 e = 0; e < ENTITY_COUNT && smAnchorCount < (int32)(sizeof(smAnchors) / sizeof(smAnchors[0])); ++e) {
            EntityBase *entity = &objectEntityList[e];
            if (!entity->classID || !HASH_MATCH_MD5(boss.hash, objectClassList[stageObjectIDs[entity->classID]].hash))
                continue;
            if (FROM_FIXED(entity->position.x) < boss.minX)
                continue;
            SMBossAnchor *anchor = &smAnchors[smAnchorCount++];
            anchor->bossClass    = (int32)(&boss - smBossClasses);
            anchor->slot         = e;
            anchor->classID      = entity->classID;
            anchor->pos.x        = FROM_FIXED(entity->position.x);
            anchor->pos.y        = FROM_FIXED(entity->position.y);
            anchor->updated      = false;
            PrintLog(PRINT_NORMAL, "boss zoom: %s%s at %d, %d", boss.name, boss.mid ? " (mid-level)" : "", anchor->pos.x, anchor->pos.y);
        }
    }
    PrintLog(PRINT_NORMAL, "boss zoom: %d boss objects in %s%s", smAnchorCount, currentSceneFolder, sceneInfo.listData[sceneInfo.listPos].id);
}
// Is this boss within reach of the point, at the largest zoom? The reach is a whole zoomed screen, the border objects wake up in and a margin:
// an object wakes up at half a screen and its border from the camera or the player, so the view is at 240 lines well before that.
static bool32 SM_BossInReach(SMBossAnchor *anchor, int32 x, int32 y, int32 extra, int32 *distX, int32 *distY)
{
    EntityBase *entity = &objectEntityList[anchor->slot];
    int32 lines        = smZoomLines > SM_BOSS_ZOOM_LINES ? smZoomLines : SM_BOSS_ZOOM_LINES;
    int32 reachX       = (smBaseW * lines / SCREEN_YSIZE > SCREEN_XMAX ? SCREEN_XMAX : smBaseW * lines / SCREEN_YSIZE) + SM_BOSS_MARGIN + extra;
    int32 reachY       = lines + SM_BOSS_MARGIN + extra;
    int32 borderX = 0x80, borderY = 0x80;
    if (entity->classID == anchor->classID) {
        int32 border = smBossClasses[anchor->bossClass].border;
        if (border && FROM_FIXED(entity->updateRange.x) > border)
            return false;
        borderX = FROM_FIXED(entity->updateRange.x) > borderX ? FROM_FIXED(entity->updateRange.x) : borderX;
        borderY = FROM_FIXED(entity->updateRange.y) > borderY ? FROM_FIXED(entity->updateRange.y) : borderY;
    }
    *distX = abs(anchor->pos.x - x);
    *distY = abs(anchor->pos.y - y);
    return *distX <= reachX + borderX && (*distY <= reachY + borderY || (entity->classID == anchor->classID && entity->active == ACTIVE_XBOUNDS));
}
// Before every object update (each fast-forward step too), and once on loading, when the player is in place but nothing is created yet.
void RSDK::SM_CheckBosses(bool32 loading)
{
    if (!smAnchorCount || !smBaseW)
        return;

    Vector2 points[CAMERA_COUNT + 1];
    int32 pointCount = 0;
    if (objectEntityList[0].classID) { // slot 0: player 1
        points[pointCount].x   = FROM_FIXED(objectEntityList[0].position.x);
        points[pointCount++].y = FROM_FIXED(objectEntityList[0].position.y);
    }
    for (int32 c = 0; c < cameraCount && !loading; ++c) {
        if (!cameras[c].targetPos)
            continue;
        int32 x = cameras[c].worldRelative ? FROM_FIXED(cameras[c].targetPos->x) : cameras[c].targetPos->x;
        int32 y = cameras[c].worldRelative ? FROM_FIXED(cameras[c].targetPos->y) : cameras[c].targetPos->y;
        if (x || y) { // a camera that has not run yet is at 0, 0
            points[pointCount].x   = x;
            points[pointCount++].y = y;
        }
    }

    int32 latch = SM_LATCH_OFF, distX = 0, distY = 0;
    SMBossAnchor *nearest = NULL; // not "near": a windows.h macro
    bool32 midRuns = false, midClose = false;
    for (int32 a = 0; a < smAnchorCount; ++a) {
        SMBossAnchor *anchor = &smAnchors[a];
        SMBossClass *boss    = &smBossClasses[anchor->bossClass];
        EntityBase *entity   = &objectEntityList[anchor->slot];
        bool32 alive         = entity->classID == anchor->classID;

        if (alive && !loading && entity->inRange && !anchor->updated) {
            bool32 first = true;
            for (int32 b = 0; b < smAnchorCount; ++b) first &= !(smAnchors[b].bossClass == anchor->bossClass && smAnchors[b].updated);
            anchor->updated = true;
            if (first)
                PrintLog(PRINT_NORMAL, "boss zoom: first update of %s, the screen is %d x %d", boss->name, screens[0].size.x, screens[0].size.y);
        }

        int32 x = 0, y = 0;
        bool32 inReach = false;
        for (int32 p = 0; p < pointCount && !inReach; ++p) inReach = SM_BossInReach(anchor, points[p].x, points[p].y, 0, &x, &y);
        if (!boss->mid && alive && !loading && (entity->active == ACTIVE_NORMAL || entity->active == ACTIVE_ALWAYS))
            inReach = true; // it runs wherever the player is (the Phantom Egg measures its arena right at the start of the level)
        if (boss->mid) {
            // it runs (and may lock the camera) from the moment it no longer waits to be in range, until it is gone from its slot
            midRuns |= alive && (entity->active == ACTIVE_NORMAL || entity->active == ACTIVE_ALWAYS);
            int32 awayX, awayY;
            for (int32 p = 0; p < pointCount && !midClose; ++p) midClose = SM_BossInReach(anchor, points[p].x, points[p].y, 0x80, &awayX, &awayY);
            if (!alive)
                continue;
        }
        if (inReach && (boss->mid ? SM_LATCH_MID : SM_LATCH_LEVEL) > latch) {
            latch = boss->mid ? SM_LATCH_MID : SM_LATCH_LEVEL;
            nearest = anchor;
            distX = x;
            distY = y;
        }
    }

    bool32 held = SM_BossZoomHeld();
    if (latch > smBossLatch)
        SM_SetBossLatch(latch, smBossClasses[nearest->bossClass].name, distX, distY);
    else if (smBossLatch == SM_LATCH_MID && !latch && !midRuns && !midClose && !smBossMusic)
        SM_SetBossLatch(SM_LATCH_OFF, "the mid-level boss is over and the player left", 0, 0);

    if (held != SM_BossZoomHeld()) {
        int32 w = screens[0].size.x, h = screens[0].size.y;
        SM_ApplySceneZoom();
        // the camera moves the view only at the end of the frame: keep its middle until then, objects look at it in between
        screens[0].position.x += (w - screens[0].size.x) / 2;
        screens[0].position.y += (h - screens[0].size.y) / 2;
        PrintLog(PRINT_NORMAL, "boss zoom: screen %d x %d -> %d x %d", w, h, screens[0].size.x, screens[0].size.y);
    }
}
// Some bosses place their parts by the width of the screen when they are created, while the level loads: they always see the original size.
static uint16 smCreateW = 0, smCreateH = 0;
void RSDK::SM_BossCreate(uint16 classID, bool32 begin)
{
    if (!begin) {
        if (smCreateW) {
            for (int32 s = 0; s < SCREEN_COUNT; ++s) SetScreenSize(s, smCreateW, smCreateH);
            smCreateW = 0;
        }
        return;
    }
    if (smBossZoomAllowed || screens[0].size.y == SCREEN_YSIZE)
        return;
#if SM_TEST_AIDS
    if (smTestNoLatch)
        return;
#endif
    for (int32 a = 0; a < smAnchorCount; ++a) {
        if (smAnchors[a].classID == classID) {
            smCreateW = screens[0].size.x;
            smCreateH = screens[0].size.y;
            for (int32 s = 0; s < SCREEN_COUNT; ++s) SetScreenSize(s, smBaseW, SCREEN_YSIZE);
            return;
        }
    }
}
static int32 smSkipReport = 0;           // the highest kind the game reported since the last input frame
static volatile int32 smSkipLive = 0;    // the last full frame's report (read by the host thread)
static volatile int32 smSkipPending = 0; // the host asked for a skip
void RSDK::SM_ReportSkip(int32 kind)
{
    if (kind > smSkipReport)
        smSkipReport = kind;
}
int32 RSDK::SM_SkipKind() { return smSkipLive; }
void RSDK::SM_Skip()
{
    if (smSkipLive)
        smSkipPending = 1;
}
bool32 RSDK::SM_PollSkip()
{
    smPocketPress   = smPocketPending; // a press lives for one frame: it does not wait for the end of a cutscene
    smPocketPending = 0;

    bool32 press  = smSkipPending && smSkipLive;
    smSkipPending = 0;
    smSkipLive    = smSkipReport;
    smSkipReport  = 0;
    return press;
}
// a stage (act, special stage, bonus stage) is running: any scene that is not in the Presentation category (logos, title, menus)
bool32 RSDK::SM_InPlay()
{
    if (sceneInfo.activeCategory >= sceneInfo.categoryCount)
        return false;
    return strcmp(sceneInfo.listCategory[sceneInfo.activeCategory].name, "Presentation") != 0;
}
int32 RSDK::smInLevel    = 0; // a Mania / Encore Mode stage is running (Android Back = pause there)
void RSDK::SM_SetMenuScreen(int32 w, int32 h, int32 winW, int32 winH)
{
    w &= ~3;
    h &= ~15;
    if (w > 0 && (w < 160 || h < SCREEN_YSIZE)) w = 0; // too small to be useful: off
    if (h > SCREEN_LINES_MAX) h = SCREEN_LINES_MAX;
    if (w * h > SCREEN_XMAX * SCREEN_YMAX) w = 0; // must fit the frame buffer
    smMenuW    = w > 0 ? w : 0;
    smMenuH    = w > 0 ? h : 0;
    smMenuWinW = winW;
    smMenuWinH = winH;
    smMenuPending = 1;
}
// SDL2: the window (canvas) size for levels; while the portrait menu is up it is kept for later
void RSDK::SM_SetGameWindow(int32 winW, int32 winH)
{
    smGameWinW = winW;
    smGameWinH = winH;
#if RETRO_RENDERDEVICE_SDL2
    if (smMenuActive != 1) {
        SDL_SetWindowSize(RenderDevice::window, winW, winH);
        SM_UpdateViewport();
    }
#endif
}
void RSDK::SM_PollZoom()
{
    if (smBossPending) {
        smBossPending = 0;
        SM_ApplySceneZoom();
    }
    if (smMenuPending) {
        smMenuPending = 0;
        SM_ApplySceneZoom();
    }
    int32 baseW = smAspectPending;
    if (baseW) {
        smAspectPending = 0;
        if (!smBaseW)
            SM_ApplySceneZoom(); // capture the start-up size first
        if (baseW != smBaseW) {
            smBaseW = baseW;
            SM_ApplySceneZoom();
        }
    }
    int32 lines = smZoomPending;
    if (!lines) return;
    smZoomPending = 0;
    if (lines != smZoomLines) {
        smZoomLines = lines;
        SM_ApplySceneZoom();
    }
}
void RSDK::SM_ApplySceneZoom()
{
    if (!smBaseW) { // first call: the render device sized the screen for the configured zoom
        smBaseW = ((screens[0].size.x * SCREEN_YSIZE / screens[0].size.y) + 3) & ~3;
        if (!smZoomLines)
            smZoomLines = screens[0].size.y;
    }
    if (sceneInfo.activeCategory >= sceneInfo.categoryCount)
        return;

    bool32 level    = SM_InLevel();
    smInLevel       = level;
    int32 h         = level ? (SM_BossZoomHeld() ? SCREEN_YSIZE : smZoomLines) : SCREEN_YSIZE;
    int32 w         = ((smBaseW * h / SCREEN_YSIZE) + 3) & ~3;
    if (w > SCREEN_XMAX) w = SCREEN_XMAX;

    // portrait touch menus: the main menu scene runs full screen at the shell's portrait size (smMenuActive 1).
    // The logos and the title screen before it (and the intro video they play) keep the game screen; the shell
    // shows them without the on-screen controls, centred on a backdrop (smMenuActive 2).
    const SceneListEntry *entry = sceneInfo.listData ? &sceneInfo.listData[sceneInfo.listPos] : NULL;
    bool32 menu  = smMenuW && entry && !strcmp(entry->folder, "Menu");
    bool32 intro = smMenuW && entry && (!strcmp(entry->folder, "Logos") || !strcmp(entry->folder, "Title"));
    if (menu) {
        w = smMenuW;
        h = smMenuH;
    }
#if RETRO_RENDERDEVICE_SDL2
    if (menu != (smMenuActive == 1) || menu) {
        if (menu && smMenuActive != 1 && !smGameWinW)
            SDL_GetWindowSize(RenderDevice::window, &smGameWinW, &smGameWinH);
        if (menu)
            SDL_SetWindowSize(RenderDevice::window, smMenuWinW, smMenuWinH);
        else if (smGameWinW)
            SDL_SetWindowSize(RenderDevice::window, smGameWinW, smGameWinH);
        SM_UpdateViewport();
    }
#endif
    smMenuActive = menu ? 1 : intro ? 2 : 0;
    if (screens[0].size.y == h && screens[0].size.x == w)
        return;

    int32 oldCenterX = TO_FIXED(screens[0].center.x), oldCenterY = TO_FIXED(screens[0].center.y);
    for (int32 s = 0; s < SCREEN_COUNT; ++s) SetScreenSize(s, w, h);
    // objects are awake up to half a screen from a camera: this follows the size (cameras with a range of their own keep it)
    for (int32 c = 0; c < cameraCount; ++c) {
#if SM_TEST_AIDS
        if (smTestNoLatch)
            break;
#endif
        if (cameras[c].offset.x == oldCenterX && cameras[c].offset.y == oldCenterY) {
            cameras[c].offset.x = TO_FIXED(screens[0].center.x);
            cameras[c].offset.y = TO_FIXED(screens[0].center.y);
        }
    }
    RenderDevice::pixelSize.x = w;
    RenderDevice::pixelSize.y = h;
#if RETRO_RENDERDEVICE_SDL2
    videoSettings.pixWidth  = w; // SDL2 vertex setup reads these (EGL keeps the configured size for re-init)
    videoSettings.pixHeight = h;
    SDL_RenderSetLogicalSize(RenderDevice::renderer, w, h);
    SM_UpdateViewport();
#endif
    RenderDevice::InitVertexBuffer();
#if RETRO_RENDERDEVICE_EGL
    SM_UpdateViewport(); // the portrait menu screen has its own shape
#endif
}

#if SM_TEST_AIDS
// Test aids (a build with SM_TEST_AIDS only), read from the environment:
//   SMT_DUMP=1               print the placed bosses, signs, capsules, players of every level, then quit
//   SMT_SCENE="Category/n"   start in scene n of that category
//   SMT_ZOOM=lines           the zoom, with "zoom in boss fights" off (SMT_ALLOW=1: on); SMT_NOLATCH=1: only the boss music holds the zoom
//   SMT_SPEED=n              game steps in a frame
// The rest (warp, beat the boss, walk to the capsule) is in the game code: Objects/Helpers/TestAids.c.
void RSDK::SM_TestStart()
{
    customSettings.disableFocusPause = true;
    smTestNoLatch                    = getenv("SMT_NOLATCH") != NULL;
    if (getenv("SMT_ZOOM")) {
        SM_SetZoom(atoi(getenv("SMT_ZOOM")));
        SM_SetBossZoom(getenv("SMT_ALLOW") != NULL);
    }
    if (getenv("SMT_POCKETMODE"))
        SM_SetPocket(atoi(getenv("SMT_POCKETMODE")));
    if (getenv("SMT_SPEED"))
        engine.gameSpeed = atoi(getenv("SMT_SPEED"));
    const char *dump = getenv("SMT_DUMP");
    if (dump) {
        static const char *names[] = { "DDWrecker", "DERobot", "AmoebaDroid", "CPZBoss", "EggJanken", "HeavyGunner", "WeatherMobile", "BigSqueeze", "SpiderMobile", "HeavyShinobi", "Shiversaw", "HotaruHiWatt", "HotaruMKII", "MetalSonic", "GigaMetal", "MSFactory", "SilverSonic", "ScrewMobile", "DCEvent", "DiveEggman", "LaundroMobile", "DBTower", "HeavyMystic", "Hatterkiller", "UberCaterkiller", "EggLoco", "GiantPistol", "MeterDroid", "MegaOctus", "Drillerdroid", "DrillerdroidO", "RockDrill", "HeavyRider", "HeavyKing", "KingClaw", "EggPistonsMKII", "Gachapandora", "CrimsonEye", "EscapeCar", "PhantomEgg", "PhantomKing", "KleptoMobile", "ERZKing", "ERZGunner", "PhantomGunner", "AIZEggRobo", "AIZKingClaw", "SignPost", "EggPrison", "Player", "StarPost", "SpecialRing", "WarpDoor", "TimePost", "EggTower", "Tuesday", "FBZTrash", "Fan", "PSZEggman", "SSZEggman", "LRZ3Outro", "ERZOutro", "BoundsMarker" };
        for (int32 c = 0; c < sceneInfo.categoryCount; ++c) {
            SceneListInfo *list = &sceneInfo.listCategory[c];
            for (int32 p = list->sceneOffsetStart; p <= list->sceneOffsetEnd; ++p) {
                sceneInfo.activeCategory = c;
                sceneInfo.listPos        = p;
                PrintLog(PRINT_NORMAL, "SMT scene %s/%d %s %s%s filter %d", list->name, p - list->sceneOffsetStart, sceneInfo.listData[p].name,
                         sceneInfo.listData[p].folder, sceneInfo.listData[p].id, sceneInfo.listData[p].filter);
                if (strcmp(list->name, "Mania Mode") && strcmp(list->name, "Encore Mode"))
                    continue;
                LoadSceneFolder();
                LoadSceneAssets();
                for (int32 n = 0; n < (int32)(sizeof(names) / sizeof(names[0])); ++n) {
                    RETRO_HASH_MD5(hash);
                    GEN_HASH_MD5(names[n], hash);
                    for (int32 e = 0; e < ENTITY_COUNT; ++e) {
                        if (objectEntityList[e].classID && HASH_MATCH_MD5(hash, objectClassList[stageObjectIDs[objectEntityList[e].classID]].hash))
                            PrintLog(PRINT_NORMAL, "SMT   %s slot %d at %d,%d vars %d %d %d %d %d %d", names[n], e, FROM_FIXED(objectEntityList[e].position.x),
                                     FROM_FIXED(objectEntityList[e].position.y), ((int32 *)objectEntityList[e].data)[0],
                                     ((int32 *)objectEntityList[e].data)[1], ((int32 *)objectEntityList[e].data)[2],
                                     ((int32 *)objectEntityList[e].data)[3], ((int32 *)objectEntityList[e].data)[4],
                                     ((int32 *)objectEntityList[e].data)[5]);
                    }
                }
            }
        }
        exit(0);
    }
    const char *scene = getenv("SMT_SCENE");
    const char *slash = scene ? strchr(scene, '/') : NULL;
    for (int32 c = 0; slash && c < sceneInfo.categoryCount; ++c) {
        if (!strncmp(sceneInfo.listCategory[c].name, scene, slash - scene) && !sceneInfo.listCategory[c].name[slash - scene]) {
            sceneInfo.activeCategory = c;
            sceneInfo.listPos        = sceneInfo.listCategory[c].sceneOffsetStart + atoi(slash + 1);
        }
    }
}
// the picture as a file (SetVideoSetting 0x5C70), numbered
void RSDK::SM_TestShot(int32 id)
{
    if (id < 0) { // -1, -2: the setting "zoom in boss fights" goes off, on
        SM_SetBossZoom(id == -2);
        return;
    }
    char name[0x40];
    sprintf_s(name, sizeof(name), "shot-%03d.ppm", id);
    FILE *file = fopen(name, "wb");
    if (!file)
        return;
    fprintf(file, "P6\n%d %d\n255\n", screens[0].size.x, screens[0].size.y);
    for (int32 y = 0; y < screens[0].size.y; ++y) {
        for (int32 x = 0; x < screens[0].size.x; ++x) {
            uint16 c      = screens[0].frameBuffer[y * screens[0].pitch + x];
            uint8 rgb[3] = { (uint8)((c >> 11) << 3), (uint8)(((c >> 5) & 0x3F) << 2), (uint8)((c & 0x1F) << 3) };
            fwrite(rgb, 1, 3, file);
        }
    }
    fclose(file);
}
#endif

void RSDK::LoadSceneFolder()
{
    // the old level is gone (or it starts over: its bosses are looked for again before anything runs)
    SM_SetBossLatch(SM_LATCH_OFF, "the scene is left", 0, 0);
    smPocketHeld = 0;
    smBossMusic   = false;
    smAnchorCount = 0;
    SM_ApplySceneZoom();
#if RETRO_PLATFORM == RETRO_ANDROID
    ShowLoadingIcon();
#endif

#if RETRO_USE_MOD_LOADER
    // run this before the game actually unloads all the objects & scene assets
    RunModCallbacks(MODCB_ONSTAGEUNLOAD, NULL);
#endif

    sceneInfo.timeCounter  = 0;
    sceneInfo.minutes      = 0;
    sceneInfo.seconds      = 0;
    sceneInfo.milliseconds = 0;

    // clear draw groups
    for (int32 i = 0; i < DRAWGROUP_COUNT; ++i) {
        drawGroups[i].entityCount = 0;
        drawGroups[i].layerCount  = 0;
    }

    // Clear Type groups
    for (int32 i = 0; i < TYPEGROUP_COUNT; ++i) {
        typeGroups[i].entryCount = 0;
    }

#if RETRO_REV02
    // Unload debug values
    ClearViewableVariables();

    // "unload" tint table
    tintLookupTable = NULL;
#endif

    // Unload TileLayers
    for (int32 l = 0; l < LAYER_COUNT; ++l) {
        MEM_ZERO(tileLayers[l]);
        for (int32 c = 0; c < CAMERA_COUNT; ++c) tileLayers[l].drawGroup[c] = -1;
    }

    SceneListInfo *list = &sceneInfo.listCategory[sceneInfo.activeCategory];
#if RETRO_REV02
    if (strcmp(currentSceneFolder, sceneInfo.listData[sceneInfo.listPos].folder) == 0 && !forceHardReset) {
        // Reload
        DefragmentAndGarbageCollectStorage(DATASET_STG);
        sceneInfo.filter = sceneInfo.listData[sceneInfo.listPos].filter;
        PrintLog(PRINT_NORMAL, "Reloading Scene \"%s - %s\" with filter %d", list->name, sceneInfo.listData[sceneInfo.listPos].name,
                 sceneInfo.listData[sceneInfo.listPos].filter);

#if RETRO_USE_MOD_LOADER
        // reload object hooks
        for (int32 h = 0; h < (int32)objectHookList.size(); ++h) {
            for (int32 i = 0; i < objectClassCount; ++i) {
                if (HASH_MATCH_MD5(objectClassList[i].hash, objectHookList[h].hash)) {
                    if (objectHookList[h].staticVars && objectClassList[i].staticVars)
                        *objectHookList[h].staticVars = *objectClassList[i].staticVars;
                    break;
                }
            }
        }
#endif

        return;
    }
#endif

#if !RETRO_REV02
    if (strcmp(currentSceneFolder, sceneInfo.listData[sceneInfo.listPos].folder) == 0) {
        // Reload
        DefragmentAndGarbageCollectStorage(DATASET_STG);
        PrintLog(PRINT_NORMAL, "Reloading Scene \"%s - %s\"", list->name, sceneInfo.listData[sceneInfo.listPos].name);

#if RETRO_USE_MOD_LOADER
        // reload object hooks
        for (int32 h = 0; h < (int32)objectHookList.size(); ++h) {
            for (int32 i = 0; i < objectClassCount; ++i) {
                if (HASH_MATCH_MD5(objectClassList[i].hash, objectHookList[h].hash)) {
                    if (objectHookList[h].staticVars && objectClassList[i].staticVars)
                        *objectHookList[h].staticVars = *objectClassList[i].staticVars;
                    break;
                }
            }
        }
#endif
        return;
    }
#endif

    // Unload stage 3DScenes & models
    Clear3DScenes();

    // Unload stage sprite animations
    ClearSpriteAnimations();

    // Unload stage surfaces
    ClearGfxSurfaces();

    // Unload stage sfx & audio channels
    ClearStageSfx();

    // Unload stage objects
    ClearStageObjects();

    // Clear draw groups
    for (int32 l = 0; l < DRAWGROUP_COUNT; ++l) {
        MEM_ZERO(drawGroups[l]);
        drawGroups[l].sorted = false;
    }

    // Clear stage storage
    DefragmentAndGarbageCollectStorage(DATASET_STG);
    DefragmentAndGarbageCollectStorage(DATASET_SFX);

    for (int32 s = 0; s < SCREEN_COUNT; ++s) {
        screens[s].position.x = 0;
        screens[s].position.y = 0;
    }

    SceneListEntry *sceneEntry = &sceneInfo.listData[sceneInfo.listPos];
    strcpy(currentSceneFolder, sceneEntry->folder);

#if RETRO_REV02
    forceHardReset   = false;
    sceneInfo.filter = sceneEntry->filter;
    PrintLog(PRINT_NORMAL, "Loading Scene \"%s - %s\" with filter %d", list->name, sceneEntry->name, sceneEntry->filter);
#endif

#if !RETRO_REV02
    PrintLog(PRINT_NORMAL, "Loading Scene \"%s - %s\"", list->name, sceneEntry->name);
#endif

    char fullFilePath[0x40];

    // Load TileConfig
    sprintf_s(fullFilePath, sizeof(fullFilePath), "Data/Stages/%s/TileConfig.bin", currentSceneFolder);
    LoadTileConfig(fullFilePath);

    // Load StageConfig
    sprintf_s(fullFilePath, sizeof(fullFilePath), "Data/Stages/%s/StageConfig.bin", currentSceneFolder);

    FileInfo info;
    InitFileInfo(&info);
    if (LoadFile(&info, fullFilePath, FMODE_RB)) {
        uint32 sig = ReadInt32(&info, false);

        if (sig != RSDK_SIGNATURE_CFG) {
            CloseFile(&info);
            return;
        }

        sceneInfo.useGlobalObjects = ReadInt8(&info);
        sceneInfo.classCount       = 0;

        if (sceneInfo.useGlobalObjects) {
            for (int32 o = 0; o < globalObjectCount; ++o) stageObjectIDs[o] = globalObjectIDs[o];
            sceneInfo.classCount = globalObjectCount;
        }
        else {
            for (int32 o = 0; o < TYPE_DEFAULT_COUNT; ++o) stageObjectIDs[o] = globalObjectIDs[o];

            sceneInfo.classCount = TYPE_DEFAULT_COUNT;
        }

        uint8 objectCount = ReadInt8(&info);
        for (int32 o = 0; o < objectCount; ++o) {
            ReadString(&info, textBuffer);

            RETRO_HASH_MD5(hash);
            GEN_HASH_MD5_BUFFER(textBuffer, hash);

            stageObjectIDs[sceneInfo.classCount] = 0;
            for (int32 id = 0; id < objectClassCount; ++id) {
                if (HASH_MATCH_MD5(hash, objectClassList[id].hash)) {
                    stageObjectIDs[sceneInfo.classCount] = id;
                    sceneInfo.classCount++;
                }
            }
        }

        for (int32 o = 0; o < sceneInfo.classCount; ++o) {
            ObjectClass *objClass = &objectClassList[stageObjectIDs[o]];
            if (objClass->staticVars && !*objClass->staticVars) {
                AllocateStorage((void **)objClass->staticVars, objClass->staticClassSize, DATASET_STG, true);

#if RETRO_REV0U
                if (objClass->staticLoad)
                    objClass->staticLoad(*objClass->staticVars);
                else
                    LoadStaticVariables((uint8 *)*objClass->staticVars, objClass->hash, sizeof(Object));

#else
                LoadStaticVariables((uint8 *)*objClass->staticVars, objClass->hash, sizeof(Object));
#endif

#if RETRO_USE_MOD_LOADER
                // even though the static load event is rev0U only, this point in the engine is "static loading"
                RunModCallbacks(MODCB_ONSTATICLOAD, (void *)objClass);
#endif

#if RETRO_USE_MOD_LOADER
                for (ModInfo &mod : modList) {
                    if (mod.staticVars.find(objClass->hash) != mod.staticVars.end()) {
                        auto sVars = mod.staticVars.at(objClass->hash);
                        RegisterStaticVariables((void **)sVars.staticVars, sVars.name.c_str(), sVars.size);
                    }
                }
#endif

                (*objClass->staticVars)->classID = o;
                if (o >= TYPE_DEFAULT_COUNT)
                    (*objClass->staticVars)->active = ACTIVE_NORMAL;
            }
        }

        for (int32 p = 0; p < PALETTE_BANK_COUNT; ++p) {
            activeStageRows[p] = ReadInt16(&info);

            for (int32 r = 0; r < 0x10; ++r) {
                if ((activeStageRows[p] >> r & 1)) {
                    for (int32 c = 0; c < 0x10; ++c) {
                        uint8 red                     = ReadInt8(&info);
                        uint8 green                   = ReadInt8(&info);
                        uint8 blue                    = ReadInt8(&info);
                        stagePalette[p][(r << 4) + c] = rgb32To16_B[blue] | rgb32To16_G[green] | rgb32To16_R[red];
                    }
                }
                else {
                    for (int32 c = 0; c < 0x10; ++c) stagePalette[p][(r << 4) + c] = 0;
                }
            }
        }

        uint8 sfxCount = ReadInt8(&info);
        char sfxPath[0x100];
        for (int32 i = 0; i < sfxCount; ++i) {
            ReadString(&info, sfxPath);
            uint8 maxConcurrentPlays = ReadInt8(&info);
            LoadSfx(sfxPath, maxConcurrentPlays, SCOPE_STAGE);
        }

        CloseFile(&info);
    }

    sprintf_s(fullFilePath, sizeof(fullFilePath), "Data/Stages/%s/16x16Tiles.gif", currentSceneFolder);
    LoadStageGIF(fullFilePath);

#if RETRO_USE_MOD_LOADER
    for (int32 h = 0; h < (int32)objectHookList.size(); ++h) {
        for (int32 i = 0; i < objectClassCount; ++i) {
            if (HASH_MATCH_MD5(objectClassList[i].hash, objectHookList[h].hash)) {
                if (objectHookList[h].staticVars && objectClassList[i].staticVars)
                    *objectHookList[h].staticVars = *objectClassList[i].staticVars;
                break;
            }
        }
    }
#endif
}
void RSDK::LoadSceneAssets()
{
#if RETRO_PLATFORM == RETRO_ANDROID
    ShowLoadingIcon();
#endif

    memset(objectEntityList, 0, ENTITY_COUNT * sizeof(EntityBase));

    SceneListEntry *sceneEntry = &sceneInfo.listData[sceneInfo.listPos];
    char fullFilePath[0x40];
    sprintf_s(fullFilePath, sizeof(fullFilePath), "Data/Stages/%s/Scene%s.bin", currentSceneFolder, sceneEntry->id);

    dataStorage[DATASET_TMP].usedStorage = 0;

    for (int32 s = 0; s < SCREEN_COUNT; ++s) screens[s].waterDrawPos = screens[s].size.y;

    if (screens[0].size.y > 0)
        memset(gfxLineBuffer, 0, screens[0].size.y * sizeof(uint8));

    memset(tileLayers, 0, LAYER_COUNT * sizeof(TileLayer));

    // Reload palette
    for (int32 b = 0; b < 8; ++b) {
        for (int32 r = 0; r < 0x10; ++r) {
            if ((activeGlobalRows[b] >> r & 1)) {
                for (int32 c = 0; c < 0x10; ++c) fullPalette[b][(r << 4) + c] = globalPalette[b][(r << 4) + c];
            }

            if ((activeStageRows[b] >> r & 1)) {
                for (int32 c = 0; c < 0x10; ++c) fullPalette[b][(r << 4) + c] = stagePalette[b][(r << 4) + c];
            }
        }
    }

    FileInfo info;
    InitFileInfo(&info);
    if (LoadFile(&info, fullFilePath, FMODE_RB)) {
        uint32 sig = ReadInt32(&info, false);

        if (sig != RSDK_SIGNATURE_SCN) {
            CloseFile(&info);
            return;
        }

        // Editor Metadata

        // I'm leaving this section here so that the "format" can be documented, since the official code is 3 lines and just skips it lol

        /*
        uint8 unknown1 = ReadInt8(&info); // usually 3, sometimes 4, LRZ1 (old) is 2

        uint8 b                = ReadInt8(&info);
        uint8 g                = ReadInt8(&info);
        uint8 r                = ReadInt8(&info);
        uint8 a                = ReadInt8(&info);
        color backgroundColor1 = (a << 24) | (r << 16) | (g << 8) | (b << 0);

        b                      = ReadInt8(&info);
        g                      = ReadInt8(&info);
        r                      = ReadInt8(&info);
        a                      = ReadInt8(&info);
        color backgroundColor2 = (a << 24) | (r << 16) | (g << 8) | (b << 0);

        uint8 unknown2 = ReadInt8(&info); // always 1 afaik
        uint8 unknown3 = ReadInt8(&info); // always 1 afaik
        uint8 unknown4 = ReadInt8(&info); // always 4 afaik
        uint8 unknown5 = ReadInt8(&info); // always 0 afaik
        uint8 unknown6 = ReadInt8(&info); // always 1 afaik
        uint8 unknown7 = ReadInt8(&info); // always 4 afaik
        uint8 unknown8 = ReadInt8(&info); // always 0 afaik

        char stampName[0x20];
        ReadString(&info, stampName);

        uint8 unknown9 = ReadInt8(&info); // usually 3, 4, or 5
        */

        // Skip over Metadata, since we won't be using it at all in-game
        Seek_Cur(&info, 0x10);
        uint8 strLen = ReadInt8(&info);
        Seek_Cur(&info, strLen + 1);

        // Tile Layers
        uint8 layerCount = ReadInt8(&info);
        for (int32 l = 0; l < layerCount; ++l) {
            TileLayer *layer = &tileLayers[l];

            // Tests in RetroED & comparing images of the RSDKv5 editor we have puts this as the most likely use for this (otherwise unused) variable
            bool32 visibleInEditor = ReadInt8(&info) != 0;
            (void)visibleInEditor; // unused

            ReadString(&info, textBuffer);
            GEN_HASH_MD5_BUFFER(textBuffer, layer->name);
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
            WebMap_SetLayerName((int32)(layer - tileLayers), textBuffer);
#endif

            layer->type         = ReadInt8(&info);
            layer->drawGroup[0] = ReadInt8(&info);
            for (int32 s = 1; s < CAMERA_COUNT; ++s) layer->drawGroup[s] = layer->drawGroup[0];

            layer->xsize = ReadInt16(&info);
            int32 shift  = 1;
            int32 shift2 = 1;
            int32 val    = 0;
            do {
                shift = shift2;
                val   = 1 << shift2++;
            } while (val < layer->xsize);
            layer->widthShift = shift;

            layer->ysize = ReadInt16(&info);
            shift        = 1;
            shift2       = 1;
            val          = 0;
            do {
                shift = shift2;
                val   = 1 << shift2++;
            } while (val < layer->ysize);
            layer->heightShift = shift;

            layer->parallaxFactor = ReadInt16(&info);
            layer->scrollSpeed    = ReadInt16(&info) << 8;
            layer->scrollPos      = 0;

            layer->layout = NULL;
            if (layer->xsize || layer->ysize) {
                AllocateStorage((void **)&layer->layout, sizeof(uint16) * (1UL << layer->widthShift) * (1UL << layer->heightShift), DATASET_STG, true);
                memset(layer->layout, 0xFF, sizeof(uint16) * (1UL << layer->widthShift) * (1UL << layer->heightShift));
            }

            int32 size = layer->xsize;
            if (size <= layer->ysize)
                size = layer->ysize;
            AllocateStorage((void **)&layer->lineScroll, TILE_SIZE * size, DATASET_STG, true);

            layer->scrollInfoCount = ReadInt16(&info);
            for (int32 s = 0; s < layer->scrollInfoCount; ++s) {
                layer->scrollInfo[s].parallaxFactor = ReadInt16(&info);
                layer->scrollInfo[s].scrollSpeed    = ReadInt16(&info) << 8;
                layer->scrollInfo[s].scrollPos      = 0;
                layer->scrollInfo[s].tilePos        = 0;
                layer->scrollInfo[s].deform         = ReadInt8(&info);

                // this isn't used anywhere in-engine, and is never set in the files. so as you might expect, no one knows what it is for!
                layer->scrollInfo[s].unknown = ReadInt8(&info);
            }

            uint8 *scrollIndexes = NULL;
            ReadCompressed(&info, (uint8 **)&scrollIndexes);
            memcpy(layer->lineScroll, scrollIndexes, TILE_SIZE * size * sizeof(uint8));
#if !RETRO_USE_ORIGINAL_CODE
            RemoveStorageEntry((void **)&scrollIndexes);
#endif
            scrollIndexes = NULL;

            uint8 *tileLayout = NULL;
            ReadCompressed(&info, (uint8 **)&tileLayout);

            int32 id = 0;
            for (int32 y = 0; y < layer->ysize; ++y) {
                for (int32 x = 0; x < layer->xsize; ++x) {
                    layer->layout[x + (y << layer->widthShift)] = (tileLayout[id + 1] << 8) + tileLayout[id + 0];
                    id += 2;
                }
            }

#if !RETRO_USE_ORIGINAL_CODE
            RemoveStorageEntry((void **)&tileLayout);
#endif
            tileLayout = NULL;
        }

        // Objects
        uint8 objectCount = ReadInt8(&info);
        editableVarList   = NULL;
        AllocateStorage((void **)&editableVarList, sizeof(EditableVarInfo) * EDITABLEVAR_COUNT, DATASET_TMP, false);

#if RETRO_REV02
        EntityBase *tempEntityList = NULL;
        AllocateStorage((void **)&tempEntityList, SCENEENTITY_COUNT * sizeof(EntityBase), DATASET_TMP, true);
#endif

        for (int32 i = 0; i < objectCount; ++i) {
            RETRO_HASH_MD5(objHash);
            objHash[0] = ReadInt32(&info, false);
            objHash[1] = ReadInt32(&info, false);
            objHash[2] = ReadInt32(&info, false);
            objHash[3] = ReadInt32(&info, false);

            int32 classID = 0;
            for (int32 o = 0; o < sceneInfo.classCount; ++o) {
                if (HASH_MATCH_MD5(objHash, objectClassList[stageObjectIDs[o]].hash)) {
                    classID = o;
                    break;
                }
            }

#if !RETRO_USE_ORIGINAL_CODE
            if (!classID && i >= TYPE_DEFAULT_COUNT)
                PrintLog(PRINT_NORMAL, "Object Class %d is unimplemented!", i);
#endif

            ObjectClass *objectClass = &objectClassList[stageObjectIDs[classID]];

            uint8 varCount           = ReadInt8(&info);
            EditableVarInfo *varList = NULL;
            AllocateStorage((void **)&varList, sizeof(EditableVarInfo) * varCount, DATASET_TMP, false);
            editableVarCount = 0;
            if (classID) {
#if RETRO_REV02
                SetEditableVar(VAR_UINT8, "filter", classID, offsetof(Entity, filter));
#endif

#if RETRO_USE_MOD_LOADER
                currentObjectID = classID;
#endif

                if (objectClass->serialize)
                    objectClass->serialize();
            }

            for (int32 e = 1; e < varCount; ++e) {
                RETRO_HASH_MD5(varHash);
                varHash[0] = ReadInt32(&info, false);
                varHash[1] = ReadInt32(&info, false);
                varHash[2] = ReadInt32(&info, false);
                varHash[3] = ReadInt32(&info, false);

                int32 varID = 0;
                MEM_ZERO(varList[e]);
                for (int32 v = 0; v < editableVarCount; ++v) {
                    if (HASH_MATCH_MD5(varHash, editableVarList[v].hash)) {
                        varID = v;
                        HASH_COPY_MD5(varList[e].hash, editableVarList[v].hash);
                        varList[e].offset = editableVarList[v].offset;
                        varList[e].active = true;
                        break;
                    }
                }

                editableVarList[varID].type = varList[e].type = ReadInt8(&info);
            }

            uint16 entityCount = ReadInt16(&info);
            for (int32 e = 0; e < entityCount; ++e) {
                uint16 slotID = ReadInt16(&info);

                EntityBase *entity = NULL;

#if RETRO_REV02
                if (slotID < SCENEENTITY_COUNT)
                    entity = &objectEntityList[slotID + RESERVE_ENTITY_COUNT];
                else
                    entity = &tempEntityList[slotID - SCENEENTITY_COUNT];
#else
                entity = &objectEntityList[slotID + RESERVE_ENTITY_COUNT];
#endif

                entity->classID = classID;
#if RETRO_REV02
                entity->filter = 0xFF;
#endif
                entity->position.x = ReadInt32(&info, false);
                entity->position.y = ReadInt32(&info, false);

                uint8 *entityBuffer = (uint8 *)entity;

                uint8 tempBuffer[0x10];
                for (int32 v = 1; v < varCount; ++v) {
                    switch (varList[v].type) {
                        case VAR_UINT8:
                        case VAR_INT8:
                            if (varList[v].active)
                                ReadBytes(&info, &entityBuffer[varList[v].offset], sizeof(int8));
                            else
                                ReadBytes(&info, tempBuffer, sizeof(int8));
                            break;

                        case VAR_UINT16:
                        case VAR_INT16:
                            if (varList[v].active)
#if !RETRO_USE_ORIGINAL_CODE
                                *(int16 *)&entityBuffer[varList[v].offset] = ReadInt16(&info);
#else
                                // This only works as intended on little-endian CPUs.
                                ReadBytes(&info, &entityBuffer[varList[v].offset], sizeof(int16));
#endif
                            else
                                ReadBytes(&info, tempBuffer, sizeof(int16));
                            break;

                        case VAR_UINT32:
                        case VAR_INT32:
                            if (varList[v].active)
#if !RETRO_USE_ORIGINAL_CODE
                                *(int32 *)&entityBuffer[varList[v].offset] = ReadInt32(&info, false);
#else
                                // This only works as intended on little-endian CPUs.
                                ReadBytes(&info, &entityBuffer[varList[v].offset], sizeof(int32));
#endif
                            else
                                ReadBytes(&info, tempBuffer, sizeof(int32));
                            break;

                        // not entirely sure on specifics here, should always be sizeof(int32) but it having a unique type implies it isn't always
                        case VAR_ENUM:
                            if (varList[v].active)
#if !RETRO_USE_ORIGINAL_CODE
                                *(int32 *)&entityBuffer[varList[v].offset] = ReadInt32(&info, false);
#else
                                // This only works as intended on little-endian CPUs.
                                ReadBytes(&info, &entityBuffer[varList[v].offset], sizeof(int32));
#endif
                            else
                                ReadBytes(&info, tempBuffer, sizeof(int32));
                            break;

                        case VAR_BOOL:
                            if (varList[v].active)
#if !RETRO_USE_ORIGINAL_CODE
                                *(bool32 *)&entityBuffer[varList[v].offset] = (bool32)ReadInt32(&info, false);
#else
                                // This only works as intended on little-endian CPUs.
                                ReadBytes(&info, &entityBuffer[varList[v].offset], sizeof(bool32));
#endif
                            else
                                ReadBytes(&info, tempBuffer, sizeof(bool32));
                            break;

                        case VAR_STRING:
                            if (varList[v].active) {
                                String *string = (String *)&entityBuffer[varList[v].offset];
                                uint16 len     = ReadInt16(&info);

                                InitString(string, "", len);
                                for (string->length = 0; string->length < len; ++string->length) string->chars[string->length] = ReadInt16(&info);
                            }
                            else {
                                Seek_Cur(&info, ReadInt16(&info) * sizeof(uint16));
                            }
                            break;

                        case VAR_VECTOR2:
                            if (varList[v].active) {
#if !RETRO_USE_ORIGINAL_CODE
                                *(int32 *)&entityBuffer[varList[v].offset]                 = ReadInt32(&info, false);
                                *(int32 *)&entityBuffer[varList[v].offset + sizeof(int32)] = ReadInt32(&info, false);
#else
                                // This only works as intended on little-endian CPUs.
                                ReadBytes(&info, &entityBuffer[varList[v].offset], sizeof(int32));
                                ReadBytes(&info, &entityBuffer[varList[v].offset + sizeof(int32)], sizeof(int32));
#endif
                            }
                            else {
                                ReadBytes(&info, tempBuffer, sizeof(int32)); // x
                                ReadBytes(&info, tempBuffer, sizeof(int32)); // y
                            }
                            break;

                        // Never used in mania so we don't know for sure, but it's our best guess!
                        case VAR_FLOAT:
                            if (varList[v].active)
#if !RETRO_USE_ORIGINAL_CODE
                                *(float *)&entityBuffer[varList[v].offset] = ReadSingle(&info);
#else
                                // This only works as intended on little-endian CPUs.
                                ReadBytes(&info, &entityBuffer[varList[v].offset], sizeof(float));
#endif
                            else
                                ReadBytes(&info, tempBuffer, sizeof(float));
                            break;

                        case VAR_COLOR:
                            if (varList[v].active)
#if !RETRO_USE_ORIGINAL_CODE
                                *(color *)&entityBuffer[varList[v].offset] = ReadInt32(&info, false);
#else
                                // This only works as intended on little-endian CPUs.
                                ReadBytes(&info, &entityBuffer[varList[v].offset], sizeof(color));
#endif
                            else
                                ReadBytes(&info, tempBuffer, sizeof(color));
                            break;
                    }
                }
            }

#if !RETRO_USE_ORIGINAL_CODE
            RemoveStorageEntry((void **)&varList);
            varList = NULL;
#endif
        }

#if RETRO_REV02
        // handle filter and stuff
        EntityBase *entity = &objectEntityList[RESERVE_ENTITY_COUNT];
        int32 activeSlot   = RESERVE_ENTITY_COUNT;
        for (int32 i = RESERVE_ENTITY_COUNT; i < SCENEENTITY_COUNT + RESERVE_ENTITY_COUNT; ++i) {
            if (sceneInfo.filter & entity->filter) {
                if (i != activeSlot) {
                    memcpy(&objectEntityList[activeSlot], entity, sizeof(EntityBase));
                    memset(entity, 0, sizeof(EntityBase));
                }

                ++activeSlot;
            }
            else {
                memset(entity, 0, sizeof(EntityBase));
            }

            entity++;
        }

        for (int32 i = 0; i < SCENEENTITY_COUNT; ++i) {
            if (sceneInfo.filter & tempEntityList[i].filter)
                memcpy(&objectEntityList[activeSlot++], &tempEntityList[i], sizeof(EntityBase));

            if (activeSlot >= SCENEENTITY_COUNT + RESERVE_ENTITY_COUNT)
                break;
        }

#if !RETRO_USE_ORIGINAL_CODE
        RemoveStorageEntry((void **)&tempEntityList);
#endif
        tempEntityList = NULL;
#endif

#if !RETRO_USE_ORIGINAL_CODE
        RemoveStorageEntry((void **)&editableVarList);
#endif
        editableVarList = NULL;

        CloseFile(&info);
    }
#if RETRO_USE_MOD_LOADER
    LoadGameXML(true); // override the stage palette *somewhere* idfk
#endif
}
void RSDK::LoadTileConfig(char *filepath)
{
    FileInfo info;
    InitFileInfo(&info);

    if (LoadFile(&info, filepath, FMODE_RB)) {
        uint32 sig = ReadInt32(&info, false);
        if (sig != RSDK_SIGNATURE_TIL) {
            CloseFile(&info);
            return;
        }

        uint8 *buffer = NULL;
        ReadCompressed(&info, &buffer);

        int32 bufPos = 0;
        for (int32 p = 0; p < CPATH_COUNT; ++p) {
            // No Flip/Stored in file
            for (int32 t = 0; t < TILE_COUNT; ++t) {
                uint8 maskHeights[0x10];
                uint8 maskActive[0x10];

                memcpy(maskHeights, buffer + bufPos, TILE_SIZE * sizeof(uint8));
                bufPos += TILE_SIZE;
                memcpy(maskActive, buffer + bufPos, TILE_SIZE * sizeof(uint8));
                bufPos += TILE_SIZE;

                bool32 yFlip              = buffer[bufPos++];
                tileInfo[p][t].floorAngle = buffer[bufPos++];
                tileInfo[p][t].lWallAngle = buffer[bufPos++];
                tileInfo[p][t].rWallAngle = buffer[bufPos++];
                tileInfo[p][t].roofAngle  = buffer[bufPos++];
                tileInfo[p][t].flag       = buffer[bufPos++];

                if (yFlip) {
                    for (int32 c = 0; c < TILE_SIZE; c++) {
                        if (maskActive[c]) {
                            collisionMasks[p][t].floorMasks[c] = 0x00;
                            collisionMasks[p][t].roofMasks[c]  = maskHeights[c];
                        }
                        else {
                            collisionMasks[p][t].floorMasks[c] = 0xFF;
                            collisionMasks[p][t].roofMasks[c]  = 0xFF;
                        }
                    }

                    // LWall rotations
                    for (int32 c = 0; c < TILE_SIZE; ++c) {
                        int32 h = 0;
                        while (true) {
                            if (h == TILE_SIZE) {
                                collisionMasks[p][t].lWallMasks[c] = 0xFF;
                                break;
                            }

                            uint8 m = collisionMasks[p][t].roofMasks[h];
                            if (m != 0xFF && c <= m) {
                                collisionMasks[p][t].lWallMasks[c] = h;
                                break;
                            }
                            else {
                                ++h;
                                if (h <= -1)
                                    break;
                            }
                        }
                    }

                    // RWall rotations
                    for (int32 c = 0; c < TILE_SIZE; ++c) {
                        int32 h = TILE_SIZE - 1;
                        while (true) {
                            if (h == -1) {
                                collisionMasks[p][t].rWallMasks[c] = 0xFF;
                                break;
                            }

                            uint8 m = collisionMasks[p][t].roofMasks[h];
                            if (m != 0xFF && c <= m) {
                                collisionMasks[p][t].rWallMasks[c] = h;
                                break;
                            }
                            else {
                                --h;
                                if (h >= TILE_SIZE)
                                    break;
                            }
                        }
                    }
                }
                else // Regular Tile
                {
                    // Collision heights
                    for (int32 c = 0; c < TILE_SIZE; ++c) {
                        if (maskActive[c]) {
                            collisionMasks[p][t].floorMasks[c] = maskHeights[c];
                            collisionMasks[p][t].roofMasks[c]  = 0x0F;
                        }
                        else {
                            collisionMasks[p][t].floorMasks[c] = 0xFF;
                            collisionMasks[p][t].roofMasks[c]  = 0xFF;
                        }
                    }

                    // LWall rotations
                    for (int32 c = 0; c < TILE_SIZE; ++c) {
                        int32 h = 0;
                        while (true) {
                            if (h == TILE_SIZE) {
                                collisionMasks[p][t].lWallMasks[c] = 0xFF;
                                break;
                            }

                            uint8 m = collisionMasks[p][t].floorMasks[h];
                            if (m != 0xFF && c >= m) {
                                collisionMasks[p][t].lWallMasks[c] = h;
                                break;
                            }
                            else {
                                ++h;
                                if (h <= -1)
                                    break;
                            }
                        }
                    }

                    // RWall rotations
                    for (int32 c = 0; c < TILE_SIZE; ++c) {
                        int32 h = TILE_SIZE - 1;
                        while (true) {
                            if (h == -1) {
                                collisionMasks[p][t].rWallMasks[c] = 0xFF;
                                break;
                            }

                            uint8 m = collisionMasks[p][t].floorMasks[h];
                            if (m != 0xFF && c >= m) {
                                collisionMasks[p][t].rWallMasks[c] = h;
                                break;
                            }
                            else {
                                --h;
                                if (h >= TILE_SIZE)
                                    break;
                            }
                        }
                    }
                }
            }

            // FlipX
            for (int32 t = 0; t < TILE_COUNT; ++t) {
                int32 off                       = (FLIP_X * TILE_COUNT);
                tileInfo[p][t + off].flag       = tileInfo[p][t].flag;
                tileInfo[p][t + off].floorAngle = -tileInfo[p][t].floorAngle;
                tileInfo[p][t + off].lWallAngle = -tileInfo[p][t].rWallAngle;
                tileInfo[p][t + off].roofAngle  = -tileInfo[p][t].roofAngle;
                tileInfo[p][t + off].rWallAngle = -tileInfo[p][t].lWallAngle;

                for (int32 c = 0; c < TILE_SIZE; ++c) {
                    int32 h = collisionMasks[p][t].lWallMasks[c];
                    if (h == 0xFF)
                        collisionMasks[p][t + off].rWallMasks[c] = 0xFF;
                    else
                        collisionMasks[p][t + off].rWallMasks[c] = 0xF - h;

                    h = collisionMasks[p][t].rWallMasks[c];
                    if (h == 0xFF)
                        collisionMasks[p][t + off].lWallMasks[c] = 0xFF;
                    else
                        collisionMasks[p][t + off].lWallMasks[c] = 0xF - h;

                    collisionMasks[p][t + off].floorMasks[c] = collisionMasks[p][t].floorMasks[0xF - c];
                    collisionMasks[p][t + off].roofMasks[c]  = collisionMasks[p][t].roofMasks[0xF - c];
                }
            }

            // FlipY
            for (int32 t = 0; t < TILE_COUNT; ++t) {
                int32 off                       = (FLIP_Y * TILE_COUNT);
                tileInfo[p][t + off].flag       = tileInfo[p][t].flag;
                tileInfo[p][t + off].floorAngle = -0x80 - tileInfo[p][t].roofAngle;
                tileInfo[p][t + off].lWallAngle = -0x80 - tileInfo[p][t].lWallAngle;
                tileInfo[p][t + off].roofAngle  = -0x80 - tileInfo[p][t].floorAngle;
                tileInfo[p][t + off].rWallAngle = -0x80 - tileInfo[p][t].rWallAngle;

                for (int32 c = 0; c < TILE_SIZE; ++c) {
                    int32 h = collisionMasks[p][t].roofMasks[c];
                    if (h == 0xFF)
                        collisionMasks[p][t + off].floorMasks[c] = 0xFF;
                    else
                        collisionMasks[p][t + off].floorMasks[c] = 0xF - h;

                    h = collisionMasks[p][t].floorMasks[c];
                    if (h == 0xFF)
                        collisionMasks[p][t + off].roofMasks[c] = 0xFF;
                    else
                        collisionMasks[p][t + off].roofMasks[c] = 0xF - h;

                    collisionMasks[p][t + off].lWallMasks[c] = collisionMasks[p][t].lWallMasks[0xF - c];
                    collisionMasks[p][t + off].rWallMasks[c] = collisionMasks[p][t].rWallMasks[0xF - c];
                }
            }

            // FlipXY
            for (int32 t = 0; t < TILE_COUNT; ++t) {
                int32 off                       = (FLIP_XY * TILE_COUNT);
                int32 offY                      = (FLIP_Y * TILE_COUNT);
                tileInfo[p][t + off].flag       = tileInfo[p][t + offY].flag;
                tileInfo[p][t + off].floorAngle = -tileInfo[p][t + offY].floorAngle;
                tileInfo[p][t + off].lWallAngle = -tileInfo[p][t + offY].rWallAngle;
                tileInfo[p][t + off].roofAngle  = -tileInfo[p][t + offY].roofAngle;
                tileInfo[p][t + off].rWallAngle = -tileInfo[p][t + offY].lWallAngle;

                for (int32 c = 0; c < TILE_SIZE; ++c) {
                    int32 h = collisionMasks[p][t + offY].lWallMasks[c];
                    if (h == 0xFF)
                        collisionMasks[p][t + off].rWallMasks[c] = 0xFF;
                    else
                        collisionMasks[p][t + off].rWallMasks[c] = 0xF - h;

                    h = collisionMasks[p][t + offY].rWallMasks[c];
                    if (h == 0xFF)
                        collisionMasks[p][t + off].lWallMasks[c] = 0xFF;
                    else
                        collisionMasks[p][t + off].lWallMasks[c] = 0xF - h;

                    collisionMasks[p][t + off].floorMasks[c] = collisionMasks[p][t + offY].floorMasks[0xF - c];
                    collisionMasks[p][t + off].roofMasks[c]  = collisionMasks[p][t + offY].roofMasks[0xF - c];
                }
            }
        }

#if !RETRO_USE_ORIGINAL_CODE
        RemoveStorageEntry((void **)&buffer);
        buffer = NULL;
#endif
        CloseFile(&info);
    }
}
void RSDK::LoadStageGIF(char *filepath)
{
    ImageGIF tileset;

    if (tileset.Load(filepath, true) && tileset.width == TILE_SIZE && tileset.height <= TILE_COUNT * TILE_SIZE) {
        tileset.pixels = tilesetPixels;
        tileset.Load(NULL, false);

        for (int32 r = 0; r < 0x10; ++r) {
            // only overwrite inactive rows
            if (!(activeStageRows[0] >> r & 1) && !(activeGlobalRows[0] >> r & 1)) {
                for (int32 c = 0; c < 0x10; ++c) {
                    uint8 red                    = (tileset.palette[(r << 4) + c] >> 0x10);
                    uint8 green                  = (tileset.palette[(r << 4) + c] >> 0x08);
                    uint8 blue                   = (tileset.palette[(r << 4) + c] >> 0x00);
                    fullPalette[0][(r << 4) + c] = rgb32To16_B[blue] | rgb32To16_G[green] | rgb32To16_R[red];
                }
            }
        }

        // Flip X
        uint8 *srcPixels = tilesetPixels;
        uint8 *dstPixels = &tilesetPixels[(FLIP_X * TILESET_SIZE) + (TILE_SIZE - 1)];
        for (int32 t = 0; t < 0x400 * TILE_SIZE; ++t) {
            for (int32 r = 0; r < TILE_SIZE; ++r) {
                *dstPixels-- = *srcPixels++;
            }

            dstPixels += (TILE_SIZE * 2);
        }

        // Flip Y
        srcPixels = tilesetPixels;
        for (int32 t = 0; t < 0x400; ++t) {
            dstPixels = &tilesetPixels[(FLIP_Y * TILESET_SIZE) + (t * TILE_DATASIZE) + (TILE_DATASIZE - TILE_SIZE)];
            for (int32 y = 0; y < TILE_SIZE; ++y) {
                for (int32 x = 0; x < TILE_SIZE; ++x) {
                    *dstPixels++ = *srcPixels++;
                }

                dstPixels -= (TILE_SIZE * 2);
            }
        }

        // Flip XY
        srcPixels = &tilesetPixels[(FLIP_Y * TILESET_SIZE)];
        dstPixels = &tilesetPixels[(FLIP_XY * TILESET_SIZE) + (TILE_SIZE - 1)];
        for (int32 t = 0; t < 0x400 * TILE_SIZE; ++t) {
            for (int32 r = 0; r < TILE_SIZE; ++r) {
                *dstPixels-- = *srcPixels++;
            }

            dstPixels += (TILE_SIZE * 2);
        }

#if RETRO_USE_ORIGINAL_CODE
        tileset.palette = NULL;
        tileset.decoder = NULL;
#endif
        tileset.pixels  = NULL;
    }
}

void RSDK::ProcessParallaxAutoScroll()
{
    for (int32 l = 0; l < LAYER_COUNT; ++l) {
        TileLayer *layer = &tileLayers[l];

        if (layer->layout) {
            layer->scrollPos += layer->scrollSpeed;

            for (int32 s = 0; s < layer->scrollInfoCount; ++s) layer->scrollInfo[s].scrollPos += layer->scrollInfo[s].scrollSpeed;
        }
    }
}
void RSDK::ProcessParallax(TileLayer *layer)
{
    if (!layer->xsize || !layer->ysize)
        return;

    int32 pixelWidth       = TILE_SIZE * layer->xsize;
    int32 pixelHeight      = TILE_SIZE * layer->ysize;
    ScanlineInfo *scanline = scanlines;
    ScrollInfo *scrollInfo = layer->scrollInfo;

    switch (layer->type) {
        default: break;

        case LAYER_HSCROLL: {
            for (int32 i = 0; i < layer->scrollInfoCount; ++i) {
                scrollInfo->tilePos = scrollInfo->scrollPos + (currentScreen->position.x * scrollInfo->parallaxFactor << 8);

                int16 tilePos = FROM_FIXED(scrollInfo->tilePos) % pixelWidth;
                if (tilePos < 0)
                    tilePos += pixelWidth;
                scrollInfo->tilePos = TO_FIXED(tilePos);

                ++scrollInfo;
            }

            int16 scrollPos =
                FROM_FIXED((int32)((layer->scrollPos + (layer->parallaxFactor * currentScreen->position.y << 8)) & 0xFFFF0000)) % pixelHeight;
            if (scrollPos < 0)
                scrollPos += pixelHeight;

            uint8 *lineScrollPtr = &layer->lineScroll[scrollPos];

            // Above water
            int32 *deformationData = &layer->deformationData[(scrollPos + (uint16)layer->deformationOffset) & 0x1FF];
            for (int32 i = 0; i < currentScreen->waterDrawPos; ++i) {
                scanline->position.x = layer->scrollInfo[*lineScrollPtr].tilePos;
                if (layer->scrollInfo[*lineScrollPtr].deform)
                    scanline->position.x += TO_FIXED(*deformationData);

                scanline->position.y = TO_FIXED(scrollPos++);

                deformationData++;
                if (scrollPos == pixelHeight) {
                    lineScrollPtr = layer->lineScroll;
                    scrollPos     = 0;
                }
                else {
                    ++lineScrollPtr;
                }
                scanline++;
            }

            // Under water
            deformationData = &layer->deformationDataW[(scrollPos + (uint16)layer->deformationOffsetW) & 0x1FF];
            for (int32 i = currentScreen->waterDrawPos; i < currentScreen->size.y; ++i) {
                scanline->position.x = layer->scrollInfo[*lineScrollPtr].tilePos;
                if (layer->scrollInfo[*lineScrollPtr].deform)
                    scanline->position.x += TO_FIXED(*deformationData);

                scanline->position.y = TO_FIXED(scrollPos++);

                deformationData++;
                if (scrollPos == pixelHeight) {
                    lineScrollPtr = layer->lineScroll;
                    scrollPos     = 0;
                }
                else {
                    ++lineScrollPtr;
                }
                scanline++;
            }
            break;
        }

        case LAYER_VSCROLL: {
            for (int32 i = 0; i < layer->scrollInfoCount; ++i) {
                scrollInfo->tilePos = scrollInfo->scrollPos + (currentScreen->position.y * scrollInfo->parallaxFactor << 8);
                scrollInfo->tilePos = TO_FIXED(FROM_FIXED(scrollInfo->tilePos) % pixelHeight);

                ++scrollInfo;
            }

            int16 scrollPos =
                FROM_FIXED((int32)((layer->scrollPos + (layer->parallaxFactor * currentScreen->position.x << 8)) & 0xFFFF0000)) % pixelWidth;
            if (scrollPos < 0)
                scrollPos += pixelWidth;

            uint8 *lineScrollPtr = &layer->lineScroll[scrollPos];

            // Above water
            for (int32 i = 0; i < currentScreen->size.x; ++i) {
                scanline->position.x = TO_FIXED(scrollPos++);
                scanline->position.y = layer->scrollInfo[*lineScrollPtr].tilePos;

                if (scrollPos == pixelWidth) {
                    lineScrollPtr = layer->lineScroll;
                    scrollPos     = 0;
                }
                else {
                    ++lineScrollPtr;
                }

                scanline++;
            }
            break;
        }

        case LAYER_ROTOZOOM: {
            int16 scrollPosX =
                FROM_FIXED((int32)((layer->scrollPos + (layer->parallaxFactor * currentScreen->position.x << 8)) & 0xFFFF0000)) % pixelWidth;
            if (scrollPosX < 0)
                scrollPosX += pixelWidth;

            int16 scrollPosY =
                FROM_FIXED((int32)((layer->scrollPos + (layer->parallaxFactor * currentScreen->position.y << 8)) & 0xFFFF0000)) % pixelHeight;
            if (scrollPosY < 0)
                scrollPosY += pixelHeight;

            for (int32 i = 0; i < currentScreen->size.y; ++i) {
                scanline->position.x = TO_FIXED(scrollPosX);
                scanline->position.y = TO_FIXED(scrollPosY++);
                scanline->deform.x   = TO_FIXED(1);
                scanline->deform.y   = TO_FIXED(0);

                scanline++;
            }
            break;
        }

        case LAYER_BASIC: {
            for (int32 i = 0; i < layer->scrollInfoCount; ++i) {
                scrollInfo->tilePos = scrollInfo->scrollPos + (currentScreen->position.x * scrollInfo->parallaxFactor << 8);

                int16 tilePos = FROM_FIXED(scrollInfo->tilePos) % pixelWidth;
                if (tilePos < 0)
                    tilePos += pixelWidth;
                scrollInfo->tilePos = TO_FIXED(tilePos);

                ++scrollInfo;
            }

            int16 scrollPos =
                FROM_FIXED((int32)((layer->scrollPos + (layer->parallaxFactor * currentScreen->position.y << 8)) & 0xFFFF0000)) % pixelHeight;
            if (scrollPos < 0)
                scrollPos += pixelHeight;

            uint8 *lineScrollPtr = &layer->lineScroll[scrollPos];

            // Above water
            for (int32 i = 0; i < currentScreen->waterDrawPos; ++i) {
                scanline->position.x = layer->scrollInfo[*lineScrollPtr].tilePos;
                scanline->position.y = TO_FIXED(scrollPos++);

                if (scrollPos == pixelHeight) {
                    lineScrollPtr = layer->lineScroll;
                    scrollPos     = 0;
                }
                else {
                    ++lineScrollPtr;
                }
                scanline++;
            }

            // Under water
            for (int32 i = currentScreen->waterDrawPos; i < currentScreen->size.y; ++i) {
                scanline->position.x = layer->scrollInfo[*lineScrollPtr].tilePos;
                scanline->position.y = TO_FIXED(scrollPos++);

                if (scrollPos == pixelHeight) {
                    lineScrollPtr = layer->lineScroll;
                    scrollPos     = 0;
                }
                else {
                    ++lineScrollPtr;
                }

                scanline++;
            }
            break;
        }
    }
}

void RSDK::ProcessSceneTimer()
{
    if (sceneInfo.timeEnabled) {
        sceneInfo.timeCounter += 100;

        if (sceneInfo.timeCounter >= 6000) {
            sceneInfo.timeCounter -= 6025;

            if (++sceneInfo.seconds >= 60) {
                sceneInfo.seconds = 0;

                if (++sceneInfo.minutes >= 60)
                    sceneInfo.minutes = 0;
            }
        }

        sceneInfo.milliseconds = sceneInfo.timeCounter / 60; // 60 == refreshRate
    }
}

void RSDK::SetScene(const char *categoryName, const char *sceneName)
{
    RETRO_HASH_MD5(catHash);
    GEN_HASH_MD5(categoryName, catHash);

    RETRO_HASH_MD5(scnHash);
    GEN_HASH_MD5(sceneName, scnHash);

    for (int32 i = 0; i < sceneInfo.categoryCount; ++i) {
        if (HASH_MATCH_MD5(sceneInfo.listCategory[i].hash, catHash)) {
            sceneInfo.activeCategory = i;
            sceneInfo.listPos        = sceneInfo.listCategory[i].sceneOffsetStart;

            for (int32 s = 0; s < sceneInfo.listCategory[i].sceneCount; ++s) {
                if (HASH_MATCH_MD5(sceneInfo.listData[sceneInfo.listCategory[i].sceneOffsetStart + s].hash, scnHash)) {
                    sceneInfo.listPos = sceneInfo.listCategory[i].sceneOffsetStart + s;
                    break;
                }
            }

            break;
        }
    }
}

void RSDK::CopyTileLayer(uint16 dstLayerID, int32 dstStartX, int32 dstStartY, uint16 srcLayerID, int32 srcStartX, int32 srcStartY, int32 countX,
                         int32 countY)
{
    if (dstLayerID < LAYER_COUNT && srcLayerID < LAYER_COUNT) {
        TileLayer *dstLayer = &tileLayers[dstLayerID];
        TileLayer *srcLayer = &tileLayers[srcLayerID];

        if (dstStartX >= 0 && dstStartX < dstLayer->xsize && dstStartY >= 0 && dstStartY < dstLayer->ysize) {
            if (srcStartX >= 0 && srcStartX < srcLayer->xsize && srcStartY >= 0 && srcStartY < srcLayer->ysize) {
                if (dstStartX + countX > dstLayer->xsize)
                    countX = dstLayer->xsize - dstStartX;

                if (dstStartY + countY > dstLayer->ysize)
                    countY = dstLayer->ysize - dstStartY;

                if (srcStartX + countX > srcLayer->xsize)
                    countX = srcLayer->xsize - srcStartX;

                if (srcStartY + countY > srcLayer->ysize)
                    countY = srcLayer->ysize - srcStartY;

                for (int32 y = 0; y < countY; ++y) {
                    for (int32 x = 0; x < countX; ++x) {
                        uint16 tile = srcLayer->layout[(x + srcStartX) + ((y + srcStartY) << srcLayer->widthShift)];
                        dstLayer->layout[(x + dstStartX) + ((y + dstStartY) << dstLayer->widthShift)] = tile;
                    }
                }
            }
        }
    }
}

void RSDK::DrawLayerHScroll(TileLayer *layer)
{
    if (!layer->xsize || !layer->ysize)
        return;

    int32 lineTileCount    = (currentScreen->pitch >> 4) - 1;
    uint8 *lineBuffer      = &gfxLineBuffer[currentScreen->clipBound_Y1];
    ScanlineInfo *scanline = &scanlines[currentScreen->clipBound_Y1];
    uint16 *frameBuffer    = &currentScreen->frameBuffer[currentScreen->pitch * currentScreen->clipBound_Y1];

    for (int32 cy = currentScreen->clipBound_Y1; cy < currentScreen->clipBound_Y2; ++cy) {
        int32 x               = scanline->position.x;
        int32 y               = scanline->position.y;
        int32 tileX           = FROM_FIXED(x);
        uint16 *activePalette = fullPalette[*lineBuffer++];

        if (tileX >= TILE_SIZE * layer->xsize)
            x = TO_FIXED(tileX - TILE_SIZE * layer->xsize);
        else if (tileX < 0)
            x = TO_FIXED(tileX + TILE_SIZE * layer->xsize);

        int32 tileRemain = TILE_SIZE - (FROM_FIXED(x) & 0xF);
        int32 sheetX     = FROM_FIXED(x) & 0xF;
        int32 sheetY     = TILE_SIZE * (FROM_FIXED(y) & 0xF);
        int32 lineRemain = currentScreen->pitch;

        int32 tx       = x >> 20;
        uint16 *layout = &layer->layout[tx + ((y >> 20) << layer->widthShift)];
        lineRemain -= tileRemain;

        if (*layout >= 0xFFFF) {
            frameBuffer += tileRemain;
        }
        else {
            uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + sheetY + sheetX];
            for (int32 x = 0; x < tileRemain; ++x) {
                if (*pixels)
                    *frameBuffer = activePalette[*pixels];
                ++pixels;
                ++frameBuffer;
            }
        }

        for (int32 l = 0; l < lineTileCount; ++l) {
            ++layout;

            if (++tx == layer->xsize) {
                tx = 0;
                layout -= layer->xsize;
            }

            if (*layout < 0xFFFF) {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + sheetY];

                uint8 index = *pixels;
                if (index)
                    *frameBuffer = activePalette[index];

                index = pixels[1];
                if (index)
                    frameBuffer[1] = activePalette[index];

                index = pixels[2];
                if (index)
                    frameBuffer[2] = activePalette[index];

                index = pixels[3];
                if (index)
                    frameBuffer[3] = activePalette[index];

                index = pixels[4];
                if (index)
                    frameBuffer[4] = activePalette[index];

                index = pixels[5];
                if (index)
                    frameBuffer[5] = activePalette[index];

                index = pixels[6];
                if (index)
                    frameBuffer[6] = activePalette[index];

                index = pixels[7];
                if (index)
                    frameBuffer[7] = activePalette[index];

                index = pixels[8];
                if (index)
                    frameBuffer[8] = activePalette[index];

                index = pixels[9];
                if (index)
                    frameBuffer[9] = activePalette[index];

                index = pixels[10];
                if (index)
                    frameBuffer[10] = activePalette[index];

                index = pixels[11];
                if (index)
                    frameBuffer[11] = activePalette[index];

                index = pixels[12];
                if (index)
                    frameBuffer[12] = activePalette[index];

                index = pixels[13];
                if (index)
                    frameBuffer[13] = activePalette[index];

                index = pixels[14];
                if (index)
                    frameBuffer[14] = activePalette[index];

                index = pixels[15];
                if (index)
                    frameBuffer[15] = activePalette[index];
            }

            frameBuffer += TILE_SIZE;
            lineRemain -= TILE_SIZE;
        }

        while (lineRemain > 0) {
            ++layout;

            if (++tx == layer->xsize) {
                tx = 0;
                layout -= layer->xsize;
            }

            tileRemain = lineRemain >= TILE_SIZE ? TILE_SIZE : lineRemain;

            if (*layout >= 0xFFFF) {
                frameBuffer += tileRemain;
            }
            else {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + sheetY];
                for (int32 x = 0; x < tileRemain; ++x) {
                    if (*pixels)
                        *frameBuffer = activePalette[*pixels];
                    ++pixels;
                    ++frameBuffer;
                }
            }

            lineRemain -= TILE_SIZE;
        }

        ++scanline;
    }
}
void RSDK::DrawLayerVScroll(TileLayer *layer)
{
    if (!layer->xsize || !layer->ysize)
        return;

    int32 lineTileCount    = (currentScreen->size.y >> 4) - 1;
    uint16 *frameBuffer    = &currentScreen->frameBuffer[currentScreen->clipBound_X1];
    ScanlineInfo *scanline = &scanlines[currentScreen->clipBound_X1];
    uint16 *activePalette  = fullPalette[gfxLineBuffer[0]];

    for (int32 cx = currentScreen->clipBound_X1; cx < currentScreen->clipBound_X2; ++cx) {
        int32 x  = scanline->position.x;
        int32 y  = scanline->position.y;
        int32 ty = FROM_FIXED(y);

        if (ty >= TILE_SIZE * layer->ysize)
            y -= TO_FIXED(TILE_SIZE * layer->ysize);
        else if (ty < 0)
            y += TO_FIXED(TILE_SIZE * layer->ysize);

        int32 tileRemain = TILE_SIZE - (FROM_FIXED(y) & 0xF);
        int32 sheetX     = FROM_FIXED(x) & 0xF;
        int32 sheetY     = FROM_FIXED(y) & 0xF;
        int32 lineRemain = currentScreen->size.y;

        uint16 *layout = &layer->layout[(x >> 20) + ((y >> 20) << layer->widthShift)];
        lineRemain -= tileRemain;

        if (*layout >= 0xFFFF) {
            frameBuffer += currentScreen->pitch * tileRemain;
        }
        else {
            uint8 *pixels = &tilesetPixels[TILE_SIZE * (sheetY + TILE_SIZE * (*layout & 0xFFF)) + sheetX];
            for (int32 y = 0; y < tileRemain; ++y) {
                if (*pixels)
                    *frameBuffer = activePalette[*pixels];
                pixels += TILE_SIZE;
                frameBuffer += currentScreen->pitch;
            }
        }

        ty = y >> 20;
        for (int32 l = 0; l < lineTileCount; ++l) {
            layout += layer->xsize;

            if (++ty == layer->ysize) {
                ty = 0;
                layout -= layer->ysize << layer->widthShift;
            }

            if (*layout >= 0xFFFF) {
                frameBuffer += TILE_SIZE * currentScreen->pitch;
            }
            else {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + sheetX];

                if (*pixels)
                    *frameBuffer = activePalette[*pixels];

                if (pixels[0x10])
                    frameBuffer[currentScreen->pitch * 1] = activePalette[pixels[0x10]];

                if (pixels[0x20])
                    frameBuffer[currentScreen->pitch * 2] = activePalette[pixels[0x20]];

                if (pixels[0x30])
                    frameBuffer[currentScreen->pitch * 3] = activePalette[pixels[0x30]];

                if (pixels[0x40])
                    frameBuffer[currentScreen->pitch * 4] = activePalette[pixels[0x40]];

                if (pixels[0x50])
                    frameBuffer[currentScreen->pitch * 5] = activePalette[pixels[0x50]];

                if (pixels[0x60])
                    frameBuffer[currentScreen->pitch * 6] = activePalette[pixels[0x60]];

                if (pixels[0x70])
                    frameBuffer[currentScreen->pitch * 7] = activePalette[pixels[0x70]];

                if (pixels[0x80])
                    frameBuffer[currentScreen->pitch * 8] = activePalette[pixels[0x80]];

                if (pixels[0x90])
                    frameBuffer[currentScreen->pitch * 9] = activePalette[pixels[0x90]];

                if (pixels[0xA0])
                    frameBuffer[currentScreen->pitch * 10] = activePalette[pixels[0xA0]];

                if (pixels[0xB0])
                    frameBuffer[currentScreen->pitch * 11] = activePalette[pixels[0xB0]];

                if (pixels[0xC0])
                    frameBuffer[currentScreen->pitch * 12] = activePalette[pixels[0xC0]];

                if (pixels[0xD0])
                    frameBuffer[currentScreen->pitch * 13] = activePalette[pixels[0xD0]];

                if (pixels[0xE0])
                    frameBuffer[currentScreen->pitch * 14] = activePalette[pixels[0xE0]];

                if (pixels[0xF0])
                    frameBuffer[currentScreen->pitch * 15] = activePalette[pixels[0xF0]];

                frameBuffer += currentScreen->pitch * TILE_SIZE;
            }

            lineRemain -= TILE_SIZE;
        }

        while (lineRemain > 0) {
            layout += layer->xsize;

            if (++ty == layer->ysize) {
                ty = 0;
                layout -= layer->ysize << layer->widthShift;
            }

            tileRemain = lineRemain >= TILE_SIZE ? TILE_SIZE : lineRemain;
            if (*layout >= 0xFFFF) {
                frameBuffer += currentScreen->pitch * sheetY;
            }
            else {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + sheetX];
                for (int32 y = 0; y < tileRemain; ++y) {
                    if (*pixels)
                        *frameBuffer = activePalette[*pixels];

                    pixels += TILE_SIZE;
                    frameBuffer += currentScreen->pitch;
                }
            }

            lineRemain -= TILE_SIZE;
        }

        frameBuffer -= currentScreen->pitch * currentScreen->size.y;

        ++scanline;
        ++frameBuffer;
    }
}
void RSDK::DrawLayerRotozoom(TileLayer *layer)
{
    if (!layer->xsize || !layer->ysize)
        return;

    uint16 *layout         = layer->layout;
    uint8 *lineBuffer      = &gfxLineBuffer[currentScreen->clipBound_Y1];
    ScanlineInfo *scanline = &scanlines[currentScreen->clipBound_Y1];
    uint16 *frameBuffer    = &currentScreen->frameBuffer[currentScreen->clipBound_X1 + currentScreen->clipBound_Y1 * currentScreen->pitch];

    int32 width    = (TILE_SIZE << layer->widthShift) - 1;
    int32 height   = (TILE_SIZE << layer->heightShift) - 1;
    int32 lineSize = currentScreen->clipBound_X2 - currentScreen->clipBound_X1;

    for (int32 cy = currentScreen->clipBound_Y1; cy < currentScreen->clipBound_Y2; ++cy) {
        int32 posX = scanline->position.x;
        int32 posY = scanline->position.y;

        uint16 *activePalette = fullPalette[*lineBuffer];
        ++lineBuffer;
        int32 fbOffset = currentScreen->pitch - lineSize;

        for (int32 cx = 0; cx < lineSize; ++cx) {
            int32 tx = posX >> 20;
            int32 ty = posY >> 20;
            int32 x  = FROM_FIXED(posX) & 0xF;
            int32 y  = FROM_FIXED(posY) & 0xF;

            uint16 tile = layout[((width >> 4) & tx) + (((height >> 4) & ty) << layer->widthShift)] & 0xFFF;
            uint8 idx   = tilesetPixels[TILE_SIZE * (y + TILE_SIZE * tile) + x];

            if (idx)
                *frameBuffer = activePalette[idx];

            posX += scanline->deform.x;
            posY += scanline->deform.y;
            ++frameBuffer;
        }

        frameBuffer += fbOffset;
        ++scanline;
    }
}
void RSDK::DrawLayerBasic(TileLayer *layer)
{
    if (!layer->xsize || !layer->ysize)
        return;

    if (currentScreen->clipBound_X1 >= currentScreen->clipBound_X2 || currentScreen->clipBound_Y1 >= currentScreen->clipBound_Y2)
        return;

    uint16 *activePalette = fullPalette[0];
    if (currentScreen->clipBound_X1 < currentScreen->clipBound_X2 && currentScreen->clipBound_Y1 < currentScreen->clipBound_Y2) {
        int32 lineSize = (currentScreen->clipBound_X2 - currentScreen->clipBound_X1) >> 4;

        ScanlineInfo *scanline = &scanlines[currentScreen->clipBound_Y1];

        int32 tx          = (currentScreen->clipBound_X1 + FROM_FIXED(scanline->position.x)) >> 4;
        int32 ty          = FROM_FIXED(scanline->position.y) >> 4;
        int32 sheetY      = FROM_FIXED(scanline->position.y) & 0xF;
        int32 sheetX      = (currentScreen->clipBound_X1 + FROM_FIXED(scanline->position.x)) & 0xF;
        int32 tileRemainX = TILE_SIZE - sheetX;
        int32 tileRemainY = TILE_SIZE - sheetY;

        uint16 *frameBuffer = &currentScreen->frameBuffer[currentScreen->clipBound_X1 + currentScreen->clipBound_Y1 * currentScreen->pitch];
        uint16 *layout      = &layer->layout[tx + (ty << layer->widthShift)];

        // Remaining pixels on top
        {
            if (*layout == 0xFFFF) {
                frameBuffer += TILE_SIZE - sheetX;
            }
            else {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + TILE_SIZE * sheetY + sheetX];

                for (int32 y = 0; y < tileRemainY; ++y) {
                    for (int32 x = 0; x < tileRemainX; ++x) {
                        if (*pixels)
                            *frameBuffer = activePalette[*pixels];
                        ++pixels;
                        ++frameBuffer;
                    }

                    pixels += sheetX;
                    frameBuffer += currentScreen->pitch - tileRemainX;
                }

                frameBuffer += tileRemainX - currentScreen->pitch * tileRemainY;
            }

            ++layout;
            if (++tx == layer->xsize) {
                tx = 0;
                layout -= layer->xsize;
            }

            for (int32 x = 0; x < lineSize; ++x) {
                if (*layout == 0xFFFF) {
                    frameBuffer += TILE_SIZE;
                }
                else {
                    uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + TILE_SIZE * sheetY];
                    for (int32 y = 0; y < tileRemainY; ++y) {
                        uint8 index = *pixels;
                        if (index)
                            *frameBuffer = activePalette[index];

                        index = pixels[1];
                        if (index)
                            frameBuffer[1] = activePalette[index];

                        index = pixels[2];
                        if (index)
                            frameBuffer[2] = activePalette[index];

                        index = pixels[3];
                        if (index)
                            frameBuffer[3] = activePalette[index];

                        index = pixels[4];
                        if (index)
                            frameBuffer[4] = activePalette[index];

                        index = pixels[5];
                        if (index)
                            frameBuffer[5] = activePalette[index];

                        index = pixels[6];
                        if (index)
                            frameBuffer[6] = activePalette[index];

                        index = pixels[7];
                        if (index)
                            frameBuffer[7] = activePalette[index];

                        index = pixels[8];
                        if (index)
                            frameBuffer[8] = activePalette[index];

                        index = pixels[9];
                        if (index)
                            frameBuffer[9] = activePalette[index];

                        index = pixels[10];
                        if (index)
                            frameBuffer[10] = activePalette[index];

                        index = pixels[11];
                        if (index)
                            frameBuffer[11] = activePalette[index];

                        index = pixels[12];
                        if (index)
                            frameBuffer[12] = activePalette[index];

                        index = pixels[13];
                        if (index)
                            frameBuffer[13] = activePalette[index];

                        index = pixels[14];
                        if (index)
                            frameBuffer[14] = activePalette[index];

                        index = pixels[15];
                        if (index)
                            frameBuffer[15] = activePalette[index];

                        frameBuffer += currentScreen->pitch;
                        pixels += TILE_SIZE;
                    }

                    frameBuffer += TILE_SIZE - currentScreen->pitch * tileRemainY;
                }

                ++layout;
                if (++tx == layer->xsize) {
                    tx = 0;
                    layout -= layer->xsize;
                }
            }

            if (*layout == 0xFFFF) {
                frameBuffer += currentScreen->pitch * tileRemainY;
            }
            else {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + TILE_SIZE * sheetY];

                for (int32 y = 0; y < tileRemainY; ++y) {
                    for (int32 x = 0; x < sheetX; ++x) {
                        if (*pixels)
                            *frameBuffer = activePalette[*pixels];
                        ++pixels;
                        ++frameBuffer;
                    }

                    pixels += tileRemainX;
                    frameBuffer += currentScreen->pitch - sheetX;
                }
            }
        }

        // We've drawn a single line of pixels, increase our variables
        frameBuffer += sheetX + -TILE_SIZE * lineSize - TILE_SIZE;
        scanline += tileRemainY;
        if (++ty == layer->ysize)
            ty = 0;

        // Draw the bulk of the tiles
        int32 lineTileCount = ((currentScreen->clipBound_Y2 - currentScreen->clipBound_Y1) >> 4) - 1;
        for (int32 l = 0; l < lineTileCount; ++l) {
            sheetX      = (currentScreen->clipBound_X1 + FROM_FIXED(scanline->position.x)) & 0xF;
            tx          = (currentScreen->clipBound_X1 + FROM_FIXED(scanline->position.x)) >> 4;
            tileRemainX = TILE_SIZE - sheetX;
            layout      = &layer->layout[tx + (ty << layer->widthShift)];

            // Draw any stray pixels on the left
            if (*layout == 0xFFFF) {
                frameBuffer += tileRemainX;
            }
            else {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + sheetX];

                for (int32 y = 0; y < TILE_SIZE; ++y) {
                    for (int32 x = 0; x < tileRemainX; ++x) {
                        if (*pixels)
                            *frameBuffer = activePalette[*pixels];
                        ++pixels;
                        ++frameBuffer;
                    }

                    pixels += sheetX;
                    frameBuffer += currentScreen->pitch - tileRemainX;
                }

                frameBuffer += tileRemainX - TILE_SIZE * currentScreen->pitch;
            }
            ++layout;
            if (++tx == layer->xsize) {
                tx = 0;
                layout -= layer->xsize;
            }

            // Draw the bulk of the tiles on this line
            for (int32 x = 0; x < lineSize; ++x) {
                if (*layout == 0xFFFF) {
                    frameBuffer += TILE_SIZE;
                }
                else {
                    uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF)];

                    for (int32 y = 0; y < TILE_SIZE; ++y) {
                        uint8 index = *pixels;
                        if (index)
                            *frameBuffer = activePalette[index];

                        index = pixels[1];
                        if (index)
                            frameBuffer[1] = activePalette[index];

                        index = pixels[2];
                        if (index)
                            frameBuffer[2] = activePalette[index];

                        index = pixels[3];
                        if (index)
                            frameBuffer[3] = activePalette[index];

                        index = pixels[4];
                        if (index)
                            frameBuffer[4] = activePalette[index];

                        index = pixels[5];
                        if (index)
                            frameBuffer[5] = activePalette[index];

                        index = pixels[6];
                        if (index)
                            frameBuffer[6] = activePalette[index];

                        index = pixels[7];
                        if (index)
                            frameBuffer[7] = activePalette[index];

                        index = pixels[8];
                        if (index)
                            frameBuffer[8] = activePalette[index];

                        index = pixels[9];
                        if (index)
                            frameBuffer[9] = activePalette[index];

                        index = pixels[10];
                        if (index)
                            frameBuffer[10] = activePalette[index];

                        index = pixels[11];
                        if (index)
                            frameBuffer[11] = activePalette[index];

                        index = pixels[12];
                        if (index)
                            frameBuffer[12] = activePalette[index];

                        index = pixels[13];
                        if (index)
                            frameBuffer[13] = activePalette[index];

                        index = pixels[14];
                        if (index)
                            frameBuffer[14] = activePalette[index];

                        index = pixels[15];
                        if (index)
                            frameBuffer[15] = activePalette[index];

                        pixels += TILE_SIZE;
                        frameBuffer += currentScreen->pitch;
                    }

                    frameBuffer -= TILE_SIZE * currentScreen->pitch;
                    frameBuffer += TILE_SIZE;
                }

                ++layout;
                if (++tx == layer->xsize) {
                    tx = 0;
                    layout -= layer->xsize;
                }
            }

            // Draw any stray pixels on the right
            if (*layout == 0xFFFF) {
                frameBuffer += TILE_SIZE * currentScreen->pitch;
            }
            else {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF)];

                for (int32 y = 0; y < TILE_SIZE; ++y) {
                    for (int32 x = 0; x < sheetX; ++x) {
                        if (*pixels)
                            *frameBuffer = activePalette[*pixels];
                        ++pixels;
                        ++frameBuffer;
                    }

                    pixels += tileRemainX;
                    frameBuffer += currentScreen->pitch - sheetX;
                }
            }
            ++layout;
            if (++tx == layer->xsize) {
                tx = 0;
                layout -= layer->xsize;
            }

            // We've drawn a single line, increase our variables
            scanline += TILE_SIZE;
            frameBuffer += sheetX + -TILE_SIZE * lineSize - TILE_SIZE;
            if (++ty == layer->ysize)
                ty = 0;
        }

        // Remaining pixels on bottom
        {
            tx          = (currentScreen->clipBound_X1 + FROM_FIXED(scanline->position.x)) >> 4;
            sheetX      = (currentScreen->clipBound_X1 + FROM_FIXED(scanline->position.x)) & 0xF;
            tileRemainX = TILE_SIZE - sheetX;
            layout      = &layer->layout[tx + (ty << layer->widthShift)];

            if (*layout != 0xFFFF) {
                frameBuffer += tileRemainX;
            }
            else {
                uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF) + sheetX];

                for (int32 y = 0; y < sheetY; ++y) {
                    for (int32 x = 0; x < tileRemainX; ++x) {
                        if (*pixels)
                            *frameBuffer = activePalette[*pixels];
                        ++pixels;
                        ++frameBuffer;
                    }

                    pixels += sheetX;
                    frameBuffer += currentScreen->pitch - tileRemainX;
                }

                frameBuffer += tileRemainX - currentScreen->pitch * sheetY;
            }
            ++layout;
            if (++tx == layer->xsize) {
                tx = 0;
                layout -= layer->xsize;
            }

            for (int32 x = 0; x < lineSize; ++x) {
                if (*layout == 0xFFFF) {
                    frameBuffer += TILE_SIZE;
                }
                else {
                    uint8 *pixels = &tilesetPixels[TILE_DATASIZE * (*layout & 0xFFF)];
                    for (int32 y = 0; y < sheetY; ++y) {
                        uint8 index = *pixels;
                        if (index)
                            *frameBuffer = activePalette[index];

                        index = pixels[1];
                        if (index)
                            frameBuffer[1] = activePalette[index];

                        index = pixels[2];
                        if (index)
                            frameBuffer[2] = activePalette[index];

                        index = pixels[3];
                        if (index)
                            frameBuffer[3] = activePalette[index];

                        index = pixels[4];
                        if (index)
                            frameBuffer[4] = activePalette[index];

                        index = pixels[5];
                        if (index)
                            frameBuffer[5] = activePalette[index];

                        index = pixels[6];
                        if (index)
                            frameBuffer[6] = activePalette[index];

                        index = pixels[7];
                        if (index)
                            frameBuffer[7] = activePalette[index];

                        index = pixels[8];
                        if (index)
                            frameBuffer[8] = activePalette[index];

                        index = pixels[9];
                        if (index)
                            frameBuffer[9] = activePalette[index];

                        index = pixels[10];
                        if (index)
                            frameBuffer[10] = activePalette[index];

                        index = pixels[11];
                        if (index)
                            frameBuffer[11] = activePalette[index];

                        index = pixels[12];
                        if (index)
                            frameBuffer[12] = activePalette[index];

                        index = pixels[13];
                        if (index)
                            frameBuffer[13] = activePalette[index];

                        index = pixels[14];
                        if (index)
                            frameBuffer[14] = activePalette[index];

                        index = pixels[15];
                        if (index)
                            frameBuffer[15] = activePalette[index];

                        pixels += TILE_SIZE;
                        frameBuffer += currentScreen->pitch;
                    }

                    frameBuffer += TILE_SIZE - currentScreen->pitch * sheetY;
                }

                ++layout;
                if (++tx == layer->xsize) {
                    tx = 0;
                    layout -= layer->xsize;
                }
            }

            if (*layout != 0xFFFF) {
                uint8 *pixels = &tilesetPixels[256 * (*layout & 0xFFF)];

                for (int32 y = 0; y < sheetY; ++y) {
                    for (int32 x = 0; x < sheetX; ++x) {
                        if (*pixels)
                            *frameBuffer = activePalette[*pixels];
                        ++pixels;
                        ++frameBuffer;
                    }

                    pixels += tileRemainX;
                }

                frameBuffer += currentScreen->pitch - sheetX;
            }
        }
    }
}

#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
#include "../Web/MapViewer.cpp"
#endif
