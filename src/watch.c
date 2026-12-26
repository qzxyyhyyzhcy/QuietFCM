/* QuietFCM | MIT | low-power event loop for KernelSU on houji */
#define _GNU_SOURCE
#include "engine.h"
#include <stdio.h>
#include <errno.h>
#include <stdint.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/inotify.h>
#include <sys/prctl.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>

static bool dry;
static volatile sig_atomic_t exiting;
static void finish(int sig) { (void)sig; exiting=1; }

static void note(const char *format,...) {
    char line[280];
    int k=snprintf(line,sizeof line,"+%llds ",(long long)boot_s());
    va_list args;
    va_start(args,format);
    vsnprintf(line+k,sizeof(line)-(size_t)k,format,args);
    va_end(args);
    if (dry) { puts(line); fflush(stdout); return; }
    struct stat st;
    if (lstat(EVENT_LOG,&st)==0 && S_ISREG(st.st_mode) && st.st_size>=8192)
        (void)rename(EVENT_LOG,PREV_LOG);
    int fd=open(EVENT_LOG,O_WRONLY|O_APPEND|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
    if (fd<0) return;
    dprintf(fd,"%s\n",line);
    close(fd);
}

static int listen_addr(void) {
    int fd=socket(AF_NETLINK,SOCK_RAW|SOCK_NONBLOCK|SOCK_CLOEXEC,NETLINK_ROUTE);
    if (fd<0) return -1;
    const struct sockaddr_nl addr={.nl_family=AF_NETLINK,
        .nl_groups=RTMGRP_IPV4_IFADDR|RTMGRP_IPV6_IFADDR};
    if (bind(fd,(const struct sockaddr*)&addr,sizeof addr)<0) {
        close(fd); return -1;
    }
    return fd;
}

/* Only address addition/removal metadata. Do not subscribe to packet flow,
   per-socket destruction, Wi-Fi scans, link counters or the system logs. */
static int address_event(int fd) {
    int changed=0;
    for(int i=0;i<16;i++) {
        _Alignas(struct nlmsghdr) char buf[4096];
        struct sockaddr_nl from={0}; socklen_t size=sizeof from;
        int len=(int)recvfrom(fd,buf,sizeof buf,MSG_DONTWAIT,(struct sockaddr*)&from,&size);
        if (len<0 && (errno==EAGAIN || errno==EINTR)) return changed;
        if (len<=0) return -1;
        if (from.nl_pid!=0) continue;
        for (struct nlmsghdr *h=(struct nlmsghdr*)buf;
             len>0 && NLMSG_OK(h,(unsigned)len); h=NLMSG_NEXT(h,len)) {
            if (h->nlmsg_type!=RTM_NEWADDR && h->nlmsg_type!=RTM_DELADDR) continue;
            if (h->nlmsg_len<NLMSG_LENGTH(sizeof(struct ifaddrmsg))) continue;
            const struct ifaddrmsg *m=NLMSG_DATA(h);
            if (m->ifa_scope==RT_SCOPE_UNIVERSE && !(m->ifa_flags & IFA_F_TENTATIVE))
                changed=1;
        }
    }
    return -1; /* bounded work even on a noisy driver; timer remains functional */
}

static int listen_flags(void) {
    int fd=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
    if (fd>=0 && inotify_add_watch(fd,".",IN_CREATE|IN_MOVED_TO|IN_DELETE_SELF|IN_MOVE_SELF)<0) {
        close(fd); return -1;
    }
    return fd;
}

static void quiet_close(int *fd) { if (*fd>=0) close(*fd); *fd=-1; }
static int acquire(bool wait) {
    int fd=open(".",O_DIRECTORY|O_RDONLY|O_CLOEXEC);
    if (fd<0) return -1;
    for (int n=0;n<=(wait?100:0);n++) {
        if (!flock(fd,LOCK_EX|LOCK_NB)) return fd;
        if (errno!=EWOULDBLOCK || !wait) break;
        usleep(100000);
    }
    close(fd);
    return -1;
}
static int cleanup(void) {
    enum list_result r=manage_list(true,false);
    if (r!=NOT_OURS) note("restore=%s",list_reason(r));
    return r==NOT_OURS || r==RESTORED ? 0 : 6;
}
static int pause_and_restore(void) {
    int f=open(PAUSE,O_CLOEXEC|O_WRONLY|O_CREAT|O_NOFOLLOW,0600);
    if (f<0) return 3;
    close(f);
    int lock=acquire(true);
    if (lock<0) return 4;
    int result=cleanup();
    close(lock);
    if (!result) puts("QuietFCM 已暂停，模块可确认的白名单改动已撤销。");
    else puts("未能安全撤销，请在正常开机后检查白名单。不会用旧名单覆盖当前设置。");
    return result;
}

static void summary(struct engine *e,unsigned events,unsigned loops) {
    struct rusage u={0},children={0};
    getrusage(RUSAGE_SELF,&u);
    getrusage(RUSAGE_CHILDREN,&children);
    long kids=(children.ru_utime.tv_sec+children.ru_stime.tv_sec)*1000000L+
        children.ru_utime.tv_usec+children.ru_stime.tv_usec;
    long us=(u.ru_utime.tv_sec+u.ru_stime.tv_sec)*1000000L+u.ru_utime.tv_usec+u.ru_stime.tv_usec;
    printf("checks=%u addr_batches=%u poll_returns=%u commands=%lu writes_or_requests=%lu "
           "would_add=%u would_reconnect=%u self_cpu_us=%ld children_cpu_us=%ld maxrss_kib=%ld\n",
           e->checks,events,loops,command_count(),mutating_count(),e->would_repair,e->would_request,us,kids,u.ru_maxrss);
    fflush(stdout);
}

static int loop(int seconds) {
    int lock=dry?-1:acquire(false);
    if (!dry && lock<0) return 4;
    int timer=timerfd_create(CLOCK_BOOTTIME,TFD_CLOEXEC|TFD_NONBLOCK);
    if (timer<0) return 5;
    int addr=listen_addr(),flags=dry?-1:listen_flags();
    bool rearm_address=false;
    struct engine e={.uid=-1,.dry=dry};
    unsigned batches=0, loops=0, burst=0;
    int64_t start=boot_s(), until=dry?start+seconds:INT64_MAX;
    int64_t next=start+(dry?0:45), checked=start, window=start;
    int previous=-1, protection=-1, result=0;
    note("start mode=%s addr=%s flags=%s timer=boottime",dry?"observe":"balanced",
         addr<0?"fallback":"yes",flags<0?"off":"yes");
    while (!exiting) {
        if (!dry && stopped()) break;
        int64_t now=boot_s();
        if (now>=until) break;
        if (now>=next) {
            unsigned fixes=e.repairs;
            struct verdict v=tick(&e,now);
            /* Once a check is pending the default network will be revalidated.
               Auxiliary IPv6 events must not starve the 60s confirmation.
               Do not collect address notifications during cooldown. */
            if (e.policy.candidate || e.policy.next_allowed>boot_s()) {
                if (addr>=0) { quiet_close(&addr); rearm_address=true; }
            } else if (rearm_address) {
                addr=listen_addr();
                rearm_address=false;
                if (addr<0) note("addr=fallback-until-restart");
            }
            checked=boot_s();
            next=checked+v.seconds;
            if (previous!=(int)v.reason || protection!=(int)e.protection ||
                e.last_action!=NONE || e.repairs!=fixes || dry) {
                const char *sent[]={"off","would-send","cancelled","dispatched","failed"};
                note("check=%u link=%s list=%s reconnect=%s next=%ds",e.checks,
                    reason(v.reason),list_reason(e.protection),sent[e.last_action],v.seconds);
                previous=v.reason; protection=e.protection;
            }
            if (dry) summary(&e,batches,loops);
            continue;
        }
        struct itimerspec spec={.it_value.tv_sec=next<until?next:until};
        if (timerfd_settime(timer,TFD_TIMER_ABSTIME,&spec,NULL)) {result=5;break;}
        struct pollfd fds[3]={{timer,POLLIN,0},{addr,POLLIN,0},{flags,POLLIN,0}};
        int n=poll(fds,3,-1);
        if (n<0 && errno==EINTR) continue;
        if (n<0) {result=5;break;}
        loops++;
        if (fds[0].revents & ~POLLIN) {result=5;break;}
        if (fds[0].revents & POLLIN) {
            uint64_t count;
            if (read(timer,&count,sizeof count)!=(ssize_t)sizeof count && errno!=EINTR) {result=5;break;}
        }
        if (fds[2].revents) {
            char tmp[4096];
            if (fds[2].revents & ~POLLIN || read(flags,tmp,sizeof tmp)<=0) quiet_close(&flags);
        }
        if (fds[1].revents) {
            now=boot_s();
            if (now-window>=60) {burst=0;window=now;}
            int event=(fds[1].revents&~POLLIN)?-1:address_event(addr);
            if (event<0 || ++burst>60) {
                quiet_close(&addr);
                note("addr=fallback-until-restart");
            } else if (event>0) {
                batches++;
                /* Coalesce in the kernel: no more address wakeups this cycle.
                   decide() compares actual validated network IDs across probes. */
                quiet_close(&addr);
                rearm_address=true;
                next=address_deadline(now,next,checked);
            }
        }
    }
    if (dry) summary(&e,batches,loops);
    else {
        if (stopped()) result=cleanup();
        note("stop result=%d checks=%u repairs=%u requests=%u",result,e.checks,e.repairs,e.requests);
    }
    quiet_close(&addr); quiet_close(&timer); quiet_close(&flags); quiet_close(&lock);
    return result;
}

static const char *seen(enum tri t) { return t==YES?"是":t==NO?"否":"未知"; }

static int inspect(bool installed) {
    if (installed) {
        int lock=acquire(false);
        printf("守护状态　%s\n",stopped()?"已暂停":lock>=0?"未运行":"运行中（持锁）");
        quiet_close(&lock);
    }
    printf("适配环境　%s\n",supported()?"小米 14 · HyperOS 4 · Android 17":"未匹配，勿启动");
    int uid=read_uid();
    printf("主用户 GMS　%s\n",uid>=0?"已发现":"未找到");
    char list[QF_MAX_LIST];
    if (read_list(list)) {
        printf("小米后台白名单　GMS %s　Outlook %s\n",
            seen(member_count(list,GMS)?YES:NO),seen(member_count(list,OUTLOOK)?YES:NO));
    } else puts("小米后台白名单　无法确认，跳过写入");
    enum tri socket=socket_up(uid);
    enum tri frozen=gms_frozen(uid);
    printf("系统冻结 GMS　%s\n",seen(frozen));
    struct service svc=(frozen==YES || uid<0) ?
        (struct service){UNKNOWN,ALARM_UNKNOWN}:read_service();
    int net=network_id();
    printf("FCM 套接字　%s　GMS 报告已连接　%s\n",seen(socket),seen(svc.connected));
    const char *a[]={"未知","未安排","已到期","已安排"};
    printf("系统重连计划　%s　默认网络已验证　%s\n",a[svc.alarm],seen(net<0?UNKNOWN:net?YES:NO));
    puts("本次只检查状态，未发重连请求。连接在线不等于通知送达。");
    return mutating_count()?7:0;
}

static int bench(void) {
    int uid=read_uid();
    if (uid<0) return 2;
    int up=0,unknown=0;
    struct timespec begin,end;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&begin);
    for (int i=0;i<32;i++) {
        enum tri t=socket_up(uid);
        up+=t==YES; unknown+=t==UNKNOWN;
    }
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&end);
    long long ns=(end.tv_sec-begin.tv_sec)*1000000000LL+(end.tv_nsec-begin.tv_nsec);
    printf("socket_checks=32 up=%d unavailable=%d average_cpu_us=%.1f\n",up,unknown,(double)ns/32000);
    return mutating_count()?7:0;
}

int main(int argc,char **argv) {
    if (geteuid()!=0 || argc<2) return 2;
    umask(0077);
    prctl(PR_SET_DUMPABLE,0,0,0,0);
    signal(SIGCHLD,SIG_DFL);
    signal(SIGTERM,finish);
    signal(SIGINT,finish);
    signal(SIGPIPE,SIG_IGN);
    if (!strcmp(argv[1],"probe") && argc==2) return inspect(false);
    if (!strcmp(argv[1],"bench") && argc==2) return bench();
    if (!strcmp(argv[1],"observe") && argc==3) {
        char *end;
        long seconds=strtol(argv[2],&end,10);
        if (*end || seconds<1 || seconds>7200) return 2;
        dry=true;
        return loop((int)seconds);
    }
    /* Production modes operate only on the root-owned installed module. */
    if (argc!=2 || chdir(MODDIR)<0) return 3;
    struct stat st;
    if (stat(".",&st) || st.st_uid || (st.st_mode&0022)) return 3;
    if (!strcmp(argv[1],"status")) return inspect(true);
    if (!strcmp(argv[1],"restore")) return pause_and_restore();
    if (strcmp(argv[1],"run") || stopped() || !supported()) return 2;
    setpriority(PRIO_PROCESS,0,10);
    return loop(0);
}
