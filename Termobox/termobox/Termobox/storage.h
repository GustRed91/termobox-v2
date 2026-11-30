#ifndef STORAGE_H
#define STORAGE_H

#include "config.h"
#include "types.h"


void write_SD(const DATA_t *data);
void appendFile(fs::FS &fs, const char *path, const DATA_t *data);

// Обработчики файлов для веба
void handleLogsList(EthernetClient &client);


#endif