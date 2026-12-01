/**
 * @file stage.c
 * @author Toesoe
 * @brief AF-5000 lens-stage and frame-group selection
 * @version 0.1
 * @date 2026-12-01
 *
 * @copyright Copyright (c) 2026
 */

#include "internal.h"

#include "src/core/error.h"
#include "src/core/log.h"
#include "src/core/scan/window.h"

int af5000SelectLensStage(struct Session *pSession)
{
    if (pSession == nullptr)
    {
        return MS_ERR_RANGE;
    }

    if (pSession->pTransport == nullptr)
    {
        return MS_ERR_UNINITIALIZED;
    }

    struct Af5000State *pState     = af5000State(pSession);
    uint16_t            targetDPI = (uint16_t)scanStageDPI(sessionModelOf(pSession), pSession->carrier.type);
    uint8_t             pageBuf[AF5000_PAGE25_READ_LEN];

    if (sessionModeSense(pSession, PROTO_PAGE_LENS, (uint8_t)AF5000_PAGE25_READ_LEN, pageBuf, sizeof pageBuf) !=
            MS_OK ||
        protoPage25Parse(pageBuf, sizeof pageBuf, &pState->page25) != MS_OK)
    {
        return MS_ERR_PROTO;
    }

    if (pState->page25.maxDPI == targetDPI)
    {
        pSession->dpi   = targetDPI;
        pSession->focus = pState->page25.focus;
        return MS_OK;
    }

    size_t pageLen = protoPage25Select(targetDPI, 0, pageBuf);

    if (pageLen == 0)
    {
        return MS_ERR_RANGE;
    }

    int rc = sessionModeSelect(pSession, pageBuf, pageLen);

    if (rc != MS_OK)
    {
        return rc;
    }

    if (sessionModeSense(pSession, PROTO_PAGE_LENS, (uint8_t)AF5000_PAGE25_READ_LEN, pageBuf, sizeof pageBuf) !=
            MS_OK ||
        protoPage25Parse(pageBuf, sizeof pageBuf, &pState->page25) != MS_OK)
    {
        return MS_ERR_PROTO;
    }

    if (pState->page25.maxDPI != targetDPI)
    {
        minscanLog(MS_LOG_ERROR, "lens: readback maxDPI=%u, want %u", pState->page25.maxDPI, targetDPI);
        return MS_ERR_PROTO;
    }

    pSession->dpi   = targetDPI;
    pSession->focus = pState->page25.focus;
    return MS_OK;
}

int af5000SetFrameGroup(struct Session *pSession, unsigned frameGroup)
{
    if (pSession == nullptr)
    {
        return MS_ERR_RANGE;
    }

    if (pSession->pTransport == nullptr)
    {
        return MS_ERR_UNINITIALIZED;
    }

    const struct ScannerModel *pModel = sessionModelOf(pSession);
    unsigned                   maxGroup;

    int rc = scannerModelMaxFrameGroup(pModel, pSession->carrier.type, &maxGroup);

    if (rc != MS_OK)
    {
        return rc;
    }

    // 0 is not a frame position; writing it rams the carrier into the casing
    if ((frameGroup == 0) || (frameGroup > maxGroup))
    {
        return MS_ERR_RANGE;
    }

    struct Af5000State *pState = af5000State(pSession);
    uint8_t             pageBuf[AF5000_PAGE24_READ_LEN];

    // verify the carrier on the wire before moving anything
    if (sessionModeSense(pSession, PROTO_PAGE_FRAME, (uint8_t)AF5000_PAGE24_READ_LEN, pageBuf, sizeof pageBuf) !=
            MS_OK ||
        protoPage24Parse(pageBuf, sizeof pageBuf, &pState->page24) != MS_OK)
    {
        return MS_ERR_PROTO;
    }

    const struct ModelCarrier *pCarrier = scannerModelCarrierByMedia(pModel, pState->page24.media);

    if ((pCarrier == nullptr) || (pCarrier->family != pSession->carrier.type))
    {
        minscanLog(MS_LOG_ERROR, "frame: page 0x24 media 0x%02x does not match the configured carrier",
                   (unsigned)pState->page24.media);
        return MS_ERR_PROTO;
    }

    if (pState->page24.frameGroup == frameGroup)
    {
        pSession->frameGroup = frameGroup;
        return MS_OK;
    }

    size_t pageLen = protoPage24Select((uint8_t)frameGroup, pageBuf);

    if (pageLen == 0)
    {
        return MS_ERR_RANGE;
    }

    rc = sessionModeSelect(pSession, pageBuf, pageLen);

    if (rc != MS_OK)
    {
        return rc;
    }

    if (sessionModeSense(pSession, PROTO_PAGE_FRAME, (uint8_t)AF5000_PAGE24_READ_LEN, pageBuf, sizeof pageBuf) !=
            MS_OK ||
        protoPage24Parse(pageBuf, sizeof pageBuf, &pState->page24) != MS_OK)
    {
        return MS_ERR_PROTO;
    }

    if (pState->page24.frameGroup != frameGroup)
    {
        minscanLog(MS_LOG_ERROR, "frame: readback group %u, want %u", pState->page24.frameGroup, frameGroup);
        return MS_ERR_PROTO;
    }

    pCarrier = scannerModelCarrierByMedia(pModel, pState->page24.media);

    if ((pCarrier == nullptr) || (pCarrier->family != pSession->carrier.type))
    {
        return MS_ERR_PROTO;
    }

    pSession->frameGroup = frameGroup;
    return MS_OK;
}
