#include "session_open.h"

#include "src/core/error.h"
#include "src/core/log.h"
#include "src/core/model/model.h"

int cliOpenSession(const char *szTag, const char *szDevice, struct LoadedCarrier *pCarrier, unsigned frameGroup,
                   struct Transport *pTransport, struct Session *pSession)
{
    char                       szResolved[TRANSPORT_PATH_MAX];
    const struct ScannerModel *pModel = nullptr;

    if ((szDevice == nullptr) || (szDevice[0] == '\0'))
    {
        const int detectRc = scannerModelFind(szResolved, sizeof szResolved, &pModel);

        if (detectRc != MS_OK)
        {
            minscanLog(MS_LOG_ERROR, "%s: %s", szTag, errToString(detectRc));
            return detectRc;
        }

        szDevice = szResolved;
    }

    int rc = transportOpen(pTransport, szDevice);

    if (rc != MS_OK)
    {
        minscanLog(MS_LOG_ERROR, "%s: open %s: %s", szTag, szDevice, errToString(rc));
        return rc;
    }

    minscanLog(MS_LOG_INFO, "%s: device %s", szTag, transportPath(pTransport));

    rc = (pModel != nullptr) ? sessionInitModel(pSession, pTransport, pCarrier, pModel) :
                               sessionInit(pSession, pTransport, pCarrier);

    if (rc != MS_OK)
    {
        minscanLog(MS_LOG_ERROR, "%s: session init: %s", szTag, errToString(rc));
        transportClose(pTransport);
        return rc;
    }

    rc = sessionSelectLensStage(pSession);

    if (rc != MS_OK)
    {
        minscanLog(MS_LOG_ERROR, "%s: lens stage: %s", szTag, errToString(rc));
        sessionDestroy(pSession);
        transportClose(pTransport);
        return rc;
    }

    rc = sessionSetFrameGroup(pSession, frameGroup);

    if (rc != MS_OK)
    {
        minscanLog(MS_LOG_ERROR, "%s: frame group %u: %s", szTag, frameGroup, errToString(rc));
        sessionDestroy(pSession);
        transportClose(pTransport);
        return rc;
    }

    return MS_OK;
}
