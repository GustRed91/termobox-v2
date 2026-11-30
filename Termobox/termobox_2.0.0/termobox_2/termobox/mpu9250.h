#ifndef MPU9250_H
#define MPU9250_H

#include "config.h"

// 🔧 Объявляем переменную как extern для доступа из всех файлов
extern bool flag_mpu;
extern MPU9250_WE myMPU9250;

void initMPU();
void readMPU();
bool isMPUReady();
void printMPUData();

#endif