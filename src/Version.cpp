/**
 * @file Version.cpp
 *
 * Version implementation file; CT_VERSION comes from the project version in CMakeLists.txt
 */
#include "Version.h"

#ifndef CT_VERSION
#define CT_VERSION "unknown"
#endif

namespace ct {

const char* version() {
    return CT_VERSION;
}

} // namespace ct
