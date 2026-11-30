#ifndef WEB_H
#define WEB_H

#include "config.h"

void resetEthernetHardware();
void initEthernet();
void handleRequest(EthernetClient &client);

void webTask(void* pvParameters);


#endif