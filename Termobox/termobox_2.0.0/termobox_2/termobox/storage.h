#ifndef STORAGE_H
#define STORAGE_H

#include "config.h"
#include "types.h"

bool saveConfigToSD();
bool loadConfigFromSD();
void initConfig();
void write_SD(const DATA_t *data);
void appendFile(fs::FS &fs, const char *path, const DATA_t *data);

// Обработчики файлов для веба
void handleLogsList(EthernetClient &client);
void handleFileDownload(EthernetClient &client, String request);
void handleFileDelete(EthernetClient &client, String request);
void handleBulkDelete(EthernetClient &client);

#endif