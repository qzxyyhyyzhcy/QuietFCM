#include "policy.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tests;
#define CHECK(expr) do { if(!(expr)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#expr);exit(1);} ++tests; } while(0)
#define TCP "  3: 00000000:1F00 007BABCD:"
#define T6 "22: 00000000000000000000FFFF08A8C001:8142 00000000000000000000FFFFABCDE123:"
#define EST " 01 00000000:00000000 02:00000100 00000000 "
#define LIVE "   Is client connected: true\n"
#define LOST "   Is client connected: false\n"
#define ALARM "    Reconnect Scheduler Alarm: "
#define NW "Active default network: 116\n  NetworkAgentInfo{network{116} score{EVER_VALIDATED} nc{[ Transports: WIFI Capabilities: "
#define CAND (struct sample){NO,{NO, ALARM_DUE},116}

int main(void) {
    CHECK(package_uid("package:com.google.android.gms.setup uid:10199\npackage:com.google.android.gms uid:10130\n")==10130);
    CHECK(package_uid("package:com.google.android.gms.foo uid:10130\n")==-1);
    CHECK(package_uid("package:com.google.android.gms uid:110130\n")==-1);
    CHECK(package_uid("package:com.google.android.gms uid:1000\n")==-1);
    CHECK(package_uid("package:com.google.android.gms uid:10130oops")==-1);
    CHECK(package_uid("package:com.google.android.gms uid:10130\npackage:com.google.android.gms uid:10131\n")==-1);
    CHECK(socket_match(TCP "146C" EST "10130 0 144",10130));
    CHECK(socket_match(T6 "146d" EST "10130 0 124",10130));
    CHECK(socket_match(T6 "146E" EST "10130",10130));
    CHECK(!socket_match(T6 "146F" EST "10130",10130));
    CHECK(!socket_match(T6 "01BB" EST "10130",10130));
    CHECK(!socket_match(T6 "146C 02 000:00 00:00 00000 10130",10130));
    CHECK(!socket_match(T6 "146C" EST "101301",10130));
    CHECK(!socket_match(TCP "146C" EST "10130",10010));
    CHECK(!socket_match(TCP "146C" EST "",10130));
    CHECK(!socket_match("bad",10130));
    CHECK(service_info(LIVE ALARM "OFF\n").connected==YES);
    CHECK(service_info(LOST ALARM "OFF\n").alarm==ALARM_OFF);
    CHECK(service_info(LOST ALARM "in PT-1H-16M-40.552S\n").alarm==ALARM_DUE);
    CHECK(service_info(LOST ALARM "in PT-0.05S\n").alarm==ALARM_DUE);
    CHECK(service_info(LOST ALARM "in PT0S\n").alarm==ALARM_DUE);
    CHECK(service_info(LOST ALARM "in PT0.002S\n").alarm==ALARM_FUTURE);
    CHECK(service_info(LOST ALARM "in PT5M50.6S\n").alarm==ALARM_FUTURE);
    CHECK(service_info(LOST ALARM "in PT-2M6S\n").alarm==ALARM_UNKNOWN);
    CHECK(service_info(LOST ALARM "in PT\n").alarm==ALARM_UNKNOWN);
    CHECK(service_info(LOST ALARM "in PT33\n").alarm==ALARM_UNKNOWN);
    CHECK(service_info("inactive").connected==UNKNOWN);
    CHECK(service_info("  Is client connected: false?\n").connected==UNKNOWN);
    CHECK(service_info(LOST LIVE).connected==UNKNOWN);
    CHECK(service_info(LOST ALARM "OFF\n" ALARM "in PT10M\n").connected==UNKNOWN);
    CHECK(service_info(LOST).alarm==ALARM_UNKNOWN);
    CHECK(active_network(NW "NOT_METERED&INTERNET&VALIDATED&FOREGROUND XXX\n")==116);
    CHECK(active_network(NW "INTERNET&NOT_VALIDATED xx")==0);
    CHECK(active_network(NW "INTERNET&CAPTIVE_PORTAL&VALIDATED ")==0);
    CHECK(active_network(NW "INTERNET&VPN\n NetworkAgentInfo{network{117} nc{[Capabilities: VALIDATED&INTERNET\n")==0);
    CHECK(active_network("Active default network: 11\n NetworkAgentInfo{network{116} nc{[Capabilities: INTERNET&VALIDATED\n")==-1);
    CHECK(active_network("Active default network: none\n")==0);
    CHECK(active_network("Active default network: 116\n NetworkAgentInfo{network{116} score{EVER_VALIDATED}\n nc{[Capabilities: INTERNET&VALIDATED\n")==-1);
    CHECK(active_network("")==-1);
    char out[QF_MAX_LIST], original[QF_MAX_LIST], big[QF_MAX_LIST+32];
    CHECK(list_valid("com.x.app, " OUTLOOK));
    CHECK(!list_valid("null"));
    CHECK(!list_valid(""));
    CHECK(!list_valid("com.x.a,"));
    CHECK(!list_valid("com.x.a,,com.b"));
    CHECK(!list_valid("com.x.a\ncom.a.z"));
    CHECK(!list_valid("com.x.a;/bad"));
    CHECK(!list_valid("com.x.a, -c"));
    CHECK(member_count("com.z.a, " GMS "  ,com.example",GMS)==1);
    CHECK(member_count(GMS ".persistent,com.x.a",GMS)==0);
    CHECK(!append_gms(GMS,out));
    CHECK(append_gms("com.foo.bar, " OUTLOOK,out));
    CHECK(strip_gms(out,original));
    CHECK(!strcmp(original,"com.foo.bar, " OUTLOOK));
    CHECK(!strip_gms(GMS,original));
    CHECK(!strip_gms("com.x.a, " GMS,original));
    CHECK(!strip_gms("com.x.a," GMS ",com.b.x",original));
    CHECK(!strip_gms(GMS "," GMS,original));
    memset(big,'x',sizeof(big));big[2]='.';big[sizeof(big)-1]=0;
    CHECK(!list_valid(big)); big[QF_MAX_LIST-5]=0;
    CHECK(!append_gms(big,out));
    CHECK(address_deadline(100,700,50)==350);
    CHECK(address_deadline(200,215,178)==215);
    CHECK(address_deadline(250,280,110)==280);
    CHECK(address_deadline(500,700,100)==530);
    CHECK(address_deadline(119,160,100)==160);
    CHECK(address_deadline(101,700,100)==400);
    CHECK(address_deadline(680,700,100)==700);
    struct policy p={0};
    struct sample s=CAND;
    CHECK(decide(&p,s,1000).reason==VERIFY_AGAIN);
    int64_t due=1060;
    for (int i=1001;i<1060;i++) due=address_deadline(i,due,1000);
    CHECK(due==1060 && decide(&p,s,due).reason==REQUEST);
    p=(struct policy){0};
    s.socket=YES; CHECK(decide(&p,s,100).reason==LINK_UP);
    s.socket=UNKNOWN; CHECK(decide(&p,s,100).reason==NO_INFO);
    s=CAND; s.gms.connected=YES; CHECK(decide(&p,s,110).reason==GMS_ACTIVE);
    s.gms.connected=UNKNOWN; CHECK(decide(&p,s,120).reason==NO_INFO);
    s=CAND; s.gms.alarm=ALARM_FUTURE; CHECK(decide(&p,s,140).reason==GMS_WAITING);
    s.gms.alarm=ALARM_UNKNOWN; CHECK(decide(&p,s,160).reason==NO_INFO);
    s=CAND; s.validated=0; CHECK(decide(&p,s,180).reason==NO_NETWORK);
    s.validated=-1; CHECK(decide(&p,s,181).reason==NO_INFO);
    s=CAND; CHECK(decide(&p,s,200).reason==VERIFY_AGAIN);
    CHECK(decide(&p,s,250).seconds==10);
    s.validated=120; CHECK(decide(&p,s,260).reason==VERIFY_AGAIN);
    CHECK(decide(&p,s,560).reason==VERIFY_AGAIN); /* expired evidence */
    s.socket=YES; CHECK(decide(&p,s,620).reason==LINK_UP);
    s=CAND; s.gms.alarm=ALARM_OFF;
    CHECK(decide(&p,s,700).reason==VERIFY_AGAIN);
    CHECK(decide(&p,s,760).reason==REQUEST);
    CHECK(p.next_allowed==1660);
    CHECK(decide(&p,s,820).reason==COOLING);
    s.socket=YES; CHECK(decide(&p,s,900).reason==LINK_UP);
    s.socket=NO; CHECK(decide(&p,s,1600).seconds==60);
    CHECK(decide(&p,s,1660).reason==VERIFY_AGAIN);
    CHECK(decide(&p,s,1720).reason==REQUEST && p.next_allowed==3520);
    CHECK(decide(&p,s,3520).reason==VERIFY_AGAIN);
    CHECK(decide(&p,s,3580).reason==REQUEST && p.next_allowed==7180);
    CHECK(decide(&p,s,7180).reason==VERIFY_AGAIN);
    CHECK(decide(&p,s,7240).reason==REQUEST && p.next_allowed==10840);
    s.socket=YES; CHECK(decide(&p,s,11000).reason==LINK_UP && p.failures==0);
    /* Every unsafe observation must invalidate the accumulated evidence. */
    for(int sock=-1;sock<=1;sock++) for(int live=-1;live<=1;live++)
        for(int a=0;a<=3;a++) for(int n=-1;n<=1;n++) {
            p=(struct policy){0};
            struct sample probe={sock,{live,a},n};
            decide(&p,probe,1000);
            bool wanted=sock==NO && live==NO && (a==ALARM_DUE || a==ALARM_OFF) && n>0;
            CHECK((decide(&p,probe,1060).reason==REQUEST)==wanted);
        }
    printf("%d policy checks passed\n",tests);
    return 0;
}
