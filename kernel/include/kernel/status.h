#ifndef _KERNEL_STATUS_H
#define _KERNEL_STATUS_H

#define KRES int

#define IS_ERROR(r) ((r) < 0)
#define CHECK(r) { KRES _r = r; if IS_ERROR(_r) { res = _r; goto exit; } }

#define RES_SUCCESS 0
#define RES_INVARG 1
#define RES_OVERFLOW 2
#define RES_CORRUPT 4
#define RES_NOMEM 5
#define RES_UNAVAILABLE 6
#define RES_TIMEOUT 7
#define RES_ACCESS_DENIED 8

#define RES_EUNKNOWN 10 // TODO: remove
#define RES_ETEST 11

static inline const char *kstatus_name(int status)
{
    int code = status < 0 ? -status : status;
    switch (code)
    {
    case RES_SUCCESS: return "RES_SUCCESS";
    case RES_INVARG: return "RES_INVARG";
    case RES_OVERFLOW: return "RES_OVERFLOW";
    case RES_CORRUPT: return "RES_CORRUPT";
    case RES_NOMEM: return "RES_NOMEM";
    case RES_UNAVAILABLE: return "RES_UNAVAILABLE";
    case RES_TIMEOUT: return "RES_TIMEOUT";
    case RES_ACCESS_DENIED: return "RES_ACCESS_DENIED";
    case RES_EUNKNOWN: return "RES_EUNKNOWN";
    case RES_ETEST: return "RES_ETEST";
    default: return "RES_UNKNOWN";
    }
}

static inline const char *kstatus_description(int status)
{
    int code = status < 0 ? -status : status;
    switch (code)
    {
    case RES_SUCCESS: return "operation completed";
    case RES_INVARG: return "invalid argument";
    case RES_OVERFLOW: return "value or range overflow";
    case RES_CORRUPT: return "data or state is corrupt";
    case RES_NOMEM: return "memory allocation failed";
    case RES_UNAVAILABLE: return "resource is unavailable";
    case RES_TIMEOUT: return "operation timed out";
    case RES_ACCESS_DENIED: return "access denied";
    case RES_EUNKNOWN: return "unspecified failure";
    case RES_ETEST: return "test operation failed";
    default: return "unrecognized status code";
    }
}

#endif
