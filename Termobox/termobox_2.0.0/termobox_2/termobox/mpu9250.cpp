#include "mpu9250.h"
#include "types.h"

// 🔧 Здесь переменная создается (выделяется память)
bool flag_mpu = false;

void initMPU() {
    Serial.println("[MPU] Initializing MPU9250...");
    
    if (!myMPU9250.init()) {
        Serial.println("❌ MPU9250 does not respond");
        flag_mpu = false;
        return;
    } else {
        Serial.println("✅ MPU9250 is connected");
    }
    
    if (!myMPU9250.initMagnetometer()) {
        Serial.println("⚠️ Magnetometer does not respond");
    } else {
        Serial.println("✅ Magnetometer is connected");
    }
    
    Serial.println("[MPU] Position MPU9250 flat and don't move - calibrating...");
    delay(1000);
    myMPU9250.autoOffsets();
    Serial.println("[MPU] ✅ Calibration done!");
    
    myMPU9250.setSampleRateDivider(5);
    myMPU9250.setAccRange(MPU9250_ACC_RANGE_2G);
    myMPU9250.enableAccDLPF(true);
    myMPU9250.setAccDLPF(MPU9250_DLPF_6);
    
    delay(1000);
    flag_mpu = true;
    Serial.println("[MPU] ✅ MPU9250 ready");
}

void readMPU() {
    if (!flag_mpu) return;
    
    // Читаем все данные из MPU9250
    xyzFloat accRaw = myMPU9250.getAccRawValues();
    xyzFloat gyrRaw = myMPU9250.getGyrRawValues();
    xyzFloat angles = myMPU9250.getAngles();
    
    if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        // Углы
        data.angle_x = angles.x;
        data.angle_y = angles.y;
        data.angle_z = angles.z;
        data.pitch = myMPU9250.getPitch();
        data.roll = myMPU9250.getRoll();
        
        // Ускорение (в g)
        data.acc_x = accRaw.x;
        data.acc_y = accRaw.y;
        data.acc_z = accRaw.z;
        
        // Угловая скорость (градусы/сек)
        data.gyro_x = gyrRaw.x;
        data.gyro_y = gyrRaw.y;
        data.gyro_z = gyrRaw.z;
        
        xSemaphoreGive(xMutex);
    }
}

bool isMPUReady() {
    return flag_mpu;
}

void printMPUData() {
    if (!flag_mpu) {
        Serial.println("[MPU] Not ready");
        return;
    }
    
    if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        Serial.println("\n=== MPU9250 DATA ===");
        Serial.printf("Angles:    X=%.2f°, Y=%.2f°, Z=%.2f°\n", data.angle_x, data.angle_y, data.angle_z);
        Serial.printf("Pitch/Roll: Pitch=%.2f°, Roll=%.2f°\n", data.pitch, data.roll);
        Serial.printf("Accel:     X=%.3fg, Y=%.3fg, Z=%.3fg\n", data.acc_x, data.acc_y, data.acc_z);
        Serial.printf("Gyro:      X=%.2f°/s, Y=%.2f°/s, Z=%.2f°/s\n", data.gyro_x, data.gyro_y, data.gyro_z);
        Serial.println("==================\n");
        xSemaphoreGive(xMutex);
    }
}