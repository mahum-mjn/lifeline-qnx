/* Lifeline: self-healing infusion pump demo for QNX 8.0 (simulation only,
 * not a medical device). One binary, three processes:
 *   supervisor -> spawns and watches "sensor" and "pump"
 *   sensor     -> sends pressure readings to pump (MsgSend)
 *   pump       -> sets the flow rate, stops if data is stale or pressure high
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

#define SUP_NAME  "lifeline_sup"
#define PUMP_NAME "lifeline_pump"
#define MS        1000000ULL
#define PERIOD    (20 * MS)
#define HB_LIMIT  (200 * MS)    /* silence that counts as a freeze */
#define BOOT_LIMIT (2000 * MS)  /* time allowed for first heartbeat */

enum { P_TICK = _PULSE_CODE_MINAVAIL, P_HB_SENSOR, P_HB_PUMP, P_RATE };
enum { SENSOR, PUMP, NCHILD };

typedef struct { uint16_t type; int pressure; } reading_t;
typedef union { uint16_t type; struct _pulse pulse; reading_t r; } lmsg_t;

typedef struct {
    const char *role;
    pid_t pid;
    uint64_t last_hb, fault_at;
    int up;
} child_t;

static child_t kid[NCHILD] = { { "sensor" }, { "pump" } };
static const char *self;

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 * MS + t.tv_nsec;
}

static void set_prio(int prio) {
    struct sched_param p = { .sched_priority = prio };
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &p);
}

/* Answer the system messages that arrive on a name_attach channel.
 * Returns 1 if the message was handled here. */
static int system_msg(int rcvid, lmsg_t *m) {
    if (rcvid == 0) {
        if (m->pulse.code == _PULSE_CODE_DISCONNECT) ConnectDetach(m->pulse.scoid);
        else if (m->pulse.code == _PULSE_CODE_UNBLOCK) MsgError(m->pulse.value.sival_int, EINTR);
        else return 0;
        return 1;
    }
    if (m->type == _IO_CONNECT) { MsgReply(rcvid, EOK, NULL, 0); return 1; }
    if (m->type >= _IO_BASE && m->type <= _IO_MAX) { MsgError(rcvid, ENOSYS); return 1; }
    return 0;
}

static void run_sensor(void) {
    set_prio(20);
    int sup = name_open(SUP_NAME, 0), pump = -1;
    if (sup == -1) exit(1);
    for (int i = 0;; i++) {
        MsgSendPulse(sup, -1, P_HB_SENSOR, getpid());
        if (pump == -1) pump = name_open(PUMP_NAME, 0);
        reading_t r = { .type = _IO_MAX + 1, .pressure = 100 + i % 40 };
        if (pump != -1 && MsgSend(pump, &r, sizeof r, NULL, 0) == -1) {
            name_close(pump);   /* pump was restarted: reconnect */
            pump = -1;
        }
        usleep(PERIOD / 1000);
    }
}

static void run_pump(void) {
    set_prio(25);
    name_attach_t *att = name_attach(NULL, PUMP_NAME, 0);
    int sup = name_open(SUP_NAME, 0);
    if (!att || sup == -1) { perror("pump"); exit(1); }
    uint64_t last_data = 0;
    int pressure = 0;
    for (;;) {
        lmsg_t m;
        uint64_t timeout = PERIOD;
        TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, NULL, &timeout, NULL);
        int rcvid = MsgReceive(att->chid, &m, sizeof m, NULL);
        if (rcvid != -1 && !system_msg(rcvid, &m) && rcvid > 0) {
            pressure = m.r.pressure;
            last_data = now_ns();
            MsgReply(rcvid, EOK, NULL, 0);
        }
        int safe = now_ns() - last_data > 100 * MS || pressure > 180;
        MsgSendPulse(sup, -1, P_HB_PUMP, getpid());
        MsgSendPulse(sup, -1, P_RATE, safe ? 0 : 50);
    }
}

static void start(int i) {
    char *args[] = { (char *)self, (char *)kid[i].role, NULL };
    int err = posix_spawn(&kid[i].pid, self, NULL, NULL, args, environ);
    if (err) { fprintf(stderr, "spawn: %s\n", strerror(err)); exit(1); }
    kid[i].last_hb = now_ns();
    kid[i].up = 0;
}

static void recover(int i, const char *why) {
    uint64_t t = now_ns();
    printf("\n!! %s %s", kid[i].role, why);
    if (kid[i].fault_at)
        printf(" (detected in %.1f ms)", (t - kid[i].fault_at) / 1e6);
    printf("%s -> restarting\n", i == PUMP ? ", flow STOPPED" : "");
    kill(kid[i].pid, SIGKILL);
    waitpid(kid[i].pid, NULL, 0);
    start(i);
    /* sensor may have been blocked on the dead pump: give it a fresh window */
    if (i == PUMP) kid[SENSOR].last_hb = now_ns();
}

static void inject(int i, int sig) {
    if (!kid[i].up) return;
    printf("\n>> injecting %s into %s\n", sig == SIGSTOP ? "FREEZE" : "CRASH", kid[i].role);
    kid[i].fault_at = now_ns();
    kill(kid[i].pid, sig);
}

static void run_supervisor(void) {
    set_prio(30);
    setvbuf(stdout, NULL, _IONBF, 0);
    name_attach_t *att = name_attach(NULL, SUP_NAME, 0);
    if (!att) { perror("name_attach (run as root)"); exit(1); }

    int coid = ConnectAttach(0, 0, att->chid, _NTO_SIDE_CHANNEL, 0);
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, 30, P_TICK, 0);
    timer_t timer;
    struct itimerspec it = { { 0, PERIOD }, { 0, PERIOD } };
    if (coid == -1 || timer_create(CLOCK_MONOTONIC, &ev, &timer) == -1 ||
        timer_settime(timer, 0, &it, NULL) == -1) { perror("timer"); exit(1); }

    fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK);
    puts("Keys (then Enter): 1 crash pump  2 freeze pump  3 crash sensor  4 freeze sensor  q quit");
    start(PUMP);
    start(SENSOR);

    int rate = 0, ticks = 0;
    for (;;) {
        lmsg_t m;
        int rcvid = MsgReceive(att->chid, &m, sizeof m, NULL);
        if (rcvid == -1 || system_msg(rcvid, &m)) continue;
        if (rcvid > 0) { MsgError(rcvid, ENOSYS); continue; }

        int code = m.pulse.code, val = m.pulse.value.sival_int;
        if (code == P_RATE) rate = val;
        if (code == P_HB_SENSOR || code == P_HB_PUMP) {
            int i = code == P_HB_SENSOR ? SENSOR : PUMP;
            if (val != kid[i].pid) continue;   /* stale pulse from old process */
            kid[i].last_hb = now_ns();
            if (!kid[i].up && kid[i].fault_at) {
                printf("OK %s back, total recovery %.1f ms\n", kid[i].role,
                       (kid[i].last_hb - kid[i].fault_at) / 1e6);
                kid[i].fault_at = 0;
            }
            kid[i].up = 1;
        }
        if (code != P_TICK) continue;

        for (int i = PUMP; i >= SENSOR; i--) {
            if (waitpid(kid[i].pid, NULL, WNOHANG) == kid[i].pid) recover(i, "CRASHED");
            else if (now_ns() - kid[i].last_hb > (kid[i].up ? HB_LIMIT : BOOT_LIMIT))
                recover(i, "FROZEN");
        }

        char key;
        while (read(STDIN_FILENO, &key, 1) == 1) {
            if (key == '1') inject(PUMP, SIGKILL);
            if (key == '2') inject(PUMP, SIGSTOP);
            if (key == '3') inject(SENSOR, SIGKILL);
            if (key == '4') inject(SENSOR, SIGSTOP);
            if (key == 'q') {
                for (int i = 0; i < NCHILD; i++) kill(kid[i].pid, SIGKILL);
                return;
            }
        }
        if (++ticks % 50 == 0)
            printf("[status] sensor:%s pump:%s flow:%d ml/h\n",
                   kid[SENSOR].up ? "OK" : "DOWN", kid[PUMP].up ? "OK" : "DOWN",
                   kid[PUMP].up ? rate : 0);
    }
}

int main(int argc, char **argv) {
    self = argv[0];
    if (argc > 1 && !strcmp(argv[1], "sensor")) run_sensor();
    else if (argc > 1 && !strcmp(argv[1], "pump")) run_pump();
    else run_supervisor();
    return 0;
}
