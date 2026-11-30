// SPDX-License-Identifier: MIT
using namespace RSDK;

// ---------------------------------------------------------------------------------------------------------
// sonicmania-mobile: on-screen touch pad (see TouchPadInputDevice.hpp)
// ---------------------------------------------------------------------------------------------------------
volatile int32 RSDK::SKU::touchPadMask = 0;

void RSDK::SKU::InputDeviceTouchPad::UpdateInput()
{
    this->prevButtonMask = this->buttonMask;
    this->buttonMask     = touchPadMask;

    int32 changedButtons = ~this->prevButtonMask & (this->prevButtonMask ^ this->buttonMask);

    // A tap on the touch menus or the title (portrait touch shells only: smMenuActive) is not a button press,
    // but it is this player's input: count it as this device's, so "the device that started the game" (player 1)
    // is the touch pad and not an idle keyboard. Otherwise the touch pad is left free and player 2 (Tails) takes it.
    bool32 tapped = smMenuActive && touchInfo.count && !this->prevTouch;
    this->prevTouch = touchInfo.count;
    if (tapped)
        changedButtons |= TOUCHPAD_A;

    if (changedButtons)
        this->inactiveTimer[0] = 0;
    else
        ++this->inactiveTimer[0];

    if (changedButtons & (TOUCHPAD_A | TOUCHPAD_START))
        this->inactiveTimer[1] = 0;
    else
        ++this->inactiveTimer[1];

    this->anyPress = (changedButtons & ~(tapped ? TOUCHPAD_A : 0)) != 0;

    this->ProcessInput(CONT_ANY);
}

void RSDK::SKU::InputDeviceTouchPad::ProcessInput(int32 controllerID)
{
    int32 mask = this->buttonMask;
    controller[controllerID].keyUp.press |= (mask & TOUCHPAD_UP) != 0;
    controller[controllerID].keyDown.press |= (mask & TOUCHPAD_DOWN) != 0;
    controller[controllerID].keyLeft.press |= (mask & TOUCHPAD_LEFT) != 0;
    controller[controllerID].keyRight.press |= (mask & TOUCHPAD_RIGHT) != 0;
    controller[controllerID].keyA.press |= (mask & TOUCHPAD_A) != 0;
    controller[controllerID].keyB.press |= (mask & TOUCHPAD_B) != 0;
    controller[controllerID].keyX.press |= (mask & TOUCHPAD_X) != 0;
    controller[controllerID].keyY.press |= (mask & TOUCHPAD_Y) != 0;
    controller[controllerID].keyStart.press |= (mask & TOUCHPAD_START) != 0;
    controller[controllerID].keySelect.press |= (mask & TOUCHPAD_SELECT) != 0;
}

RSDK::SKU::InputDeviceTouchPad *RSDK::SKU::InitTouchPadInputDevice(uint32 id)
{
    if (inputDeviceCount >= INPUTDEVICE_COUNT)
        return NULL;

    if (inputDeviceList[inputDeviceCount] && inputDeviceList[inputDeviceCount]->active)
        return NULL;

    if (inputDeviceList[inputDeviceCount])
        delete inputDeviceList[inputDeviceCount];

    InputDeviceTouchPad *device       = new InputDeviceTouchPad();
    inputDeviceList[inputDeviceCount] = device;

    device->buttonMask     = 0;
    device->prevButtonMask = 0;
    device->prevTouch      = 0;
    device->active         = true;
    device->disabled       = false;
    // present as an Xbox-layout pad so in-game prompts show A/B/X/Y like the on-screen buttons
    device->gamepadType = (DEVICE_API_NONE << 16) | (DEVICE_TYPE_CONTROLLER << 8) | (DEVICE_XBOX << 0);
    device->id          = id;

    for (int32 i = 0; i < PLAYER_COUNT; ++i) {
        if (inputSlots[i] == id) {
            inputSlotDevices[i] = device;
            device->isAssigned  = true;
        }
    }

    inputDeviceCount++;
    return device;
}

void RSDK::SKU::InitTouchPadInputAPI()
{
    uint32 hash     = 0;
    char idBuffer[] = "TouchPadDevice";
    GenerateHashCRC(&hash, idBuffer);
    InitTouchPadInputDevice(hash);
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// called from web/controls.js
extern "C" EMSCRIPTEN_KEEPALIVE void web_set_touchpad(int mask) { RSDK::SKU::touchPadMask = mask; }
// fast-forward: 1 = normal, N = N game updates per frame
extern "C" EMSCRIPTEN_KEEPALIVE void web_set_game_speed(int speed) { RSDK::engine.gameSpeed = speed < 1 ? 1 : (speed > 8 ? 8 : speed); }
#endif
