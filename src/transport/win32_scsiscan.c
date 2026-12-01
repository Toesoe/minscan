/**
 * @file win32_scsiscan.c
 * @author Toesoe
 * @brief Win32 still-image / scanner-class transport
 * @version 0.1
 * @date 2026-11-23
 *
 * @copyright Copyright (c) 2026
 *
 * @note the scanner is claimed by the still-image class driver, so the generic
 *       SPTI path does not reach it. this backend uses the scanner-class
 *       interface instead: IOCTL_SCSISCAN_CMD for CDBs and
 *       IOCTL_SCSISCAN_GET_INFO for enumeration, matching what the vendor's
 *       MFSIFLib does. a CHECK CONDITION is returned to the caller rather than
 *       treated as an I/O failure
 */

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include "src/core/error.h"
#include "src/core/log.h"
#include "src/transport/transport.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// clang-format off: the Windows headers depend on each other in this order
#include <windows.h>
#include <setupapi.h>
#if defined(__MINGW32__)
#include <ddk/scsiscan.h>
#else
#include <scsiscan.h>
#endif
// clang-format on

#define WIN32_SCSI_GOOD            0x00
#define WIN32_SCSI_CHECK_CONDITION 0x02
#define WIN32_SCANNER_MAX          32

// GUID_DEVINTERFACE_IMAGE, also the Image setup class
static const GUID guidDevInterfaceImage = {
    0x6bdd1fc6, 0x810f, 0x11d0, {0xbe, 0xc7, 0x08, 0x00, 0x2b, 0xe2, 0x09, 0x2f}
};

struct win32_scsiscan
{
    HANDLE hDevice;
};

static int win32MapError(DWORD err)
{
    switch (err)
    {
        case ERROR_BUSY:
        case ERROR_SHARING_VIOLATION:
        case ERROR_DEVICE_IN_USE:
            return MS_ERR_BUSY;

        case ERROR_NOT_READY:
        case ERROR_DEVICE_NOT_CONNECTED:
        case ERROR_NO_MEDIA_IN_DRIVE:
            return MS_ERR_NOT_READY;

        case ERROR_SEM_TIMEOUT:
        case ERROR_TIMEOUT:
            return MS_ERR_TIMEOUT;

        case ERROR_INVALID_FUNCTION:
        case ERROR_NOT_SUPPORTED:
            return MS_ERR_UNSUPPORTED;

        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return MS_ERR_NOMEM;

        default:
            return MS_ERR_IO;
    }
}

static void win32SetTimeout(HANDLE hDevice, unsigned timeoutMs)
{
    ULONG timeoutSec = (timeoutMs + 999u) / 1000u;
    DWORD bytes      = 0;

    if (timeoutSec == 0)
    {
        timeoutSec = 1;
    }

    // best effort: the driver may not implement this control
    (void)DeviceIoControl(hDevice, IOCTL_SCSISCAN_SET_TIMEOUT, &timeoutSec, (DWORD)sizeof timeoutSec, NULL, 0, &bytes,
                          NULL);
}

/**
 * @brief list every Image-class interface and the legacy scanner port names
 *
 * The backend yields candidates only; the model registry performs the INQUIRY match, so no vendor or model is
 * hardcoded here. SetupDi is authoritative when it lists anything; the legacy names are a fallback for old drivers.
 */
static int win32Enumerate(TransportEnumFn pFn, void *pCtx)
{
    bool yielded = false;
    HDEVINFO hDevInfo = SetupDiGetClassDevsA(&guidDevInterfaceImage, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);

    if (hDevInfo != INVALID_HANDLE_VALUE)
    {
        for (DWORD index = 0;; index++)
        {
            SP_DEVICE_INTERFACE_DATA did = {0};

            did.cbSize = (DWORD)sizeof did;

            if (!SetupDiEnumDeviceInterfaces(hDevInfo, NULL, &guidDevInterfaceImage, index, &did))
            {
                break;
            }

            DWORD needed = 0;

            (void)SetupDiGetDeviceInterfaceDetailA(hDevInfo, &did, NULL, 0, &needed, NULL);

            if (needed == 0)
            {
                continue;
            }

            SP_DEVICE_INTERFACE_DETAIL_DATA_A *pDetail = malloc(needed);

            if (pDetail == NULL)
            {
                continue;
            }

            pDetail->cbSize = (DWORD)sizeof *pDetail;

            if (SetupDiGetDeviceInterfaceDetailA(hDevInfo, &did, pDetail, needed, NULL, NULL))
            {
                yielded = true;

                if (pFn(pDetail->DevicePath, pCtx) != 0)
                {
                    free(pDetail);
                    SetupDiDestroyDeviceInfoList(hDevInfo);
                    return MS_OK;
                }
            }

            free(pDetail);
        }

        SetupDiDestroyDeviceInfoList(hDevInfo);
    }

    if (yielded)
    {
        return MS_OK;
    }

    static const char *const known[] = {"\\\\.\\scanner", "\\\\.\\sbp2scan", "\\\\.\\usbscan"};

    for (size_t i = 0; i < (sizeof known / sizeof known[0]); i++)
    {
        if (pFn(known[i], pCtx) != 0)
        {
            return MS_OK;
        }
    }

    for (int i = 0; i < WIN32_SCANNER_MAX; i++)
    {
        char szCandidate[32];

        snprintf(szCandidate, sizeof szCandidate, "\\\\.\\Scanner%d", i);

        if (pFn(szCandidate, pCtx) != 0)
        {
            return MS_OK;
        }
    }

    return MS_OK;
}

static int win32Open(struct Transport *pTransport, const char *szPath)
{
    HANDLE hDevice = CreateFileA(szPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);

    if (hDevice == INVALID_HANDLE_VALUE)
    {
        const DWORD err = GetLastError();

        minscanLog(MS_LOG_ERROR, "win32: open %s: error %lu", szPath, (unsigned long)err);
        return win32MapError(err);
    }

    struct win32_scsiscan *pDev = calloc(1, sizeof *pDev);

    if (pDev == NULL)
    {
        CloseHandle(hDevice);
        return MS_ERR_NOMEM;
    }

    pDev->hDevice    = hDevice;
    pTransport->pCtx = pDev;
    return MS_OK;
}

static int win32Exec(const struct Transport *pTransport, const uint8_t *pCdb, const size_t cdbLen,
                     enum TransportDirection dir, uint8_t *pBuf, size_t bufLen, unsigned timeoutMs,
                     struct TransportResult *pRes)
{
    if ((pTransport == NULL) || (pTransport->pCtx == NULL) || (pCdb == NULL) || (pRes == NULL) || (cdbLen == 0) ||
        (cdbLen > TRANSPORT_CDB_MAX))
    {
        return MS_ERR_RANGE;
    }
    if ((dir != TRANSPORT_DIR_NONE) && (pBuf == NULL))
    {
        return MS_ERR_RANGE;
    }
    if (bufLen > 0xffffffffu)
    {
        return MS_ERR_RANGE;
    }

    struct win32_scsiscan *pDev = pTransport->pCtx;

    UCHAR        srbStatus                  = 0;
    UCHAR        sense[TRANSPORT_SENSE_MAX] = {0};
    SCSISCAN_CMD cmd;
    DWORD        bytes = 0;

    memset(&cmd, 0, sizeof cmd);
    cmd.Size           = (ULONG)sizeof cmd;
    cmd.SrbFlags       = (dir == TRANSPORT_DIR_IN)  ? SRB_FLAGS_DATA_IN :
                         (dir == TRANSPORT_DIR_OUT) ? SRB_FLAGS_DATA_OUT :
                                                      SRB_FLAGS_NO_DATA_TRANSFER;
    cmd.CdbLength      = (UCHAR)cdbLen;
    cmd.SenseLength    = (UCHAR)sizeof sense;
    cmd.TransferLength = (ULONG)bufLen;
    memcpy(cmd.Cdb, pCdb, cdbLen);
    cmd.pSrbStatus   = &srbStatus;
    cmd.pSenseBuffer = sense;

    win32SetTimeout(pDev->hDevice, timeoutMs);

    memset(pRes, 0, sizeof *pRes);

    const BOOL  ok  = DeviceIoControl(pDev->hDevice, IOCTL_SCSISCAN_CMD, &cmd, (DWORD)sizeof cmd,
                                      (dir == TRANSPORT_DIR_NONE) ? NULL : pBuf, (DWORD)bufLen, &bytes, NULL);
    const DWORD err = ok ? 0 : GetLastError();

    pRes->status        = WIN32_SCSI_GOOD;
    pRes->backendStatus = ((uint32_t)srbStatus << 16) | (err & 0xffffu);
    pRes->senseLen      = 0;
    pRes->resid         = 0;

    const UCHAR srb = (UCHAR)SRB_STATUS(srbStatus);

    if ((srb == SRB_STATUS_SUCCESS) || (srb == SRB_STATUS_DATA_OVERRUN))
    {
        if ((dir == TRANSPORT_DIR_IN) && (bytes <= bufLen))
        {
            pRes->resid = (int32_t)(bufLen - bytes);
        }
        return MS_OK;
    }

    // the class driver reports a completed CHECK CONDITION through autosense
    if (((srbStatus & SRB_STATUS_AUTOSENSE_VALID) != 0) || (sense[0] != 0))
    {
        pRes->status   = WIN32_SCSI_CHECK_CONDITION;
        pRes->senseLen = sizeof sense;
        memcpy(pRes->sense, sense, sizeof sense);
        return MS_OK;
    }

    switch (srb)
    {
        case SRB_STATUS_BUSY:
            return MS_ERR_BUSY;

        case SRB_STATUS_TIMEOUT:
        case SRB_STATUS_COMMAND_TIMEOUT:
        case SRB_STATUS_SELECTION_TIMEOUT:
            return MS_ERR_TIMEOUT;

        case SRB_STATUS_NO_DEVICE:
        case SRB_STATUS_INVALID_LUN:
        case SRB_STATUS_INVALID_TARGET_ID:
            return MS_ERR_NOT_READY;

        case SRB_STATUS_INVALID_REQUEST:
        case SRB_STATUS_BAD_FUNCTION:
        case SRB_STATUS_BAD_SRB_BLOCK_LENGTH:
            return MS_ERR_RANGE;

        default:
            return ok ? MS_ERR_PROTO : win32MapError(err);
    }
}

static void win32Close(struct Transport *pTransport)
{
    if ((pTransport == NULL) || (pTransport->pCtx == NULL))
    {
        return;
    }

    struct win32_scsiscan *pDev = pTransport->pCtx;

    if (pDev->hDevice != INVALID_HANDLE_VALUE)
    {
        CloseHandle(pDev->hDevice);
    }

    free(pDev);
    pTransport->pCtx = NULL;
}

static const struct TransportOps win32Ops = {
    .kind   = TRANSPORT_KIND_SCSI,
    .enumerate = win32Enumerate,
    .open   = win32Open,
    .exec   = win32Exec,
    .close  = win32Close,
};

const struct TransportOps *transportGetOps(void)
{
    return &win32Ops;
}
