/* This entire translation unit replaces the Android runner in the test executable.
 * The syscalls that send broadcasts/write Settings are not linked. */
struct fixture {
    const char *uid, *svc, *network;
    enum tri link;
    enum tri freeze;
    char list[QF_MAX_LIST];
    unsigned operations[RECONNECT+1];
    bool fail_get,fail_set,concurrent,race,fail_broadcast;
} db;
bool supported(void) { return true; }
enum tri gms_frozen(int uid) { (void)uid; return db.freeze; }
enum tri socket_up(int uid) {
    (void)uid;
    return db.link;
}
static bool query(enum operation op,const char *arg,char *out,size_t size) {
    calls++;
    db.operations[op]++;
    out[0]=0;
    switch (op) {
        case GET_UID: snprintf(out,size,"%s\n",db.uid); break;
        case GET_LIST:
            if (db.fail_get) return false;
            if (db.concurrent && db.operations[GET_LIST]==2)
                snprintf(db.list,sizeof db.list,"com.new.app,com.base.app");
            snprintf(out,size,"%s\n",db.list);
            break;
        case NET_DUMP:
            snprintf(out,size,"%s\n",db.network);
            if (db.race && db.operations[NET_DUMP]==2) db.link=YES;
            break;
        case GCM_DUMP: snprintf(out,size,"%s\n",db.svc); break;
        case RECONNECT:
            ++changes;
            if (db.fail_broadcast) return false;
            snprintf(out,size,"Broadcast completed: result=0\n");
            break;
        case SET_LIST:
            ++changes;
            if (db.fail_set) return false;
            snprintf(db.list,sizeof db.list,"%s",arg);
            break;
    }
    return true;
}
