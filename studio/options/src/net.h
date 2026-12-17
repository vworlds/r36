// net.h - the console's network settings, through console/r36-net (ConnMan). Every call runs in the background
// (a scan or a connection takes seconds); the screen keeps drawing. One job at a time.
// On the laptop there is no r36-net: sample networks stand in, so the app can be tried in the simulator.
#pragma once

#include <stdbool.h>

typedef struct Network {
    char id[128];      // ConnMan's service id
    char name[64];
    int strength;      // 0..100
    bool secured;      // needs a password
    bool saved;        // connected before: no password needed
    char state[16];    // idle, association, configuration, ready, online, failure
    bool nearby;       // false: a saved network that is out of range (listed after the nearby ones)
} Network;

typedef struct NetStatus {
    bool known;        // a status has been read
    bool offline;      // airplane mode
    bool wifi;         // the Wi-Fi radio is on
    char connectedName[64];   // "" when not connected
} NetStatus;

typedef enum NetJob { NET_NONE, NET_STATUS, NET_SCAN, NET_OFFLINE, NET_CONNECT, NET_FORGET } NetJob;

void NetInit(const char *appDir);
bool NetSample(void);            // true: sample networks (no r36-net here)
bool NetBusy(void);
NetJob NetFinished(void);        // the job that just finished (once), or NET_NONE

void NetRefresh(void);           // status
void NetScan(void);              // status, then the networks: the nearby ones, then the saved ones out of range
void NetSetOffline(bool on);     // then status
void NetConnect(const Network *n, const char *password);   // password "" for open or saved networks
void NetForget(const Network *n);   // a saved network, nearby or not

NetStatus NetGetStatus(void);
int NetGetNetworks(const Network **list);
const char *NetError(void);      // the last job's error, "" when it worked
