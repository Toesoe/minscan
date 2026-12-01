/**
 * @file transport.h
 * @author Toesoe
 * @brief OS-independent SCSI transport interface
 * @version 0.1
 * @date 2026-11-05
 *
 * @copyright Copyright (c) 2026
 *
 * @note the core never includes <scsi/sg.h>. a backend supplies one @ref TransportOps table
 *
 * @note not thread-safe, use one handle per device
 */

#ifndef MINSCAN_TRANSPORT_H_
#define MINSCAN_TRANSPORT_H_

#include <stddef.h>
#include <stdint.h>

#define TRANSPORT_SENSE_MAX 32
#define TRANSPORT_CDB_MAX   16
#define TRANSPORT_PATH_MAX  128

/** @brief data-phase direction for @ref TransportOps::exec */
enum TransportDirection
{
    TRANSPORT_DIR_NONE = 0, ///< no data phase (TUR, 31/02 park)
    TRANSPORT_DIR_IN   = 1, ///< device -> host (READ, MODE SENSE)
    TRANSPORT_DIR_OUT  = 2, ///< host -> device (WRITE, MODE SELECT)
};

/** @brief how a backend carries SCSI commands */
enum TransportKind
{
    TRANSPORT_KIND_SCSI     = 0, ///< native SCSI/SPTI/scanner-class passthrough
    TRANSPORT_KIND_USB_BULK = 1, ///< vendor bulk framing over USB
};

/** @brief transport-neutral device identity (INQUIRY on a SCSI transport) */
struct TransportInfo
{
    enum TransportKind kind;        ///< backend kind
    char               vendor[9];   ///< trimmed INQUIRY vendor
    char               product[17]; ///< trimmed INQUIRY product
    uint8_t            pdt;         ///< SCSI peripheral device type
};

/** @brief result of one SCSI command */
struct TransportResult
{
    uint8_t  status;                     ///< SCSI status byte: 0x00 GOOD, 0x02 CHECK CONDITION, ...
    uint32_t backendStatus;              ///< backend detail for logs: Linux DID<<16|driver, Win32 GetLastError
    int32_t  resid;                      ///< residual bytes: requested minus transferred; 0 on a full transfer
    uint8_t  sense[TRANSPORT_SENSE_MAX]; ///< sense data; only meaningful on CHECK CONDITION
    size_t   senseLen;                   ///< valid bytes in @ref sense
};

struct Transport;

/** @brief visitor for @ref transportEnumerate
 *
 * @param szPath candidate device string accepted by @ref transportOpen
 * @param pCtx caller context
 * @return 0 to continue, non-zero to stop the walk
 */
typedef int (*TransportEnumFn)(const char *szPath, void *pCtx);

/** @brief portable backend vtable */
struct TransportOps
{
    enum TransportKind kind; ///< how this backend carries SCSI commands

    /** @brief list every candidate device this backend can see
     *
     * @param pFn called once per candidate; the backend makes no model or vendor decision
     * @param pCtx caller context
     * @return MS_OK when the walk completed, or an error when the inventory itself is unavailable
     */
    int (*enumerate)(TransportEnumFn pFn, void *pCtx);

    /** @brief open a device and attach backend state to the handle */
    int (*open)(struct Transport *pTransport, const char *szPath);

    /** @brief execute one CDB on an open transport */
    int (*exec)(const struct Transport *pTransport, const uint8_t *pCdb, const size_t cdbLen,
                enum TransportDirection dir, uint8_t *pBuf, size_t bufLen, unsigned timeoutMs,
                struct TransportResult *pRes);

    /** @brief close a transport and release backend state */
    void (*close)(struct Transport *pTransport);
};

/** @brief caller-owned transport handle */
struct Transport
{
    const struct TransportOps *pOps;                     ///< backend vtable; nullptr on a closed handle
    void                      *pCtx;                     ///< backend-private state; nullptr if unopened/closed
    char                       path[TRANSPORT_PATH_MAX]; ///< resolved device string
};

// implemented by the selected backend

/** @brief return the backend vtable for this platform */
const struct TransportOps *transportGetOps(void);

/** @brief walk every candidate device this backend can see
 *
 * @param pFn called once per candidate; no model or vendor filtering happens here
 * @param pCtx caller context
 * @return int status code; MS_ERR_UNSUPPORTED when the backend cannot enumerate
 *
 * @note callers that need a supported scanner open each candidate and match it against the model registry
 */
int transportEnumerate(TransportEnumFn pFn, void *pCtx);

/** @brief initialize a transport handle for a device
 *
 * @param pTransport caller-owned handle
 * @param path explicit device string; nullptr or "" is rejected so autodetect stays model-aware
 * @return int status code
 */
int transportOpen(struct Transport *pTransport, const char *path);

/** @brief device string the handle was opened with (resolved after autodetect) */
const char *transportPath(const struct Transport *pTransport);

/** @brief SCSI command carrier kind of the backend, without opening a device */
enum TransportKind transportKind(void);

/**
 * @brief read transport-neutral device identity
 *
 * @param pTransport open transport
 * @param pInfo receives kind, vendor, product and PDT
 * @return int status code; MS_ERR_PROTO when INQUIRY is rejected
 *
 * @note this is the one place that issues INQUIRY, so model detection never assumes a device path or a USB ID
 */
int transportInfo(const struct Transport *pTransport, struct TransportInfo *pInfo);

// CHECK CONDITION is a completed command; inspect status/sense
/** @brief execute one CDB on an open transport */
int transportExec(const struct Transport *pTransport, const uint8_t *pCdb, const size_t cdbLen,
                  enum TransportDirection dir, uint8_t *pBuf, size_t bufLen, unsigned timeoutMs,
                  struct TransportResult *pRes);

/** @brief close an open transport */
void transportClose(struct Transport *pTransport);

#endif // MINSCAN_TRANSPORT_H_
