#ifndef WEB_H
#define WEB_H

#include "config.h"

void handleRequest(EthernetClient& client);
void resetEthernetHardware();
void sendProgmem(EthernetClient& client, const char* pgmStr);

#endif
