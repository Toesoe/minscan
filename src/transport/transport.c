/**
 * @file transport.c
 * @author Toesoe
 * @brief transport implementation
 * @version 0.1
 * @date 2026-11-05
 *
 * @copyright Copyright (c) 2026
 *
 */

#include "transport.h"

#include "src/core/error.h"
#include "src/core/wire/scsi.h"
#include "src/platform/time.h"

#include <stdio.h>
#include <string.h>

#define TRANSPORT_INQUIRY_LEN   36u
#define TRANSPORT_INQUIRY_TRIES 4

static void trimField(char *sz, size_t len)
{
    while (len > 0)
    {
        const char c = sz[len - 1];

        if ((c != ' ') && (c != '\t') && (c != '\r') && (c != '\n') && (c != '\0'))
        {
            break;
        }
        sz[--len] = '\0';
    }
}

enum TransportKind transportKind(void)
{
    const struct TransportOps *ops = transportGetOps();

    return (ops != nullptr) ? ops->kind : TRANSPORT_KIND_SCSI;
}

int transportInfo(const struct Transport *pTransport, struct TransportInfo *pInfo)
{
    if ((pTransport == nullptr) || (pTransport->pOps == nullptr) || (pInfo == nullptr))
    {
        return MS_ERR_RANGE;
    }

    memset(pInfo, 0, sizeof *pInfo);
    pInfo->kind = pTransport->pOps->kind;

    uint8_t                cdb[6] = {0x12, 0x00, 0x00, 0x00, (uint8_t)TRANSPORT_INQUIRY_LEN, 0x00};
    uint8_t                buf[TRANSPORT_INQUIRY_LEN];
    struct TransportResult res;

    for (int attempt = 0; attempt < TRANSPORT_INQUIRY_TRIES; attempt++)
    {
        const int rc = transportExec(pTransport, cdb, sizeof cdb, TRANSPORT_DIR_IN, buf, sizeof buf, 5000u, &res);

        if (rc == MS_ERR_BUSY)
        {
            (void)timeSleepMs(50u);
            continue;
        }
        if (rc != MS_OK)
        {
            return rc;
        }
        if (res.status == PROTO_SCSI_BUSY)
        {
            (void)timeSleepMs(50u);
            continue;
        }
        if ((res.status == PROTO_SCSI_CHECK_CONDITION) && (res.senseLen >= 14u) && ((res.sense[2] & 0x0fu) == 0x06u))
        {
            (void)timeSleepMs(50u);
            continue;
        }
        if ((res.status != PROTO_SCSI_GOOD) || (res.resid != 0))
        {
            return MS_ERR_PROTO;
        }

        pInfo->pdt = (uint8_t)(buf[0] & 0x1fu);
        memcpy(pInfo->vendor, &buf[8], 8);
        memcpy(pInfo->product, &buf[16], 16);
        pInfo->vendor[8]   = '\0';
        pInfo->product[16] = '\0';
        trimField(pInfo->vendor, 8);
        trimField(pInfo->product, 16);
        return MS_OK;
    }

    return MS_ERR_NOT_READY;
}

int transportEnumerate(TransportEnumFn pFn, void *pCtx)
{
    if (pFn == nullptr)
    {
        return MS_ERR_RANGE;
    }

    const struct TransportOps *ops = transportGetOps();

    if ((ops == nullptr) || (ops->enumerate == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }

    return ops->enumerate(pFn, pCtx);
}

int transportOpen(struct Transport *pTransport, const char *szPath)
{
    if ((pTransport == nullptr) || (szPath == nullptr) || (szPath[0] == '\0'))
    {
        return MS_ERR_RANGE;
    }

    const struct TransportOps *ops = transportGetOps();

    if ((ops == nullptr) || (ops->open == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }

    pTransport->pOps = ops;
    pTransport->pCtx = nullptr;
    snprintf(pTransport->path, sizeof pTransport->path, "%s", szPath);

    const int rc = ops->open(pTransport, szPath);

    if (rc != MS_OK)
    {
        pTransport->pOps    = nullptr;
        pTransport->pCtx    = nullptr;
        pTransport->path[0] = '\0';
    }
    return rc;
}

const char *transportPath(const struct Transport *pTransport)
{
    return (pTransport != nullptr) ? pTransport->path : nullptr;
}

int transportExec(const struct Transport *pTransport, const uint8_t *pCdb, const size_t cdbLen,
                  enum TransportDirection dir, uint8_t *pBuf, size_t bufLen, unsigned timeoutMs,
                  struct TransportResult *pRes)
{
    if (pTransport == nullptr || pTransport->pOps == nullptr || pTransport->pOps->exec == nullptr || pCdb == nullptr ||
        pRes == nullptr)
    {
        return MS_ERR_RANGE;
    }
    return pTransport->pOps->exec(pTransport, pCdb, cdbLen, dir, pBuf, bufLen, timeoutMs, pRes);
}

void transportClose(struct Transport *pTransport)
{
    if (pTransport == nullptr)
    {
        return;
    }
    if (pTransport->pOps != nullptr && pTransport->pOps->close != nullptr)
    {
        pTransport->pOps->close(pTransport);
    }
    pTransport->pOps    = nullptr;
    pTransport->pCtx    = nullptr;
    pTransport->path[0] = '\0';
}
