/**
 * @file profile.c
 * @author Toesoe
 * @brief Minolta DiMAGE Scan Multi Pro (AF-5000) model profile and operation table
 * @version 0.1
 * @date 2026-12-01
 *
 * @copyright Copyright (c) 2026
 *
 * @note the profile data and the vtable are the only things the registry needs. the operation bodies live beside this
 *       file in the AF-5000 backend.
 */

#include "internal.h"
#include "src/core/wire/scsi.h"

// vendor format-preset table (FUN_10008ab0)
static const uint16_t af5000Codes35mm[] = {SCAN_FORMAT_35MM};
static const uint16_t af5000CodesB680[] = {SCAN_FORMAT_6X8};
static const uint16_t af5000CodesB690[] = {SCAN_FORMAT_6X9, SCAN_FORMAT_6X9_ALT};
static const uint16_t af5000CodesB645[] = {SCAN_FORMAT_6X45};
static const uint16_t af5000CodesB660[] = {SCAN_FORMAT_6X6};
static const uint16_t af5000CodesB670[] = {SCAN_FORMAT_6X7};

static const struct DescriptorFormat af5000Formats[] = {
    {af5000Codes35mm, 1, "35mm",       2, 4728, 7008,  4800, 591, 876,  600},
    {af5000CodesB680, 1, "B680",       3, 7128, 9720,  3200, 891, 1215, 400},
    {af5000CodesB690, 2, "B690 (6x9)", 3, 7128, 10560, 3200, 891, 1320, 400},
    {af5000CodesB645, 1, "B645",       3, 7128, 5376,  3200, 891, 672,  400},
    {af5000CodesB660, 1, "B660 (6x6)", 3, 7128, 7128,  3200, 891, 891,  400},
    {af5000CodesB670, 1, "B670 (6x7)", 3, 7128, 8832,  3200, 891, 1104, 400},
};

static const struct ModelCarrier af5000Carriers[] = {
    {
     .family            = SCAN_CARRIER_35MM,
     .label             = "35mm",
     .mediaCode         = PROTO_MEDIA_CODE_35MM,
     .defaultFormatCode = SCAN_FORMAT_35MM,
     .maxDPI            = PROTO_MAX_DPI_35MM,
     .maxFrameGroup     = PROTO_MAX_FRAME_GROUP_35,
     .rowUnitFactor     = 2,
     .focusWindow       = 0x113bu,
     .focusAim          = 21338u,
     .formatGroup       = 0xf3u,
     .formatStage       = 0x04u,
     .aimBaseA          = 1977u,
     .aimBaseB          = 9158u, // slot B is slot A plus one 38 mm pitch (7181 rows @4800)
    },
    {
     .family            = SCAN_CARRIER_120,
     .label             = "120",
     .mediaCode         = PROTO_MEDIA_CODE_120,
     .defaultFormatCode = SCAN_FORMAT_6X9,
     .maxDPI            = PROTO_MAX_DPI_120,
     .maxFrameGroup     = PROTO_MAX_FRAME_GROUP_120,
     .rowUnitFactor     = 3,
     .focusWindow       = 0x0dbbu,
     .focusAim          = 19749u,
     .formatGroup       = 0x43u,
     .formatStage       = 0x00u,
     .aimBaseA          = 1272u,
     .aimBaseB          = 1272u,
     },
};

static const struct ModelLimits af5000Limits = {
    .maxCols       = {[SCAN_CARRIER_35MM] = 4728, [SCAN_CARRIER_120] = 7128},
    .maxRows       = {[SCAN_CARRIER_35MM] = 7024, [SCAN_CARRIER_120] = 10560},
    .divisorMax    = 16,
    .planes        = 4,
    .hasIR         = true,
    .mirrored      = false,
    .colorRowDelta = 16,
    .focusWidth    = 256,
    .monoAimDelta  = 8,
    .baseGain      = {0.103, 0.103, 0.091},
};

static const struct ModelCalibration af5000Calibration = {
    .ladderFirst35  = 0x06,
    .ladderFirst120 = 0x03,
    .ladderSteps    = 3,
    .satWord35      = 0x0004u,
    .satWord120     = 0x0009u,
    .pageStatus     = true,
};

static const struct ModelIdentity af5000Identity = {
    .vendor     = "MINOLTA",
    .product    = "SCAN MULTI",
    .productAlt = "2887",
    .pdt        = 6,
};

static const struct ModelOps af5000Ops = {
    .open             = af5000Open,
    .close            = af5000Close,
    .observe          = af5000Observe,
    .readCarrier      = af5000ReadCarrier,
    .readExposure     = af5000ReadExposure,
    .calibrate        = af5000Calibrate,
    .ensureCalibrated = af5000EnsureCalibrated,
    .readBase         = af5000ReadBase,
    .selectLensStage  = af5000SelectLensStage,
    .setFrameGroup    = af5000SetFrameGroup,
    .acquire          = af5000Acquire,
    .autofocus        = af5000Autofocus,
    .measureFocus     = af5000MeasureFocus,
    .park             = af5000Park,
    .eject            = af5000Eject,
};

const struct ScannerModel af5000Model = {
    .id           = SCANNER_MODEL_AF5000,
    .displayName  = "DiMAGE Scan Multi Pro",
    .pIdentity    = &af5000Identity,
    .pLimits      = &af5000Limits,
    .pCarriers    = af5000Carriers,
    .carrierCount = sizeof af5000Carriers / sizeof af5000Carriers[0],
    .pFormats     = af5000Formats,
    .formatCount  = sizeof af5000Formats / sizeof af5000Formats[0],
    .pCalibration = &af5000Calibration,
    .pOps         = &af5000Ops,
    .pVendor      = nullptr,
};
