/**
 * @file lifecycle.c
 * @author Toesoe
 * @brief AF-5000 backend open/close and mechanism commands
 * @version 0.1
 * @date 2026-12-01
 *
 * @copyright Copyright (c) 2026
 */

#include "internal.h"

#include "src/core/error.h"
#include "src/core/log.h"

#include <string.h>

int af5000Open(struct Session *pSession)
{
    if (pSession == nullptr)
    {
        return MS_ERR_RANGE;
    }

    // the session buffer is zeroed before open; reset explicitly so a reused backing store is deterministic
    memset(af5000State(pSession), 0, sizeof(struct Af5000State));
    return MS_OK;
}

void af5000Close(struct Session *pSession)
{
    if (pSession == nullptr)
    {
        return;
    }

    // no heap-backed resources yet; zero the cache so a later reopen does not trust stale pages
    memset(af5000State(pSession), 0, sizeof(struct Af5000State));
}

int af5000Park(struct Session *pSession)
{
    if ((pSession == nullptr) || (pSession->pTransport == nullptr))
    {
        return MS_ERR_RANGE;
    }

    return sessionParkTransport(pSession);
}

int af5000Eject(struct Session *pSession)
{
    if ((pSession == nullptr) || (pSession->pTransport == nullptr))
    {
        return MS_ERR_RANGE;
    }

    return sessionEjectTransport(pSession->pTransport);
}
