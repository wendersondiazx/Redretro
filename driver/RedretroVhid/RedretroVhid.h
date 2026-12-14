// Driver-private state. The user-mode contract lives in RedretroVhidPublic.h.
#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <hidport.h>
#include <vhf.h>
#include "RedretroVhidPublic.h"

typedef struct _DEVICE_CONTEXT DEVICE_CONTEXT, *PDEVICE_CONTEXT;

// One virtual HID gamepad (a VHF child device).
typedef struct _PAD_CONTEXT {
    PDEVICE_CONTEXT Device;
    ULONG Slot;
    VHFHANDLE Vhf;
    WDFFILEOBJECT Owner;       // app handle that plugged it in; unplugged when that handle closes
    WDFQUEUE RumbleQueue;      // pended IOCTL_REDRETRO_WAIT_RUMBLE requests
    BOOLEAN RumblePending;
    UCHAR Strong, Weak;
} PAD_CONTEXT, *PPAD_CONTEXT;

struct _DEVICE_CONTEXT {
    WDFDEVICE Device;
    WDFSPINLOCK RumbleLock;
    PAD_CONTEXT Pads[REDRETRO_MAX_PADS];
};

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, RedretroGetDeviceContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD RedretroEvtDeviceAdd;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL RedretroEvtIoDeviceControl;
EVT_WDF_FILE_CLEANUP RedretroEvtFileCleanup;
EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP RedretroEvtSelfManagedIoCleanup;
EVT_VHF_ASYNC_OPERATION RedretroEvtVhfWriteReport;
