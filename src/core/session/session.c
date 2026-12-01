/**
 * @file session.c
 * @author your name (you@domain.com)
 * @brief device-neutral session lifecycle and model dispatch
 * @version 0.1
 * @date 18-11-2026
 *
 * @copyright Copyright (c) 2026
 *
 */

#include "internal.h"
#include "src/core/error.h"
#include "src/core/log.h"
#include "src/core/scan/window.h"
#include "src/platform/time.h"

#include <string.h>

#define READY_TIMEOUT_MS (60u * TIME_PER_SEC)

const struct ScannerModel *sessionModelOf(const struct Session *pSession)
{
    if ((pSession != nullptr) && (pSession->pModel != nullptr))
    {
        return pSession->pModel;
    }
    return scannerModelDefault();
}

static const struct ModelOps *sessionOps(const struct Session *pSession)
{
    const struct ScannerModel *pModel = sessionModelOf(pSession);

    return (pModel != nullptr) ? pModel->pOps : nullptr;
}

int sessionObserve(struct Session *pSession, struct SessionObservation *pOut)
{
    if ((pSession == nullptr) || (pOut == nullptr))
    {
        return MS_ERR_RANGE;
    }

    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->observe == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->observe(pSession, pOut);
}

int sessionInit(struct Session *pSession, struct Transport *pTransport, struct LoadedCarrier *pCarrier)
{
    return sessionInitModel(pSession, pTransport, pCarrier, nullptr);
}

void sessionDestroy(struct Session *pSession)
{
    if (pSession == nullptr)
    {
        return;
    }

    if (pSession->pModel != nullptr)
    {
        const struct ModelOps *pOps = pSession->pModel->pOps;

        if ((pOps != nullptr) && (pOps->close != nullptr))
        {
            pOps->close(pSession);
        }
    }

    pSession->pModel    = nullptr;
    pSession->pModelCtx = nullptr;
}

int sessionInitModel(struct Session *pSession, struct Transport *pTransport, struct LoadedCarrier *pCarrier,
                     const struct ScannerModel *pModel)
{
    if (pSession == nullptr || pTransport == nullptr || pCarrier == nullptr)
    {
        return MS_ERR_RANGE;
    }

    if (((int)pCarrier->type < (int)SCAN_CARRIER_35MM) || ((int)pCarrier->type > (int)SCAN_CARRIER_120))
    {
        return MS_ERR_RANGE;
    }

    if (((int)pCarrier->film < (int)SCAN_FILM_COLOR_NEG) || ((int)pCarrier->film > (int)SCAN_FILM_MONO))
    {
        return MS_ERR_RANGE;
    }

    memset(pSession, 0, sizeof *pSession);
    atomic_init(&pSession->cancelRequested, false);
    pSession->signalCancelRequested = 0;
    pSession->pTransport            = pTransport;
    pSession->carrier               = *pCarrier;

    int rc = sessionWaitReady(pSession, READY_TIMEOUT_MS);

    if (rc != MS_OK)
    {
        minscanLog(MS_LOG_ERROR, "init: wait ready: %s", errToString(rc));
        return rc;
    }

    if (pModel == nullptr)
    {
        pModel = scannerModelDetect(pTransport);
    }

    if (pModel == nullptr)
    {
        minscanLog(MS_LOG_ERROR, "init: transport does not identify a supported scanner model");
        return MS_ERR_UNSUPPORTED;
    }

    sessionBindModel(pSession, pModel);

    if ((pModel->pOps != nullptr) && (pModel->pOps->open != nullptr))
    {
        rc = pModel->pOps->open(pSession);

        if (rc != MS_OK)
        {
            minscanLog(MS_LOG_ERROR, "init: backend open: %s", errToString(rc));
            return rc;
        }
    }

    minscanLog(MS_LOG_DEBUG, "init: model %s (id %d)", scannerModelName(pModel->id), (int)pModel->id);

    const struct DescriptorFormat *pFormat;

    if (pSession->carrier.formatCode != 0)
    {
        pFormat = scanFormatByCode(pModel, pSession->carrier.formatCode);
    }
    else
    {
        pFormat = scanDefaultFormatFor(pModel, pSession->carrier.type);
    }

    if (pFormat == nullptr)
    {
        minscanLog(MS_LOG_ERROR, "init: unknown format code 0x%02x", (unsigned)pSession->carrier.formatCode);
        return MS_ERR_RANGE;
    }

    const unsigned stageDPI = scanStageDPI(pModel, pSession->carrier.type);

    if (pFormat->maxDPI != stageDPI)
    {
        minscanLog(MS_LOG_ERROR, "init: format 0x%02x is not a %s preset", (unsigned)pFormat->codes[0],
                   pSession->carrier.type == SCAN_CARRIER_35MM ? "35mm" : "120");
        return MS_ERR_RANGE;
    }

    struct SessionObservation observed;
    rc = sessionObserve(pSession, &observed);

    if (rc != MS_OK)
    {
        minscanLog(MS_LOG_ERROR, "init: observe: %s", errToString(rc));
        return rc;
    }

    if (!observed.carrierValid)
    {
        minscanLog(MS_LOG_ERROR, "init: no usable carrier detected");
        return MS_ERR_NOT_READY;
    }

    if (observed.carrier != pSession->carrier.type)
    {
        minscanLog(MS_LOG_ERROR, "init: requested %s but device reports %s",
                   pSession->carrier.type == SCAN_CARRIER_35MM ? "35mm" : "120",
                   observed.carrier == SCAN_CARRIER_35MM ? "35mm" : "120");
        return MS_ERR_RANGE;
    }

    unsigned maxGroup;

    if (scannerModelMaxFrameGroup(pModel, observed.carrier, &maxGroup) != MS_OK || observed.frameGroup > maxGroup)
    {
        minscanLog(MS_LOG_ERROR, "init: frame group %u out of range 1..%u", observed.frameGroup, maxGroup);
        return MS_ERR_PROTO;
    }

    pSession->frameGroup      = observed.frameGroup;
    pSession->dpi             = observed.maxDPI;
    pSession->focus           = observed.focus;
    pSession->calibratedMedia = observed.carrier;

    minscanLog(MS_LOG_DEBUG, "init: carrier=%s frameGroup=%u maxDPI=%u focus=%+d",
               observed.carrier == SCAN_CARRIER_35MM ? "35mm" : "120", observed.frameGroup, observed.maxDPI,
               observed.focus);

    if ((pModel->pOps == nullptr) || (pModel->pOps->readExposure == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }

    rc = pModel->pOps->readExposure(pSession);

    if (rc != MS_OK)
    {
        minscanLog(MS_LOG_ERROR, "init: read exposure: %s", errToString(rc));
        return rc;
    }

    return MS_OK;
}

int sessionSelectLensStage(struct Session *pSession)
{
    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->selectLensStage == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->selectLensStage(pSession);
}

int sessionSetFrameGroup(struct Session *pSession, unsigned frameGroup)
{
    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->setFrameGroup == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->setFrameGroup(pSession, frameGroup);
}

int sessionCheckCarrier(struct Session *pSession)
{
    if ((pSession == nullptr) || (pSession->pTransport == nullptr))
    {
        return MS_ERR_RANGE;
    }

    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->readCarrier == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }

    enum Carrier observed;
    int          rc = pOps->readCarrier(pSession, &observed);

    if (rc == MS_ERR_NOT_READY)
    {
        return MS_OK; // no carrier / unknown: keep state; eject+reinsert same is fine
    }

    if (rc != MS_OK)
    {
        return rc;
    }

    if (observed != pSession->carrier.type)
    {
        minscanLog(MS_LOG_WARN, "carrier: device reports %s but session is configured for %s",
                   observed == SCAN_CARRIER_35MM ? "35mm" : "120",
                   pSession->carrier.type == SCAN_CARRIER_35MM ? "35mm" : "120");
    }

    if (observed != pSession->calibratedMedia)
    {
        if (pSession->isCalibrated)
        {
            minscanLog(MS_LOG_INFO, "carrier: %s -> %s; calibration invalidated",
                       pSession->calibratedMedia == SCAN_CARRIER_35MM ? "35mm" : "120",
                       observed == SCAN_CARRIER_35MM ? "35mm" : "120");
        }

        pSession->isCalibrated    = false;
        pSession->carrierSwitched = true;
    }

    return MS_OK;
}

int sessionCalibrate(struct Session *pSession)
{
    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->calibrate == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->calibrate(pSession);
}

int sessionEnsureCalibrated(struct Session *pSession)
{
    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->ensureCalibrated == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->ensureCalibrated(pSession);
}

int sessionReadBase(struct Session *pSession, unsigned div, uint16_t **ppBase, int *pCols)
{
    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->readBase == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->readBase(pSession, div, ppBase, pCols);
}

int sessionAcquire(struct Session *pSession, const struct Acquisition *pAcquisition, struct Frame *pFrame)
{
    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->acquire == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->acquire(pSession, pAcquisition, pFrame);
}

int sessionAutofocus(struct Session *pSession, unsigned frame, int16_t *pOutFocus)
{
    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->autofocus == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->autofocus(pSession, frame, pOutFocus);
}

int sessionMeasureFocus(struct Session *pSession, int16_t focus, double *pOutScore)
{
    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps == nullptr) || (pOps->measureFocus == nullptr))
    {
        return MS_ERR_UNSUPPORTED;
    }
    return pOps->measureFocus(pSession, focus, pOutScore);
}

int sessionPark(struct Session *pSession)
{
    if (pSession == nullptr)
    {
        return MS_ERR_RANGE;
    }

    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps != nullptr) && (pOps->park != nullptr))
    {
        return pOps->park(pSession);
    }
    return sessionParkTransport(pSession);
}

int sessionEject(struct Session *pSession)
{
    if (pSession == nullptr)
    {
        return MS_ERR_RANGE;
    }

    const struct ModelOps *pOps = sessionOps(pSession);

    if ((pOps != nullptr) && (pOps->eject != nullptr))
    {
        return pOps->eject(pSession);
    }
    return sessionEjectTransport(pSession->pTransport);
}
