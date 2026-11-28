namespace SKU
{

struct InputDevicePaddleboat : InputDevice {
    void UpdateInput();
    void ProcessInput(int32 controllerID);
    void CloseDevice();

    Paddleboat_Controller_Data inputState[2];
    uint8 activeState;
    uint8 controllerID;

    uint8 stateUp;
    uint8 stateDown;
    uint8 stateLeft;
    uint8 stateRight;
    uint8 stateA;
    uint8 stateB;
    uint8 stateX;
    uint8 stateY;
    uint8 stateStart;
    uint8 stateSelect;
    uint8 stateBumper_L;
    uint8 stateBumper_R;
    uint8 stateStick_L;
    uint8 stateStick_R;
    float hDelta_L;
    float vDelta_L;
    float hDelta_R;
    float vDelta_R;
    float deltaBumper_L;
    float deltaTrigger_L;
    float deltaBumper_R;
    float deltaTrigger_R;
};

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
};

InputDeviceTouchPad *InitTouchPadInputDevice(uint32 id);

InputDevicePaddleboat *InitPaddleboatInputDevice(uint32 id, uint8 controllerID);
void InitPaddleboatInputAPI();
void ProcessPaddleboatInputDevices();

void PaddleboatStatusCallback(const int32 jid, const Paddleboat_ControllerStatus status, void *);

} // namespace SKU