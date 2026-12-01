/**
 * @file capi.h
 * @brief stable C ABI for embedding minscan
 *
 * The internals (struct Session/Frame/Transport) are deliberately hidden. A
 * session owns the scanner transport and the last frame; frames are planar
 * uint16_t buffers with a row stride that may exceed cols * 2.
 */
#ifndef MINSCAN_CAPI_H_
#define MINSCAN_CAPI_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct MsSession MsSession;

enum MsCarrier
{
    MS_API_MEDIA_35MM = 0,
    MS_API_MEDIA_120  = 1,
};

enum MsFilm
{
    MS_API_FILM_COLOR_NEG = 0,
    MS_API_FILM_COLOR_POS = 1,
    MS_API_FILM_MONO      = 2,
};

enum MsPhase
{
    MS_API_PHASE_CALIBRATE = 0,
    MS_API_PHASE_FOCUS     = 1,
    MS_API_PHASE_SCAN      = 2,
};

typedef struct MsLoadedCarrier
{
    int    type;        ///< @ref MsCarrier
    int    film;        ///< @ref MsFilm
    int    format_code; ///< 0 = default for media
    int    glassless;   ///< HA-P2 insert (120 only)
    double ev;          ///< exposure offset in stops
} MsLoadedCarrier;

typedef struct MsRequest
{
    int    dpi;
    int    frame_group; ///< 1-based group; 0 = current
    int    slot;        ///< 35mm only: 0 = A, 1 = B
    int    autofocus;
    int    capture_ir; ///< acquire the IR plane (4-plane read)
    int    ice;        ///< run minscan's ICE (otherwise raw IR is returned)
    int    prescan;    ///< hardware prescan/index pass (no arming, fixed div 8)
    int    glassless;  ///< 120 only: HA-P2 glassless insert
    double ev;
} MsRequest;

/** @brief progress callback: phase, done, total */
typedef void (*MsProgressFn)(void *ctx, int phase, int done, int total);

/** @brief device visitor for @ref ms_enumerate
 *
 * @p device is the string @ref ms_open accepts, @p modelId is the stable
 * scanner-model key and @p modelName is its display name
 */
typedef void (*MsDeviceFn)(void *ctx, const char *device, int modelId, const char *modelName);

/** @brief report every attached supported scanner
 *
 * @p fn is called once per device in inventory order; it may be nullptr to
 * only count
 */
int ms_enumerate(MsDeviceFn fn, void *ctx, char *err, size_t errlen);

/** @brief probe a device without keeping it open (enumeration)
 *
 * @p device may be nullptr or empty to autodetect a supported scanner.
 * @p media receives @ref MsMedia when a carrier is detected, or -1 when no
 * usable carrier is loaded. It may be nullptr.
 */
int ms_probe(const char *device, int *media, char *err, size_t errlen);

/** @brief autodetect a supported scanner without opening it
 *
 * @p device receives the device string and @p deviceLen is its size. Returns
 * MS_ERR_NOT_FOUND when nothing is attached and MS_ERR_RANGE when more than
 * one supported scanner is attached; use @ref ms_enumerate to list them.
 */
int ms_detect(char *device, size_t deviceLen, char *err, size_t errlen);

/** @brief open the transport; configure before scanning
 *
 * @p device may be nullptr or empty to autodetect a supported scanner, which
 * fails when more than one is attached.
 */
MsSession *ms_open(const char *device, char *err, size_t errlen);

/** @brief close the transport and free the last frame */
void ms_close(MsSession *session);

/** @brief device path the session opened (resolved after autodetect); nullptr for a null session */
const char *ms_device(const MsSession *session);

/** @brief bind a carrier and read its pages; call again after a carrier switch */
int ms_configure(MsSession *session, const MsLoadedCarrier *carrier, char *err, size_t errlen);

/** @brief force the vendor calibration ladder (normally automatic on first scan) */
int ms_calibrate(MsSession *session, MsProgressFn progress, void *ctx, char *err, size_t errlen);

/** @brief acquire and process one frame; the result stays in the session */
int ms_scan(MsSession *session, const MsRequest *request, MsProgressFn progress, void *ctx, char *err, size_t errlen);

/** @brief request cancellation from a progress callback or another thread */
void ms_cancel(MsSession *session);

/** @brief geometry of the last frame; row_stride is in bytes */
int ms_frame_geometry(const MsSession *session, int *rows, int *cols, int *planes, size_t *row_stride);

/** @brief plane pointer (R=0, G=1, B=2, IR=3), valid until the next scan/close */
const uint16_t *ms_frame_plane(const MsSession *session, int plane);

/** @brief free the last frame */
void ms_frame_free(MsSession *session);

/** @brief eject the carrier (31 00); returns 0 on success */
int ms_eject(MsSession *session, char *err, size_t errlen);

/** @brief detected model key (stable enum), or -1 when the session is null or not configured */
int ms_model_id(const MsSession *session);

/** @brief detected model display name, or nullptr when the session is null or not configured */
const char *ms_model_name(const MsSession *session);

#ifdef __cplusplus
}
#endif

#endif // MINSCAN_CAPI_H_
