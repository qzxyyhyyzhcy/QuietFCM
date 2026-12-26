/* QuietFCM | MIT */
#define _GNU_SOURCE
#include "engine.h"
#include <fcntl.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

bool stopped(void) {
    return access(PAUSE,F_OK)==0 || access("disable",F_OK)==0 || access("remove",F_OK)==0;
}
bool owned(void) {
    struct stat st;
    return !lstat(OWNED,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() && st.st_size==0;
}
static bool make_marker(void) {
    if (owned()) return true;
    int fd=open(OWNED,O_WRONLY|O_CREAT|O_NOFOLLOW|O_CLOEXEC|O_EXCL,0600);
    if (fd==-1) return false;
    close(fd);
    return true;
}

/* The settings CLI has no atomic compare/swap. Read twice, only change our own
   exact token, verify by reading again. A reformatted list is not proof of ownership. */
enum list_result manage_list(bool remove,bool dry) {
    char first[QF_MAX_LIST],second[QF_MAX_LIST],desired[QF_MAX_LIST];
    bool had=owned();
    if (remove && !had) return NOT_OURS;
    if (!read_list(first)) return INVALID_LIST;
    int n=member_count(first,GMS);
    if (remove) {
        if (!n) {
            if (!dry) unlink(OWNED);
            return NOT_OURS;
        }
        if (!strip_gms(first,desired)) return STALE_OWNER;
    } else {
        if (n) {
            if (!dry && had && !strip_gms(first,desired)) unlink(OWNED);
            return LIST_IS_SET;
        }
        if (!append_gms(first,desired)) return INVALID_LIST;
        if (dry) return NEED_ADD;
    }
    if (dry) return NOT_OURS;
    if (!remove && !make_marker()) return NO_LEDGER;
    if (!read_list(second) || strcmp(first,second) || (!remove && stopped())) {
        if (!remove && !had) unlink(OWNED);
        return CONTENDED;
    }
    bool sent=write_list(desired);
    bool checked=read_list(second);
    if (!checked || strcmp(second,desired)) {
        if (checked && !remove && !had) unlink(OWNED);
        return FAILED_WRITE;
    }
    if (remove) unlink(OWNED);
    /* The observed value is authoritative even when cmd reports an error. */
    (void)sent;
    return remove ? RESTORED : ADDED;
}

static bool modified(const char *path,const struct stat *old,struct stat *curr) {
    memset(curr,0,sizeof(*curr));
    if (stat(path,curr)) return false;
    return old->st_ino!=curr->st_ino || old->st_size!=curr->st_size ||
        old->st_mtim.tv_sec!=curr->st_mtim.tv_sec || old->st_mtim.tv_nsec!=curr->st_mtim.tv_nsec;
}

static void refresh(struct engine *e,int64_t now) {
    struct stat st;
    bool newpkg=modified("/data/system/packages.list",&e->packages,&st);
    if (!e->setup || now-e->uid_at>=21600 ||
        ((newpkg || e->uid<0) && now-e->uid_at>=LIST_FLOOR)) {
        int uid=read_uid();
        if (!e->setup || uid!=e->uid) {
            e->policy.candidate=0;
            e->checked=false;
        }
        e->uid=uid; e->packages=st; e->uid_at=now; e->setup=true;
    }
    if (e->uid<0) return;
    /* Metadata only. No inotify subscription to unrelated settings writes. */
    bool newlist=modified("/data/system/users/0/settings_system.xml",&e->systems,&st);
    if (!e->checked || now-e->list_at>=LIST_INTERVAL ||
        ((newlist || !e->listed) && now-e->list_at>=LIST_FLOOR)) {
        e->protection=manage_list(false,e->dry);
        e->listed=e->protection==LIST_IS_SET || e->protection==ADDED;
        if (e->protection==ADDED) e->repairs++;
        if (e->protection==NEED_ADD) e->would_repair++;
        e->systems=st; e->list_at=now; e->checked=true;
    }
}

/* Fast path: local kernel data only. The slow probes run only if the socket is
   absent and not cooling. An absent 5228-5230 socket alone never authorizes a fix. */
struct verdict tick(struct engine *e,int64_t now) {
    ++e->checks;
    e->last_action=NONE;
    refresh(e,now);
    if (e->uid<0) return (struct verdict){NO_PACKAGE,IDLE_INTERVAL};
    struct sample s={socket_up(e->uid),{UNKNOWN,ALARM_UNKNOWN},-1};
    if (s.socket==NO && now>=e->policy.next_allowed) {
        /* Do not use Binder to prod a frozen process merely to take a reading. */
        if (gms_frozen(e->uid)==YES) {
            e->policy.candidate=0;
            return (struct verdict){FROZEN,IDLE_INTERVAL};
        }
        s.gms=read_service();
        if (s.gms.connected==NO && (s.gms.alarm==ALARM_OFF || s.gms.alarm==ALARM_DUE))
            s.validated=network_id();
    }
    struct verdict v=decide(&e->policy,s,now);
    if (v.reason==REQUEST) {
        /* The system may have recovered while the Binder queries were running. */
        if (socket_up(e->uid)!=NO || read_uid()!=e->uid || gms_frozen(e->uid)==YES) {
            e->last_action=ABORTED;
        } else if (e->dry) {
            e->last_action=DRY; ++e->would_request;
        } else if (stopped()) {
            e->last_action=ABORTED;
        } else {
            ++e->requests;
            e->last_action=reconnect()?DISPATCHED:FAILED;
        }
    }
    return v;
}
const char *reason(enum outcome r) {
    static const char *const names[]={
        "socket-ok","unknown","network-not-ready","service-connected","gms-retrying",
        "verify-in-60s","cooldown","stalled","no-owner-gms","gms-frozen"
    };
    return names[r];
}
const char *list_reason(enum list_result r) {
    static const char *const names[]={
        "unknown-list","present","added","would-add","restored","untouched",
        "ownership-unclear","concurrent-change","no-ownership-marker","write-unverified"
    };
    return names[r];
}
