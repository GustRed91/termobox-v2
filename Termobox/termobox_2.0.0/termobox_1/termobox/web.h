#ifndef WEB_H
#define WEB_H

#include "config.h"

void resetEthernetHardware();
void checkEthernetHealth();
void webTask(void* pvParameters);
void handleRequest(EthernetClient &client);

#endif