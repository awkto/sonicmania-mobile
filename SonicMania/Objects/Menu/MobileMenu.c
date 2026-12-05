// SPDX-License-Identifier: MIT
// sonicmania-mobile: portrait touch layout for the menu scene.
// When the shell runs the menu scene on a portrait screen (engine SM_SetMenuScreen: narrow and tall), the menus
// placed for a 424x240 screen are rearranged into a single column that fits it: the same objects and art, so they
// look the same and keep working, and taps drive them through the game's own touch handling. Long lists (the save
// slots) scroll by dragging; a drag never presses a button.
#include "Game.h"

#define MM_CARD_W     (MIN(ScreenInfo->size.x - 24, 296)) // save slot card in portrait: one wide card per row
#define MM_CARD_H     (80)
#define MM_NOSAVE_H   (56)
#define MM_CARD_GAP   (10)
#define MM_STRIP_H    (22) // play setup strip under a Mania card: BUDDY and SWAP (#37)
#define MM_DRAG_START (6) // pixels a finger moves before a touch counts as a drag
#define MM_LONGPRESS  (36) // frames a finger rests on a saved card before it goes into edit mode
#define MM_HEADER_H   (76) // pinned heading area at the top of a scrolling menu
#define MM_FOOTER_H   (34) // pinned prompt row at the bottom

// a menu that scrolls by dragging (the save selects)
typedef struct {
    EntityUIControl *control;
    int32 min, max;       // its camera range (16.16)
    Entity *pinned[8];    // heading + prompts that stay at the top while it scrolls
    int32 pinnedY[8];     // their offset from the camera centre (16.16)
    int32 pinnedCount;
    int32 footerH;        // footer height (cards are cut off above it)
} MobileMenuScroll;
#define MM_SCROLL_MAX (48)
static MobileMenuScroll mmScroll[MM_SCROLL_MAX];
static int32 mmScrollCount;
static MobileMenuScroll *mmTouchScroll; // the menu the current touch started in
static int32 mmConfirmPromptID = -1;    // text frame of the CONFIRM prompt (hidden: a tap confirms)

static bool32 mmTouching, mmDragging;
// long press on a saved card: edit mode (lead editable, the picture becomes DELETE); tap the card or hold again to leave
static EntityUISaveSlot *mmEditSlot;
static int32 mmHoldFrames;
static bool32 mmHoldFired;
static float mmLastTX, mmLastTY; // where the finger last was (screen pixels): the edit-mode card tap goes by it
static float mmTouchY0, mmTouchYLast;
static int32 mmScrollY0;
static int32 mmFling; // scroll speed after the finger lets go (16.16 per frame)

bool32 MobileMenu_IsPortrait(void) { return ScreenInfo->size.y > ScreenInfo->size.x; }
static void MobileMenu_DrawSaveSlotCard(EntityUISaveSlot *self, int32 x, int32 y);

// ---- play setup (#37): lead, buddy and swap style chosen per save slot ------------------------------------------
// Kept here while the menu is open (index 8 = no-save slot), read from the save the first time a card needs it and
// written into the save when the game starts (MobileMenu_StoreSetup). Encore slots: swap ENCORE is Encore Mode as it
// was (its own characters and pool); NONE / FREE play the Encore levels under Mania rules with the chosen characters.
// An Encore save keeps the rules it was started with.
typedef struct {
    uint8 lead, buddy, swap, ready;
    uint8 rulesFixed; // a saved Encore game: Encore rules or Mania rules stay as they are
    uint8 wasNew;     // the card was a new game when this was read (deleting a save reads it again)
} MobileMenuSetup;
static MobileMenuSetup mmSetup[2][9];

static const uint8 mmCharIDs[]    = { ID_SONIC, ID_TAILS, ID_KNUCKLES, ID_MIGHTY, ID_RAY };
static const char *mmCharNames[]  = { "SONIC", "TAILS", "KNUCKLES", "MIGHTY", "RAY" };

static int32 MobileMenu_CharIndex(uint8 id)
{
    for (int32 i = 0; i < 5; ++i) {
        if (mmCharIDs[i] == id)
            return i;
    }
    return -1;
}

// the save card's character frame (0 = Sonic & Tails, 1..5 = Sonic, Tails, Knuckles, Mighty, Ray)
static int32 MobileMenu_FrameOf(MobileMenuSetup *setup)
{
    if (setup->lead == ID_SONIC && setup->buddy == ID_TAILS)
        return 0;
    return MobileMenu_CharIndex(setup->lead) + 1;
}

static bool32 MobileMenu_HasSetupUI(EntityUISaveSlot *slot) { return MobileMenu_IsPortrait(); }

// FREE always swaps the two chosen characters; ENCORE does on a Mania card (#38) and is Encore mode itself on an Encore card
static bool32 MobileMenu_SwapNeedsBuddy(EntityUISaveSlot *slot, int32 swap)
{
    return swap == SWAPSTYLE_FREE || (swap == SWAPSTYLE_ENCORE && !slot->encoreMode);
}

static MobileMenuSetup *MobileMenu_SetupOf(EntityUISaveSlot *slot)
{
    int32 index            = slot->type == UISAVESLOT_NOSAVE ? 8 : (slot->slotID & 7);
    MobileMenuSetup *setup = &mmSetup[slot->encoreMode ? 1 : 0][index];
    if (setup->ready && setup->wasNew == (slot->isNewSave != false))
        return setup;

    setup->ready  = true;
    setup->wasNew = slot->isNewSave != false;
    setup->swap  = slot->encoreMode ? SWAPSTYLE_ENCORE : SWAPSTYLE_NONE;
    SaveRAM *saveRAM = slot->type == UISAVESLOT_NOSAVE ? NULL : (SaveRAM *)SaveGame_GetDataPtr(slot->slotID, slot->encoreMode);
    bool32 saved     = saveRAM && saveRAM->saveState != SAVEGAME_BLANK;
    int32 packed     = saved ? saveRAM->zoneTimes[SAVEGAME_SETUP_SLOT] : 0;
    setup->rulesFixed = slot->encoreMode && saved;
    if (SAVEGAME_SETUP_VALID(packed)) {
        setup->lead  = SAVEGAME_SETUP_LEAD(packed);
        setup->buddy = SAVEGAME_SETUP_BUDDY(packed);
        setup->swap  = SAVEGAME_SETUP_SWAP(packed);
    }
    else if (slot->encoreMode) {
        setup->lead  = ID_SONIC; // Encore rules: the story picks the characters; this is what NONE / FREE start with
        setup->buddy = ID_TAILS;
        setup->swap  = SWAPSTYLE_ENCORE;
    }
    else {
        // the card's own character: frame 0 is Sonic & Tails
        int32 frame  = slot->frameID >= 0 && slot->frameID <= 5 ? slot->frameID : 0;
        setup->lead  = frame ? mmCharIDs[frame - 1] : ID_SONIC;
        setup->buddy = frame ? ID_NONE : ID_TAILS;
    }
    if (MobileMenu_CharIndex(setup->lead) < 0)
        setup->lead = ID_SONIC;
    if (setup->buddy == setup->lead || MobileMenu_CharIndex(setup->buddy) < 0)
        setup->buddy = ID_NONE;
    if (setup->swap > SWAPSTYLE_ENCORE || (!setup->buddy && MobileMenu_SwapNeedsBuddy(slot, setup->swap)))
        setup->swap = SWAPSTYLE_NONE;
    return setup;
}

// an Encore slot set to Mania rules (#37)
bool32 MobileMenu_IsManiaRules(void *entity)
{
    EntityUISaveSlot *slot = (EntityUISaveSlot *)entity;
    return slot->encoreMode && MobileMenu_SetupOf(slot)->swap != SWAPSTYLE_ENCORE;
}

// Encore rules: the characters come from the story
static bool32 MobileMenu_CharsLocked(EntityUISaveSlot *slot, MobileMenuSetup *setup)
{
    return slot->encoreMode && setup->swap == SWAPSTYLE_ENCORE;
}

static void MobileMenu_SetupChanged(EntityUISaveSlot *slot, MobileMenuSetup *setup)
{
    if (!slot->encoreMode && (slot->isNewSave || slot->type == UISAVESLOT_NOSAVE))
        slot->frameID = MobileMenu_FrameOf(setup);
    slot->buttonBouncePos    = 0x8000;
    slot->buttonBounceOffset = 0;
    RSDK.PlaySfx(UIWidgets->sfxBleep, false, 255);
    UISaveSlot_HandleSaveIcons();
}

// touch callbacks (RSDK_THIS = the save slot)
static void MobileMenu_NextLead(void)
{
    RSDK_THIS(UISaveSlot);
    MobileMenuSetup *setup = MobileMenu_SetupOf(self);
    if (MobileMenu_CharsLocked(self, setup)) {
        RSDK.PlaySfx(UIWidgets->sfxFail, false, 255);
        return;
    }
    setup->lead = mmCharIDs[(MobileMenu_CharIndex(setup->lead) + 1) % 5];
    if (setup->buddy == setup->lead)
        setup->buddy = mmCharIDs[(MobileMenu_CharIndex(setup->buddy) + 1) % 5];
    MobileMenu_SetupChanged(self, setup);
}

static void MobileMenu_NextBuddy(void)
{
    RSDK_THIS(UISaveSlot);
    MobileMenuSetup *setup = MobileMenu_SetupOf(self);
    if (MobileMenu_CharsLocked(self, setup)) {
        RSDK.PlaySfx(UIWidgets->sfxFail, false, 255);
        return;
    }
    // none, then every character but the lead
    int32 i = setup->buddy ? MobileMenu_CharIndex(setup->buddy) + 1 : 0;
    if (i < 5 && mmCharIDs[i] == setup->lead)
        ++i;
    setup->buddy = i < 5 ? mmCharIDs[i] : ID_NONE;
    if (!setup->buddy && MobileMenu_SwapNeedsBuddy(self, setup->swap))
        setup->swap = SWAPSTYLE_NONE;
    MobileMenu_SetupChanged(self, setup);
}

static void MobileMenu_NextSwap(void)
{
    RSDK_THIS(UISaveSlot);
    MobileMenuSetup *setup = MobileMenu_SetupOf(self);
    // NONE -> FREE (with a buddy) -> ENCORE (Encore slots: new games only; Mania slots: with a buddy, #38) -> NONE;
    // a saved Encore game keeps its rules
    int32 swap = setup->swap;
    if (self->encoreMode && setup->rulesFixed && swap == SWAPSTYLE_ENCORE) {
        RSDK.PlaySfx(UIWidgets->sfxFail, false, 255);
        return;
    }
    do {
        swap = (swap + 1) % (SWAPSTYLE_ENCORE + 1);
    } while ((!setup->buddy && MobileMenu_SwapNeedsBuddy(self, swap)) || (swap == SWAPSTYLE_ENCORE && self->encoreMode && setup->rulesFixed));
    if (swap == setup->swap) {
        RSDK.PlaySfx(UIWidgets->sfxFail, false, 255);
        return;
    }
    setup->swap = swap;
    MobileMenu_SetupChanged(self, setup);
}

// called when a story game starts from this slot: the setup goes into the save (or the no-save slot)
void MobileMenu_StoreSetup(void *entity, void *saveData)
{
    EntityUISaveSlot *slot = (EntityUISaveSlot *)entity;
    SaveRAM *saveRAM       = (SaveRAM *)saveData;
    if (!saveRAM)
        return;
    MobileMenuSetup *setup = MobileMenu_SetupOf(slot);
    if (MobileMenu_CharsLocked(slot, setup)) {
        saveRAM->zoneTimes[SAVEGAME_SETUP_SLOT] = 0; // Encore rules: no setup
        return;
    }
    saveRAM->zoneTimes[SAVEGAME_SETUP_SLOT] = SAVEGAME_SETUP_PACK(setup->lead, setup->buddy, setup->swap, slot->encoreMode != false);
    if (slot->encoreMode) {
        saveRAM->playerID = setup->lead | (setup->buddy << 8); // the Encore card shows these
        saveRAM->stock    = ID_NONE;
    }
    else {
        saveRAM->characterID = MobileMenu_FrameOf(setup); // new game, no-save, or a lead edited on a saved card
    }
}

// edit mode (long press on a saved card)
static void MobileMenu_EndEdit(void)
{
    mmEditSlot = NULL;
    RSDK.PlaySfx(UIWidgets->sfxBleep, false, 255);
}

static void MobileMenu_DeleteYes(void)
{
    EntityUIDialog *dialog = (EntityUIDialog *)UIDialog->activeDialog;
    EntityUISaveSlot *slot = (EntityUISaveSlot *)dialog->entityPtr;
    mmEditSlot             = NULL;
    UISaveSlot_DeleteDLG_CB(); // clears the save and writes the file; the card's setup is read again once it shows NEW
    UNUSED(slot);
}

static void MobileMenu_AskDelete(void)
{
    RSDK_THIS(UISaveSlot);
    String msg;
    INIT_STRING(msg);
    Localization_GetString(&msg, STR_DELETEPOPUP);
    EntityUIDialog *dialog = UIDialog_CreateDialogYesNo(&msg, MobileMenu_DeleteYes, NULL, false, true);
    if (dialog)
        dialog->entityPtr = (Entity *)self;
}

static bool32 MobileMenu_IsEditing(EntityUISaveSlot *slot) { return slot == mmEditSlot && !slot->isNewSave && slot->type == UISAVESLOT_REGULAR; }

static int32 MobileMenu_CardH(EntityUISaveSlot *slot);
static int32 MobileMenu_BodyH(EntityUISaveSlot *slot);

// a tap on the card body in edit mode (a card has only four touch areas, so the body sorts it out by position):
// the picture deletes, the character column cycles the lead, anywhere else leaves edit mode
static void MobileMenu_EditTap(void)
{
    RSDK_THIS(UISaveSlot);
    int32 w  = MM_CARD_W;
    int32 lx = ScreenInfo->position.x + (int32)mmLastTX - FROM_FIXED(self->position.x);
    int32 ly = ScreenInfo->position.y + (int32)mmLastTY - FROM_FIXED(self->position.y);
    int32 by = -(MobileMenu_CardH(self) - MobileMenu_BodyH(self)) / 2;
    if (abs(lx - (-w / 2 + 48)) < 45 && abs(ly - by) < 30)
        MobileMenu_AskDelete();
    else if (lx > -8 && abs(ly - by) < MobileMenu_BodyH(self) / 2)
        MobileMenu_NextLead();
    else
        MobileMenu_EndEdit();
}

// the saved card under a screen point (game pixels), if any
static EntityUISaveSlot *MobileMenu_SavedCardAt(float sx, float sy);

// the card's player icons: the lead with the buddy behind (Encore's two-character icon)
static bool32 MobileMenu_DrawSetupPlayers(EntityUISaveSlot *self, int32 x, int32 y)
{
    MobileMenuSetup *setup = MobileMenu_SetupOf(self);
    if (MobileMenu_CharsLocked(self, setup))
        return false; // Encore rules: the card's own art
    if (!setup->buddy || MobileMenu_FrameOf(setup) == 0) {
        if (!self->encoreMode)
            return false; // single character or Sonic & Tails: the card's own art
        // Encore slot, Mania rules: draw it the way a Mania card does
        int32 frameID    = self->frameID;
        self->encoreMode = false;
        self->frameID    = MobileMenu_FrameOf(setup);
        UISaveSlot_DrawPlayerIcons(x, y);
        self->encoreMode = true;
        self->frameID    = frameID;
        return true;
    }
    uint8 friends[3] = { 0, 0, 0 };
    UISaveSlot_DrawPlayerIcon_Encore(setup->lead, true, setup->buddy, friends, 0, x + 4 * self->buttonBounceOffset, y + 4 * self->buttonBounceOffset);
    UISaveSlot_DrawPlayerIcon_Encore(setup->lead, false, setup->buddy, friends, 0, x - 4 * self->buttonBounceOffset,
                                     y - 4 * self->buttonBounceOffset);
    return true;
}

// small-font label, centred; strings are cached (SetSpriteString turns the characters into frame numbers)
#define MM_LABELS_MAX (24)
static struct {
    char text[24];
    String string;
} mmLabels[MM_LABELS_MAX];
static int32 mmLabelCount;

static void MobileMenu_DrawLabel(const char *text, int32 x, int32 y)
{
    int32 l = 0;
    for (; l < mmLabelCount; ++l) {
        if (!strcmp(mmLabels[l].text, text))
            break;
    }
    if (l == mmLabelCount) {
        if (mmLabelCount >= MM_LABELS_MAX)
            return;
        ++mmLabelCount;
        strncpy(mmLabels[l].text, text, sizeof(mmLabels[l].text) - 1);
        INIT_STRING(mmLabels[l].string);
        RSDK.SetString(&mmLabels[l].string, text);
        RSDK.SetSpriteString(UIWidgets->fontFrames, 0, &mmLabels[l].string);
    }
    String *string = &mmLabels[l].string;
    Animator animator;
    memset(&animator, 0, sizeof(animator));
    RSDK.SetSpriteAnimation(UIWidgets->fontFrames, 0, &animator, true, 0);
    Vector2 drawPos;
    drawPos.x = x - (RSDK.GetStringWidth(UIWidgets->fontFrames, 0, string, 0, string->length, 0) << 15);
    drawPos.y = y;
    RSDK.DrawText(&animator, &drawPos, string, 0, string->length, ALIGN_LEFT, 0, NULL, NULL, false);
}

static void MobileMenu_DrawSetupStrip(EntityUISaveSlot *self, int32 x, int32 y, int32 w)
{
    MobileMenuSetup *setup = MobileMenu_SetupOf(self);
    int32 pillW            = (w - 18) / 2;
    char text[24];
    for (int32 p = 0; p < 2; ++p) {
        int32 cx = x + TO_FIXED(p ? (pillW >> 1) + 3 : -(pillW >> 1) - 3);
        RSDK.DrawRect(cx - TO_FIXED(pillW >> 1), y - TO_FIXED(8), TO_FIXED(pillW), TO_FIXED(16), 0x000000, 0xFF, INK_NONE, false);
        const char *swaps[] = { "NONE", "FREE", "ENCORE" };
        if (p == 0 && MobileMenu_CharsLocked(self, setup))
            snprintf(text, sizeof(text), "BUDDY: STORY");
        else if (p == 0)
            snprintf(text, sizeof(text), "BUDDY: %s", setup->buddy ? mmCharNames[MobileMenu_CharIndex(setup->buddy)] : "NONE");
        else
            snprintf(text, sizeof(text), "SWAP: %s", swaps[setup->swap <= SWAPSTYLE_ENCORE ? setup->swap : 0]);
        MobileMenu_DrawLabel(text, cx, y);
    }
}

// card body (without the setup strip): the no-save card is shorter unless it has a strip under it
static int32 MobileMenu_BodyH(EntityUISaveSlot *slot)
{
    return slot->type == UISAVESLOT_NOSAVE && !MobileMenu_HasSetupUI(slot) ? MM_NOSAVE_H : MM_CARD_H;
}

static int32 MobileMenu_CardH(EntityUISaveSlot *slot) { return MobileMenu_BodyH(slot) + (MobileMenu_HasSetupUI(slot) ? MM_STRIP_H : 0); }

static EntityUIControl *MobileMenu_FindControl(const char *name)
{
    String tag;
    INIT_STRING(tag);
    RSDK.SetString(&tag, name);
    foreach_all(UIControl, control)
    {
        if (RSDK.CompareStrings(&tag, &control->tag, false))
            return control;
    }
    return NULL;
}

// place an entity relative to the control's camera centre (pixels)
static void MobileMenu_Place(Entity *entity, EntityUIControl *control, int32 x, int32 y)
{
    entity->position.x = control->startPos.x + TO_FIXED(x);
    entity->position.y = control->startPos.y + TO_FIXED(y);
}

// heading at the top, BACK prompt top left, the other prompts top right
// returns the height of the footer it made (0: none)
static int32 MobileMenu_PlaceTop(EntityUIControl *control, MobileMenuScroll *pin)
{
    int32 top = -(ScreenInfo->size.y >> 1);
    int32 hw  = ScreenInfo->size.x >> 1;

    if (control->heading) {
        MobileMenu_Place((Entity *)control->heading, control, 0, top + 52);
        if (pin)
            control->heading->drawGroup = 3;
        control->heading->startPos = control->heading->position;
        if (pin && pin->pinnedCount < 8) {
            pin->pinned[pin->pinnedCount]    = (Entity *)control->heading;
            pin->pinnedY[pin->pinnedCount++] = TO_FIXED(top + 52);
        }
    }

    // BACK top left; CONFIRM hidden (a tap confirms); any other prompts (delete, game options) in a footer row
    int32 footer = 0;
    for (int32 p = 0; p < control->promptCount; ++p) {
        EntityUIButtonPrompt *prompt = control->prompts[p];
        int32 x                      = -hw + 22;
        int32 y                      = top + 16;
        if (prompt->buttonID == 0 && (mmConfirmPromptID < 0 || prompt->promptID == mmConfirmPromptID)) {
            // CONFIRM (its own update turns it visible again: park it off screen); other A prompts (APPLY) stay
            MobileMenu_Place((Entity *)prompt, control, -0x4000, 0); // far left of every menu
            prompt->startPos      = prompt->position;
            prompt->headingAnchor = UIBUTTONPROMPT_ANCHOR_NONE;
            continue;
        }
        if (prompt->buttonID == 0) { // a kept A prompt (APPLY): top right
            x = hw - 52;
        }
        else if (prompt->buttonID != 1) {
            x = hw - 56 - 96 * footer++; // bottom right (the player name tag is bottom left)
            y = (ScreenInfo->size.y >> 1) - 18;
        }
        MobileMenu_Place((Entity *)prompt, control, x, y);
        prompt->startPos      = prompt->position;
        prompt->headingAnchor = UIBUTTONPROMPT_ANCHOR_NONE; // they follow the heading in a 424 layout
        if (pin)
            prompt->drawGroup = 3;
        if (pin && pin->pinnedCount < 8) {
            pin->pinned[pin->pinnedCount]    = (Entity *)prompt;
            pin->pinnedY[pin->pinnedCount++] = TO_FIXED(y);
        }
    }
    return footer ? MM_FOOTER_H : 0;
}

static void MobileMenu_LayoutMainMenu(EntityUIControl *control)
{
    int32 top = -(ScreenInfo->size.y >> 1);
    MobileMenu_PlaceTop(control, NULL);

    // the diorama (picture of the highlighted mode) under the heading
    foreach_all(UIDiorama, diorama)
    {
        if (diorama->parent == (Entity *)control || UIControl_ContainsPos(control, &diorama->position))
            MobileMenu_Place((Entity *)diorama, control, -(ScreenInfo->size.x >> 1), top + 82 + 81);
    }

    // buttons in a straight column below it (the shifter that staggers them diagonally is switched off),
    // spaced to fit above the player name in the bottom corner
    if (control->shifter)
        control->shifter->parent = NULL;
    int32 first   = top + 262;
    int32 last    = (ScreenInfo->size.y >> 1) - 46;
    int32 spacing = control->buttonCount > 1 ? (last - first) / (control->buttonCount - 1) : 0;
    if (spacing > 36)
        spacing = 36;
    for (int32 b = 0; b < control->buttonCount; ++b) {
        if (control->buttons[b])
            MobileMenu_Place((Entity *)control->buttons[b], control, 24, first + spacing * b);
    }
}

static void MobileMenu_LayoutSaveSelect(EntityUIControl *control)
{
    if (mmScrollCount >= MM_SCROLL_MAX)
        return;
    MobileMenuScroll *scroll = &mmScroll[mmScrollCount++];
    memset(scroll, 0, sizeof(*scroll));
    scroll->control = control;

    int32 top       = -(ScreenInfo->size.y >> 1);
    scroll->footerH = MobileMenu_PlaceTop(control, scroll);

    // no-save slot first, then the save files, one card per row
    int32 y = top + 84;
    for (int32 pass = 0; pass < 2; ++pass) {
        for (int32 b = 0; b < control->buttonCount; ++b) {
            EntityUISaveSlot *slot = (EntityUISaveSlot *)control->buttons[b];
            if (!slot || slot->classID != UISaveSlot->classID || (slot->type == UISAVESLOT_NOSAVE) != (pass == 0))
                continue;
            int32 h = MobileMenu_CardH(slot);
            MobileMenu_Place((Entity *)slot, control, 0, y + (h >> 1));
            slot->updateRange.y = TO_FIXED(MM_CARD_H + MM_STRIP_H);
            y += h + MM_CARD_GAP;
        }
    }

    // camera range: from the top of the list to its end (plus a margin)
    control->noClamp     = true;
    scroll->min          = control->startPos.y;
    int32 contentEnd     = y + 8 + scroll->footerH;
    int32 bottom         = ScreenInfo->size.y >> 1;
    scroll->max          = control->startPos.y + (contentEnd > bottom ? TO_FIXED(contentEnd - bottom) : 0);
    control->position.y  = scroll->min;
    control->targetPos.y = scroll->min;
}


// ---- every other menu: reflow its rows into a single narrow column ------------------------------------------------
// The 424-wide layouts are read as rows (items at about the same height). A row that fits the screen width stays a
// row; a wider one is split into several rows (a 2-column grid becomes one column, 4 character boxes become 2 x 2).
// A label button with its value next to it (VIDEO: SCREEN FILTER  < NONE >) gets the value under the label when the
// pair is too wide. The rows keep their order and their spacing, starting where they started under the heading, and
// a menu taller than the screen scrolls by dragging.
#define MM_ITEMS_MAX (48)
typedef struct {
    Entity *entity;
    int32 x, y; // original position relative to the menu's camera centre (pixels)
    int32 w, h; // rough size (pixels)
    bool32 isButton;
} MobileMenuItem;

static bool32 MobileMenu_IsClass(Entity *entity, Object *object) { return object && entity->classID == object->classID; }

static bool32 MobileMenu_IsDecor(Entity *entity)
{
    return MobileMenu_IsClass(entity, (Object *)UIInfoLabel) || MobileMenu_IsClass(entity, (Object *)UIMedallionPanel)
           || MobileMenu_IsClass(entity, (Object *)UITABanner) || MobileMenu_IsClass(entity, (Object *)UISubHeading);
}

// a button's choices (UIChoice, UIResPicker, ...) sit in the slots just before it and move with it
static int32 MobileMenu_Choices(Entity *button, Entity **list)
{
    if (!MobileMenu_IsClass(button, (Object *)UIButton))
        return 0;
    EntityUIButton *b = (EntityUIButton *)button;
    int32 slot        = RSDK.GetEntitySlot(b);
    int32 count       = 0;
    for (int32 i = 0; i < b->choiceCount && count < 8; ++i) {
        Entity *choice = RSDK_GET_ENTITY_GEN(slot - b->choiceCount + i);
        if (choice->classID)
            list[count++] = choice;
    }
    return count;
}

static void MobileMenu_MoveBy(Entity *entity, int32 dx, int32 dy, bool32 isUIItem)
{
    entity->position.x += dx;
    entity->position.y += dy;
    if (isUIItem) { // MANIA_UI_ITEM_BASE: buttons keep a start position too
        ((EntityUIButton *)entity)->startPos.x += dx;
        ((EntityUIButton *)entity)->startPos.y += dy;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UITABanner)) {
        ((EntityUITABanner *)entity)->startPos.x += dx;
        ((EntityUITABanner *)entity)->startPos.y += dy;
    }
}

// move an item (and a button's choices) so its position is (x, y) relative to the camera centre
static void MobileMenu_MoveItem(EntityUIControl *control, MobileMenuItem *item, int32 x, int32 y)
{
    int32 dx = control->startPos.x + TO_FIXED(x) - item->entity->position.x;
    int32 dy = control->startPos.y + TO_FIXED(y) - item->entity->position.y;
    MobileMenu_MoveBy(item->entity, dx, dy, item->isButton);
    Entity *choices[8];
    int32 count = MobileMenu_Choices(item->entity, choices);
    for (int32 c = 0; c < count; ++c) MobileMenu_MoveBy(choices[c], dx, dy, true);
    if (count) {
        ((EntityUIButton *)item->entity)->firstChoicePos.x += dx;
        ((EntityUIButton *)item->entity)->firstChoicePos.y += dy;
    }
}

// rough drawn size of a menu item (the touch sizes are only set once the items have updated)
static void MobileMenu_UISize(Entity *entity, int32 *w, int32 *h)
{
    *w = 96;
    *h = 48;
    if (MobileMenu_IsClass(entity, (Object *)UIButton)) {
        *w = FROM_FIXED(((EntityUIButton *)entity)->size.x + ((EntityUIButton *)entity)->size.y);
        *h = FROM_FIXED(((EntityUIButton *)entity)->size.y);
    }
    else if (MobileMenu_IsClass(entity, (Object *)UISlider)) {
        *w = 254;
        *h = 24;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UICharButton)) {
        *w = 96;
        *h = 100;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UIVsCharSelector)) {
        *w = 96;
        *h = 120;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UIVsZoneButton)) {
        *w = 80;
        *h = 56;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UIVsResults)) {
        *w = 96;
        *h = MAX(FROM_FIXED(((EntityUIVsResults *)entity)->size.y), 48);
    }
    else if (MobileMenu_IsClass(entity, (Object *)UIKeyBinder)) {
        *w = 100;
        *h = 12;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UITAZoneModule)) {
        *w = 312;
        *h = 78;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UIRankButton)) {
        *w = 280;
        *h = 16;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UISaveSlot)) {
        *w = 96;
        *h = ((EntityUISaveSlot *)entity)->type == UISAVESLOT_NOSAVE ? 68 : 164;
    }
    else if (MobileMenu_IsClass(entity, (Object *)UIChoice)) {
        *w = FROM_FIXED(((EntityUIChoice *)entity)->size.x + ((EntityUIChoice *)entity)->size.y);
        *h = FROM_FIXED(((EntityUIChoice *)entity)->size.y);
    }
    if (*w < 8)
        *w = 96;
    if (*h < 4)
        *h = 24;
}

static int32 MobileMenu_UIWidth(Entity *entity)
{
    int32 w, h;
    MobileMenu_UISize(entity, &w, &h);
    return w;
}

static int32 MobileMenu_UIHeight(Entity *entity)
{
    int32 w, h;
    MobileMenu_UISize(entity, &w, &h);
    return h;
}

static void MobileMenu_LayoutGeneric(EntityUIControl *control)
{
    int32 W   = ScreenInfo->size.x;
    int32 H   = ScreenInfo->size.y;
    int32 top = -(H >> 1);
    int32 fit = W - 12; // widest row that stays a row

    // collect the buttons (once each) and the decorations in the menu's area
    MobileMenuItem items[MM_ITEMS_MAX];
    int32 count = 0;
    Entity *taken[MM_ITEMS_MAX * 4];
    int32 takenCount = 0;
    for (int32 b = 0; b < control->buttonCount && count < MM_ITEMS_MAX; ++b) {
        Entity *button = (Entity *)control->buttons[b];
        if (!button)
            continue;
        bool32 seen = false;
        for (int32 i = 0; i < count; ++i) seen |= items[i].entity == button;
        if (seen)
            continue;
        MobileMenuItem *item = &items[count++];
        item->entity         = button;
        item->isButton       = true;
        item->x              = FROM_FIXED(button->position.x - control->startPos.x);
        item->y              = FROM_FIXED(button->position.y - control->startPos.y);
        item->w              = MobileMenu_UIWidth(button);
        item->h              = MobileMenu_UIHeight(button);
        taken[takenCount++]  = button;
        takenCount += MobileMenu_Choices(button, &taken[takenCount]);
    }

    EntityUIOptionPanel *panel = NULL;
    for (int32 e = RESERVE_ENTITY_COUNT; e < ENTITY_COUNT - TEMPENTITY_COUNT && count < MM_ITEMS_MAX; ++e) {
        Entity *entity = RSDK_GET_ENTITY_GEN(e);
        if (!entity->classID || abs(entity->position.x - control->startPos.x) > (control->size.x >> 1)
            || abs(entity->position.y - control->startPos.y) > (control->size.y >> 1))
            continue;
        if (MobileMenu_IsClass(entity, (Object *)UIOptionPanel)) {
            panel = (EntityUIOptionPanel *)entity;
            continue;
        }
        if (!MobileMenu_IsDecor(entity))
            continue;
        bool32 seen = false;
        for (int32 i = 0; i < takenCount; ++i) seen |= taken[i] == entity;
        if (seen)
            continue;
        MobileMenuItem *item = &items[count++];
        item->entity         = entity;
        item->isButton       = false;
        item->x              = FROM_FIXED(entity->position.x - control->startPos.x);
        item->y              = FROM_FIXED(entity->position.y - control->startPos.y);
        item->w              = MobileMenu_IsClass(entity, (Object *)UIMedallionPanel) ? 140 : 200;
        item->h              = MobileMenu_IsClass(entity, (Object *)UIMedallionPanel) ? 72 : 20;
    }
    if (!count)
        return;

    // sort by height on the screen, then left to right
    for (int32 i = 1; i < count; ++i) {
        MobileMenuItem item = items[i];
        int32 j             = i - 1;
        while (j >= 0 && (items[j].y > item.y + 8 || (abs(items[j].y - item.y) <= 8 && items[j].x > item.x))) {
            items[j + 1] = items[j];
            --j;
        }
        items[j + 1] = item;
    }

    // two button columns that are separate lists (not a grid with matching rows): the second goes under the first
    {
        int32 colX[2] = { 0, 0 }, colN[2] = { 0, 0 }, nCols = 0;
        bool32 more   = false;
        for (int32 i = 0; i < count; ++i) {
            if (!items[i].isButton)
                continue;
            int32 c = 0;
            while (c < nCols && abs(items[i].x - colX[c]) > 24) ++c;
            if (c == nCols) {
                if (nCols == 2) {
                    more = true;
                    break;
                }
                colX[nCols++] = items[i].x;
            }
            colN[c]++;
        }
        if (!more && nCols == 2 && colN[0] >= 2 && colN[1] >= 2) {
            int32 left = colX[0] < colX[1] ? 0 : 1;
            bool32 grid = colN[0] == colN[1];
            for (int32 i = 0; i < count && grid; ++i) {
                if (!items[i].isButton)
                    continue;
                bool32 partner = false;
                for (int32 j = 0; j < count; ++j)
                    partner |= j != i && items[j].isButton && abs(items[j].y - items[i].y) <= 4 && abs(items[j].x - items[i].x) > 24;
                grid &= partner;
            }
            if (!grid) {
                int32 minY[2] = { 9999, 9999 }, maxY[2] = { -9999, -9999 };
                for (int32 i = 0; i < count; ++i) {
                    if (!items[i].isButton)
                        continue;
                    int32 c = abs(items[i].x - colX[0]) <= 24 ? 0 : 1;
                    minY[c] = MIN(minY[c], items[i].y);
                    maxY[c] = MAX(maxY[c], items[i].y);
                }
                int32 right = 1 - left;
                int32 step  = colN[left] > 1 ? (maxY[left] - minY[left]) / (colN[left] - 1) : 32;
                for (int32 i = 0; i < count; ++i) {
                    if (items[i].isButton && abs(items[i].x - colX[right]) <= 24) {
                        items[i].y = maxY[left] + step + (items[i].y - minY[right]);
                        items[i].x = colX[left];
                    }
                }
                for (int32 i = 1; i < count; ++i) { // sort again
                    MobileMenuItem item = items[i];
                    int32 j             = i - 1;
                    while (j >= 0 && (items[j].y > item.y + 8 || (abs(items[j].y - item.y) <= 8 && items[j].x > item.x))) {
                        items[j + 1] = items[j];
                        --j;
                    }
                    items[j + 1] = item;
                }
            }
        }
    }

    // a decoration off to the side of the buttons (the medallion panel next to EXTRAS) goes after them
    MobileMenuItem tail[8];
    int32 tailCount = 0;
    for (int32 i = 0; i < count; ++i) {
        if (items[i].isButton || abs(items[i].x) < 80 || tailCount >= 8)
            continue;
        bool32 rowHasButton = false;
        for (int32 j = 0; j < count; ++j) rowHasButton |= items[j].isButton && abs(items[j].y - items[i].y) <= 8;
        if (rowHasButton)
            continue;
        tail[tailCount++] = items[i];
        for (int32 j = i; j < count - 1; ++j) items[j] = items[j + 1];
        --count;
        --i;
    }

    int32 panelTop = 0;
    if (panel && count)
        panelTop = FROM_FIXED(panel->position.y - (panel->size.y >> 1) - control->startPos.y) - items[0].y;

    // rows
    int32 shift  = top + 52 + 92; // the heading moves from -92 to top + 52: a row at original y lands at y + shift
    int32 extra  = 0;
    int32 bottom = top;
    for (int32 r = 0; r < count;) {
        int32 rowY = items[r].y;
        int32 n    = 0;
        while (r + n < count && abs(items[r + n].y - rowY) <= 8) ++n;
        MobileMenuItem *row = &items[r];
        int32 nextY         = r + n < count ? items[r + n].y : rowY + MAX(row[0].h + 12, 24);
        int32 gap           = nextY - rowY;
        int32 y             = rowY + shift + extra;

        if (n == 1) {
            MobileMenuItem *item = row;
            int32 itemBottom     = y + item->h / 2;
            Entity *choices[8];
            int32 choiceCount = MobileMenu_Choices(item->entity, choices);
            if (choiceCount) { // label + value
                int32 cx    = FROM_FIXED(choices[0]->position.x - control->startPos.x);
                int32 cw    = MobileMenu_UIWidth(choices[0]) + MobileMenu_UIHeight(choices[0]); // (slanted ends)
                int32 bw    = item->w + item->h;
                int32 left  = MIN(item->x - bw / 2, cx - cw / 2);
                int32 right = MAX(item->x + bw / 2, cx + cw / 2);
                if (right - left <= fit) {
                    MobileMenu_MoveItem(control, item, item->x - (left + right) / 2, y);
                }
                else { // value under the label, the pair slanting right like the original rows
                    int32 dy = MAX(item->h, 16) + 4;
                    MobileMenu_MoveItem(control, item, -(W >> 1) + 8 + bw / 2, y);
                    int32 cdx = TO_FIXED((W >> 1) - 8 - cw / 2) - (choices[0]->position.x - control->startPos.x);
                    int32 cdy = TO_FIXED(dy);
                    for (int32 c = 0; c < choiceCount; ++c) MobileMenu_MoveBy(choices[c], cdx, cdy, true);
                    ((EntityUIButton *)item->entity)->firstChoicePos.x += cdx;
                    ((EntityUIButton *)item->entity)->firstChoicePos.y += cdy;
                    extra += dy;
                    itemBottom += dy;
                }
            }
            else {
                int32 x = MobileMenu_IsClass(item->entity, (Object *)UISlider) ? -69 : 0; // (its bar is to the right)
                MobileMenu_MoveItem(control, item, x, y);
            }
            bottom = MAX(bottom, itemBottom);
        }
        else {
            int32 pitch = 9999, itemW = 0, itemH = 0;
            for (int32 i = 1; i < n; ++i) pitch = MIN(pitch, row[i].x - row[i - 1].x);
            for (int32 i = 0; i < n; ++i) {
                itemW = MAX(itemW, row[i].w);
                itemH = MAX(itemH, row[i].h);
            }
            int32 perRow = n;
            while (perRow > 1 && (perRow - 1) * pitch + itemW > fit) --perRow;
            int32 chunks = (n + perRow - 1) / perRow;
            perRow       = (n + chunks - 1) / chunks;
            int32 rowH   = MIN(MAX(gap, itemH + 6), itemH + 16);
            for (int32 c = 0; c < chunks; ++c) {
                int32 first = c * perRow;
                int32 cnt   = MIN(perRow, n - first);
                for (int32 j = 0; j < cnt; ++j)
                    MobileMenu_MoveItem(control, &row[first + j], (2 * j - (cnt - 1)) * pitch / 2, y + c * rowH);
            }
            extra += (chunks - 1) * rowH;
            bottom = MAX(bottom, y + (chunks - 1) * rowH + itemH / 2);
        }
        r += n;
    }

    // side decorations under everything
    int32 y = bottom + 8;
    for (int32 t = 0; t < tailCount; ++t) {
        MobileMenu_MoveItem(control, &tail[t], 0, y + tail[t].h / 2);
        y += tail[t].h + 8;
        bottom = y;
    }

    // the blue option panel grows to hold the rows
    if (panel) {
        int32 pTop    = items[0].y + shift + panelTop;
        int32 pBottom = bottom + 30;
        int32 hgt     = MAX(pBottom - pTop, 136);
        panel->size.x       = TO_FIXED(W);
        panel->size.y       = TO_FIXED(hgt);
        panel->position.x   = control->startPos.x;
        panel->position.y   = control->startPos.y + TO_FIXED(pTop + hgt / 2);
        panel->startPos     = panel->position;
        panel->drawPosTop.x = panel->position.x - TO_FIXED((W >> 1) - 66);
        panel->drawPosTop.y = panel->position.y - TO_FIXED(hgt / 2 - 13);
        panel->drawPosBottom.x = panel->position.x + TO_FIXED((W >> 1) - (panel->botAlignRight ? 50 : 222));
        panel->drawPosBottom.y = panel->position.y + TO_FIXED(hgt / 2 - 11);
        bottom                 = pTop + hgt;
    }

    // camera: scroll when the menu is taller than the screen
    if (mmScrollCount >= MM_SCROLL_MAX) {
        MobileMenu_PlaceTop(control, NULL);
        return;
    }
    MobileMenuScroll *scroll = &mmScroll[mmScrollCount++];
    memset(scroll, 0, sizeof(*scroll));
    scroll->control = control;
    scroll->footerH = MobileMenu_PlaceTop(control, scroll);
    control->noClamp = true;
    scroll->min      = control->startPos.y;
    int32 end        = bottom + 8 + scroll->footerH;
    scroll->max      = control->startPos.y + (end > (H >> 1) ? TO_FIXED(end - (H >> 1)) : 0);
    control->position.y  = scroll->min;
    control->targetPos.y = scroll->min;
}

// The menus sit on a grid 512 wide and 256 tall in the scene. A portrait screen is taller than 256, and the
// lists grow downwards, so every row of menus is moved far apart (with everything inside each menu's area).
#define MM_ROW_SPREAD (2048)
static void MobileMenu_Spread(void)
{
    EntityUIControl *controls[64];
    int32 offsets[64];
    int32 count = 0;
    foreach_all(UIControl, control)
    {
        if (count < 64) {
            controls[count] = control;
            offsets[count]  = TO_FIXED(MM_ROW_SPREAD * ((FROM_FIXED(control->startPos.y) + 128) / 256));
            ++count;
        }
    }

    for (int32 e = RESERVE_ENTITY_COUNT; e < ENTITY_COUNT - TEMPENTITY_COUNT; ++e) {
        Entity *entity = RSDK_GET_ENTITY_GEN(e);
        if (!entity->classID || entity->classID == UIControl->classID)
            continue;
        for (int32 c = 0; c < count; ++c) {
            EntityUIControl *control = controls[c];
            if (abs(entity->position.x - control->startPos.x) <= (control->size.x >> 1)
                && abs(entity->position.y - control->startPos.y) <= (control->size.y >> 1)) {
                entity->position.y += offsets[c];
                if (entity->classID == UIHeading->classID)
                    ((EntityUIHeading *)entity)->startPos.y += offsets[c];
                else if (entity->classID == UIButtonPrompt->classID)
                    ((EntityUIButtonPrompt *)entity)->startPos.y += offsets[c];
                break;
            }
        }
    }

    for (int32 c = 0; c < count; ++c) {
        controls[c]->startPos.y += offsets[c];
        controls[c]->position.y += offsets[c];
        controls[c]->targetPos.y += offsets[c];
    }
}

void MobileMenu_Layout(void)
{
    memset(mmSetup, 0, sizeof(mmSetup)); // read again from the saves
    mmLabelCount  = 0;                   // strings live in the scene's storage
    mmScrollCount = 0;
    mmTouchScroll = NULL;
    mmEditSlot    = NULL;
    if (!MobileMenu_IsPortrait())
        return;

    MobileMenu_Spread();

    EntityUIControl *control;
    mmConfirmPromptID = -1;
    if ((control = MobileMenu_FindControl("Main Menu"))) {
        for (int32 p = 0; p < control->promptCount; ++p) {
            if (control->prompts[p]->buttonID == 0)
                mmConfirmPromptID = control->prompts[p]->promptID;
        }
        MobileMenu_LayoutMainMenu(control);
    }
    if ((control = MobileMenu_FindControl("Save Select")))
        MobileMenu_LayoutSaveSelect(control);
    if ((control = MobileMenu_FindControl("Encore Mode")))
        MobileMenu_LayoutSaveSelect(control);

    // the save menus' delete prompts are found by position when the menus are set up; the portrait layout moves
    // them into the footer, so look them up from the menus' own prompt lists (a NULL one crashed on return
    // from a stage)
#if MANIA_USE_PLUS
    EntityUIControl *saveMenus[2] = { ManiaModeMenu->saveSelectMenu, ManiaModeMenu->encoreSaveSelect };
    for (int32 m = 0; m < 2; ++m) {
        EntityUIControl *menu = saveMenus[m];
        for (int32 p = 0; menu && p < menu->promptCount; ++p) {
            if (menu->prompts[p] && menu->prompts[p]->buttonID == 2) {
                if (m == 0 && !ManiaModeMenu->delSavePrompt)
                    ManiaModeMenu->delSavePrompt = menu->prompts[p];
                if (m == 1 && !ManiaModeMenu->delSavePrompt_Encore)
                    ManiaModeMenu->delSavePrompt_Encore = menu->prompts[p];
            }
        }
    }
#endif

    // the rest: reflowed (menus with their own moving parts keep their layout, only heading and prompts move)
    foreach_all(UIControl, other)
    {
        char name[0x40];
        RSDK.GetCString(name, &other->tag);
        if (!strcmp(name, "Main Menu") || !strcmp(name, "Save Select") || !strcmp(name, "Encore Mode"))
            continue;
        if (!strcmp(name, "Leaderboards") || !strcmp(name, "Replays") || !strncmp(name, "Controls ", 9) && strcmp(name, "Controls KB")
            && strcmp(name, "Controls WIN")) {
            MobileMenu_PlaceTop(other, NULL);
            continue;
        }
        MobileMenu_LayoutGeneric(other);
    }
#ifdef SMDBG_MENU
    MobileMenu_Dump();
#endif
}

static MobileMenuScroll *MobileMenu_ScrollOf(Entity *control)
{
    for (int32 i = 0; i < mmScrollCount; ++i) {
        if ((Entity *)mmScroll[i].control == control)
            return &mmScroll[i];
    }
    return NULL;
}

// every frame, before the menu objects update: drag scrolling and the pinned header
void MobileMenu_Update(void)
{
    if (!mmScrollCount || !MobileMenu_IsPortrait())
        return;

    MobileMenuScroll *scroll = NULL;
    for (int32 i = 0; i < mmScrollCount; ++i) {
        EntityUIControl *c = mmScroll[i].control;
        if (c->active == ACTIVE_ALWAYS && c->state == UIControl_ProcessInputs && !c->dialogHasFocus)
            scroll = &mmScroll[i];
    }

    if (TouchInfo->count && TouchInfo->x[0] >= 0.0f) {
        mmLastTX = TouchInfo->x[0] * ScreenInfo->size.x;
        mmLastTY = TouchInfo->y[0] * ScreenInfo->size.y;
    }
    if (scroll && TouchInfo->count) {
        EntityUIControl *control = scroll->control;
        float y                  = TouchInfo->y[0] * ScreenInfo->size.y;
        if (!mmTouching || mmTouchScroll != scroll) {
            mmTouching    = true;
            mmDragging    = false;
            mmHoldFrames  = 0;
            mmHoldFired   = false;
            mmTouchScroll = scroll;
            mmTouchY0     = y;
            mmTouchYLast  = y;
            mmScrollY0    = control->position.y;
            mmFling       = 0;
        }
        else if (!mmDragging && (y - mmTouchY0 > MM_DRAG_START || mmTouchY0 - y > MM_DRAG_START)) {
            mmDragging = true;
        }

        if (mmDragging) {
            mmFling      = -(int32)((y - mmTouchYLast) * 65536.0f);
            mmTouchYLast = y;
            int32 pos    = mmScrollY0 - (int32)((y - mmTouchY0) * 65536.0f);
            if (pos < scroll->min)
                pos = scroll->min;
            if (pos > scroll->max)
                pos = scroll->max;
            control->position.y  = pos;
            control->targetPos.y = pos;
            // the finger is scrolling, not pressing: keep it away from the buttons
            for (int32 t = 0; t < TouchInfo->count; ++t) TouchInfo->x[t] = -1.0f;
        }
        else if (!mmHoldFired && ++mmHoldFrames >= MM_LONGPRESS) {
            // long press on a saved card: in or out of edit mode
            EntityUISaveSlot *slot = MobileMenu_SavedCardAt(TouchInfo->x[0] * ScreenInfo->size.x, y);
            if (slot) {
                mmHoldFired = true;
                mmEditSlot  = mmEditSlot == slot ? NULL : slot;
                RSDK.PlaySfx(UIWidgets->sfxWoosh, false, 255);
            }
        }
        if (mmHoldFired) // the press was the long press: no tap when the finger lifts
            for (int32 t = 0; t < TouchInfo->count; ++t) TouchInfo->x[t] = -1.0f;
    }
    else {
        mmTouching   = false;
        mmDragging   = false;
        mmHoldFrames = 0;
        mmHoldFired  = false;
        if (mmFling && scroll && scroll == mmTouchScroll) { // glide on after a flick, slowing down
            EntityUIControl *control = scroll->control;
            control->position.y += mmFling;
            control->targetPos.y = control->position.y;
            mmFling              = mmFling * 7 / 8;
            if (abs(mmFling) < 0x4000)
                mmFling = 0;
        }
        else {
            mmFling = 0;
        }
    }

    for (int32 i = 0; i < mmScrollCount; ++i) {
        MobileMenuScroll *s     = &mmScroll[i];
        EntityUIControl *control = s->control;
        control->position.x  = control->startPos.x; // portrait menus never pan sideways
        control->targetPos.x = control->startPos.x;
        if (control->targetPos.y < s->min)
            control->targetPos.y = s->min;
        if (control->targetPos.y > s->max)
            control->targetPos.y = s->max;
        if (control->position.y < s->min) {
            control->position.y = control->targetPos.y = s->min;
            if (s == mmTouchScroll)
                mmFling = 0;
        }
        if (control->position.y > s->max) {
            control->position.y = control->targetPos.y = s->max;
            if (s == mmTouchScroll)
                mmFling = 0;
        }
        for (int32 p = 0; p < s->pinnedCount; ++p) s->pinned[p]->position.y = control->position.y + s->pinnedY[p];
    }
}

static EntityUISaveSlot *MobileMenu_SavedCardAt(float sx, float sy)
{
    int32 x = TO_FIXED(ScreenInfo->position.x) + (int32)(sx * 65536.0f);
    int32 y = TO_FIXED(ScreenInfo->position.y) + (int32)(sy * 65536.0f);
    if (sy < MM_HEADER_H)
        return NULL;
    foreach_active(UISaveSlot, slot)
    {
        EntityUIControl *control = (EntityUIControl *)slot->parent;
        if (!control || control->active != ACTIVE_ALWAYS || slot->type != UISAVESLOT_REGULAR || slot->isNewSave)
            continue;
        if (abs(slot->position.x - x) < TO_FIXED(MM_CARD_W / 2) && abs(slot->position.y - y) < TO_FIXED(MobileMenu_CardH(slot) / 2))
            return slot;
    }
    return NULL;
}

// ---- save slot card, wide (portrait) ------------------------------------------------------------------------------
// picture on the left, players / lives / emeralds on the right; same sprites as the tall card

static void MobileMenu_SetTouch(EntityUISaveSlot *slot, int32 i, int32 x, int32 y, int32 w, int32 h, void (*cb)(void))
{
    slot->touchPosSizeM[i].x   = TO_FIXED(w);
    slot->touchPosSizeM[i].y   = TO_FIXED(h);
    slot->touchPosOffsetM[i].x = TO_FIXED(x);
    slot->touchPosOffsetM[i].y = TO_FIXED(y);
    if (cb)
        slot->touchPosCallbacks[i] = cb;
}

static void MobileMenu_SaveSlotTouchAreas(EntityUISaveSlot *slot)
{

    int32 total = MobileMenu_CardH(slot);
    int32 h     = MobileMenu_BodyH(slot);
    int32 by    = -(total - h) / 2; // card body centre (the setup strip sits under it)
    MobileMenu_SetTouch(slot, 0, 0, 0, MM_CARD_W, total, NULL);

    int32 rx = MM_CARD_W / 2 - 68;  // right column centre
    int32 px = -MM_CARD_W / 2 + 48; // picture centre

    if (MobileMenu_HasSetupUI(slot)) {
        // Mania card (#37): the character column cycles the lead (new games), the strip's two pills the buddy and
        // the swap style; the rest of the card starts the game (the smallest touched area wins)
        int32 pillW = (MM_CARD_W - 18) / 2;
        int32 sy    = total / 2 - 13;
        bool32 editing  = MobileMenu_IsEditing(slot);
        bool32 pickLead = slot->isNewSave || slot->type == UISAVESLOT_NOSAVE;
        bool32 zones    = slot->touchPosCount >= 3 && slot->touchPosCallbacks[1] == UISaveSlot_NextZone;
        int32 i         = 1;
        if (editing) // edit mode: the card body no longer starts the game (MobileMenu_EditTap)
            MobileMenu_SetTouch(slot, 0, 0, 0, MM_CARD_W, total, MobileMenu_EditTap);
        else if (pickLead)
            MobileMenu_SetTouch(slot, i++, MM_CARD_W / 4 - 4, by, MM_CARD_W / 2 + 8, h - 4, MobileMenu_NextLead);
        else if (zones) // finished game: the picture picks the zone to replay
            MobileMenu_SetTouch(slot, i++, px, by, 90, h - 4, UISaveSlot_NextZone);
        MobileMenu_SetTouch(slot, i++, -(pillW >> 1) - 3, sy, pillW + 4, 20, MobileMenu_NextBuddy);
        MobileMenu_SetTouch(slot, i++, (pillW >> 1) + 3, sy, pillW + 4, 20, MobileMenu_NextSwap);
        slot->touchPosCount = i;
        return;
    }

    if (slot->touchPosCount >= 3 && slot->touchPosCallbacks[1] == UISaveSlot_NextCharacter) {
        // the whole character column cycles the character (the smallest touched area wins over the card,
        // so the rest of the card still starts the game); the "previous" area is switched off
        MobileMenu_SetTouch(slot, 1, MM_CARD_W / 4 - 4, 0, MM_CARD_W / 2 + 8, h - 4, NULL);
        MobileMenu_SetTouch(slot, 2, 0, 0, 0, 0, NULL);
    }
    else if (slot->touchPosCount >= 3) {
        bool32 zone = slot->touchPosCallbacks[1] == UISaveSlot_NextZone;
        int32 x     = zone ? px : rx;
        int32 dy    = slot->type == UISAVESLOT_NOSAVE ? 18 : 26;
        for (int32 i = 1; i <= 2; ++i)
            MobileMenu_SetTouch(slot, i, x, i == 1 ? -dy : dy, 40, dy + 4, NULL);
    }
}

// ---- landscape (#37) ------------------------------------------------------------------------------------------
// The stock tall cards stay as they are; the play setup shows as two rows (BUDDY, SWAP) under the card, or inside
// its foot when the screen is too short for that. The lead is the stock character arrows (Mania cards) or a tap on
// the characters (Encore cards under Mania rules).
#define ML_ROW_W (92)
#define ML_ROW_H (12)

static bool32 MobileMenu_LandscapeUI(EntityUISaveSlot *slot)
{
    return !MobileMenu_IsPortrait() && (slot->type == UISAVESLOT_REGULAR || slot->type == UISAVESLOT_NOSAVE);
}

// centre of setup row 0 (buddy) or 1 (swap), in px from the card centre
static int32 MobileMenu_LandscapeRowY(EntityUISaveSlot *slot, int32 row)
{
    int32 half   = slot->type == UISAVESLOT_NOSAVE ? 34 : 82; // card outline half height
    int32 bottom = half + 3;                                   // and its drop shadow
    int32 cardY  = FROM_FIXED(slot->position.y) - ScreenInfo->position.y;
    if (ScreenInfo->size.y - (cardY + bottom) >= 2 * ML_ROW_H + 3)
        return bottom + 2 + ML_ROW_H / 2 + row * (ML_ROW_H + 1);
    return half - 2 - ML_ROW_H / 2 - (1 - row) * (ML_ROW_H + 1); // inside the foot of the card
}

void MobileMenu_DrawLandscapeSetup(void *entity)
{
    EntityUISaveSlot *slot = (EntityUISaveSlot *)entity;
    if (!MobileMenu_LandscapeUI(slot))
        return;
    MobileMenuSetup *setup  = MobileMenu_SetupOf(slot);
    static const char *shortNames[] = { "SONIC", "TAILS", "KNUX", "MIGHTY", "RAY" };
    static const char *swaps[]      = { "NONE", "FREE", "ENCORE" };
    char text[24];
    for (int32 r = 0; r < 2; ++r) {
        int32 cy = slot->position.y + TO_FIXED(MobileMenu_LandscapeRowY(slot, r));
        RSDK.DrawRect(slot->position.x - TO_FIXED(ML_ROW_W / 2), cy - TO_FIXED(ML_ROW_H / 2), TO_FIXED(ML_ROW_W), TO_FIXED(ML_ROW_H), 0x000000, 0xFF,
                      INK_NONE, false);
        if (r == 0 && MobileMenu_CharsLocked(slot, setup))
            snprintf(text, sizeof(text), "BUDDY: STORY");
        else if (r == 0)
            snprintf(text, sizeof(text), "BUDDY: %s", setup->buddy ? shortNames[MobileMenu_CharIndex(setup->buddy)] : "NONE");
        else
            snprintf(text, sizeof(text), "SWAP: %s", swaps[setup->swap <= SWAPSTYLE_ENCORE ? setup->swap : 0]);
        MobileMenu_DrawLabel(text, slot->position.x, cy);
    }
}

bool32 MobileMenu_DrawLandscapePlayers(void *entity, int32 x, int32 y)
{
    static bool32 drawing; // MobileMenu_DrawSetupPlayers draws the stock icons itself for some cards
    EntityUISaveSlot *slot = (EntityUISaveSlot *)entity;
    if (drawing || !MobileMenu_LandscapeUI(slot))
        return false;
    drawing       = true;
    bool32 drawn  = MobileMenu_DrawSetupPlayers(slot, x, y);
    drawing       = false;
    return drawn;
}

// the stock arrows set the card's frame (0 = Sonic & Tails, 1..5 = one character): the setup follows
void MobileMenu_LeadFromFrame(void *entity)
{
    EntityUISaveSlot *slot = (EntityUISaveSlot *)entity;
    if (slot->encoreMode)
        return;
    MobileMenuSetup *setup = MobileMenu_SetupOf(slot);
    int32 frame            = slot->frameID >= 0 && slot->frameID <= 5 ? slot->frameID : 0;
    bool32 wasPair         = setup->lead == ID_SONIC && setup->buddy == ID_TAILS;
    setup->lead            = frame ? mmCharIDs[frame - 1] : ID_SONIC;
    if (!frame)
        setup->buddy = ID_TAILS;
    else if (wasPair || setup->buddy == setup->lead)
        setup->buddy = ID_NONE; // "Sonic & Tails" -> "Sonic" alone, as the stock card means it
    if (!setup->buddy && MobileMenu_SwapNeedsBuddy(slot, setup->swap))
        setup->swap = SWAPSTYLE_NONE;
}

static void MobileMenu_LandscapeTouch(EntityUISaveSlot *slot)
{
    MobileMenuSetup *setup = MobileMenu_SetupOf(slot);
    bool32 nosave          = slot->type == UISAVESLOT_NOSAVE;
    bool32 fresh           = nosave || slot->isNewSave;
    int32 iconY            = nosave ? 0 : 32; // where the stock card draws the characters

    // area 1: the characters (new games) or the zone picture (finished games); the rest of the card starts the game
    if (slot->touchPosCount >= 3 && slot->touchPosCallbacks[1] == UISaveSlot_NextZone)
        MobileMenu_SetTouch(slot, 1, 0, -48, 88, 60, NULL);
    else if (fresh && !slot->encoreMode)
        MobileMenu_SetTouch(slot, 1, 0, iconY, 72, 48, UISaveSlot_NextCharacter);
    else if (fresh && !MobileMenu_CharsLocked(slot, setup))
        MobileMenu_SetTouch(slot, 1, 0, iconY, 72, 48, MobileMenu_NextLead);
    else
        MobileMenu_SetTouch(slot, 1, 0, 0, 0, 0, StateMachine_None);
    MobileMenu_SetTouch(slot, 2, 0, MobileMenu_LandscapeRowY(slot, 0), ML_ROW_W, ML_ROW_H + 1, MobileMenu_NextBuddy);
    MobileMenu_SetTouch(slot, 3, 0, MobileMenu_LandscapeRowY(slot, 1), ML_ROW_W, ML_ROW_H + 1, MobileMenu_NextSwap);
    slot->touchPosCount = 4;
}

void MobileMenu_SaveSlotTouch(void *entity)
{
    EntityUISaveSlot *slot = (EntityUISaveSlot *)entity;
    if (!MobileMenu_IsPortrait()) {
        if (MobileMenu_LandscapeUI(slot))
            MobileMenu_LandscapeTouch(slot);
        return;
    }

    MobileMenu_SaveSlotTouchAreas(slot);

    // a card scrolled under the pinned heading or the prompt footer is cut off there: so are its touch areas, so a
    // tap on a prompt (X DELETE, Y GAME OPTS.) does not also press the card behind it
    MobileMenuScroll *scroll = MobileMenu_ScrollOf(slot->parent);
    int32 top                = ScreenInfo->position.y + MM_HEADER_H;
    int32 bottom             = ScreenInfo->position.y + ScreenInfo->size.y - (scroll ? scroll->footerH : 0);
    for (int32 i = 0; i < slot->touchPosCount; ++i) {
        int32 cy = FROM_FIXED(slot->position.y + slot->touchPosOffsetM[i].y);
        int32 h  = FROM_FIXED(slot->touchPosSizeM[i].y);
        int32 t  = MAX(cy - h / 2, top);
        int32 b  = MIN(cy + h / 2, bottom);
        if (b <= t) {
            slot->touchPosSizeM[i].x = slot->touchPosSizeM[i].y = 0;
        }
        else {
            slot->touchPosSizeM[i].y   = TO_FIXED(b - t);
            slot->touchPosOffsetM[i].y = TO_FIXED((t + b) / 2) - slot->position.y;
        }
    }
}

bool32 MobileMenu_DrawSaveSlot(void *entity)
{
    EntityUISaveSlot *self = (EntityUISaveSlot *)entity;
    if (!MobileMenu_IsPortrait())
        return false;

    int32 x = self->position.x;
    int32 y = self->position.y;

    // cards scroll under the pinned heading: cut them off below it
    MobileMenuScroll *scroll = MobileMenu_ScrollOf(self->parent);
    int32 footerH            = scroll ? scroll->footerH : 0;
    RSDK.SetClipBounds(SceneInfo->currentScreenID, 0, MM_HEADER_H, ScreenInfo->size.x, ScreenInfo->size.y - footerH);
    MobileMenu_DrawSaveSlotCard(self, x, y);
    RSDK.SetClipBounds(SceneInfo->currentScreenID, 0, 0, ScreenInfo->size.x, ScreenInfo->size.y);
    RSDK.DrawCircle(ScreenInfo->center.x, ScreenInfo->center.y, self->fxRadius, 0x000000, self->alpha, INK_ALPHA, true);
    return true;
}

static void MobileMenu_DrawSaveSlotCard(EntityUISaveSlot *self, int32 x, int32 y)
{
    Vector2 drawPos;
    int32 w  = MM_CARD_W;
    int32 h  = MobileMenu_CardH(self);
    int32 px = x + TO_FIXED(-w / 2 + 48); // picture centre
    int32 rx = x + TO_FIXED(w / 2 - 68);  // right column centre

    RSDK.DrawRect(x - TO_FIXED(w / 2 - 3), y - TO_FIXED(h / 2 - 3), TO_FIXED(w), TO_FIXED(h), 0xFFFFFF, 127, INK_BLEND, false);
    UIWidgets_DrawRectOutline_Blended(x + TO_FIXED(3), y + TO_FIXED(3), w, h);
    if (self->isSelected || MobileMenu_IsEditing(self))
        UIWidgets_DrawRectOutline_Flash(x, y, w, h);
    else
        UIWidgets_DrawRectOutline_Black(x, y, w, h);

    // Mania card (#37): setup strip at the bottom, the card's contents above it
    bool32 setupUI = MobileMenu_HasSetupUI(self);
    if (setupUI) {
        MobileMenu_DrawSetupStrip(self, x, y + TO_FIXED(h / 2 - 13), w);
        y -= TO_FIXED(MM_STRIP_H / 2);
    }

    if (self->type == UISAVESLOT_NOSAVE) {
        self->uiAnimator.frameID = 1;
        drawPos.x                = px;
        drawPos.y                = y;
        RSDK.DrawSprite(&self->uiAnimator, &drawPos, false);
        RSDK.DrawSprite(&self->zoneNameAnimator, &drawPos, false);
        if (!setupUI || !MobileMenu_DrawSetupPlayers(self, rx, y))
            UISaveSlot_DrawPlayerIcons(rx, y);
        if (!self->encoreMode && !setupUI)
            UIWidgets_DrawUpDownArrows(rx, y, 36);
        return;
    }

    // picture: zone (saved game) or NEW
    self->uiAnimator.frameID = 0;
    drawPos.x                = px;
    drawPos.y                = y;
    RSDK.DrawSprite(&self->uiAnimator, &drawPos, false);
    if (self->isNewSave || self->saveZoneID == 0xFF) {
        RSDK.DrawSprite(&self->iconBGAnimator, &drawPos, false);
        RSDK.DrawSprite(&self->saveStatusAnimator, &drawPos, false);
    }
    else if (self->saveZoneID <= ZONE_COUNT_SAVEFILE) {
        SpriteFrame *frame = RSDK.GetFrame(UISaveSlot->aniFrames, 5, self->saveZoneID);
        frame->pivotX      = -43;
        frame->width       = 86;
        frame->sprX        = 0;
        RSDK.DrawSprite(&self->zoneIconAnimator, &drawPos, false);
        RSDK.DrawSprite(&self->zoneNameAnimator, &drawPos, false);
    }

    if (self->isNewSave) {
        if (!setupUI || !MobileMenu_DrawSetupPlayers(self, rx, y))
            UISaveSlot_DrawPlayerIcons(rx, y);
        if (!self->encoreMode && !setupUI)
            UIWidgets_DrawUpDownArrows(rx, y, 52);
    }
    else {
        if (!setupUI || !MobileMenu_DrawSetupPlayers(self, rx, y - TO_FIXED(14)))
            UISaveSlot_DrawPlayerIcons(rx, y - TO_FIXED(14));
        UISaveSlot_DrawPlayerInfo(rx, y + TO_FIXED(12));

        RSDK.DrawRect(rx - TO_FIXED(45), y + TO_FIXED(20), TO_FIXED(90), TO_FIXED(16), 0x000000, 0xFF, INK_NONE, false);
        drawPos.x = rx - TO_FIXED(36);
        drawPos.y = y + TO_FIXED(28);
        for (int32 i = 0; i < 7; ++i) {
            self->emeraldsAnimator.frameID = ((1 << i) & self->saveEmeralds) ? i : 7;
            RSDK.DrawSprite(&self->emeraldsAnimator, &drawPos, false);
            drawPos.x += TO_FIXED(12);
        }

        if (MobileMenu_IsEditing(self)) {
            // edit mode: the picture is the DELETE button, the card flashes
            RSDK.DrawRect(px - TO_FIXED(40), y - TO_FIXED(10), TO_FIXED(80), TO_FIXED(20), 0xC01818, 0xFF, INK_NONE, false);
            MobileMenu_DrawLabel("DELETE", px, y);
            MobileMenu_DrawLabel("TAP CARD: DONE", rx, y - TO_FIXED(36));
        }
        else if (self->listID == 1) // finished game: pick the zone to replay
            UIWidgets_DrawUpDownArrows(px, y, 40);
    }

}

#ifdef SMDBG_MENU
// test builds: every menu item's position on the screen (game pixels from the top left) when its menu is shown
void MobileMenu_Dump(void)
{
    foreach_all(UIControl, control)
    {
        char tag[0x40];
        RSDK.GetCString(tag, &control->tag);
        int32 sx = control->startPos.x - TO_FIXED(ScreenInfo->size.x >> 1);
        int32 sy = control->startPos.y - TO_FIXED(ScreenInfo->size.y >> 1);
        printf("MMDBG control [%s] buttons=%d\n", tag, control->buttonCount);
        for (int32 b = 0; b < control->buttonCount; ++b) {
            Entity *e = (Entity *)control->buttons[b];
            if (e)
                printf("MMDBG   %d class=%d screen=%d,%d\n", b, e->classID, FROM_FIXED(e->position.x - sx), FROM_FIXED(e->position.y - sy));
        }
        for (int32 i = RESERVE_ENTITY_COUNT; i < ENTITY_COUNT - TEMPENTITY_COUNT; ++i) {
            Entity *e = RSDK_GET_ENTITY_GEN(i);
            if (e->classID && abs(e->position.x - control->startPos.x) <= TO_FIXED(240) && abs(e->position.y - control->startPos.y) <= TO_FIXED(400))
                printf("MMDBG     ent slot=%d class=%d screen=%d,%d vis=%d\n", i, e->classID, FROM_FIXED(e->position.x - sx), FROM_FIXED(e->position.y - sy), e->visible);
        }
    }
}
#endif
