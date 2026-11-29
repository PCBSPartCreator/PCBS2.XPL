// Single source of truth for the version. Also included by version.rc, so
// keep this file to plain #defines.
#ifndef XPL_VERSION_H
#define XPL_VERSION_H

#define XPL_VERSION_MAJOR 1
#define XPL_VERSION_MINOR 0
#define XPL_VERSION_PATCH 6

// rc.exe can't stringize/concatenate reliably, so the strings are spelled out.
#define XPL_VERSION_STR      "1.0.6"
#define XPL_VERSION_FULL_STR "1.0.6.0"

#endif
