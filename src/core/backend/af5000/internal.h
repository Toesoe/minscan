/**
 * @file internal.h
 * @author Toesoe
 * @brief private definitions shared by the AF-5000 backend translation units
 * @version 0.1
 * @date 2026-12-01
 *
 * @copyright Copyright (c) 2026
 *
 * @note the backend owns every AF-5000 page, selector and descriptor detail. the session layer only sees the neutral
 *       @ref ModelOps hooks and @ref SessionObservation.
 */

#ifndef AF5000_INTERNAL_H_
#define AF5000_INTERNAL_H_

#include "src/core/model/model.h"
#include "src/core/scan/exposure.h"
#include "src/core/session/internal.h"
#include "src/core/wire/pages.h"

#include <stdbool.h>
#include <stdint.h>

#define AF5000_PAGE24_READ_LEN 9u  ///< page 0x24 MODE SENSE response length
#define AF5000_PAGE25_READ_LEN 11u ///< page 0x25 MODE SENSE response length
#define AF5000_PAGE28_READ_LEN 8u  ///< page 0x28 MODE SENSE response length

/** @brief AF-5000 state cached behind @ref Session::pModelCtx */
struct Af5000State
{
    struct ProtoPage24 page24;     ///< cached page 0x24 (frame group/media)
    struct ProtoPage25 page25;     ///< cached page 0x25 (lens stage/focus)
    struct ProtoPage28 page28;     ///< cached page 0x28 (job state/status)
    bool               pagesValid; ///< page24/25/28 cache is populated
    struct Sat         sat35;      ///< cached Sat quadruple for 35mm
    struct Sat         sat120;     ///< cached Sat quadruple for 120
};

_Static_assert(sizeof(struct Af5000State) <= SESSION_MODEL_STATE_BYTES, "AF-5000 state exceeds the inline buffer");

static inline struct Af5000State *af5000State(struct Session *pSession)
{
    return (struct Af5000State *)sessionModelState(pSession);
}

static inline const struct Af5000State *af5000StateConst(const struct Session *pSession)
{
    return (const struct Af5000State *)sessionModelStateConst(pSession);
}

// profile and operations, implemented in this directory
int  af5000Open(struct Session *pSession);
void af5000Close(struct Session *pSession);
int  af5000Observe(struct Session *pSession, struct SessionObservation *pOut);
int  af5000ReadCarrier(struct Session *pSession, enum Carrier *pOut);
int  af5000ReadExposure(struct Session *pSession);
int  af5000SelectLensStage(struct Session *pSession);
int  af5000SetFrameGroup(struct Session *pSession, unsigned frameGroup);
int  af5000Calibrate(struct Session *pSession);
int  af5000EnsureCalibrated(struct Session *pSession);
int  af5000ReadBase(struct Session *pSession, unsigned div, uint16_t **ppBase, int *pCols);
int  af5000Acquire(struct Session *pSession, const struct Acquisition *pAcquisition, struct Frame *pFrame);
int  af5000Autofocus(struct Session *pSession, unsigned frame, int16_t *pOutFocus);
int  af5000MeasureFocus(struct Session *pSession, int16_t focus, double *pOutScore);
int  af5000Park(struct Session *pSession);
int  af5000Eject(struct Session *pSession);

// helpers shared between backend translation units
const struct Sat *af5000SatFor(const struct Session *pSession, enum Carrier carrier);
bool              af5000SatIsZero(const struct Sat *pSat);
int af5000DeriveExposure(const struct Session *pSession, const struct Acquisition *pAcquisition, struct Exposure *pOut);
int af5000BuildJobDescriptor(const struct Session *pSession, const struct Acquisition *pAcquisition, enum Job job,
                             const struct Exposure *pExposure, struct Descriptor *pDescriptorOut);
int af5000BuildFocusDescriptor(const struct Session *pSession, enum Job job, const struct Exposure *pExposure,
                               struct Descriptor *pDescriptorOut);
struct Exposure af5000FocusExposureFor(enum Carrier carrier);
struct Exposure af5000FocusOpenExposureFor(enum Carrier carrier);
int             af5000WaitIdle(struct Session *pSession, unsigned timeoutMs);

#endif // AF5000_INTERNAL_H_
