// RedretroVhid: root-enumerated KMDF driver that exposes up to four virtual HID gamepads
// through the Virtual HID Framework (VHF). The Redretro app plugs pads in, streams input
// reports through IOCTLs and receives rumble requests written by games.
// Author: Wenderson Dias.
#include "RedretroVhid.h"

static UCHAR g_ReportDescriptor[] = {
    0x05, 0x01,             // Usage Page (Generic Desktop)
    0x09, 0x05,             // Usage (Game Pad)
    0xA1, 0x01,             // Collection (Application)
    0x85, REDRETRO_INPUT_REPORT_ID,
    0x05, 0x09,             //   Usage Page (Button)
    0x19, 0x01, 0x29, 0x10, //   Usage Minimum 1, Maximum 16
    0x15, 0x00, 0x25, 0x01, //   Logical 0..1
    0x75, 0x01, 0x95, 0x10, //   16 x 1 bit
    0x81, 0x02,             //   Input (Data, Var, Abs)
    0x05, 0x01,             //   Usage Page (Generic Desktop)
    0x09, 0x39,             //   Usage (Hat switch)
    0x15, 0x01, 0x25, 0x08, //   Logical 1..8
    0x35, 0x00, 0x46, 0x3B, 0x01, // Physical 0..315
    0x65, 0x14,             //   Unit (degrees)
    0x75, 0x04, 0x95, 0x01, //   1 x 4 bits
    0x81, 0x42,             //   Input (Data, Var, Abs, Null state)
    0x65, 0x00,             //   Unit (none)
    0x35, 0x00, 0x45, 0x00, //   Physical reset
    0x75, 0x04, 0x95, 0x01, 0x81, 0x03, // 4-bit padding
    0x09, 0x30, 0x09, 0x31, 0x09, 0x33, 0x09, 0x34, // X, Y, Rx, Ry
    0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, // Logical -32768..32767
    0x75, 0x10, 0x95, 0x04,
    0x81, 0x02,
    0x09, 0x32, 0x09, 0x35, // Z (left trigger), Rz (right trigger)
    0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x02,
    0x81, 0x02,
    0x85, REDRETRO_RUMBLE_REPORT_ID,
    0x06, 0x00, 0xFF,       //   Usage Page (Vendor)
    0x09, 0x01,             //   Usage (rumble: strong, weak)
    0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x02,
    0x91, 0x02,             //   Output (Data, Var, Abs)
    0xC0                    // End Collection
};

static const GUID GUID_DEVINTERFACE_REDRETRO = REDRETRO_INTERFACE_GUID_INIT;
static const WCHAR* g_InstanceIds[REDRETRO_MAX_PADS] = { L"RedretroPad1", L"RedretroPad2", L"RedretroPad3", L"RedretroPad4" };

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, RedretroEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}

NTSTATUS RedretroEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    UNREFERENCED_PARAMETER(Driver);
    PAGED_CODE();

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDeviceSelfManagedIoCleanup = RedretroEvtSelfManagedIoCleanup;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_FILEOBJECT_CONFIG fileConfig;
    WDF_FILEOBJECT_CONFIG_INIT(&fileConfig, WDF_NO_EVENT_CALLBACK, WDF_NO_EVENT_CALLBACK, RedretroEvtFileCleanup);
    WdfDeviceInitSetFileObjectConfig(DeviceInit, &fileConfig, WDF_NO_OBJECT_ATTRIBUTES);

    WDF_OBJECT_ATTRIBUTES attributes;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, DEVICE_CONTEXT);
    attributes.ExecutionLevel = WdfExecutionLevelPassive;
    WDFDEVICE device;
    NTSTATUS status = WdfDeviceCreate(&DeviceInit, &attributes, &device);
    if (!NT_SUCCESS(status)) return status;

    PDEVICE_CONTEXT ctx = RedretroGetDeviceContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->Device = device;
    WDF_OBJECT_ATTRIBUTES lockAttributes;
    WDF_OBJECT_ATTRIBUTES_INIT(&lockAttributes);
    lockAttributes.ParentObject = device;
    status = WdfSpinLockCreate(&lockAttributes, &ctx->RumbleLock);
    if (!NT_SUCCESS(status)) return status;

    status = WdfDeviceCreateDeviceInterface(device, &GUID_DEVINTERFACE_REDRETRO, NULL);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG queueConfig;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchSequential);
    queueConfig.EvtIoDeviceControl = RedretroEvtIoDeviceControl;
    status = WdfIoQueueCreate(device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) return status;

    for (ULONG i = 0; i < REDRETRO_MAX_PADS; ++i) {
        ctx->Pads[i].Device = ctx;
        ctx->Pads[i].Slot = i;
        WDF_IO_QUEUE_CONFIG manual;
        WDF_IO_QUEUE_CONFIG_INIT(&manual, WdfIoQueueDispatchManual);
        status = WdfIoQueueCreate(device, &manual, WDF_NO_OBJECT_ATTRIBUTES, &ctx->Pads[i].RumbleQueue);
        if (!NT_SUCCESS(status)) return status;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS RedretroPlugIn(_In_ PDEVICE_CONTEXT ctx, _In_ ULONG slot, _In_ WDFFILEOBJECT owner)
{
    PPAD_CONTEXT pad = &ctx->Pads[slot];
    if (pad->Vhf) return pad->Owner == owner ? STATUS_SUCCESS : STATUS_DEVICE_BUSY;

    VHF_CONFIG config;
    VHF_CONFIG_INIT(&config, WdfDeviceWdmGetDeviceObject(ctx->Device), (USHORT)sizeof(g_ReportDescriptor), g_ReportDescriptor);
    config.VhfClientContext = pad;
    config.VendorID = 0x1209;   // pid.codes (open hardware); 0x0001 is its shared test PID.
    config.ProductID = 0x0001;
    config.VersionNumber = 0x0200;
    config.InstanceID = (PWSTR)g_InstanceIds[slot];
    config.InstanceIDLength = (USHORT)(wcslen(g_InstanceIds[slot]) * sizeof(WCHAR));
    config.EvtVhfAsyncOperationWriteReport = RedretroEvtVhfWriteReport;

    VHFHANDLE handle = NULL;
    NTSTATUS status = VhfCreate(&config, &handle);
    if (!NT_SUCCESS(status)) return status;
    status = VhfStart(handle);
    if (!NT_SUCCESS(status)) { VhfDelete(handle, TRUE); return status; }
    pad->Vhf = handle;
    pad->Owner = owner;
    return STATUS_SUCCESS;
}

static VOID RedretroUnplug(_In_ PDEVICE_CONTEXT ctx, _In_ ULONG slot)
{
    PPAD_CONTEXT pad = &ctx->Pads[slot];
    if (pad->Vhf) { VhfDelete(pad->Vhf, TRUE); pad->Vhf = NULL; }
    pad->Owner = NULL;
    WdfSpinLockAcquire(ctx->RumbleLock);
    pad->RumblePending = FALSE; pad->Strong = pad->Weak = 0;
    WdfSpinLockRelease(ctx->RumbleLock);
    WdfIoQueuePurgeSynchronously(pad->RumbleQueue);
    WdfIoQueueStart(pad->RumbleQueue);
}

static BOOLEAN RedretroTryCompleteRumble(_In_ PPAD_CONTEXT pad)
{
    // Caller holds RumbleLock.
    if (!pad->RumblePending) return FALSE;
    WDFREQUEST request;
    if (!NT_SUCCESS(WdfIoQueueRetrieveNextRequest(pad->RumbleQueue, &request))) return FALSE;
    REDRETRO_RUMBLE* out = NULL;
    NTSTATUS status = WdfRequestRetrieveOutputBuffer(request, sizeof(REDRETRO_RUMBLE), (PVOID*)&out, NULL);
    if (NT_SUCCESS(status)) {
        out->Slot = pad->Slot; out->Strong = pad->Strong; out->Weak = pad->Weak;
        pad->RumblePending = FALSE;
        WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, sizeof(REDRETRO_RUMBLE));
    } else {
        WdfRequestComplete(request, status);
    }
    return TRUE;
}

VOID RedretroEvtVhfWriteReport(_In_ PVOID VhfClientContext, _In_ VHFOPERATIONHANDLE VhfOperationHandle,
    _In_opt_ PVOID VhfOperationContext, _In_ PHID_XFER_PACKET HidTransferPacket)
{
    UNREFERENCED_PARAMETER(VhfOperationContext);
    PPAD_CONTEXT pad = (PPAD_CONTEXT)VhfClientContext;
    NTSTATUS status = STATUS_INVALID_PARAMETER;
    if (HidTransferPacket && HidTransferPacket->reportId == REDRETRO_RUMBLE_REPORT_ID && HidTransferPacket->reportBufferLen >= 3) {
        WdfSpinLockAcquire(pad->Device->RumbleLock);
        pad->Strong = HidTransferPacket->reportBuffer[1];
        pad->Weak = HidTransferPacket->reportBuffer[2];
        pad->RumblePending = TRUE;
        RedretroTryCompleteRumble(pad);
        WdfSpinLockRelease(pad->Device->RumbleLock);
        status = STATUS_SUCCESS;
    }
    VhfAsyncOperationComplete(VhfOperationHandle, status);
}

static NTSTATUS RedretroReadSlot(_In_ WDFREQUEST request, _Out_ ULONG* slot)
{
    ULONG* in = NULL;
    NTSTATUS status = WdfRequestRetrieveInputBuffer(request, sizeof(ULONG), (PVOID*)&in, NULL);
    if (!NT_SUCCESS(status)) return status;
    if (*in >= REDRETRO_MAX_PADS) return STATUS_INVALID_PARAMETER;
    *slot = *in;
    return STATUS_SUCCESS;
}

VOID RedretroEvtIoDeviceControl(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request, _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength, _In_ ULONG IoControlCode)
{
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PDEVICE_CONTEXT ctx = RedretroGetDeviceContext(WdfIoQueueGetDevice(Queue));
    WDFFILEOBJECT file = WdfRequestGetFileObject(Request);
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    ULONG_PTR info = 0;
    ULONG slot = 0;

    switch (IoControlCode) {
    case IOCTL_REDRETRO_GET_VERSION: {
        ULONG* out = NULL;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), (PVOID*)&out, NULL);
        if (NT_SUCCESS(status)) { *out = REDRETRO_PROTOCOL_VERSION; info = sizeof(ULONG); }
        break;
    }
    case IOCTL_REDRETRO_PLUGIN:
        status = RedretroReadSlot(Request, &slot);
        if (NT_SUCCESS(status)) status = RedretroPlugIn(ctx, slot, file);
        break;
    case IOCTL_REDRETRO_UNPLUG:
        status = RedretroReadSlot(Request, &slot);
        if (NT_SUCCESS(status)) {
            if (ctx->Pads[slot].Owner && ctx->Pads[slot].Owner != file) status = STATUS_ACCESS_DENIED;
            else RedretroUnplug(ctx, slot);
        }
        break;
    case IOCTL_REDRETRO_SUBMIT_REPORT: {
        REDRETRO_SUBMIT* in = NULL;
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(REDRETRO_SUBMIT), (PVOID*)&in, NULL);
        if (!NT_SUCCESS(status)) break;
        if (in->Slot >= REDRETRO_MAX_PADS) { status = STATUS_INVALID_PARAMETER; break; }
        PPAD_CONTEXT pad = &ctx->Pads[in->Slot];
        if (!pad->Vhf) { status = STATUS_DEVICE_NOT_CONNECTED; break; }
        if (pad->Owner != file) { status = STATUS_ACCESS_DENIED; break; }
        REDRETRO_GAMEPAD_REPORT report = in->Report; // VHF copies; keep a stable local anyway
        report.ReportId = REDRETRO_INPUT_REPORT_ID;
        HID_XFER_PACKET packet;
        packet.reportId = REDRETRO_INPUT_REPORT_ID;
        packet.reportBuffer = (PUCHAR)&report;
        packet.reportBufferLen = sizeof(report);
        status = VhfReadReportSubmit(pad->Vhf, &packet);
        break;
    }
    case IOCTL_REDRETRO_WAIT_RUMBLE:
        status = RedretroReadSlot(Request, &slot);
        if (!NT_SUCCESS(status)) break;
        if (OutputBufferLength < sizeof(REDRETRO_RUMBLE)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        if (!ctx->Pads[slot].Vhf || ctx->Pads[slot].Owner != file) { status = STATUS_DEVICE_NOT_CONNECTED; break; }
        status = WdfRequestForwardToIoQueue(Request, ctx->Pads[slot].RumbleQueue);
        if (NT_SUCCESS(status)) {
            WdfSpinLockAcquire(ctx->RumbleLock);
            RedretroTryCompleteRumble(&ctx->Pads[slot]);
            WdfSpinLockRelease(ctx->RumbleLock);
            return; // completed later (or just now) from the manual queue
        }
        break;
    default:
        break;
    }
    WdfRequestCompleteWithInformation(Request, status, info);
}

VOID RedretroEvtFileCleanup(_In_ WDFFILEOBJECT FileObject)
{
    // The app closed its handle (or crashed): remove every pad it owned.
    PDEVICE_CONTEXT ctx = RedretroGetDeviceContext(WdfFileObjectGetDevice(FileObject));
    for (ULONG i = 0; i < REDRETRO_MAX_PADS; ++i)
        if (ctx->Pads[i].Owner == FileObject) RedretroUnplug(ctx, i);
}

VOID RedretroEvtSelfManagedIoCleanup(_In_ WDFDEVICE Device)
{
    PDEVICE_CONTEXT ctx = RedretroGetDeviceContext(Device);
    for (ULONG i = 0; i < REDRETRO_MAX_PADS; ++i)
        if (ctx->Pads[i].Vhf) { VhfDelete(ctx->Pads[i].Vhf, TRUE); ctx->Pads[i].Vhf = NULL; ctx->Pads[i].Owner = NULL; }
}
