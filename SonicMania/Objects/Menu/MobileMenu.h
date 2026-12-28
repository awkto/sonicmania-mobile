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
#ifdef SMDBG_MENU
void MobileMenu_Dump(void);
#endif

#endif //! OBJ_MOBILEMENU_H
