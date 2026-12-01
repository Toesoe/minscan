/**
 * @file window.c
 * @author Toesoe (code at toesoe dot dev)
 * @brief scan geometry: format presets, divisors, format window, frame aim and row units
 * @version 0.1
 * @date 17-11-2026
 *
 * @copyright Copyright (c) 2026
 *
 */

#include "window.h"

#include "src/core/error.h"
#include "src/core/model/model.h"
#include "src/core/wire/descriptor.h"

#include <math.h>
#include <stddef.h>

/**
 * @brief return the current lens stage's maximum DPI
 *
 * @param pModel scanner profile; nullptr uses the default model
 * @param carrier carrier (decides lens stage)
 * @return unsigned max DPI for requested stage, 0 when the carrier is unknown
 */
unsigned scanStageDPI(const struct ScannerModel *pModel, enum Carrier carrier)
{
    const struct ModelCarrier *pCarrier = scannerModelCarrier(pModel, carrier);

    return (pCarrier != nullptr) ? pCarrier->maxDPI : 0;
}

/**
 * @brief map a job to a job class + variant set
 *
 * @param pParams current set of descriptor params
 * @param pClassOut mapped class
 * @param pVariantOut mapped variant
 * @return int status code
 */
static int shapeFor(const struct DescriptorParameters *pParams, int *pClassOut, int *pVariantOut)
{
    if (!pClassOut || !pVariantOut)
    {
        return MS_ERR_RANGE;
    }

    int class = 0;

    switch (pParams->job)
    {
        case SCAN_JOB_PRESCAN:
        {
            class = 1;
            break;
        }
        case SCAN_JOB_FOCUS:
        case SCAN_JOB_FOCUS_OPEN:
        {
            class = 3;
            break;
        }
        default:
            break;
    }

    // variant precedence is arm -> focus -> IR; IR must not override either
    int variant = 0;

    if (pParams->job == SCAN_JOB_ARM)
    {
        variant = 1;
    }
    else if (class == 3)
    {
        variant = 2;
    }
    else if (pParams->ir)
    {
        variant = 3;
    }

    *pClassOut   = class;
    *pVariantOut = variant;
    return MS_OK;
}

/**
 * @brief map a job to a format window word and frame aim short
 *
 * @param pModel scanner profile
 * @param pParams current set of descriptor params
 * @param pFormatWindowOut mapped format window word
 * @param pFrameAimOut mapped frame aim short
 * @return int status code
 */
static int formatWindowAndAim(const struct ScannerModel *pModel, const struct DescriptorParameters *pParams, int class,
                              uint32_t *pFormatWindowOut, uint16_t *pFrameAimOut)
{
    if (!pParams || !pFormatWindowOut || !pFrameAimOut)
    {
        return MS_ERR_RANGE;
    }

    const struct ModelCarrier *pCarrier = scannerModelCarrier(pModel, pParams->carrier);

    if (pCarrier == nullptr)
    {
        return MS_ERR_RANGE;
    }

    if (class == 3)
    {
        *pFormatWindowOut = pCarrier->focusWindow;
        *pFrameAimOut     = pCarrier->focusAim;
        return MS_OK;
    }

    uint16_t aimBase = pCarrier->aimBaseA;

    if ((pParams->carrier == SCAN_CARRIER_35MM) && (pParams->slot != 0))
    {
        aimBase = pCarrier->aimBaseB;
    }

    if (pParams->film == SCAN_FILM_MONO)
    {
        aimBase = (uint16_t)(aimBase + pModel->pLimits->monoAimDelta);
    }

    *pFormatWindowOut = (uint32_t)pCarrier->formatGroup | ((uint32_t)pCarrier->formatStage << 8);
    *pFrameAimOut     = (uint16_t)(pCarrier->rowUnitFactor * aimBase);

    return MS_OK;
}

unsigned scanCoarseDivisor(unsigned div)
{
    if (div < 4)
    {
        return 1;
    }
    else if (div < 8)
    {
        return 2;
    }
    else if (div < 16)
    {
        return 4;
    }
    else
    {
        return 8;
    }
}

const struct DescriptorFormat *scanFormatByCode(const struct ScannerModel *pModel, uint16_t code)
{
    if (pModel == nullptr)
    {
        pModel = scannerModelDefault();
    }

    if (pModel == nullptr)
    {
        return nullptr;
    }

    for (unsigned i = 0; i < pModel->formatCount; i++)
    {
        const struct DescriptorFormat *pFormat = &pModel->pFormats[i];

        for (unsigned j = 0; j < pFormat->codeCount; j++)
        {
            if (pFormat->codes[j] == code)
            {
                return pFormat;
            }
        }
    }
    return nullptr;
}

const struct DescriptorFormat *scanDefaultFormatFor(const struct ScannerModel *pModel, enum Carrier carrier)
{
    const struct ModelCarrier *pCarrier = scannerModelCarrier(pModel, carrier);

    if (pCarrier == nullptr)
    {
        return nullptr;
    }
    return scanFormatByCode(pModel, pCarrier->defaultFormatCode);
}

int scanDivisorForDPI(const struct ScannerModel *pModel, enum Carrier carrier, unsigned dpi, unsigned *pDiv)
{
    const struct DescriptorFormat *pFormat;
    unsigned                       div;

    if (pDiv == nullptr || dpi == 0)
    {
        return MS_ERR_RANGE;
    }
    pFormat = scanDefaultFormatFor(pModel, carrier);
    if (pFormat == nullptr || pFormat->maxDPI % dpi != 0)
    {
        return MS_ERR_RANGE;
    }
    div = pFormat->maxDPI / dpi;
    switch (div)
    {
        case 1:
        case 2:
        case 4:
        case 8:
        case 16:
            *pDiv = div;
            return MS_OK;
        default:
            return MS_ERR_RANGE;
    }
}

int scanResolveWindow(const struct DescriptorParameters *pParams, struct Window *pOut)
{
    if ((pParams == nullptr) || (pOut == nullptr) || (pParams->div == 0))
    {
        return MS_ERR_RANGE;
    }

    const struct ScannerModel *pModel = (pParams->pModel != nullptr) ? pParams->pModel : scannerModelDefault();

    if (pModel == nullptr)
    {
        return MS_ERR_UNSUPPORTED;
    }

    const struct DescriptorFormat *pFormat = (pParams->formatCode != 0) ?
                                                 scanFormatByCode(pModel, pParams->formatCode) :
                                                 scanDefaultFormatFor(pModel, pParams->carrier);
    if (pFormat == nullptr)
    {
        return MS_ERR_RANGE;
    }

    const unsigned stageDPI = scanStageDPI(pModel, pParams->carrier);

    // the format row must belong to the configured lens stage
    if ((stageDPI == 0) || (pFormat->maxDPI != stageDPI))
    {
        return MS_ERR_RANGE;
    }

    const bool color = (pParams->film != SCAN_FILM_MONO);

    int class   = 0;
    int variant = 0;
    int rc      = shapeFor(pParams, &class, &variant);
    if (rc != MS_OK)
    {
        return rc;
    }

    const unsigned dpi = pFormat->maxDPI / pParams->div;
    if (dpi == 0)
    {
        return MS_ERR_RANGE;
    }

    const unsigned referenceDPI = stageDPI;
    const unsigned divisor      = referenceDPI / dpi;
    const double   ratio        = (double)referenceDPI / (double)dpi;
    const uint8_t  remainder    = (uint8_t)((ratio - trunc(ratio)) * 256.0);

    uint32_t formatWindow = 0;
    uint16_t frameAim     = 0;

    rc = formatWindowAndAim(pModel, pParams, class, &formatWindow, &frameAim);
    if (rc != MS_OK)
    {
        return rc;
    }
    if (pParams->job == SCAN_JOB_ARM)
    {
        frameAim = 0;
    }

    uint16_t width      = pFormat->width;
    uint16_t scaledRows = 1;

    if (class == 3)
    {
        width = pModel->pLimits->focusWidth;
    }
    else if (pParams->job != SCAN_JOB_ARM)
    {
        int rows = pFormat->height;

        if (color)
        {
            rows += pModel->pLimits->colorRowDelta;
        }
        if ((pParams->carrier == SCAN_CARRIER_120) && color && (pParams->job == SCAN_JOB_SCAN))
        {
            // the captured 6x9 color scan is 16 ref-px shorter; the delta above cancels it
            rows -= pModel->pLimits->colorRowDelta;
        }

        scaledRows = (uint16_t)((unsigned)pFormat->rowUnitFactor * (unsigned)rows);
    }

    unsigned rowUnit = (class == 0) ? scanCoarseDivisor(divisor) : divisor;

    rowUnit *= pFormat->rowUnitFactor;
    if (scaledRows == 1)
    {
        rowUnit = 1; // the fill skips the K scale when scaledRows == 1
    }

    uint8_t divisorField   = (uint8_t)divisor;
    uint8_t remainderField = remainder;

    if ((pParams->job == SCAN_JOB_ARM) || (class == 3))
    {
        divisorField   = 1;
        remainderField = 0;
    }

    pOut->pFormat        = pFormat;
    pOut->class          = class;
    pOut->variant        = variant;
    pOut->divisor        = divisor;
    pOut->formatWindow   = formatWindow;
    pOut->frameAim       = frameAim;
    pOut->width          = width;
    pOut->scaledRows     = scaledRows;
    pOut->rowUnit        = (uint8_t)rowUnit;
    pOut->divisorField   = divisorField;
    pOut->remainderField = remainderField;
    pOut->ratio          = ratio;
    return MS_OK;
}
