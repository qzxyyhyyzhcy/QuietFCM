/* QuietFCM | MIT */
#include "policy.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <limits.h>

static const char *next_line(const char *s) {
    const char *nl = strchr(s, '\n');
    return nl ? nl + 1 : s + strlen(s);
}
static const char *trim(const char *s) {
    while (*s == ' ' || *s == '\t') ++s;
    return s;
}
static bool prefix(const char *s, const char *key) {
    return !strncmp(s, key, strlen(key));
}
static bool equals_line(const char *s, const char *token) {
    if (!prefix(s,token)) return false;
    s = trim(s + strlen(token));
    return !*s || *s == '\n' || *s == '\r';
}

/* cmd package list packages -U --user 0 PACKAGE uses substring matching. */
int package_uid(const char *s) {
    const char tag[] = "package:" GMS " uid:";
    int found = -1;
    for (; *s; s = next_line(s)) {
        if (!prefix(s, tag)) continue;
        char *end;
        const char *v = s + sizeof(tag)-1;
        long n = strtol(v, &end, 10);
        if (found > 0 || !isdigit((unsigned char)*v) || !equals_line(end, "") ||
            n < GMS_UID_MIN || n > GMS_UID_MAX) return -1;
        found = (int)n;
    }
    return found;
}

/* Positive hint only. No address, inode or payload is retained. */
bool socket_match(const char *line, unsigned uid) {
    if (uid < GMS_UID_MIN || uid > GMS_UID_MAX) return false;
    for (int field = 0; field <= 7; field++) {
        line = trim(line);
        size_t n = strcspn(line," \t\n\r");
        if (!n) return false;
        if (field == 2) {
            if ((n != 13 && n != 37) || line[n-5] != ':') return false;
            const char *port = line + n-4;
            if (port[0]!='1' || port[1]!='4' || port[2]!='6' ||
                !strchr("CcDdEe",port[3])) return false; /* 0x146c..0x146e */
        }
        if (field == 3 && (n != 2 || line[0]!='0' || line[1]!='1')) return false;
        if (field == 7) {
            char *end;
            unsigned long id = strtoul(line,&end,10);
            return isdigit((unsigned char)*line) && end==line+n && id==uid;
        }
        line += n;
    }
    return false;
}

static bool cap(const char *s, size_t n, const char *capability) {
    for (size_t i=0; i<n;) {
        size_t j=i;
        while (j<n && s[j]!='&') ++j;
        if (j-i==strlen(capability) && !memcmp(s+i,capability,j-i)) return true;
        i=j+1;
    }
    return false;
}

/* "EVER_VALIDATED" in the score and historical networks are not proof. */
int active_network(const char *dump) {
    const char key[]="Active default network:";
    int id = -1;
    const char *s=dump;
    for (;*s;s=next_line(s)) {
        const char *t=trim(s);
        if (!prefix(t,key)) continue;
        t=trim(t+sizeof(key)-1);
        char *end;
        long x=strtol(t,&end,10);
        if (!isdigit((unsigned char)*t) || !equals_line(end,"") || x<=0 || x>65535) return 0;
        id=(int)x;
        break;
    }
    if (id<0) return -1;
    char label[64];
    snprintf(label,sizeof(label),"NetworkAgentInfo{network{%d}",id);
    for (;*s;s=next_line(s)) {
        if (!prefix(trim(s),label)) continue;
        const char *end=next_line(s);
        const char *nc=strstr(s,"nc{[");
        if (!nc || nc>=end) return -1;
        const char *caps=strstr(nc,"Capabilities:");
        if (!caps || caps>=end) return -1;
        caps=trim(caps+strlen("Capabilities:"));
        size_t n=strcspn(caps," \n\r\t]}");
        if (!n || caps+n>end) return -1;
        if (cap(caps,n,"CAPTIVE_PORTAL")) return 0;
        return cap(caps,n,"VALIDATED") && cap(caps,n,"INTERNET") ? id : 0;
    }
    return -1;
}

static enum alarm_state duration_state(const char *s) {
    if (equals_line(s,"OFF")) return ALARM_OFF;
    if (!prefix(s,"in PT")) return ALARM_UNKNOWN;
    s+=5;
    bool negative=false, positive=false, seen=false;
    while (*s && *s!='\n' && *s!='\r') {
        bool neg=(*s=='-');
        if (neg) s++;
        if (!isdigit((unsigned char)*s)) return ALARM_UNKNOWN;
        bool nz=false,decimal=false;
        while (isdigit((unsigned char)*s)) { nz|=*s!='0'; s++; }
        if (*s=='.') {
            s++; decimal=true;
            if (!isdigit((unsigned char)*s)) return ALARM_UNKNOWN;
            while (isdigit((unsigned char)*s)) { nz|=*s!='0'; s++; }
        }
        if (!*s || !strchr("HMS",*s) || (decimal && *s!='S')) return ALARM_UNKNOWN;
        seen=true;
        negative|=neg && nz;
        positive|=!neg && nz;
        s++;
    }
    if (!seen || (negative && positive)) return ALARM_UNKNOWN;
    return positive ? ALARM_FUTURE : ALARM_DUE;
}

struct service service_info(const char *s) {
    struct service out={UNKNOWN, ALARM_UNKNOWN};
    const char state[]="Is client connected:", alarm[]="Reconnect Scheduler Alarm:";
    bool a=false,b=false;
    for (;*s;s=next_line(s)) {
        const char *v=trim(s);
        if (prefix(v,state)) {
            if (a) return (struct service){UNKNOWN,ALARM_UNKNOWN};
            a=true;
            v=trim(v+sizeof(state)-1);
            out.connected=equals_line(v,"true")? YES : equals_line(v,"false")? NO : UNKNOWN;
        } else if (prefix(v,alarm)) {
            if (b) return (struct service){UNKNOWN,ALARM_UNKNOWN};
            b=true;
            out.alarm=duration_state(trim(v+sizeof(alarm)-1));
        }
    }
    return out;
}

bool list_valid(const char *s) {
    if (!s || !*s || strlen(s)>=QF_MAX_LIST) return false;
    for (;;) {
        s=trim(s);
        bool dotted=false;
        while (true) {
            if (!isalpha((unsigned char)*s)) return false;
            while (isalnum((unsigned char)*s) || *s=='_') s++;
            if (*s!='.') break;
            ++s;
            dotted=true;
        }
        if (!dotted) return false;
        s=trim(s);
        if (!*s) return true;
        if (*s++!=',') return false;
    }
}

int member_count(const char *s, const char *pkg) {
    size_t n=strlen(pkg);
    int count=0;
    while (*s) {
        s=trim(s);
        if (!strncmp(s,pkg,n)) {
            const char *sep=trim(s+n);
            if (!*sep || *sep==',') ++count;
        }
        const char *comma=strchr(s,',');
        if (!comma) break;
        s=comma+1;
    }
    return count;
}

#define MY_SUFFIX "," GMS
bool append_gms(const char *s, char *out) {
    if (!list_valid(s) || member_count(s,GMS) ||
        strlen(s)+sizeof(MY_SUFFIX)>QF_MAX_LIST) return false;
    memcpy(out,s,strlen(s));
    memcpy(out+strlen(s),MY_SUFFIX,sizeof(MY_SUFFIX));
    return true;
}
bool strip_gms(const char *s, char *out) {
    if (!list_valid(s) || member_count(s,GMS)!=1 || strlen(s)<sizeof(MY_SUFFIX)) return false;
    size_t n=strlen(s)-(sizeof(MY_SUFFIX)-1);
    if (strcmp(s+n,MY_SUFFIX)) return false;
    memcpy(out,s,n);
    out[n]=0;
    return list_valid(out);
}

static struct verdict wait_for(enum outcome why,int seconds) {
    return (struct verdict){why,seconds};
}

struct verdict decide(struct policy *p, struct sample s, int64_t now) {
    const int cooldown[]={900,1800,3600};
    if (s.socket==YES || s.gms.connected==YES) {
        /* Brief reconnections do not erase a rate limit. */
        p->candidate=0;
        if (now>=p->next_allowed) p->failures=0;
        return wait_for(s.socket==YES?LINK_UP:GMS_ACTIVE,IDLE_INTERVAL);
    }
    if (now<p->next_allowed) {
        p->candidate=0;
        int64_t left=p->next_allowed-now;
        return wait_for(COOLING, left<IDLE_INTERVAL?(int)left:IDLE_INTERVAL);
    }
    if (s.socket!=NO || s.gms.connected!=NO || s.gms.alarm==ALARM_UNKNOWN) {
        p->candidate=0;
        return wait_for(NO_INFO,IDLE_INTERVAL);
    }
    if (s.gms.alarm==ALARM_FUTURE) {
        p->candidate=0;
        return wait_for(GMS_WAITING,IDLE_INTERVAL);
    }
    if (s.validated<=0) {
        p->candidate=0;
        return wait_for(s.validated==0?NO_NETWORK:NO_INFO,IDLE_INTERVAL);
    }
    if (!p->candidate || now<p->candidate || now-p->candidate>CONFIRM_MAX ||
        p->candidate_net!=s.validated) {
        p->candidate=now;
        p->candidate_net=s.validated;
        return wait_for(VERIFY_AGAIN,DOUBLE_CHECK);
    }
    if (now-p->candidate<DOUBLE_CHECK)
        return wait_for(VERIFY_AGAIN,DOUBLE_CHECK-(int)(now-p->candidate));
    p->candidate=0;
    p->next_allowed=now+cooldown[p->failures>2?2:p->failures];
    if (p->failures<3) p->failures++;
    return wait_for(REQUEST,DOUBLE_CHECK);
}

/* Coalesce address storms without ever postponing an earlier check. */
int64_t address_deadline(int64_t now, int64_t scheduled, int64_t last_check) {
    int64_t possible=now+EVENT_GRACE;
    if (possible<last_check+EVENT_GAP) possible=last_check+EVENT_GAP;
    return scheduled<possible?scheduled:possible;
}
