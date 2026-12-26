/* QuietFCM | MIT. Only the two explicit command types below can request changes. */
#ifndef QF_ANDROID_H
#define QF_ANDROID_H
#include "policy.h"

enum operation { GET_UID, GET_LIST, GCM_DUMP, NET_DUMP, SET_LIST, RECONNECT };
int64_t boot_s(void);
bool supported(void);
int read_uid(void);
enum tri socket_up(int uid);
enum tri gms_frozen(int uid);
struct service read_service(void);
int network_id(void);
bool read_list(char *output);
bool write_list(const char *value);
bool reconnect(void);
unsigned long command_count(void);
unsigned long mutating_count(void);
#endif
