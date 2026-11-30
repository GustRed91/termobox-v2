#ifndef STORAGE_H
#define STORAGE_H

#include "types.h"

void write_SD(const DATA_t* data);
void appendFile(fs::FS& fs, const char* path, const DATA_t* data);
void handleLogsList(EthernetClient& client);

#endif
