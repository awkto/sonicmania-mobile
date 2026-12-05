// SPDX-License-Identifier: MIT
// sonicmania-mobile: portrait touch layout for the menu scene (see MobileMenu.c)
#ifndef OBJ_MOBILEMENU_H
#define OBJ_MOBILEMENU_H

#include "Game.h"

bool32 MobileMenu_IsPortrait(void);
void MobileMenu_Layout(void);
void MobileMenu_Update(void);
// UISaveSlot hooks (entity = EntityUISaveSlot): wide card touch areas and drawing in portrait
void MobileMenu_SaveSlotTouch(void *entity);
bool32 MobileMenu_DrawSaveSlot(void *entity);
// play setup (#37): written into the save when a story game starts from the slot
void MobileMenu_StoreSetup(void *entity, void *saveRAM); // saveRAM: SaveRAM *
bool32 MobileMenu_IsManiaRules(void *entity);          // an Encore slot set to swap NONE / FREE
// landscape (#37): the stock tall cards get the setup as two rows under them
void MobileMenu_DrawLandscapeSetup(void *entity);
bool32 MobileMenu_DrawLandscapePlayers(void *entity, int32 x, int32 y); // true: drawn (lead + buddy), skip the stock icons
void MobileMenu_LeadFromFrame(void *entity);                             // the stock character arrows changed the card
#ifdef SMDBG_MENU
void MobileMenu_Dump(void);
#endif

#endif //! OBJ_MOBILEMENU_H
