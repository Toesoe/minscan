/**
 * @file internal.h
 * @brief framework helpers shared by the session layer and model backends
 * @version 0.1
 * @date 18-11-2026
 *
 * @copyright Copyright (c) 2026
 *
 * @note this is the API a model backend may use. device pages, page lengths and selector words do not belong here;
 *       they live under src/core/backend/.
 */

#ifndef SESSION_INTERNAL_H_
#define SESSION_INTERNAL_H_

#include "session.h"
#include "src/core/wire/cdb.h"
#include "src/core/wire/descriptor.h"
#include "src/core/wire/scsi.h"
#include "src/transport/transport.h"

#define SESSION_READ_TIMEOUT_MS 10000u
#define SESSION_SENSE_FIXED_LEN 14u ///< fixed sense: key at +2, asc at +12, ascq at +13

#define SESSION_FOCUS_MIN       (-250)
#define SESSION_FOCUS_MAX       250

// io.c

/**
 * @brief log a failed command and return MS_ERR_PROTO
 *
 * @param szOperation string containing error type (e.g. "mode select")
 * @param pRes pointer to transfer result containing error code
 * @return int status code
 */
int sessionLogScsiError(const char *szOperation, const struct TransportResult *pRes);

/**
 * @brief execute a CDB, wrapped in retry policy
 *
 * @param pSession pointer to active session
 * @param pCdb pointer to cdb
 * @param cdbLen length of cdb
 * @param dir command direction (TRANSPORT_DIR_NONE/IN/OUT)
 * @param pBuf pointer to buffer for data phase; can be null
 * @param bufLen length of data in pBuf
 * @param timeoutMs timeout per attempt, in milliseconds
 * @param pRes status, sense and resid land here
 * @return int status code. also returns MS_OK on a CHECK CONDITION so callers can log sense
 */
int sessionExecCdb(struct Session *pSession, const uint8_t *pCdb, size_t cdbLen, enum TransportDirection dir,
                   uint8_t *pBuf, size_t bufLen, unsigned timeoutMs, struct TransportResult *pRes);

/**
 * @brief read a single page (MODE SENSE(6))
 *
 * @param pSession pointer to active session
 * @param page page code to read
 * @param allocLen the allocation-length byte for this read
 * @param pBuf pointer to destination buffer
 * @param len length of data buffer: 1..255
 * @return int status code
 */
int sessionModeSense(struct Session *pSession, uint8_t page, uint8_t allocLen, uint8_t *pBuf, size_t len);

/**
 * @brief write a single page (MODE SELECT(6))
 *
 * @param pSession pointer to active session
 * @param pData pointer to data buffer to write
 * @param len length of data buffer
 * @return int status code
 */
int sessionModeSelect(struct Session *pSession, uint8_t *pData, size_t len);

/**
 * @brief write the full scan descriptor (WRITE(10)). 10s timeout.
 *
 * @param pSession pointer to active session
 * @param pDescriptor pointer to descriptor to write
 * @return int status code
 */
int sessionWriteDescriptor(struct Session *pSession, const struct Descriptor *pDescriptor);

/**
 * @brief fetch a parameter (READ(10))
 *
 * @param pSession pointer to active session
 * @param selector selector byte for parameter
 * @param word parameter word
 * @param pBuf pointer to destination buffer
 * @param len length of destination buffer
 * @return int status code
 */
int sessionReadParam(struct Session *pSession, uint8_t selector, uint16_t word, uint8_t *pBuf, size_t len);

/**
 * @brief stop the mechanism. sends an ignored TUR and the park command
 *
 * @param pSession pointer to active session
 * @return int status code
 */
int sessionQuiesce(struct Session *pSession);

/**
 * @brief wrapper around sessionQuiesce; aborts when rc == MS_ERR_TIMEOUT
 *
 * @param pSession pointer to active session
 * @param rc result code of previous operation
 */
void sessionQuiesceUnlessTimeout(struct Session *pSession, int rc);

/**
 * @brief send the vendor park command over a session transport
 *
 * @param pSession pointer to active session
 * @return int status code
 */
int sessionParkTransport(struct Session *pSession);

/**
 * @brief wait until scanner is ready (TUR poll loop). uses transportExec directly, bypasses sessionExec
 *
 * @param pSession pointer to active session
 * @param timeoutMs default 60000
 * @return int status code; MS_OK when ready, MS_ERR_NOT_READY on a good CHECK CONDITION else MS_ERR_PROTO
 */
int sessionWaitReady(struct Session *pSession, unsigned timeoutMs);

// session.c

/**
 * @brief model in effect for a session, falling back to the default profile
 *
 * @note lets the test harness and pre-init callers use the dispatch helpers without a detected model
 */
const struct ScannerModel *sessionModelOf(const struct Session *pSession);

#endif //! SESSION_INTERNAL_H_
