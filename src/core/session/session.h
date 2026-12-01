/**
 * @file session.h
 * @author Toesoe
 * @brief carrier/session state machine: lens, frame, job descriptor, burst, focus
 * @version 0.1
 * @date 2026-11-05
 *
 * @copyright Copyright (c) 2026
 *
 * @note session owns device state, transport owns only the SCSI handle
 */
#ifndef MINSCAN_SESSION_H_
#define MINSCAN_SESSION_H_

#include "src/core/frame.h"
#include "src/core/model/model.h"
#include "src/core/scan/request.h"
#include "src/transport/transport.h"

#include <signal.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/** @brief carrier configuration; supplied by user but validated against scanner readings where possible */
struct LoadedCarrier
{
    enum Carrier  type;       ///< 35mm or 120
    enum FilmType film;       ///< host-side film identity (color neg/pos, b/w)
    uint16_t      formatCode; ///< vendor format code; 0 = default for @ref Carrier
    bool          glassless;  ///< glassless carrier/insert (only applicable for 120)
    int           uniA;       ///< UniA (multi-format) holder/insert
    double        ev;         ///< default manual exposure offset
};

/** @brief one prescan/scan request */
struct Acquisition
{
    enum Job job;        ///< job type: prescan, scan, arming or focus
    unsigned div;        ///< resolution divisor
    unsigned frameGroup; ///< 1-based group; 0 = leave the current group alone
    unsigned slot;       ///< 35 mm only: 0 = A, 1 = B inside the group
    bool     ir;         ///< also read IR in the current run. faster when false
    unsigned readPasses; ///< multisampling factor; 0 = default
    int16_t  focus;      ///< 0 = use device's stored focus
    double   ev;         ///< exposure offset in stops
};

/** @brief optional per-step focus observer */
typedef void (*FocusLogFn)(void *pCtx, const char *szTag, int16_t focus, double metric);

/** @brief coarse progress phases reported by the session */
enum SessionPhase
{
    SESSION_PHASE_CALIBRATE = 0,
    SESSION_PHASE_FOCUS     = 1,
    SESSION_PHASE_SCAN      = 2,
};

/** @brief progress callback: phase, done, total */
typedef void (*SessionProgressFn)(void *pCtx, int phase, int done, int total);

/** @brief inline storage for a model backend's private state */
#define SESSION_MODEL_STATE_BYTES 512u

/** @brief session/device state */
struct Session
{
    const struct Transport    *pTransport; ///< open transport; not owned
    const struct ScannerModel *pModel;     ///< detected scanner
    void                      *pModelCtx;  ///< backend state, points at @ref modelState by default
    struct LoadedCarrier       carrier;    ///< carrier configuration

    uint16_t     dpi;             ///< current device dpi
    int16_t      focus;           ///< last committed focus
    unsigned     frameGroup;      ///< active frame group
    bool         isCalibrated;    ///< whether this session has valid shading calibration
    enum Carrier calibratedMedia; ///< carrier media used for the last successful calibration
    bool         carrierSwitched; ///< sessionCheckCarrier saw a different carrier; do not restore cached calibration

    _Alignas(16) unsigned char modelState[SESSION_MODEL_STATE_BYTES]; ///< backing storage for @ref pModelCtx

    FocusLogFn pFocusLog; ///< optional focus-step observer
    void      *pFocusCtx; ///< context for @ref pFocusLog

    SessionProgressFn     pProgress;             ///< optional coarse progress observer
    void                 *pProgressCtx;          ///< context for @ref pProgress
    _Atomic bool          cancelRequested;       ///< set by the API from another thread
    volatile sig_atomic_t signalCancelRequested; ///< set by a CLI signal handler
};

/** @brief true when either an API thread or a signal handler requested cancellation */
static inline bool sessionCancelRequested(const struct Session *pSession)
{
    return atomic_load_explicit(&pSession->cancelRequested, memory_order_relaxed) ||
           (pSession->signalCancelRequested != 0);
}

/** @brief backend state, falls back to inline buffer when caller skips setup */
static inline void *sessionModelState(struct Session *pSession)
{
    return (pSession->pModelCtx != nullptr) ? pSession->pModelCtx : (void *)pSession->modelState;
}

/** @brief mirrors @ref sessionModelState */
static inline const void *sessionModelStateConst(const struct Session *pSession)
{
    return (pSession->pModelCtx != nullptr) ? pSession->pModelCtx : (const void *)pSession->modelState;
}

/** @brief bind a model and point its backend at the inline state buffer */
static inline void sessionBindModel(struct Session *pSession, const struct ScannerModel *pModel)
{
    pSession->pModel    = pModel;
    pSession->pModelCtx = (pModel != nullptr) ? (void *)pSession->modelState : nullptr;
}

/**
 * @brief bind a transport and carrier, wait for the device, and cache its state
 *
 * @param pSession session to initialise; zeroed and populated here
 * @param pTransport open transport; borrowed, not owned
 * @param pCarrier carrier configuration; copied into the session
 * @return int status code
 *
 * @note resolves the model by INQUIRY, resolves the format row, waits ready, asks the backend for a neutral
 *       observation, verifies that the observed carrier matches @p pCarrier, then refreshes the exposure reference.
 *       call before any other session operation
 */
int sessionInit(struct Session *pSession, struct Transport *pTransport, struct LoadedCarrier *pCarrier);

/**
 * @brief bind an explicit scanner model instead of detecting one by INQUIRY
 *
 * @param pSession session to initialise; zeroed and populated here
 * @param pTransport open transport; borrowed, not owned
 * @param pCarrier carrier configuration; copied into the session
 * @param pModel model profile to use; nullptr detects from the transport
 * @return int status code
 *
 * @note the test harness and a future ``--model`` override use this to skip detection
 */
int sessionInitModel(struct Session *pSession, struct Transport *pTransport, struct LoadedCarrier *pCarrier,
                     const struct ScannerModel *pModel);

/**
 * @brief release backend resources held by an initialised session
 *
 * @param pSession session from @ref sessionInit
 *
 * @note does not close the transport, which the caller owns. safe to call more than once
 */
void sessionDestroy(struct Session *pSession);

/**
 * @brief poll TUR until the mechanism is ready
 *
 * @param pSession pointer to active session
 * @param timeoutMs overall timeout; 0 = 60 s
 * @return int status code; MS_ERR_NOT_READY on timeout or a hard sense
 *
 * @note talks to the transport directly instead of sessionExecCdb so it owns the retry policy: busy, unit-attention and
 *       becoming-ready are retried, anything else returns immediately
 */
int sessionWaitReady(struct Session *pSession, unsigned timeoutMs);

/**
 * @brief ask the backend for a neutral snapshot of the current device state
 *
 * @param pSession pointer to active session
 * @param pOut snapshot to fill; carrierValid is false when no usable carrier is fitted
 * @return int status code, MS_ERR_PROTO if a device page cannot be read
 */
int sessionObserve(struct Session *pSession, struct SessionObservation *pOut);

/**
 * @brief select the lens stage implied by the carrier
 *
 * @param pSession pointer to active session
 * @return int status code
 *
 * @note the backend re-reads the live stage first because it can differ from the cached one (3200 until a 35 mm
 *       carrier is inserted and enumerated, 4800 after). a stage change resets focus to 0
 */
int sessionSelectLensStage(struct Session *pSession);

/**
 * @brief select a frame group
 *
 * @param pSession pointer to active session
 * @param frameGroup 1-based group, within the carrier's maximum
 * @return int status code
 *
 * @note 0 is rejected, it is not a frame position and rams the carrier into the housing. the carrier is verified
 *       against the configured type before the move
 */
int sessionSetFrameGroup(struct Session *pSession, unsigned frameGroup);

/**
 * @brief re-read the carrier and invalidate calibration if its type changed
 *
 * @param pSession pointer to active session
 * @return int status code
 *
 * @note eject/reinsert of the same carrier (the device reporting no carrier in between) does not invalidate but a
 *       format switch does, so the next acquire or autofocus recalibrates
 */
int sessionCheckCarrier(struct Session *pSession);

/**
 * @brief run the carrier-specific calibration ladder
 *
 * @param pSession pointer to active session
 * @return int status code
 *
 * @note the backend runs whatever sequence its mechanism needs, re-reads its exposure reference afterwards, and only
 *       sets the calibration flag on success
 */
int sessionCalibrate(struct Session *pSession);

/**
 * @brief reuse a persistent or device-reported calibration, otherwise run the ladder
 *
 * @param pSession pointer to active session
 * @return int status code
 *
 * @note the backend decides when the device requires a fresh calibration; a cache miss falls back to
 *       @ref sessionCalibrate
 */
int sessionEnsureCalibrated(struct Session *pSession);

/**
 * @brief read the model's base (gain) reference for the 4-plane/IR path, decimated to the scan divisor
 *
 * @param pSession pointer to active session
 * @param div scan divisor. the table is averaged down to cols/div columns
 * @param [out] ppBase malloc'd 4-plane table, nullptr on failure
 * @param [out] pCols columns per plane in @p ppBase
 * @return int status code
 *
 * @note the 3-plane path does not need it. free the result!
 */
int sessionReadBase(struct Session *pSession, unsigned div, uint16_t **ppBase, int *pCols);

/**
 * @brief run one prescan or scan
 *
 * @param pSession pointer to active session
 * @param pAcquisition request: job, divisor, frame group, slot, IR, passes, focus and EV
 * @param [out] pFrame allocated frame, zeroed on entry
 * @return int status code
 */
int sessionAcquire(struct Session *pSession, const struct Acquisition *pAcquisition, struct Frame *pFrame);

/**
 * @brief run a focus sweep and commit the best position
 *
 * @param pSession pointer to active session
 * @param frame 1-based frame group to measure on
 * @param [out] pOutFocus committed focus position
 * @return int status code
 *
 * @note runs the opener, a coarse sweep across the focus range, then a fine sweep around the peak. the final focus
 *       write commits the position and is read back from the device. parks on exit
 */
int sessionAutofocus(struct Session *pSession, unsigned frame, int16_t *pOutFocus);

/**
 * @brief measure the focus score at one position and commit it
 *
 * @param pSession pointer to active session
 * @param focus focus position to measure, within SESSION_FOCUS_MIN..MAX
 * @param [out] pOutScore mean focus score over the reads
 * @return int status code
 *
 * @note writes a focus measurement, takes the model's measurement reads, then verifies the commit against the device
 *       and stores it as the session focus. does not park
 */
int sessionMeasureFocus(struct Session *pSession, int16_t focus, double *pOutScore);

/**
 * @brief send the vendor park command
 *
 * @param pSession pointer to active session
 * @return int status code
 */
int sessionPark(struct Session *pSession);

/**
 * @brief send the vendor eject command (31 00) over an open transport
 *
 * @param pTransport open transport; no session or carrier configuration is needed
 * @return int status code
 *
 * @note eject is valid before @ref sessionInit: the CLI and ``ms_eject`` use this
 *       form so a carrier can be ejected without configuring one first
 */
int sessionEjectTransport(const struct Transport *pTransport);

/**
 * @brief send the vendor eject command (31 00) on a configured session
 *
 * @param pSession pointer to active session
 * @return int status code
 */
int sessionEject(struct Session *pSession);

#endif // MINSCAN_SESSION_H_
