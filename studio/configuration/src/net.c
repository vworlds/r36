// net.c - runs console/r36-net in a worker thread and reads its tab-separated lines (see r36-net's help).
#include "net.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "r36.h"

#define MAX_NETWORKS 32

static char helper[512];   // r36-net's path ("" on the laptop: sample networks)
static pthread_t worker;
static atomic_int busy, finished;

// the job (set by the main thread while idle) and its results (set by the worker; read when it is done)
static NetJob job;
static char jobId[128], jobPassword[128];
static bool jobOffline;
static NetStatus status;
static Network networks[MAX_NETWORKS];
static int networkCount;
static char error[160];

void NetInit(const char *appDir) {
    // the app runs from <r36>/system/configuration; r36-net is in <r36>/bin
    snprintf(helper, sizeof helper, "%s/../../bin/r36-net", appDir);
    if (access(helper, X_OK) != 0) helper[0] = 0;
    R36Log("options: %s", helper[0] ? helper : "no r36-net here: sample networks");
}

bool NetSample(void) { return !helper[0]; }
bool NetBusy(void) { return atomic_load(&busy); }
NetJob NetFinished(void) { return (NetJob)atomic_exchange(&finished, NET_NONE); }
NetStatus NetGetStatus(void) { return status; }
int NetGetNetworks(const Network **list) { *list = networks; return networkCount; }
const char *NetError(void) { return error; }

// --- the real thing: r36-net

static char *Field(char **p) {   // the next tab-separated field of a line
    char *s = *p, *tab = strchr(s, '\t');
    if (tab) *tab = 0, *p = tab + 1;
    else *p = s + strlen(s);
    return s;
}

static void Parse(char *line) {
    line[strcspn(line, "\r\n")] = 0;
    char *p = line, *kind = Field(&p);
    if (strcmp(kind, "offline") == 0) status.offline = atoi(Field(&p)), status.known = true;
    else if (strcmp(kind, "wifi") == 0) status.wifi = atoi(Field(&p));
    else if (strcmp(kind, "connected") == 0) {
        Field(&p);
        snprintf(status.connectedName, sizeof status.connectedName, "%s", Field(&p));
    } else if (strcmp(kind, "known") == 0) {   // a saved network: marks a nearby one, or adds one out of range
        char *id = Field(&p), *name = Field(&p);
        for (int i = 0; i < networkCount; i++)
            if (strcmp(networks[i].id, id) == 0) { networks[i].saved = true; return; }
        if (networkCount >= MAX_NETWORKS) return;
        Network *n = &networks[networkCount++];
        memset(n, 0, sizeof *n);
        snprintf(n->id, sizeof n->id, "%s", id);
        snprintf(n->name, sizeof n->name, "%s", name);
        n->secured = n->saved = true;
        snprintf(n->state, sizeof n->state, "idle");
    } else if (strcmp(kind, "net") == 0 && networkCount < MAX_NETWORKS) {
        Network *n = &networks[networkCount++];
        n->nearby = true;
        snprintf(n->id, sizeof n->id, "%s", Field(&p));
        n->strength = atoi(Field(&p));
        n->secured = atoi(Field(&p));
        n->saved = atoi(Field(&p));
        snprintf(n->state, sizeof n->state, "%s", Field(&p));
        snprintf(n->name, sizeof n->name, "%s", Field(&p));
    } else if (strcmp(kind, "error") == 0) {
        snprintf(error, sizeof error, "%s", Field(&p));
    }
}

static void Run(const char *args, const char *input) {   // r36-net <args> [< input], parsing what it prints
    char cmd[1024], inputFile[64] = "";
    if (input) {   // the password goes through a private file, never the command line
        snprintf(inputFile, sizeof inputFile, "/tmp/r36-net-XXXXXX");
        int fd = mkstemp(inputFile);
        if (fd < 0) { snprintf(error, sizeof error, "cannot make a temporary file"); return; }
        if (write(fd, input, strlen(input)) < 0 || write(fd, "\n", 1) < 0) {}
        close(fd);
        snprintf(cmd, sizeof cmd, "'%s' %s < '%s' 2>/dev/null", helper, args, inputFile);
    } else {
        snprintf(cmd, sizeof cmd, "'%s' %s 2>/dev/null", helper, args);
    }
    FILE *f = popen(cmd, "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) Parse(line);
        pclose(f);
    } else {
        snprintf(error, sizeof error, "cannot run r36-net");
    }
    if (inputFile[0]) unlink(inputFile);
}

static void RunStatus(void) {
    NetStatus keep = status;
    memset(&status, 0, sizeof status);
    Run("status", NULL);
    if (!status.known) status = keep;   // it failed: keep what we knew
}

// --- the laptop: sample networks

static Network samples[] = {
    {"wifi_sample_home", "Home WiFi", 92, true, true, "idle", true},
    {"wifi_sample_casa", "Casa-5G", 71, true, false, "idle", true},
    {"wifi_sample_vodafone", "Vodafone-A3F1", 48, true, false, "idle", true},
    {"wifi_sample_library", "Library Guest", 30, false, false, "idle", true},
    {"wifi_sample_cafe", "Cafe Free WiFi", 15, false, false, "idle", true},
    {"wifi_sample_grandma", "Grandma's WiFi", 0, true, true, "idle", false},
    {"wifi_sample_school", "School", 0, true, true, "idle", false},
};
#define SAMPLE_COUNT (int)(sizeof samples / sizeof samples[0])
static bool sampleOffline;
static char sampleConnected[64] = "Home WiFi";

static void Sample(void) {
    usleep(job == NET_SCAN ? 1500000 : job == NET_CONNECT ? 2000000 : 300000);   // as slow as the real thing
    switch (job) {
        case NET_OFFLINE: sampleOffline = jobOffline; break;
        case NET_CONNECT:
            for (int i = 0; i < SAMPLE_COUNT; i++) {
                if (strcmp(samples[i].id, jobId) != 0) continue;
                if (samples[i].secured && !samples[i].saved && strcmp(jobPassword, "password123") != 0) {
                    snprintf(error, sizeof error, "wrong password (try password123)");
                } else {
                    snprintf(sampleConnected, sizeof sampleConnected, "%s", samples[i].name);
                    samples[i].saved = samples[i].saved || samples[i].secured;
                }
            }
            break;
        case NET_FORGET:
            for (int i = 0; i < SAMPLE_COUNT; i++) {
                if (strcmp(samples[i].id, jobId) != 0) continue;
                samples[i].saved = false;
                if (strcmp(samples[i].name, sampleConnected) == 0) sampleConnected[0] = 0;
            }
            break;
        default: break;
    }
    status = (NetStatus){true, sampleOffline, !sampleOffline, ""};
    if (!sampleOffline) snprintf(status.connectedName, sizeof status.connectedName, "%s", sampleConnected);
    if (job == NET_SCAN) {
        networkCount = 0;
        if (!sampleOffline)
            for (int i = 0; i < SAMPLE_COUNT; i++) {
                if (!samples[i].nearby && !samples[i].saved) continue;   // forgotten and out of range: gone
                networks[networkCount] = samples[i];
                if (strcmp(samples[i].name, sampleConnected) == 0) snprintf(networks[networkCount].state, 16, "online");
                networkCount++;
            }
    }
}

// --- the worker

static void *Work(void *arg) {
    (void)arg;
    error[0] = 0;
    if (!helper[0]) {
        Sample();
    } else {
        char args[200];
        switch (job) {
            case NET_STATUS: break;
            case NET_SCAN: {
                networkCount = 0;
                Run("scan", NULL);
                char keep[sizeof error];   // no saved list (an older image) is not an error worth showing
                snprintf(keep, sizeof keep, "%s", error);
                Run("known", NULL);
                if (strcmp(error, keep) != 0) R36Log("options: %s", error);
                snprintf(error, sizeof error, "%s", keep);
                break;
            }
            case NET_OFFLINE: Run(jobOffline ? "offline on" : "offline off", NULL); break;
            case NET_CONNECT:
                snprintf(args, sizeof args, "connect '%s'", jobId);
                Run(args, jobPassword);
                break;
            case NET_FORGET:
                snprintf(args, sizeof args, "forget '%s'", jobId);
                Run(args, NULL);
                break;
            default: break;
        }
        char keepError[sizeof error];
        snprintf(keepError, sizeof keepError, "%s", error);
        RunStatus();   // every job ends with a fresh status
        snprintf(error, sizeof error, "%s", keepError);
    }
    memset(jobPassword, 0, sizeof jobPassword);
    atomic_store(&finished, job);
    atomic_store(&busy, 0);
    return NULL;
}

static void Start(NetJob j) {
    if (atomic_load(&busy)) return;
    job = j;
    atomic_store(&busy, 1);
    if (pthread_create(&worker, NULL, Work, NULL) != 0) {
        atomic_store(&busy, 0);
        return;
    }
    pthread_detach(worker);
}

static bool SafeId(const char *id) {   // ConnMan ids: letters, digits and _ (it goes on a command line)
    for (const char *p = id; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_')) return false;
    return *id != 0;
}

void NetRefresh(void) { Start(NET_STATUS); }
void NetScan(void) { Start(NET_SCAN); }
void NetSetOffline(bool on) {
    if (NetBusy()) return;
    jobOffline = on;
    Start(NET_OFFLINE);
}
void NetConnect(const Network *n, const char *password) {
    if (NetBusy() || !SafeId(n->id)) return;
    snprintf(jobId, sizeof jobId, "%s", n->id);
    snprintf(jobPassword, sizeof jobPassword, "%s", password ? password : "");
    Start(NET_CONNECT);
}
void NetForget(const Network *n) {
    if (NetBusy() || !SafeId(n->id)) return;
    snprintf(jobId, sizeof jobId, "%s", n->id);
    Start(NET_FORGET);
}
