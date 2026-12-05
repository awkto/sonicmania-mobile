// ---------------------------------------------------------------------
// RSDK Project: Sonic Mania
// Object Description: LogoSetup Object
// Object Author: Christian Whitehead/Simon Thomley/Hunter Bridges
// Decompiled by: Rubberduckycooly & RMGRich
// ---------------------------------------------------------------------

#include "Game.h"

ObjectLogoSetup *LogoSetup;

#if MANIA_USE_PLUS
// sonicmania-mobile: direct start. A launcher that has its own save select can ask the game to skip its menus and start a
// Mania Mode save slot at once (continue it, or a new game with a character): it writes DirectStart.bin into the game's user
// folder before the engine starts. The request is used once (the game clears it); without the file nothing changes.
typedef struct {
    int32 magic;     // DIRECTSTART_MAGIC
    int32 version;   // 1
    int32 slot;      // Mania Mode save slot 0..7, -1 = no save (a new game that is not saved)
    int32 newGame;   // 1: a new game in the slot (it is overwritten)
    int32 character; // new game: 0 Sonic & Tails, 1 Sonic, 2 Tails, 3 Knuckles, 4 Mighty, 5 Ray (4, 5 only with Plus)
    int32 zone;      // a finished save: the zone to play (0 Green Hill .. 11 Titanic Monarch), -1 = its own
    int32 reserved[2];
} LogoSetup_DirectStartRequest;
#define DIRECTSTART_MAGIC (0x54525344) // "DSRT"
static LogoSetup_DirectStartRequest directStart;
static LogoSetup_DirectStartRequest directStartClear;
static bool32 directStartChecked = false;
static bool32 directStartPending = false;

static void LogoSetup_DirectStart_Cleared(int32 status) {}

static void LogoSetup_DirectStart_Saved(bool32 success)
{
    directStartPending = false;
    RSDK.LoadScene();
}

static void LogoSetup_DirectStart_Go(bool32 success)
{
    LogoSetup_DirectStartRequest *rq = &directStart;
    bool32 noSave                     = rq->slot < 0;
    int32 slot                        = noSave ? NO_SAVE_SLOT : (rq->slot & 7);
    SaveRAM *saveRAM                  = (SaveRAM *)SaveGame_GetDataPtr(slot, false);

    TimeAttackData_Clear();
    globals->gameMode   = MODE_MANIA;
    globals->saveSlotID = slot;
    globals->medalMods  = 0;
    if (noSave) {
        memset(globals->noSaveSlot, 0, 0x400);
        globals->continues = 0;
    }

    int32 frame = rq->character;
    if (frame < 0 || frame > 5 || (frame >= 4 && !API.CheckDLC(DLC_PLUS)))
        frame = 0;

    bool32 newGame = noSave || rq->newGame || saveRAM->saveState == SAVEGAME_BLANK;
    int32 zone     = 0;
    if (newGame && !noSave) {
        memset(saveRAM, 0, 0x400);
        saveRAM->saveState         = SAVEGAME_INPROGRESS;
        saveRAM->characterID       = frame;
        saveRAM->zoneID            = 0;
        saveRAM->lives             = 3;
        saveRAM->collectedEmeralds = 0;
        saveRAM->continues         = 0;
    }
    else {
        frame              = saveRAM->characterID;
        globals->medalMods = saveRAM->medalMods;
        zone               = saveRAM->zoneID;
        if (saveRAM->saveState == SAVEGAME_COMPLETE) {
            SaveGame_ClearCollectedSpecialRings();
            saveRAM->score    = 0;
            saveRAM->score1UP = 500000;
            if (rq->zone >= 0 && rq->zone <= 11)
                zone = rq->zone;
        }
    }
    saveRAM->medalMods = globals->medalMods;

    switch (frame) {
        case 0: // Sonic & Tails
        case 1: globals->playerID = ID_SONIC; break;
        case 2: globals->playerID = ID_TAILS; break;
        case 3: globals->playerID = ID_KNUCKLES; break;
        case 4: globals->playerID = ID_MIGHTY; break;
        case 5: globals->playerID = ID_RAY; break;
        default: break;
    }
    if (globals->medalMods & MEDAL_ANDKNUCKLES)
        globals->playerID |= ID_KNUCKLES_ASSIST;
    else if (!frame)
        globals->playerID |= ID_TAILS_ASSIST;
    // the slot's play setup (#37: buddy, swap style), as the save select loads it; a new game has none (the defaults)
    SaveGame_ApplySetup(newGame && !noSave ? NULL : noSave ? (SaveRAM *)globals->noSaveSlot : saveRAM);

    if (newGame) {
        RSDK.SetScene("Cutscenes", "Angel Island Zone");
    }
    else {
        RSDK.SetScene("Mania Mode", "");
        int32 resume = SaveGame_GetResumeIndex(saveRAM, zone, false, frame);
        SceneInfo->listPos += resume >= 0 ? resume : TimeAttackData_GetManiaListPos(zone, ACT_1, frame);
    }
    if (noSave) {
        globals->initCoolBonus = false;
        LogoSetup_DirectStart_Saved(true);
    }
    else {
        SaveGame_SaveFile(LogoSetup_DirectStart_Saved);
    }
}

static void LogoSetup_DirectStart_Loaded(int32 status)
{
    if (status != STATUS_OK || directStart.magic != DIRECTSTART_MAGIC || directStart.version != 1) {
        directStartPending = false;
        return;
    }
    memset(&directStartClear, 0, sizeof(directStartClear));
    API_SaveUserFile("DirectStart.bin", &directStartClear, sizeof(directStartClear), LogoSetup_DirectStart_Cleared, false);
    if (!SaveGame->saveRAM)
        SaveGame->saveRAM = (SaveRAM *)globals->noSaveSlot;
    SaveGame_LoadFile(LogoSetup_DirectStart_Go);
}
#endif

void LogoSetup_Update(void)
{
    RSDK_THIS(LogoSetup);

#if MANIA_USE_PLUS
    // sonicmania-mobile: a direct start is being read (at most 2 s, then the logos go on as usual)
    static int32 directStartWait = 0;
    if (directStartPending && ++directStartWait < 300)
        return;
#endif

    StateMachine_Run(self->state);

    ScreenInfo->position.x = 0x100 - ScreenInfo->center.x;
}

void LogoSetup_LateUpdate(void) {}

void LogoSetup_StaticUpdate(void) {}

void LogoSetup_Draw(void)
{
    RSDK_THIS(LogoSetup);

    StateMachine_Run(self->stateDraw);
}

void LogoSetup_Create(void *data)
{
    RSDK_THIS(LogoSetup);

    if (!SceneInfo->inEditor) {
        self->active    = ACTIVE_ALWAYS;
        self->visible   = true;
        self->drawGroup = 12;
        self->state     = sku_region == REGION_JP ? LogoSetup_State_CESAScreen : LogoSetup_State_ShowLogos;
        self->state     = LogoSetup_State_SM_Skip; // sonicmania-mobile: no boot logos, straight to the title
        self->stateDraw = LogoSetup_Draw_Fade;
        self->timer     = 1024;
    }
}

void LogoSetup_StageLoad(void)
{
#if MANIA_USE_PLUS
    // sonicmania-mobile: a direct start request (once per run, the first time the logos load)
    if (!directStartChecked) {
        directStartChecked = true;
        directStartPending = true;
        memset(&directStart, 0, sizeof(directStart));
        API_LoadUserFile("DirectStart.bin", &directStart, sizeof(directStart), LogoSetup_DirectStart_Loaded);
    }
#endif

    LogoSetup->sfxSega = RSDK.GetSfx("Stage/Sega.wav");
    RSDK.ResetEntitySlot(0, LogoSetup->classID, NULL);
    UIPicture->aniFrames = RSDK.LoadSpriteAnimation("Logos/Logos.bin", SCOPE_STAGE);

    // What... is this for...?
    // LogoSetup is never in any other stages besides category 0, scene 0 (Logos) so this should never be used...
    // However it was even updated for plus which means it has to have been some sort of dev/debug feature

    if (SceneInfo->listPos >= 3) {
        switch (SceneInfo->listPos) {
            case 3: globals->playerID = ID_SONIC; break;
            case 4: globals->playerID = ID_TAILS; break;
            case 5: globals->playerID = ID_KNUCKLES; break;
#if MANIA_USE_PLUS
            case 6: globals->playerID = ID_MIGHTY; break;
            case 7: globals->playerID = ID_RAY; break;
#endif
            default: break;
        }
    }
}

// sonicmania-mobile: a new touch on the screen (skips the logos like a button press)
static bool32 LogoSetup_NewTap(void)
{
    static int32 touchedPrev = 0;
    bool32 tap  = TouchInfo->count && !touchedPrev;
    touchedPrev = TouchInfo->count;
    return tap;
}

bool32 LogoSetup_ImageCallback(void)
{
    bool32 tap = LogoSetup_NewTap();
    if ((LogoSetup->timer > 120
         && (ControllerInfo->keyA.press || ControllerInfo->keyB.press || ControllerInfo->keyStart.press || LogoSetup->timer >= 300))
        || (LogoSetup->timer > 30 && tap)) {
        return true;
    }

    LogoSetup->timer++;
    return false;
}

void LogoSetup_State_SM_Skip(void)
{
    ++SceneInfo->listPos;
    RSDK.LoadScene();
}

void LogoSetup_State_CESAScreen(void)
{
    RSDK_THIS(LogoSetup);

    LogoSetup->timer = 0;
#if MANIA_USE_PLUS
    RSDK.LoadImage("CESA.png", 60.0, 2.0, LogoSetup_ImageCallback);
#else
    RSDK.LoadImage("CESA.tga", 60.0, 2.0, LogoSetup_ImageCallback);
#endif

    self->timer = 1024;
    self->state = LogoSetup_State_ShowLogos;
}

void LogoSetup_State_ShowLogos(void)
{
    RSDK_THIS(LogoSetup);

    if (self->timer <= 0) {
        if (!ScreenInfo->position.y)
            RSDK.PlaySfx(LogoSetup->sfxSega, false, 0xFF);

        self->timer     = 0;
        self->state     = LogoSetup_State_FadeToNextLogos;
        self->stateDraw = StateMachine_None;
    }
    else {
        self->timer -= 16;
    }
}

void LogoSetup_State_FadeToNextLogos(void)
{
    RSDK_THIS(LogoSetup);

    bool32 tap = LogoSetup_NewTap();
    if (++self->timer > 120 || (self->timer > 30 && (ControllerInfo->keyStart.press || tap))) {
        self->timer     = 0;
        self->state     = LogoSetup_State_NextLogos;
        self->stateDraw = LogoSetup_Draw_Fade;
    }
}

void LogoSetup_State_NextLogos(void)
{
    RSDK_THIS(LogoSetup);

    if (self->timer >= 1024) {
        if (ScreenInfo->position.y >= SCREEN_YSIZE) {
            ++SceneInfo->listPos;
            RSDK.LoadScene();
        }
        else {
            ScreenInfo->position.y += SCREEN_YSIZE;
            self->state     = LogoSetup_State_ShowLogos;
            self->stateDraw = LogoSetup_Draw_Fade;
            self->timer     = 0x400;
        }
    }
    else {
        self->timer += 16;
    }
}

void LogoSetup_Draw_Fade(void)
{
    RSDK_THIS(LogoSetup);

    RSDK.FillScreen(0x000000, self->timer, self->timer - 128, self->timer - 256);
}

#if GAME_INCLUDE_EDITOR
void LogoSetup_EditorDraw(void) {}

void LogoSetup_EditorLoad(void) {}
#endif

void LogoSetup_Serialize(void) {}
