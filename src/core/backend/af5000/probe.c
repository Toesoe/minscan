/**
 * @file probe.c
 * @author Toesoe
 * @brief AF-5000 device observation, carrier detection and exposure reference
 * @version 0.1
 * @date 2026-12-01
 *
 * @copyright Copyright (c) 2026
 */

#include "internal.h"

#include "src/core/error.h"
#include "src/core/log.h"
#include "src/core/wire/cdb.h"
#include "src/core/wire/scsi.h"
#include "src/platform/time.h"

#include <stdint.h>

// SatExpTime: four big-endian u16 values behind selector 0x81
#define SAT_BYTES          8u
#define SAT_READ_TIMEOUT_MS 5000u

// page 0x28 idle poll
#define IDLE_POLL_MS 100u
#define IDLE_STATUS_IDLE 0x0000u

static void parseSatExpTime(const uint8_t buf[SAT_BYTES], struct Sat *pSat)
{
    pSat->red   = (uint16_t)(((uint16_t)buf[0] << 8) | buf[1]);
    pSat->green = (uint16_t)(((uint16_t)buf[2] << 8) | buf[3]);
    pSat->blue  = (uint16_t)(((uint16_t)buf[4] << 8) | buf[5]);
    pSat->ir    = (uint16_t)(((uint16_t)buf[6] << 8) | buf[7]);
}

int af5000Observe(struct Session *pSession, struct SessionObservation *pOut)
{
    if ((pSession == nullptr) || (pSession->pTransport == nullptr) || (pOut == nullptr))
    {
        return MS_ERR_RANGE;
    }

    struct Af5000State *pState = af5000State(pSession);

    pState->pagesValid = false;

    uint8_t buf[AF5000_PAGE25_READ_LEN];

    if (sessionModeSense(pSession, PROTO_PAGE_FRAME, (uint8_t)AF5000_PAGE24_READ_LEN, buf, AF5000_PAGE24_READ_LEN) !=
            MS_OK ||
        protoPage24Parse(buf, AF5000_PAGE24_READ_LEN, &pState->page24) != MS_OK)
    {
        return MS_ERR_PROTO;
    }

    if (sessionModeSense(pSession, PROTO_PAGE_LENS, (uint8_t)AF5000_PAGE25_READ_LEN, buf, AF5000_PAGE25_READ_LEN) !=
            MS_OK ||
        protoPage25Parse(buf, AF5000_PAGE25_READ_LEN, &pState->page25) != MS_OK)
    {
        return MS_ERR_PROTO;
    }

    if (sessionModeSense(pSession, PROTO_PAGE_JOB, (uint8_t)AF5000_PAGE28_READ_LEN, buf, AF5000_PAGE28_READ_LEN) !=
            MS_OK ||
        protoPage28Parse(buf, AF5000_PAGE28_READ_LEN, &pState->page28) != MS_OK)
    {
        return MS_ERR_PROTO;
    }

    pState->pagesValid = true;

    const struct ModelCarrier *pCarrier = scannerModelCarrierByMedia(sessionModelOf(pSession), pState->page24.media);

    pOut->carrierValid = (pCarrier != nullptr);
    pOut->carrier      = (pCarrier != nullptr) ? pCarrier->family : SCAN_CARRIER_35MM;
    pOut->maxDPI       = pState->page25.maxDPI;
    pOut->focus        = pState->page25.focus;
    pOut->frameGroup   = pState->page24.frameGroup;
    return MS_OK;
}

int af5000ReadCarrier(struct Session *pSession, enum Carrier *pOut)
{
    if ((pSession == nullptr) || (pSession->pTransport == nullptr) || (pOut == nullptr))
    {
        return MS_ERR_RANGE;
    }

    struct Af5000State *pState = af5000State(pSession);
    uint8_t             buf[AF5000_PAGE24_READ_LEN];

    if (sessionModeSense(pSession, PROTO_PAGE_FRAME, (uint8_t)AF5000_PAGE24_READ_LEN, buf, sizeof buf) != MS_OK ||
        protoPage24Parse(buf, sizeof buf, &pState->page24) != MS_OK)
    {
        return MS_ERR_PROTO;
    }

    const struct ModelCarrier *pCarrier = scannerModelCarrierByMedia(sessionModelOf(pSession), pState->page24.media);

    if (pCarrier == nullptr)
    {
        return MS_ERR_NOT_READY; // no carrier / unknown code
    }

    *pOut = pCarrier->family;
    return MS_OK;
}

int af5000ReadExposure(struct Session *pSession)
{
    if (pSession == nullptr || pSession->pTransport == nullptr)
    {
        return MS_ERR_RANGE;
    }

    const struct ScannerModel     *pModel = sessionModelOf(pSession);
    const struct ModelCalibration *pCal   = (pModel != nullptr) ? pModel->pCalibration : nullptr;

    if (pCal == nullptr)
    {
        return MS_ERR_UNSUPPORTED;
    }

    struct Af5000State     *pState = af5000State(pSession);
    uint8_t                 cdb[10];
    uint8_t                 buf[SAT_BYTES];
    struct TransportResult  res;
    size_t                  cdbLen = protoCDBRead(PROTO_SEL_SAT_35, pCal->satWord35, (uint32_t)sizeof buf, cdb);
    int                     rc     = sessionExecCdb(pSession, cdb, cdbLen, TRANSPORT_DIR_IN, buf, sizeof buf,
                                                     SAT_READ_TIMEOUT_MS, &res);

    if (rc != MS_OK)
    {
        return rc;
    }

    if (res.status != PROTO_SCSI_GOOD || res.resid != 0)
    {
        return sessionLogScsiError("SatExpTime 35mm", &res);
    }

    parseSatExpTime(buf, &pState->sat35);

    cdbLen = protoCDBRead(PROTO_SEL_SAT_120, pCal->satWord120, (uint32_t)sizeof buf, cdb);
    rc     = sessionExecCdb(pSession, cdb, cdbLen, TRANSPORT_DIR_IN, buf, sizeof buf, SAT_READ_TIMEOUT_MS, &res);

    if (rc != MS_OK)
    {
        return rc;
    }

    if (res.status != PROTO_SCSI_GOOD || res.resid != 0)
    {
        return sessionLogScsiError("SatExpTime 120", &res);
    }

    parseSatExpTime(buf, &pState->sat120);
    return MS_OK;
}

const struct Sat *af5000SatFor(const struct Session *pSession, enum Carrier carrier)
{
    const struct Af5000State *pState = af5000StateConst(pSession);

    if (carrier == SCAN_CARRIER_35MM)
    {
        return &pState->sat35;
    }

    if (carrier == SCAN_CARRIER_120)
    {
        return &pState->sat120;
    }

    return nullptr;
}

int af5000WaitIdle(struct Session *pSession, unsigned timeoutMs)
{
    if ((pSession == nullptr) || (pSession->pTransport == nullptr))
    {
        return MS_ERR_RANGE;
    }

    if (timeoutMs == 0)
    {
        timeoutMs = 10u * TIME_PER_SEC;
    }

    struct TimeDeadline deadline;

    if (timeDeadlineAfter(timeoutMs, &deadline) != MS_OK)
    {
        return MS_ERR_IO;
    }

    struct Af5000State *pState = af5000State(pSession);
    uint8_t             buf[AF5000_PAGE28_READ_LEN];
    int                 lastRc     = MS_OK;
    uint16_t            lastStatus = 0xffffu;

    while (!timeIsDeadlineExpired(&deadline))
    {
        if (sessionCancelRequested(pSession))
        {
            return MS_ERR;
        }

        int rc = sessionModeSense(pSession, PROTO_PAGE_JOB, (uint8_t)AF5000_PAGE28_READ_LEN, buf, sizeof buf);

        if (rc == MS_OK && protoPage28Parse(buf, sizeof buf, &pState->page28) == MS_OK)
        {
            lastRc     = MS_OK;
            lastStatus = pState->page28.status;

            if (lastStatus == IDLE_STATUS_IDLE)
            {
                return MS_OK;
            }
        }
        else
        {
            lastRc = (rc != MS_OK) ? rc : MS_ERR_PROTO;
        }

        (void)timeSleepMs(IDLE_POLL_MS);
    }

    if (lastRc != MS_OK)
    {
        return lastRc;
    }

    minscanLog(MS_LOG_DEBUG, "wait idle: page 0x28 status 0x%04x", lastStatus);
    return MS_ERR_NOT_READY;
}
