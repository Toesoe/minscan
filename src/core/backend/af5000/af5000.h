/**
 * @file af5000.h
 * @author Toesoe
 * @brief registry entry for the DiMAGE Scan Multi Pro backend
 * @version 0.1
 * @date 2026-12-01
 *
 * @copyright Copyright (c) 2026
 *
 * @note only the model descriptor is exported. the operation bodies are backend-private and stay behind the vtable.
 */
#ifndef AF5000_H_
#define AF5000_H_

#include "src/core/model/model.h"

/** @brief the AF-5000 entry in the model registry */
extern const struct ScannerModel af5000Model;

#endif // AF5000_H_
