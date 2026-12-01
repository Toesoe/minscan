#include "src/core/error.h"
#include "src/core/image/image.h"
#include "src/core/image/tiff.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tiffio.h>

#ifdef _WIN32
#include <process.h>
#define TEST_GETPID() _getpid()
#else
#include <unistd.h>
#define TEST_GETPID() getpid()
#endif

/** @brief create a unique scratch path in the platform temp directory */
static bool makeTempPath(char *buf, size_t len)
{
    const char *dir = getenv("TMPDIR");

#ifdef _WIN32
    if ((dir == nullptr) || (dir[0] == '\0'))
    {
        dir = getenv("TEMP");
    }
#endif

    if ((dir == nullptr) || (dir[0] == '\0'))
    {
        dir = ".";
    }

    for (unsigned attempt = 0; attempt < 1000; attempt++)
    {
        if (snprintf(buf, len, "%s/minscan_tiff_%ld_%u", dir, (long)TEST_GETPID(), attempt) >= (int)len)
        {
            return false;
        }

        FILE *pProbe = fopen(buf, "rb");

        if (pProbe == nullptr)
        {
            return true;
        }
        fclose(pProbe);
    }

    return false;
}

static void frameSet(struct Frame *pFrame, int plane, int row, int col, uint16_t value)
{
    uint16_t *pRow = (uint16_t *)((uint8_t *)pFrame->ppPlanes[plane] + (size_t)row * pFrame->rowStride);
    pRow[col]      = value;
}

static uint16_t frameGet(const struct Frame *pFrame, int plane, int row, int col)
{
    const uint16_t *pRow =
        (const uint16_t *)((const uint8_t *)pFrame->ppPlanes[plane] + (size_t)row * pFrame->rowStride);
    return pRow[col];
}

/** @brief true when a regular file can be opened for reading */
static bool fileExists(const char *szPath)
{
    FILE *pFile = fopen(szPath, "rb");

    if (pFile == nullptr)
    {
        return false;
    }
    fclose(pFile);
    return true;
}

int main(void)
{
    char path[512];

    if (!makeTempPath(path, sizeof path))
    {
        fprintf(stderr, "temp path failed\n");
        return 1;
    }

    const int rows = 6;
    const int cols = 8;

    struct Frame frame = {0};
    CHECK(imageFrameAlloc(&frame, rows, cols, 3) == MS_OK);

    for (int channel = 0; channel < 3; channel++)
        for (int row = 0; row < rows; row++)
            for (int col = 0; col < cols; col++)
                frameSet(&frame, channel, row, col, (uint16_t)(1000 + channel * 100 + row * 10 + col));

    CHECK(tiffWrite(path, &frame, 1.0, false, false) == MS_OK);

    TIFF *pIn = TIFFOpen(path, "r");
    CHECK(pIn != nullptr);

    uint32_t width = 0, height = 0;
    CHECK(TIFFGetField(pIn, TIFFTAG_IMAGEWIDTH, &width) == 1);
    CHECK(TIFFGetField(pIn, TIFFTAG_IMAGELENGTH, &height) == 1);
    CHECK(width == (uint32_t)cols);
    CHECK(height == (uint32_t)rows);

    uint16_t *pRow = malloc((size_t)TIFFScanlineSize(pIn));
    CHECK(pRow != nullptr);

    for (uint32_t y = 0; y < height; y++)
    {
        CHECK(TIFFReadScanline(pIn, pRow, y, 0) == 1);

        for (uint32_t x = 0; x < width; x++)
        {
            for (int channel = 0; channel < 3; channel++)
            {
                const uint16_t got  = pRow[(size_t)x * 3u + (size_t)channel];
                const uint16_t want = frameGet(&frame, channel, (int)y, (int)x);
                CHECK(got == want);
            }
        }
    }

    free(pRow);
    TIFFClose(pIn);

    // 4-plane sidecar and skipIR combinations
    struct Frame frame4 = {0};
    CHECK(imageFrameAlloc(&frame4, rows, cols, 4) == MS_OK);

    for (int channel = 0; channel < 4; channel++)
        for (int row = 0; row < rows; row++)
            for (int col = 0; col < cols; col++)
                frameSet(&frame4, channel, row, col, (uint16_t)(2000 + channel * 100 + row * 10 + col));

    char irPath[sizeof path + 8];
    CHECK(snprintf(irPath, sizeof irPath, "%s_IR", path) > 0);
    remove(irPath);

    // --ir: RGB output plus the _IR sidecar
    CHECK(tiffWrite(path, &frame4, 1.0, false, true) == MS_OK);
    CHECK(fileExists(irPath));
    remove(irPath);

    // plain RGB (IR omitted): no sidecar
    CHECK(tiffWrite(path, &frame4, 1.0, false, false) == MS_OK);
    CHECK(!fileExists(irPath));

    TIFF *pRgb = TIFFOpen(path, "r");
    CHECK(pRgb != nullptr);
    uint16_t samples = 0;
    CHECK(TIFFGetField(pRgb, TIFFTAG_SAMPLESPERPIXEL, &samples) == 1);
    CHECK(samples == 3);
    TIFFClose(pRgb);

    // a 3-plane frame cannot request RGBI or a separate IR plane
    CHECK(tiffWrite(path, &frame, 1.0, true, false) == MS_ERR_RANGE);
    CHECK(tiffWrite(path, &frame, 1.0, false, true) == MS_ERR_RANGE);

    // --rgbi alone writes 4 samples, no sidecar
    CHECK(tiffWrite(path, &frame4, 1.0, true, false) == MS_OK);
    CHECK(!fileExists(irPath));

    pRgb = TIFFOpen(path, "r");
    CHECK(pRgb != nullptr);
    CHECK(TIFFGetField(pRgb, TIFFTAG_SAMPLESPERPIXEL, &samples) == 1);
    CHECK(samples == 4);
    TIFFClose(pRgb);

    // --ir --rgbi writes 4 samples and the sidecar
    CHECK(tiffWrite(path, &frame4, 1.0, true, true) == MS_OK);
    CHECK(fileExists(irPath));
    remove(irPath);

    pRgb = TIFFOpen(path, "r");
    CHECK(pRgb != nullptr);
    CHECK(TIFFGetField(pRgb, TIFFTAG_SAMPLESPERPIXEL, &samples) == 1);
    CHECK(samples == 4);
    TIFFClose(pRgb);

    remove(irPath);
    imageFrameFreePlanes(&frame4);

    remove(path);
    imageFrameFreePlanes(&frame);
    return 0;
}
