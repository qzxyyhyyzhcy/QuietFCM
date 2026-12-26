/* Run only in a throwaway directory. All network and Android I/O is stubbed. */
#define QF_MOCK
#include "../src/android.c"
#include "engine.h"
#include <limits.h>
#include <sys/stat.h>
static int n;
#define EXPECT(expr) do { if (!(expr)) {fprintf(stderr,"engine failed: %s at %d\n",#expr,__LINE__);exit(1);} n++; } while(0)
#define BASE "com.base.app, " OUTLOOK
#define MANAGED BASE "," GMS
#define GOOD_NETWORK "Active default network: 116\n NetworkAgentInfo{network{116} nc{[ Transports: WIFI Capabilities: VALIDATED&INTERNET "
#define STALLED "  Is client connected: false\n    Reconnect Scheduler Alarm: in PT-1H-20M-4S\n"
#define READY "Is client connected: true\nReconnect Scheduler Alarm: OFF\n"
#define WAITING "Is client connected: false\nReconnect Scheduler Alarm: in PT56S\n"
static struct engine reset(void) {
    unlink(OWNED);
    changes=calls=0;
    db=(struct fixture){.uid="package:com.google.android.gms uid:10130",.list=BASE,.link=YES,
        .svc=READY,.network=GOOD_NETWORK};
    return (struct engine){.uid=-1};
}
int main(void) {
    char directory[]="./mock.XXXXXX";
    if (!mkdtemp(directory) || chdir(directory)) return 10;
    struct engine e=reset();
    EXPECT(manage_list(false,true)==NEED_ADD);
    EXPECT(!mutating_count() && !owned());
    EXPECT(manage_list(false,false)==ADDED);
    EXPECT(owned() && !strcmp(db.list,MANAGED));
    EXPECT(manage_list(false,false)==LIST_IS_SET && changes==1);
    EXPECT(manage_list(true,false)==RESTORED);
    EXPECT(!strcmp(db.list,BASE) && !owned());
    EXPECT(manage_list(true,false)==NOT_OURS && changes==2);
    e=reset();
    strcpy(db.list,MANAGED);
    EXPECT(manage_list(false,false)==LIST_IS_SET && !owned());
    EXPECT(manage_list(true,false)==NOT_OURS && !changes);
    e=reset();
    db.concurrent=true;
    EXPECT(manage_list(false,false)==CONTENDED && !owned() && !changes);
    EXPECT(!strcmp(db.list,"com.new.app,com.base.app"));
    EXPECT(manage_list(false,false)==ADDED);
    strcpy(db.list,"com.new.app,com.base.app, " GMS);
    EXPECT(manage_list(true,false)==STALE_OWNER && changes==1);
    EXPECT(manage_list(false,false)==LIST_IS_SET && !owned());
    e=reset();
    db.fail_set=true;
    EXPECT(manage_list(false,false)==FAILED_WRITE && !owned() && !strcmp(db.list,BASE));
    db.fail_set=false;
    EXPECT(manage_list(false,false)==ADDED);
    db.fail_set=true;
    EXPECT(manage_list(true,false)==FAILED_WRITE && owned());
    db.fail_get=true;
    EXPECT(manage_list(true,false)==INVALID_LIST && owned());
    e=reset();
    strcpy(db.list,"null");
    EXPECT(manage_list(false,false)==INVALID_LIST && !changes);
    strcpy(db.list,"invalid;exit");
    EXPECT(manage_list(false,false)==INVALID_LIST && !changes);
    e=reset();
    db.uid="package:com.google.android.gms.sidecar uid:10000";
    EXPECT(tick(&e,100).reason==NO_PACKAGE && !changes);
    e=reset(); db.link=NO; db.svc=STALLED; db.freeze=YES;
    EXPECT(tick(&e,100).reason==FROZEN && !db.operations[GCM_DUMP] && !db.operations[NET_DUMP]);
    db.freeze=NO;
    EXPECT(tick(&e,700).reason==VERIFY_AGAIN && !db.operations[RECONNECT]);
    e=reset(); e.dry=true; db.link=NO;db.svc=STALLED;
    EXPECT(tick(&e,100).reason==VERIFY_AGAIN && !changes && !owned());
    EXPECT(tick(&e,160).reason==REQUEST && !changes && e.would_request==1);
    EXPECT(e.last_action==DRY && e.would_repair==1);
    e=reset(); db.link=NO; db.svc=STALLED;
    EXPECT(tick(&e,100).reason==VERIFY_AGAIN && e.repairs==1);
    EXPECT(tick(&e,160).reason==REQUEST && e.requests==1);
    EXPECT(db.operations[RECONNECT]==1 && e.last_action==DISPATCHED);
    unsigned long before=calls;
    EXPECT(tick(&e,220).reason==COOLING && calls==before);
    EXPECT(tick(&e,1060).reason==VERIFY_AGAIN);
    db.fail_broadcast=true;
    EXPECT(tick(&e,1120).reason==REQUEST && e.last_action==FAILED);
    EXPECT(tick(&e,1180).reason==COOLING && e.requests==2);
    e=reset(); db.link=NO;db.svc=STALLED;db.race=true;
    EXPECT(tick(&e,100).reason==VERIFY_AGAIN);
    EXPECT(tick(&e,160).reason==REQUEST && e.last_action==ABORTED && e.requests==0);
    e=reset(); db.link=NO;db.svc=WAITING;
    EXPECT(tick(&e,100).reason==GMS_WAITING && !db.operations[NET_DUMP]);
    db.svc=READY; EXPECT(tick(&e,700).reason==GMS_ACTIVE && e.requests==0);
    db.svc=STALLED;db.network="Active default network: none";
    EXPECT(tick(&e,1300).reason==NO_NETWORK && e.requests==0);
    db.link=UNKNOWN; before=calls;
    EXPECT(tick(&e,1360).reason==NO_INFO && calls==before);
    e=reset();db.link=NO;db.svc=STALLED;
    EXPECT(tick(&e,100).reason==VERIFY_AGAIN);
    int f=open("disable",O_WRONLY|O_CREAT|O_EXCL,0600);
    EXPECT(f>=0);close(f);
    EXPECT(tick(&e,160).reason==REQUEST && e.last_action==ABORTED && !db.operations[RECONNECT]);
    EXPECT(manage_list(true,false)==RESTORED);
    EXPECT(manage_list(false,false)==CONTENDED && !owned());
    unlink("disable");
    e=reset();
    for(int i=0;i<144;i++) EXPECT(tick(&e,100+(int64_t)i*600).reason==LINK_UP);
    EXPECT(e.checks==144 && e.repairs==1 && !e.requests && db.operations[GCM_DUMP]==0 && db.operations[NET_DUMP]==0);
    EXPECT(db.operations[GET_UID]==4 && db.operations[GET_LIST]>=48 && db.operations[GET_LIST]<=146);
    unsigned read_count=db.operations[GET_LIST];
    strcpy(db.list,BASE);
    EXPECT(tick(&e,86500).reason==LINK_UP && e.repairs==2);
    EXPECT(manage_list(true,false)==RESTORED);
    EXPECT(!strcmp(db.list,BASE));
    printf("simulated day: checks=144 whitelist_reads=%u reconnect=0 GCM/NET dumps=0\n",read_count);
    e=reset(); db.svc=STALLED; db.link=NO;
    int64_t time=100;
    while (time<86500) {
        struct verdict v=tick(&e,time);
        time+=v.seconds;
    }
    EXPECT(e.requests>0 && e.requests<=26);
    printf("simulated 24h permanent outage: %u requests after backoff\n",e.requests);
    EXPECT(manage_list(true,false)==RESTORED);
    EXPECT(chdir("..")==0);
    EXPECT(rmdir(directory)==0);
    printf("%d engine checks passed, no Android commands executed\n",n);
    return 0;
}
