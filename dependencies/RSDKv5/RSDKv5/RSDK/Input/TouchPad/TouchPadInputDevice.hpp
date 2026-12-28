// SPDX-License-Identifier: MIT
// sonicmania-mobile: on-screen touch controls as a virtual gamepad (Android + web).
// The UI layer (Java TouchControlsView / web controls.js) writes a TouchPadButtons bitmask
// into touchPadMask; this device turns it into normal controller input.
namespace SKU
{

// sonicmania-mobile: virtual gamepad driven by the on-screen touch controls (Java TouchControlsView)
enum TouchPadButtons {
    TOUCHPAD_UP     = 1 << 0,
    TOUCHPAD_DOWN   = 1 << 1,
    TOUCHPAD_LEFT   = 1 << 2,
    TOUCHPAD_RIGHT  = 1 << 3,
    TOUCHPAD_A      = 1 << 4,
    TOUCHPAD_B      = 1 << 5,
    TOUCHPAD_X      = 1 << 6,
    TOUCHPAD_Y      = 1 << 7,
    TOUCHPAD_START  = 1 << 8,
    TOUCHPAD_SELECT = 1 << 9,
};

extern volatile int32 touchPadMask;

struct InputDeviceTouchPad : InputDevice {
    void UpdateInput();
    void ProcessInput(int32 controllerID);

    int32 buttonMask;
    int32 prevButtonMask;
    int32 prevTouch; // screen touched last frame (taps on the touch menus count as this device)
};

InputDeviceTouchPad *InitTouchPadInputDevice(uint32 id);
void InitTouchPadInputAPI();

} // namespace SKU
