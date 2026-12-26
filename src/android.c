/* QuietFCM | MIT. Android observations stay in memory and are never logged raw. */
#define _GNU_SOURCE
#include "android.h"
#include <errno.h>
#include <unistd.h>
#include <stddef.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <dirent.h>

static unsigned long calls, changes;
unsigned long command_count(void) { return calls; }
unsigned long mutating_count(void) { return changes; }

static int64_t clock_ms(clockid_t clock) {
    struct timespec t;
    if (clock_gettime(clock,&t)) _exit(30);
    return (int64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
int64_t boot_s(void) { return clock_ms(CLOCK_BOOTTIME)/1000; }

#ifndef QF_MOCK
/* Direct argv, never a shell. Cap runtime and memory even on a hung service. */
static bool capture(char *const argv[], char *out, size_t size) {
    int fd[2];
    if (pipe2(fd,O_CLOEXEC)<0) return false;
    ++calls;
    pid_t child=fork();
    if (!child) {
        int nullfd=open("/dev/null",O_RDWR);
        if (nullfd<0 || dup2(fd[1],1)<0 || dup2(nullfd,2)<0 || dup2(nullfd,0)<0) _exit(126);
        if (nullfd>2) close(nullfd);
        signal(SIGINT,SIG_DFL); signal(SIGTERM,SIG_DFL);
        char *env[]={"PATH=/system/bin:/system/xbin","ANDROID_DATA=/data","ANDROID_ROOT=/system",
                     "ANDROID_RUNTIME_ROOT=/apex/com.android.runtime","LANG=C",NULL};
        execve(argv[0],argv,env);
        _exit(127);
    }
    close(fd[1]);
    if (child<0) { close(fd[0]); return false; }
    int64_t end=clock_ms(CLOCK_MONOTONIC)+6000;
    size_t offset=0;
    bool eof=false;
    while (offset<size-1) {
        struct pollfd p={.fd=fd[0],.events=POLLIN};
        int64_t left=end-clock_ms(CLOCK_MONOTONIC);
        if (left<=0) break;
        int r=poll(&p,1,(int)left);
        if (r<0 && errno==EINTR) continue;
        if (r<=0) break;
        ssize_t n=read(fd[0],out+offset,size-offset-1);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) { eof=n==0; break; }
        offset+=(size_t)n;
    }
    close(fd[0]);
    out[offset]=0;
    int status=0;
    while (eof && clock_ms(CLOCK_MONOTONIC)<end) {
        pid_t done=waitpid(child,&status,WNOHANG);
        if (done==child) return WIFEXITED(status) && WEXITSTATUS(status)==0 &&
            memchr(out,0,offset)==NULL;
        if (done<0 && errno!=EINTR) return false;
        struct timespec tiny={0,4000000};
        nanosleep(&tiny,NULL);
    }
    /* An unreaped direct child cannot have its PID reused. */
    kill(child,SIGKILL);
    while (waitpid(child,&status,0)<0 && errno==EINTR) {}
    return false;
}

bool supported(void) {
    char buf[100];
    char *get[]={"/system/bin/getprop","ro.product.device",NULL};
    if (!capture(get,buf,sizeof(buf)) || strcmp(buf,"houji\n")) return false;
    get[1]="ro.mi.os.version.name";
    if (!capture(get,buf,sizeof(buf)) || strncmp(buf,"OS4.",4)) return false;
    get[1]="ro.build.version.sdk";
    return capture(get,buf,sizeof(buf)) && !strcmp(buf,"37\n");
}

static bool query(enum operation op,const char *arg,char *out,size_t size) {
    char *uid[]={"/system/bin/cmd","package","list","packages","-U","--user","0",GMS,NULL};
    char *get[]={"/system/bin/cmd","settings","--user","0","get","system",MILLET,NULL};
    char *set[]={"/system/bin/cmd","settings","--user","0","put","system",MILLET,(char*)arg,NULL};
    char *activity[]={"/system/bin/dumpsys","-t","4","activity","service",GMS "/.gcm.GcmService",NULL};
    char *network[]={"/system/bin/dumpsys","-t","4","connectivity",NULL};
    char *request[]={"/system/bin/cmd","activity","broadcast","--user","0","-a",
                     "com.google.android.intent.action.GCM_RECONNECT","-p",GMS,NULL};
    switch (op) {
        case GET_UID:   return capture(uid,out,size);
        case GET_LIST:  return capture(get,out,size);
        case GCM_DUMP:  return capture(activity,out,size);
        case NET_DUMP:  return capture(network,out,size);
        case SET_LIST:  ++changes; return capture(set,out,size);
        case RECONNECT: ++changes; return capture(request,out,size);
    }
    return false;
}
#else
#include "mock_io.h"
#endif

int read_uid(void) {
    char out[4096];
    return query(GET_UID,NULL,out,sizeof(out)) ? package_uid(out) : -1;
}

bool read_list(char *out) {
    if (!query(GET_LIST,NULL,out,QF_MAX_LIST)) return false;
    size_t n=strlen(out);
    if (!n || out[n-1]!='\n') return false;
    out[n-1]=0;
    return list_valid(out);
}
bool write_list(const char *val) {
    char out[1024];
    return list_valid(val) && query(SET_LIST,val,out,sizeof(out)) && !out[0];
}

struct service read_service(void) {
    struct service result={UNKNOWN,ALARM_UNKNOWN};
    const size_t limit=512*1024;
    char *out=malloc(limit);
    if (out && query(GCM_DUMP,NULL,out,limit) && !strstr(out,"DUMP TIMEOUT"))
        result=service_info(out);
    free(out);
    return result;
}

int network_id(void) {
    int n=-1;
    const size_t limit=1536*1024;
    char *out=malloc(limit);
    if (out && query(NET_DUMP,NULL,out,limit) && !strstr(out,"DUMP TIMEOUT"))
        n=active_network(out);
    free(out);
    return n;
}

bool reconnect(void) {
    char out[4096];
    return query(RECONNECT,NULL,out,sizeof(out)) && strstr(out,"Broadcast completed:")!=NULL;
}

#ifndef QF_MOCK
/* The owner UID can have UI and helper processes too. Only inspect the
   GMS core and its persistent process, and never write any cgroup files. */
enum tri gms_frozen(int uid) {
    if (uid<GMS_UID_MIN || uid>GMS_UID_MAX) return UNKNOWN;
    char base[96],path[180],name[64],line[64];
    snprintf(base,sizeof base,"/sys/fs/cgroup/apps/uid_%d",uid);
    DIR *dir=opendir(base);
    if (!dir) return UNKNOWN;
    struct dirent *ent;
    enum tri result=UNKNOWN;
    while ((ent=readdir(dir))) {
        if (strncmp(ent->d_name,"pid_",4)) continue;
        const char *s=ent->d_name+4;
        if (!*s || strspn(s,"0123456789")!=strlen(s) || strlen(s)>9) continue;
        snprintf(path,sizeof path,"/proc/%.9s/cmdline",s);
        int fd=open(path,O_RDONLY|O_CLOEXEC);
        if (fd<0) continue;
        ssize_t n=read(fd,name,sizeof(name)-1);
        close(fd);
        if (n<=0) continue;
        name[n]=0;
        if (strcmp(name,GMS) && strcmp(name,GMS ".persistent")) continue;
        snprintf(path,sizeof path,"%s/pid_%.9s/cgroup.events",base,s);
        FILE *f=fopen(path,"re");
        if (!f) continue;
        while (fgets(line,sizeof line,f)) {
            if (!strcmp(line,"frozen 1\n")) result=YES;
            if (!strcmp(line,"frozen 0\n") && result!=YES) result=NO;
        }
        fclose(f);
        if (result==YES) break;
    }
    closedir(dir);
    return result;
}

static enum tri scan(const char *path,int uid) {
    FILE *f=fopen(path,"re");
    if (!f) return UNKNOWN;
    char buf[768];
    enum tri v=UNKNOWN;
    if (fgets(buf,sizeof(buf),f) && strstr(buf,"local_address") && strstr(buf,"uid")) {
        v=NO;
        while (fgets(buf,sizeof(buf),f)) {
            if (!strchr(buf,'\n')) { v=UNKNOWN; break; }
            if (socket_match(buf,(unsigned)uid)) { v=YES; break; }
        }
        if (ferror(f)) v=UNKNOWN;
    }
    fclose(f);
    return v;
}

enum tri socket_up(int uid) {
    if (uid<GMS_UID_MIN || uid>GMS_UID_MAX) return UNKNOWN;
    enum tri v6=scan("/proc/net/tcp6",uid);
    if (v6==YES) return YES;
    enum tri v4=scan("/proc/net/tcp",uid);
    if (v4==YES) return YES;
    return v6==NO && v4==NO ? NO : UNKNOWN;
}
#endif
