#ifndef OBJ_TESTAIDS_H
#define OBJ_TESTAIDS_H

#include "Game.h"

// sonicmania-mobile: test aids for the boss zoom latch, see TestAids.c
#if SM_TEST_AIDS
void TestAids_InitGlobals(GlobalVariables *vars);
void TestAids_Tick(void);
#endif

#endif //! OBJ_TESTAIDS_H
