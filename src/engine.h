/* QuietFCM | MIT */
#ifndef QF_ENGINE_H
#define QF_ENGINE_H
#include "android.h"
#include <sys/stat.h>
#define MODULE_ID "quiet_fcm"
#define MODDIR "/data/adb/modules/" MODULE_ID
#define OWNED ".qf-gms"
#define PAUSE ".qf-pause"
#define EVENT_LOG ".qf-log"
#define PREV_LOG ".qf-log-prev"
enum list_result { INVALID_LIST, LIST_IS_SET, ADDED, NEED_ADD, RESTORED, NOT_OURS, STALE_OWNER, CONTENDED, NO_LEDGER, FAILED_WRITE };
enum sent { NONE, DRY, ABORTED, DISPATCHED, FAILED };
struct engine {
    struct policy policy;
    struct stat systems, packages;
    int64_t uid_at, list_at;
    int uid;
    bool setup, checked, dry, listed;
    unsigned checks, repairs, requests, would_repair, would_request;
    enum list_result protection;
    enum sent last_action;
};
bool stopped(void);
bool owned(void);
enum list_result manage_list(bool remove, bool dry);
struct verdict tick(struct engine *e, int64_t now);
const char *reason(enum outcome r);
const char *list_reason(enum list_result r);
#endif
