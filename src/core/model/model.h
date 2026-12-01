/**
 * @file model.h
 * @author Toesoe
 * @brief declarative scanner-model profile and per-model operation table
 * @version 0.1
 * @date 2026-12-01
 *
 * @copyright Copyright (c) 2026
 *
 * @note this header is deliberately neutral: it forward-declares the session and transport so scan/, image/ and
 *       session/ can all include it without a cycle. each scanner model owns one backend under src/core/backend/;
 *       the backend supplies both the declarative profile and the ModelOps implementation.
 */
#ifndef MINSCAN_MODEL_H_
#define MINSCAN_MODEL_H_

#include "src/core/scan/request.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct Acquisition;
struct Frame;
struct Session;
struct Transport;

/** @brief stable model key; the display name is derived from this */
enum ScannerModelId
{
    SCANNER_MODEL_AF5000 = 0, ///< Minolta DiMAGE Scan Multi Pro (2887)
    SCANNER_MODEL_COUNT
};

/** @brief vendor format codes from the FUN_10008ab0 table */
#define SCAN_FORMAT_35MM    1u
#define SCAN_FORMAT_6X45    2u
#define SCAN_FORMAT_6X6     4u
#define SCAN_FORMAT_6X7     8u
#define SCAN_FORMAT_6X8     0x10u
#define SCAN_FORMAT_6X9     0x20u
#define SCAN_FORMAT_6X9_ALT 0x80u

/** @brief one vendor format-preset row (FUN_10008ab0) */
struct DescriptorFormat
{
    const uint16_t *codes; ///< vendor format codes that share this row
    unsigned        codeCount;
    const char     *name;          ///< diagnostic name
    uint8_t         rowUnitFactor; ///< K: 3 for 6x formats, 2 for 35 mm
    uint16_t        width;         ///< full-frame columns
    uint16_t        height;        ///< full-frame wire rows
    uint16_t        maxDPI;        ///< stage maximum
    uint16_t        prescanWidth;  ///< prescan columns
    uint16_t        prescanHeight; ///< prescan rows
    uint16_t        prescanDPI;    ///< prescan dpi
};

/** @brief how a model identifies itself on an opened transport (INQUIRY strings) */
struct ModelIdentity
{
    const char *vendor;     ///< case-insensitive vendor prefix, e.g. "MINOLTA"
    const char *product;    ///< case-insensitive product substring, e.g. "SCAN MULTI"
    const char *productAlt; ///< optional second product substring, e.g. the model number
    uint8_t     pdt;        ///< SCSI peripheral device type; 6 = scanner
};

/** @brief device-wide geometry and pipeline capabilities */
struct ModelLimits
{
    unsigned maxCols[SCAN_CARRIER_COUNT]; ///< full-width columns per carrier family
    unsigned maxRows[SCAN_CARRIER_COUNT]; ///< full-height rows per carrier family
    unsigned divisorMax;                  ///< largest supported resolution divisor
    uint8_t  planes;                      ///< maximum planes per row
    bool     hasIR;                       ///< model can deliver an IR plane
    bool     mirrored;                    ///< sensor rows are delivered bottom-up
    uint8_t  colorRowDelta;               ///< extra reference rows on a colour scan
    uint16_t focusWidth;                  ///< fixed focus-block column count
    uint8_t  monoAimDelta;                ///< mono film frame-aim shift
    double   baseGain[3];                 ///< 0x83 factory-bank strength, R/G/B
};

/** @brief carrier-family data and the geometry the format window needs */
struct ModelCarrier
{
    enum Carrier family;            ///< shared pipeline behaviour (35mm / 120)
    const char  *label;             ///< CLI/diagnostic label, e.g. "35mm", "6x9"
    uint8_t      mediaCode;         ///< value of page 0x24 media (or the model's carrier source)
    uint16_t     defaultFormatCode; ///< format row used when the caller asks for 0
    uint16_t     maxDPI;            ///< lens-stage maximum
    unsigned     maxFrameGroup;     ///< 1-based frame groups
    uint8_t      rowUnitFactor;     ///< K in the descriptor row unit
    uint16_t     focusWindow;       ///< format-window word for focus-class blocks
    uint16_t     focusAim;          ///< frame aim for focus-class blocks
    uint8_t      formatGroup;       ///< format-window group byte
    uint8_t      formatStage;       ///< format-window stage byte
    uint16_t     aimBaseA;          ///< frame-aim base, slot A
    uint16_t     aimBaseB;          ///< frame-aim base, slot B
};

/** @brief calibration-ladder and exposure-readback constants */
struct ModelCalibration
{
    uint8_t  ladderFirst35;  ///< first ladder state on 35 mm
    uint8_t  ladderFirst120; ///< first ladder state on 120
    uint8_t  ladderSteps;    ///< states per sweep
    uint16_t satWord35;      ///< selector word for the 35 mm exposure quadruple
    uint16_t satWord120;     ///< selector word for the 120 exposure quadruple
    bool     pageStatus;     ///< page 0x28 status is the calibration authority
};

/**
 * @brief neutral snapshot the backend fills from its own device state
 *
 * @note this is the only device state the session reads. page numbers, descriptor bytes and selector words stay in the
 *       backend; @ref Session::pModelCtx carries whatever the backend needs between calls.
 */
struct SessionObservation
{
    bool         carrierValid; ///< false when no usable carrier is fitted
    enum Carrier carrier;      ///< observed carrier when @ref carrierValid
    uint16_t     maxDPI;       ///< lens stage currently reported by the device
    int16_t      focus;        ///< current focus position
    unsigned     frameGroup;   ///< active frame group
};

/**
 * @brief per-model operations
 *
 * @note every hook takes the session so a backend can keep private state behind @ref Session::pModelCtx. carrier
 *       policy (calibration invalidation) stays in the session; the backend only reports what it sees.
 */
struct ModelOps
{
    int (*open)(struct Session *pSession);
    void (*close)(struct Session *pSession);
    int (*observe)(struct Session *pSession, struct SessionObservation *pOut);
    int (*readCarrier)(struct Session *pSession, enum Carrier *pOut);
    int (*readExposure)(struct Session *pSession);
    int (*calibrate)(struct Session *pSession);
    int (*ensureCalibrated)(struct Session *pSession);
    int (*readBase)(struct Session *pSession, unsigned div, uint16_t **ppBase, int *pCols);
    int (*selectLensStage)(struct Session *pSession);
    int (*setFrameGroup)(struct Session *pSession, unsigned frameGroup);
    int (*acquire)(struct Session *pSession, const struct Acquisition *pAcquisition, struct Frame *pFrame);
    int (*autofocus)(struct Session *pSession, unsigned frame, int16_t *pOutFocus);
    int (*measureFocus)(struct Session *pSession, int16_t focus, double *pOutScore);
    int (*park)(struct Session *pSession);
    int (*eject)(struct Session *pSession);
};

/** @brief one scanner model */
struct ScannerModel
{
    enum ScannerModelId            id;          ///< stable key
    const char                    *displayName; ///< human-readable name shown by the API
    const struct ModelIdentity    *pIdentity;   ///< INQUIRY match rule
    const struct ModelLimits      *pLimits;     ///< geometry and capabilities
    const struct ModelCarrier     *pCarriers;   ///< carrier table
    unsigned                       carrierCount;
    const struct DescriptorFormat *pFormats; ///< format-preset table
    unsigned                       formatCount;
    const struct ModelCalibration *pCalibration;
    const struct ModelOps         *pOps;    ///< operation table
    const void                    *pVendor; ///< model-private quirks
};

/** @brief display name for a model key; "unknown" for an invalid key */
const char *scannerModelName(enum ScannerModelId id);

/** @brief model entry for a key, or nullptr */
const struct ScannerModel *scannerModelById(enum ScannerModelId id);

/** @brief the only model when exactly one is registered; used by pre-open CLI validation */
const struct ScannerModel *scannerModelDefault(void);

/**
 * @brief identify a model from the opened transport's INQUIRY data
 *
 * @param pTransport open transport
 * @return const struct ScannerModel* matched model, or nullptr when unsupported
 */
const struct ScannerModel *scannerModelDetect(const struct Transport *pTransport);

/**
 * @brief visitor for @ref scannerModelEnumerate
 *
 * @param szPath device string accepted by @ref transportOpen
 * @param pModel matched profile
 * @param pCtx caller context
 * @return 0 to continue the walk, non-zero to stop
 */
typedef int (*ScannerModelVisitor)(const char *szPath, const struct ScannerModel *pModel, void *pCtx);

/**
 * @brief walk every attached device and report each one that the registry recognises
 *
 * @param pVisitor called once per supported device in inventory order; may be nullptr to only count
 * @param pCtx caller context
 * @return int status code; MS_ERR_NOT_FOUND when the backend has no inventory, otherwise MS_OK
 *
 * @note this is what makes autodetect model-agnostic: the transport lists candidates, this opens each one, reads its
 *       INQUIRY identity and matches the registry. multiple supported scanners are all reported.
 */
int scannerModelEnumerate(ScannerModelVisitor pVisitor, void *pCtx);

/**
 * @brief resolve the single attached supported scanner
 *
 * @param szPath receives the device string
 * @param pathLen size of @p szPath
 * @param ppModel receives the matched profile, or nullptr when the caller only needs the path
 * @return int status code; MS_ERR_NOT_FOUND for none, MS_ERR_RANGE for more than one
 *
 * @note ambiguous inventories are rejected rather than silently picking one; callers that can offer a choice should
 *       use @ref scannerModelEnumerate
 */
int scannerModelFind(char *szPath, size_t pathLen, const struct ScannerModel **ppModel);

/** @brief carrier entry for a family, or nullptr */
const struct ModelCarrier *scannerModelCarrier(const struct ScannerModel *pModel, enum Carrier family);

/** @brief carrier entry for a model-specific media code, or nullptr */
const struct ModelCarrier *scannerModelCarrierByMedia(const struct ScannerModel *pModel, uint8_t mediaCode);

/** @brief maximum frame group for a carrier family; MS_ERR_RANGE for an unknown carrier */
int scannerModelMaxFrameGroup(const struct ScannerModel *pModel, enum Carrier carrier, unsigned *pMaxGroup);

#endif // MINSCAN_MODEL_H_
