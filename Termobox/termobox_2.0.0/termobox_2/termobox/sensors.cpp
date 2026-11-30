#include "sensors.h"
#include "types.h"
#include "rtc_time.h"
#include "mpu9250.h"

void printAddress(uint8_t* deviceAddress) {
    for (uint8_t i = 0; i < 8; i++) {
        if (deviceAddress[i] < 16) Serial.print("0");
        Serial.print(deviceAddress[i], HEX);
    }
    Serial.println();
}

void initSensors() {
    sensor_ten.begin();
    sensor_amb.begin();
    sensor_cam.begin();
    sensor_box.begin();
    if (!sensor_ten.getAddress(thermometer1, 0)) Serial.println("❌ Sensor 1 not found");
    if (!sensor_amb.getAddress(thermometer2, 0)) Serial.println("❌ Sensor 2 not found");
    if (!sensor_cam.getAddress(thermometer3, 0)) Serial.println("❌ Sensor 3 not found");
    if (!sensor_box.getAddress(thermometer4, 0)) Serial.println("❌ Sensor 4 not found");
    sensor_ten.setResolution(12);
    sensor_amb.setResolution(12);
    sensor_cam.setResolution(12);
    sensor_box.setResolution(12);
    Serial.print("Sensors: ");
    printAddress(thermometer1);
    printAddress(thermometer2);
    printAddress(thermometer3);
    printAddress(thermometer4);
}

void resetTemperatureSensor(OneWire* ds, DallasTemperature* sensor, const char* sensorName) {
    Serial.printf("[SENSOR] 🔁 Resetting %s sensor...\n", sensorName);
    ds->reset();
    vTaskDelay(pdMS_TO_TICKS(SENSOR_RESET_DELAY));
    sensor->begin();
    sensor->setResolution(12);
    vTaskDelay(pdMS_TO_TICKS(200));
}

bool validateTemperature(SensorValidation_t* sensorVal, double newTemp, const char* sensorName) {
    if (sensorVal->lastValidTemp == 0.0 && sensorVal->invalidCount == 0 && sensorVal->resetCount == 0) {
        sensorVal->lastValidTemp = newTemp;
        sensorVal->currentTemp = newTemp;
        return true;
    }
    double diff = abs(newTemp - sensorVal->lastValidTemp);
    if (diff > TEMP_JUMP_THRESHOLD) {
        sensorVal->invalidCount++;
        Serial.printf("[SENSOR] ⚠️ %s: Jump detected! Diff=%.1f°C (Count: %u/%u)\n",
            sensorName, diff, sensorVal->invalidCount, MAX_INVALID_COUNT);
        if (sensorVal->invalidCount >= MAX_INVALID_COUNT) {
            Serial.printf("[SENSOR] ❌ %s: Too many invalid readings! Resetting...\n", sensorName);
            sensorVal->sensorError = true;
            sensorVal->invalidCount = 0;
            sensorVal->resetCount++;
            return false;
        }
        return false;
    }
    sensorVal->invalidCount = 0;
    sensorVal->lastValidTemp = newTemp;
    sensorVal->currentTemp = newTemp;
    sensorVal->sensorError = false;
    return true;
}

void tempMeasure(void* pvParameters) {
    unsigned long lastUpdate = 0;
    unsigned long lastResetTime[4] = {0, 0, 0, 0};
    bool needReset[4] = {false, false, false, false};
    unsigned long lastMPURead = 0;
    
    while(1) {
        if (currentTime - lastUpdate >= UPDATE_INTERVAL_TEMP) {
            sensor_cam.requestTemperatures();
            sensor_ten.requestTemperatures();
            sensor_box.requestTemperatures();
            sensor_amb.requestTemperatures();
            vTaskDelay(pdMS_TO_TICKS(100));
            
            double temp_cam_raw = sensor_cam.getTempCByIndex(0);
            double temp_ten_raw = sensor_ten.getTempCByIndex(0);
            double temp_box_raw = sensor_box.getTempCByIndex(0);
            double temp_amb_raw = sensor_amb.getTempCByIndex(0);
            
            if (temp_cam_raw == -127.0 || temp_cam_raw == -196.6) {
                sensor_cam_val.invalidCount++;
                if (sensor_cam_val.invalidCount >= MAX_INVALID_COUNT &&
                    currentTime - lastResetTime[0] > SENSOR_RESET_DELAY * 2) {
                    needReset[0] = true;
                    lastResetTime[0] = currentTime;
                }
            } else {
                validateTemperature(&sensor_cam_val, temp_cam_raw, "CAM");
            }
            
            if (temp_ten_raw == -127.0 || temp_ten_raw == -196.6) {
                sensor_ten_val.invalidCount++;
                if (sensor_ten_val.invalidCount >= MAX_INVALID_COUNT &&
                    currentTime - lastResetTime[1] > SENSOR_RESET_DELAY * 2) {
                    needReset[1] = true;
                    lastResetTime[1] = currentTime;
                }
            } else {
                validateTemperature(&sensor_ten_val, temp_ten_raw, "TEN");
            }
            
            if (temp_box_raw == -127.0 || temp_box_raw == -196.6) {
                sensor_box_val.invalidCount++;
                if (sensor_box_val.invalidCount >= MAX_INVALID_COUNT &&
                    currentTime - lastResetTime[2] > SENSOR_RESET_DELAY * 2) {
                    needReset[2] = true;
                    lastResetTime[2] = currentTime;
                }
            } else {
                validateTemperature(&sensor_box_val, temp_box_raw, "BOX");
            }
            
            if (temp_amb_raw == -127.0 || temp_amb_raw == -196.6) {
                sensor_amb_val.invalidCount++;
                if (sensor_amb_val.invalidCount >= MAX_INVALID_COUNT &&
                    currentTime - lastResetTime[3] > SENSOR_RESET_DELAY * 2) {
                    needReset[3] = true;
                    lastResetTime[3] = currentTime;
                }
            } else {
                validateTemperature(&sensor_amb_val, temp_amb_raw, "AMB");
            }
            
            if (needReset[0]) {
                resetTemperatureSensor(&DS_Cam, &sensor_cam, "CAM");
                needReset[0] = false;
                sensor_cam_val.invalidCount = 0;
            }
            if (needReset[1]) {
                resetTemperatureSensor(&DS_Ten, &sensor_ten, "TEN");
                needReset[1] = false;
                sensor_ten_val.invalidCount = 0;
            }
            if (needReset[2]) {
                resetTemperatureSensor(&DS_Box, &sensor_box, "BOX");
                needReset[2] = false;
                sensor_box_val.invalidCount = 0;
            }
            if (needReset[3]) {
                resetTemperatureSensor(&DS_Amb, &sensor_amb, "AMB");
                needReset[3] = false;
                sensor_amb_val.invalidCount = 0;
            }
            
            // 🔧 Чтение MPU9250 (каждые 500мс)
            if (currentTime - lastMPURead >= 500) {
                readMPU();
                lastMPURead = currentTime;
            }
            
            if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                data.temp_cam_current = sensor_cam_val.currentTemp;
                data.temp_ten_current = sensor_ten_val.currentTemp;
                data.temp_box_current = sensor_box_val.currentTemp;
                data.temp_amb_current = sensor_amb_val.currentTemp;
                data.temp_cam_error = data.temp_cam_current - data.temp_cam_target;
                xSemaphoreGive(xMutex);
            }
            lastUpdate = currentTime;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}