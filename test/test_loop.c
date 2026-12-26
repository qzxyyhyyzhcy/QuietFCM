/* Exercise the release loop's real timer, lock and inotify on a private working
 * directory. The Android command runner is replaced by the in-memory mock.
 * No clocks are sped up. No writes outside the dedicated test directory. */
#define QF_MOCK
#include "../src/android.c"
#define main disabled_entry_point
#include "../src/watch.c"
#undef main

int main(void) {
    char tmp[]="./loop.XXXXXX";
    if (!mkdtemp(tmp) || chdir(tmp)!=0) return 10;
    db=(struct fixture){.uid="package:com.google.android.gms uid:10130",
          .link=YES,.svc="",.network="",.list="com.example.baseline, " OUTLOOK};
    int lock=acquire(false);
    if (lock<0 || acquire(false)>=0) return 11;
    close(lock);
    int64_t start=boot_s();
    pid_t child=fork();
    if (child<0) return 12;
    if (!child) {
        sleep(46);
        int fd=open("disable",O_CREAT|O_WRONLY|O_EXCL,0600);
        if (fd<0) _exit(1);
        close(fd);
        _exit(0);
    }
    alarm(65); /* test watchdog, no wake-from-suspend capability */
    int r=loop(0);
    alarm(0);
    int status;
    if (waitpid(child,&status,0)!=child || status!=0 || r!=0) return 13;
    if (strcmp(db.list,"com.example.baseline, " OUTLOOK) || owned()) return 14;
    if (db.operations[SET_LIST]!=2 || db.operations[RECONNECT] ||
        db.operations[GCM_DUMP] || db.operations[NET_DUMP]) return 15;
    if (boot_s()-start<45) return 16;
    FILE *log=fopen(EVENT_LOG,"r");
    if (!log) return 17;
    char buf[512]; bool started=false, checked=false, restored=false, stopped_ok=false;
    while (fgets(buf,sizeof(buf),log)) {
        if (strstr(buf,"flags=yes")) started=true;
        if (strstr(buf,"link=socket-ok list=added")) checked=true;
        if (strstr(buf,"restore=restored")) restored=true;
        if (strstr(buf,"stop result=0 checks=1 repairs=1 requests=0")) stopped_ok=true;
        if (strstr(buf,"com.example.baseline") || strstr(buf,OUTLOOK)) return 18;
    }
    fclose(log);
    if (!started || !checked || !restored || !stopped_ok) return 19;
    if (unlink("disable") || unlink(EVENT_LOG) || chdir("..") || rmdir(tmp)) return 20;
    puts("loop: lock, 45s grace, simulated GMS allowlist, inotify disable, exact restore, clean exit OK");
    return 0;
}
