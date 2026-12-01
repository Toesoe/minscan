/**
 * @file model.c
 * @author Toesoe
 * @brief scanner-model registry, identification, and lookup helpers
 * @version 0.1
 * @date 2026-12-01
 *
 * @copyright Copyright (c) 2026
 *
 * @note the registry is the only place that knows every supported model. each profile lives in its own backend
 *       directory; this file matches INQUIRY strings and resolves carriers.
 */

#include "model.h"

#include "src/core/backend/af5000/af5000.h"
#include "src/core/error.h"
#include "src/core/log.h"
#include "src/transport/transport.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static const struct ScannerModel *const scannerModels[] = {
    &af5000Model,
};

const struct ScannerModel *scannerModelById(enum ScannerModelId id)
{
    for (size_t i = 0; i < sizeof scannerModels / sizeof scannerModels[0]; i++)
    {
        if (scannerModels[i]->id == id)
        {
            return scannerModels[i];
        }
    }
    return nullptr;
}

const char *scannerModelName(enum ScannerModelId id)
{
    const struct ScannerModel *pModel = scannerModelById(id);

    return (pModel != nullptr) ? pModel->displayName : "unknown";
}

const struct ScannerModel *scannerModelDefault(void)
{
    if ((sizeof scannerModels / sizeof scannerModels[0]) == 1)
    {
        return scannerModels[0];
    }
    return nullptr;
}

static bool containsCI(const char *szHaystack, const char *szNeedle)
{
    if ((szHaystack == nullptr) || (szNeedle == nullptr))
    {
        return true;
    }

    const size_t needleLen = strlen(szNeedle);

    if (needleLen == 0)
    {
        return true;
    }

    for (const char *p = szHaystack; *p != '\0'; p++)
    {
        size_t i = 0;

        while ((i < needleLen) && (p[i] != '\0') &&
               (tolower((unsigned char)p[i]) == tolower((unsigned char)szNeedle[i])))
        {
            i++;
        }
        if (i == needleLen)
        {
            return true;
        }
    }
    return false;
}

static bool vendorMatches(const char *szVendor, const char *szMatch)
{
    if (szMatch == nullptr)
    {
        return true;
    }

    const size_t len = strlen(szMatch);

    for (size_t i = 0; i < len; i++)
    {
        if ((szVendor[i] == '\0') || (tolower((unsigned char)szVendor[i]) != tolower((unsigned char)szMatch[i])))
        {
            return false;
        }
    }
    return true;
}

const struct ScannerModel *scannerModelDetect(const struct Transport *pTransport)
{
    struct TransportInfo info;

    if (transportInfo(pTransport, &info) != MS_OK)
    {
        return nullptr;
    }

    for (size_t i = 0; i < sizeof scannerModels / sizeof scannerModels[0]; i++)
    {
        const struct ScannerModel  *pModel    = scannerModels[i];
        const struct ModelIdentity *pIdentity = pModel->pIdentity;

        if ((pIdentity->pdt != 0) && (info.pdt != pIdentity->pdt))
        {
            continue;
        }
        if (!vendorMatches(info.vendor, pIdentity->vendor))
        {
            continue;
        }
        if (!containsCI(info.product, pIdentity->product) && !containsCI(info.product, pIdentity->productAlt))
        {
            continue;
        }
        return pModel;
    }
    return nullptr;
}

struct ModelWalk
{
    ScannerModelVisitor pVisitor;
    void               *pCtx;
};

static int modelWalkCandidate(const char *szPath, void *pCtx)
{
    struct ModelWalk *pWalk = pCtx;
    struct Transport  transport;

    if (transportOpen(&transport, szPath) != MS_OK)
    {
        return 0; // gone, busy or not ours: keep walking
    }

    const struct ScannerModel *pModel = scannerModelDetect(&transport);
    int                        stop   = 0;

    if (pModel != nullptr)
    {
        minscanLog(MS_LOG_DEBUG, "detect: %s is %s", szPath, scannerModelName(pModel->id));

        if (pWalk->pVisitor != nullptr)
        {
            stop = (pWalk->pVisitor(szPath, pModel, pWalk->pCtx) != 0);
        }
    }

    transportClose(&transport);
    return stop;
}

int scannerModelEnumerate(ScannerModelVisitor pVisitor, void *pCtx)
{
    struct ModelWalk walk = {.pVisitor = pVisitor, .pCtx = pCtx};
    const int        rc   = transportEnumerate(modelWalkCandidate, &walk);

    // no inventory and no backend both mean "nothing attached", not a failure to enumerate
    if ((rc == MS_ERR_NOT_FOUND) || (rc == MS_ERR_UNSUPPORTED))
    {
        return MS_OK;
    }

    return rc;
}

struct ModelFind
{
    char                      *szPath;
    size_t                     pathLen;
    const struct ScannerModel *pModel;
    int                        count;
};

static int modelFindVisitor(const char *szPath, const struct ScannerModel *pModel, void *pCtx)
{
    struct ModelFind *pFind = pCtx;

    pFind->count++;

    if (pFind->count == 1)
    {
        snprintf(pFind->szPath, pFind->pathLen, "%s", szPath);
        pFind->pModel = pModel;
    }

    return 0; // keep walking so a second scanner is reported, not silently ignored
}

int scannerModelFind(char *szPath, size_t pathLen, const struct ScannerModel **ppModel)
{
    if ((szPath == nullptr) || (pathLen == 0))
    {
        return MS_ERR_RANGE;
    }

    struct ModelFind find = {.szPath = szPath, .pathLen = pathLen, .pModel = nullptr, .count = 0};

    const int rc = scannerModelEnumerate(modelFindVisitor, &find);

    if (rc != MS_OK)
    {
        return rc;
    }

    if (find.count == 0)
    {
        minscanLog(MS_LOG_ERROR, "detect: no supported scanner found");
        return MS_ERR_NOT_FOUND;
    }

    if (find.count > 1)
    {
        minscanLog(MS_LOG_ERROR, "detect: %d supported scanners; pass a device explicitly", find.count);
        return MS_ERR_RANGE;
    }

    if (ppModel != nullptr)
    {
        *ppModel = find.pModel;
    }

    minscanLog(MS_LOG_INFO, "detect: %s (%s)", szPath, scannerModelName(find.pModel->id));
    return MS_OK;
}

const struct ModelCarrier *scannerModelCarrier(const struct ScannerModel *pModel, enum Carrier family)
{
    if (pModel == nullptr)
    {
        pModel = scannerModelDefault();
    }

    if (pModel == nullptr)
    {
        return nullptr;
    }

    for (unsigned i = 0; i < pModel->carrierCount; i++)
    {
        if (pModel->pCarriers[i].family == family)
        {
            return &pModel->pCarriers[i];
        }
    }
    return nullptr;
}

const struct ModelCarrier *scannerModelCarrierByMedia(const struct ScannerModel *pModel, uint8_t mediaCode)
{
    if (pModel == nullptr)
    {
        pModel = scannerModelDefault();
    }

    if (pModel == nullptr)
    {
        return nullptr;
    }

    for (unsigned i = 0; i < pModel->carrierCount; i++)
    {
        if (pModel->pCarriers[i].mediaCode == mediaCode)
        {
            return &pModel->pCarriers[i];
        }
    }
    return nullptr;
}

int scannerModelMaxFrameGroup(const struct ScannerModel *pModel, enum Carrier carrier, unsigned *pMaxGroup)
{
    if (pMaxGroup == nullptr)
    {
        return MS_ERR_RANGE;
    }

    const struct ModelCarrier *pCarrier = scannerModelCarrier(pModel, carrier);

    if (pCarrier == nullptr)
    {
        return MS_ERR_RANGE;
    }

    *pMaxGroup = pCarrier->maxFrameGroup;
    return MS_OK;
}
