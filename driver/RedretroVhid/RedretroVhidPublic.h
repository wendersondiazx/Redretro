// Shared contract between the Redretro app (user mode) and RedretroVhid.sys (kernel mode).
#pragma once

// {66F2DDB2-88D3-4D3C-A4F7-92A86D4C3301}
#define REDRETRO_INTERFACE_GUID_INIT { 0x66F2DDB2, 0x88D3, 0x4D3C, {0xA4,0xF7,0x92,0xA8,0x6D,0x4C,0x33,0x01} }

#define REDRETRO_MAX_PADS 4
#define REDRETRO_PROTOCOL_VERSION 2
#define REDRETRO_INPUT_REPORT_ID 1
#define REDRETRO_RUMBLE_REPORT_ID 2

#define REDRETRO_CTL(n) CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800 + (n), METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_REDRETRO_GET_VERSION   REDRETRO_CTL(0)  // out: ULONG
#define IOCTL_REDRETRO_PLUGIN        REDRETRO_CTL(1)  // in: ULONG slot
#define IOCTL_REDRETRO_UNPLUG        REDRETRO_CTL(2)  // in: ULONG slot
#define IOCTL_REDRETRO_SUBMIT_REPORT REDRETRO_CTL(3)  // in: REDRETRO_SUBMIT
#define IOCTL_REDRETRO_WAIT_RUMBLE   REDRETRO_CTL(4)  // in: ULONG slot, out: REDRETRO_RUMBLE (pended)

#pragma pack(push, 1)
// HID input report: 16 buttons, hat (1..8, 0 = centred), 4 stick axes, 2 trigger axes.
typedef struct _REDRETRO_GAMEPAD_REPORT {
    unsigned char ReportId;      // REDRETRO_INPUT_REPORT_ID
    unsigned short Buttons;      // bit n = HID button n+1
    unsigned char Hat;           // low nibble
    short LeftX, LeftY, RightX, RightY; // -32768..32767, Y down (HID convention)
    unsigned char LeftTrigger, RightTrigger;
} REDRETRO_GAMEPAD_REPORT;

typedef struct _REDRETRO_SUBMIT {
    unsigned long Slot;
    REDRETRO_GAMEPAD_REPORT Report;
} REDRETRO_SUBMIT;

typedef struct _REDRETRO_RUMBLE {
    unsigned long Slot;
    unsigned char Strong, Weak;
} REDRETRO_RUMBLE;
#pragma pack(pop)

// HID button order used by the report (matches the common Xbox-style SDL layout).
enum RedretroHidButton {
    RRB_A = 0, RRB_B, RRB_X, RRB_Y, RRB_LB, RRB_RB, RRB_BACK, RRB_START,
    RRB_LS, RRB_RS, RRB_GUIDE, RRB_SHARE, RRB_TOUCHPAD, RRB_MUTE, RRB_EXTRA1, RRB_EXTRA2
};
