/* QuietFCM | MIT | pure decisions, no Android calls */
#ifndef QF_POLICY_H
#define QF_POLICY_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define GMS "com.google.android.gms"
#define OUTLOOK "com.microsoft.office.outlook"
#define MILLET "MILLET_NO_RESTRICT_APP"
#define QF_MAX_LIST 8192
#define IDLE_INTERVAL 600
#define DOUBLE_CHECK 60
#define EVENT_GRACE 30
#define EVENT_GAP 300
#define LIST_INTERVAL 1800
#define LIST_FLOOR 600
#define CONFIRM_MAX 240
#define GMS_UID_MIN 10000
#define GMS_UID_MAX 19999

enum tri { UNKNOWN = -1, NO = 0, YES = 1 };
enum alarm_state { ALARM_UNKNOWN, ALARM_OFF, ALARM_DUE, ALARM_FUTURE };
struct service { enum tri connected; enum alarm_state alarm; };
enum outcome {
    LINK_UP, NO_INFO, NO_NETWORK, GMS_ACTIVE, GMS_WAITING,
    VERIFY_AGAIN, COOLING, REQUEST, NO_PACKAGE, FROZEN
};
struct policy {
    int64_t candidate, next_allowed;
    int candidate_net;
    unsigned failures;
};
struct sample {
    enum tri socket;
    struct service gms;
    int validated; /* >0 = currently validated network id; 0 = offline; -1 = unknown */
};
struct verdict { enum outcome reason; int seconds; };

int package_uid(const char *output);
bool socket_match(const char *line, unsigned uid);
int active_network(const char *dump);
struct service service_info(const char *dump);
bool list_valid(const char *s);
int member_count(const char *s, const char *pkg);
bool append_gms(const char *original, char *result);
/* Remove the one app we appended only if our exact suffix still exists. */
bool strip_gms(const char *current, char *result);
struct verdict decide(struct policy *p, struct sample s, int64_t now);
int64_t address_deadline(int64_t now, int64_t scheduled, int64_t last_check);
#endif
