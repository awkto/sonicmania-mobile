// SPDX-License-Identifier: MIT
// sonicmania-mobile: portrait touch layout for the menu scene.
// When the shell runs the menu scene on a portrait screen (engine SM_SetMenuScreen: narrow and tall), the menus
// placed for a 424x240 screen are rearranged into a single column that fits it: the same objects and art, so they
// look the same and keep working, and taps drive them through the game's own touch handling. Long lists (the save
// slots) scroll by dragging; a drag never presses a button.
#include "Game.h"

#define MM_CARD_W     (232) // save slot card in portrait: one wide card per row
#define MM_CARD_H     (80)
#define MM_NOSAVE_H   (56)
#define MM_CARD_GAP   (10)
#define MM_DRAG_START (6) // pixels a finger moves before a touch counts as a drag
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
#define MM_SCROLL_MAX (4)
static MobileMenuScroll mmScroll[MM_SCROLL_MAX];
static int32 mmScrollCount;
static MobileMenuScroll *mmTouchScroll; // the menu the current touch started in

static bool32 mmTouching, mmDragging;
static float mmTouchY0, mmTouchYLast;
static int32 mmScrollY0;
static int32 mmFling; // scroll speed after the finger lets go (16.16 per frame)

bool32 MobileMenu_IsPortrait(void) { return ScreenInfo->size.y > ScreenInfo->size.x; }
static void MobileMenu_DrawSaveSlotCard(EntityUISaveSlot *self, int32 x, int32 y);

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
        if (prompt->buttonID == 0) { // (its own update turns it visible again: park it off screen)
            MobileMenu_Place((Entity *)prompt, control, -0x4000, 0); // far left of every menu
            prompt->startPos      = prompt->position;
            prompt->headingAnchor = UIBUTTONPROMPT_ANCHOR_NONE;
            continue;
        }
        if (prompt->buttonID != 1) {
            x = footer++ ? 12 : -hw + 14;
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
            int32 h = slot->type == UISAVESLOT_NOSAVE ? MM_NOSAVE_H : MM_CARD_H;
            MobileMenu_Place((Entity *)slot, control, 0, y + (h >> 1));
            slot->updateRange.y = TO_FIXED(MM_CARD_H);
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
    mmScrollCount = 0;
    mmTouchScroll = NULL;
    if (!MobileMenu_IsPortrait())
        return;

    MobileMenu_Spread();

    EntityUIControl *control;
    if ((control = MobileMenu_FindControl("Main Menu")))
        MobileMenu_LayoutMainMenu(control);
    if ((control = MobileMenu_FindControl("Save Select")))
        MobileMenu_LayoutSaveSelect(control);
    if ((control = MobileMenu_FindControl("Encore Mode")))
        MobileMenu_LayoutSaveSelect(control);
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

    if (scroll && TouchInfo->count) {
        EntityUIControl *control = scroll->control;
        float y                  = TouchInfo->y[0] * ScreenInfo->size.y;
        if (!mmTouching || mmTouchScroll != scroll) {
            mmTouching    = true;
            mmDragging    = false;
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
    }
    else {
        mmTouching = false;
        mmDragging = false;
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

// ---- save slot card, wide (portrait) ------------------------------------------------------------------------------
// picture on the left, players / lives / emeralds on the right; same sprites as the tall card

void MobileMenu_SaveSlotTouch(void *entity)
{
    EntityUISaveSlot *slot = (EntityUISaveSlot *)entity;
    if (!MobileMenu_IsPortrait())
        return;

    int32 h = slot->type == UISAVESLOT_NOSAVE ? MM_NOSAVE_H : MM_CARD_H;
    slot->touchPosSizeM[0].x   = TO_FIXED(MM_CARD_W);
    slot->touchPosSizeM[0].y   = TO_FIXED(h);
    slot->touchPosOffsetM[0].x = 0;
    slot->touchPosOffsetM[0].y = 0;

    int32 rx = MM_CARD_W / 2 - 68; // right column centre
    int32 px = -MM_CARD_W / 2 + 48; // picture centre
    if (slot->touchPosCount >= 3) {
        bool32 zone = slot->touchPosCallbacks[1] == UISaveSlot_NextZone;
        int32 x     = zone ? px : rx;
        int32 dy    = slot->type == UISAVESLOT_NOSAVE ? 18 : 26;
        for (int32 i = 1; i <= 2; ++i) {
            slot->touchPosSizeM[i].x   = TO_FIXED(40);
            slot->touchPosSizeM[i].y   = TO_FIXED(dy + 4);
            slot->touchPosOffsetM[i].x = TO_FIXED(x);
            slot->touchPosOffsetM[i].y = TO_FIXED(i == 1 ? -dy : dy);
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
    int32 h  = self->type == UISAVESLOT_NOSAVE ? MM_NOSAVE_H : MM_CARD_H;
    int32 px = x + TO_FIXED(-w / 2 + 48); // picture centre
    int32 rx = x + TO_FIXED(w / 2 - 68);  // right column centre

    RSDK.DrawRect(x - TO_FIXED(w / 2 - 3), y - TO_FIXED(h / 2 - 3), TO_FIXED(w), TO_FIXED(h), 0xFFFFFF, 127, INK_BLEND, false);
    UIWidgets_DrawRectOutline_Blended(x + TO_FIXED(3), y + TO_FIXED(3), w, h);
    if (self->isSelected)
        UIWidgets_DrawRectOutline_Flash(x, y, w, h);
    else
        UIWidgets_DrawRectOutline_Black(x, y, w, h);

    if (self->type == UISAVESLOT_NOSAVE) {
        self->uiAnimator.frameID = 1;
        drawPos.x                = px;
        drawPos.y                = y;
        RSDK.DrawSprite(&self->uiAnimator, &drawPos, false);
        RSDK.DrawSprite(&self->zoneNameAnimator, &drawPos, false);
        UISaveSlot_DrawPlayerIcons(rx, y);
        if (!self->encoreMode)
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
        UISaveSlot_DrawPlayerIcons(rx, y);
        if (!self->encoreMode)
            UIWidgets_DrawUpDownArrows(rx, y, 52);
    }
    else {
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

        if (self->listID == 1) // finished game: pick the zone to replay
            UIWidgets_DrawUpDownArrows(px, y, 40);
    }

}

#ifdef SMDBG_MENU
void MobileMenu_Dump(void)
{
    foreach_all(UIControl, control)
    {
        char tag[0x40];
        RSDK.GetCString(tag, &control->tag);
        printf("MMDBG control [%s] pos=%d,%d size=%d,%d buttons=%d rows=%d cols=%d\n", tag, control->position.x >> 16, control->position.y >> 16,
               control->size.x >> 16, control->size.y >> 16, control->buttonCount, control->rowCount, control->columnCount);
    }
}
#endif
