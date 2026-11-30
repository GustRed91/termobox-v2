#include "control.h"
#include "types.h"
#include "rtc_time.h"

/**
 * Выводит текущие данные системы в Serial в читаемом формате.
 */
void printData(void) {
    Serial.print("Время: "); Serial.print(get_time());
    Serial.print(" | Время работы: "); Serial.print(currentTime/1000); Serial.print("с");
    Serial.print(" | T_amb: "); Serial.print(data.temp_amb_current);
    Serial.print(" | T_box: "); Serial.print(data.temp_box_current);
    Serial.print(" | T_cam: "); Serial.print(data.temp_cam_current);
    Serial.print(" | Err: "); Serial.print(data.temp_cam_error);
    Serial.print(" | T_ten: "); Serial.print(data.temp_ten_current);
    Serial.print(" | PID: "); Serial.println(data.pid_output);
}

/**
 * Выводит данные для графика в формате CSV (текущая, уставка, корпус).
 */
void printGraghData(void) {
    Serial.print(data.temp_cam_current); Serial.print(',');
    Serial.print(data.temp_cam_target); Serial.print(',');
    Serial.println(data.temp_box_current);
}

/**
 * Задача термоконтроля (FreeRTOS).
 * Реализует ПИД-регулятор для поддержания температуры камеры.
 * Управляет нагревателем на основе текущей температуры и уставки.
 */
void control(void* pvParameters) {
    unsigned long lastControl = 0;
    unsigned long lastUpdate = 0;
    while(1) {
        currentTime = millis();

        if (currentTime - lastUpdate >= UPDATE_INTERVAL_TEMP) {
            sensorsT.requestTemperatures();
            vTaskDelay(pdMS_TO_TICKS(100));

            data.temp_cam_current = sensorsT.getTempC(sensor_cam);
            data.temp_ten_current = sensorsT.getTempC(sensor_ten);
            data.temp_box_current = sensorsT.getTempC(sensor_box);
            data.temp_amb_current = sensorsT.getTempC(sensor_amb);
            data.temp_cam_error = data.temp_cam_current - data.temp_cam_target;
        }

        bool doControl = false;
        float localTarget = 0, localCurrent = 0;
        uint8_t localPusk = 0;
        if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
            localTarget = data.temp_cam_target;
            localCurrent = data.temp_cam_current;
            localPusk = pusk;
            if (currentTime - lastControl >= UPDATE_INTERVAL_CONTROL) {
                doControl = true;
            }
            xSemaphoreGive(xMutex);
        }
        if (pusk && (currentTime - lastControl) >= UPDATE_INTERVAL_CONTROL) {
            PID.input = localCurrent;
            PID.setpoint = localTarget;
            PID.getResult();
            float pidResult = PID.output;
            analogWrite(TEN_PIN, (int)constrain(pidResult, 0, 255));
            if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                data.pid_output = pidResult;
                xSemaphoreGive(xMutex);
                if (graph) {
                    printGraghData();
                } else {
                    printData();
                }
            }
            lastControl = currentTime;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}