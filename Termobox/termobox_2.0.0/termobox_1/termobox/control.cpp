#include "control.h"
#include "types.h"
#include "rtc_time.h"

void printData(void) {
    Serial.print("Время: "); Serial.print(get_time());
    Serial.print(" | Uptime: "); Serial.print(currentTime/1000); Serial.print("c");
    Serial.print(" | T_amb: "); Serial.print(data.temp_amb_current);
    Serial.print(" | T_box: "); Serial.print(data.temp_box_current);
    Serial.print(" | T_cam: "); Serial.print(data.temp_cam_current);
    Serial.print(" | Err: "); Serial.print(data.temp_cam_error);
    Serial.print(" | T_ten: "); Serial.print(data.temp_ten_current);
    Serial.print(" | PID: "); Serial.println(data.pid_output);
}

void printGraghData(void) {
    Serial.print(data.temp_cam_current); Serial.print(',');
    Serial.print(data.temp_cam_target); Serial.print(',');
    Serial.println(data.temp_box_current);
}

void termocontrol(void* pvParameters) {
    unsigned long lastControl = 0;
    while(1) {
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
        if (doControl && localPusk) {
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