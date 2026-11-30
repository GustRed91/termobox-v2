#include "control.h"
#include "types.h"
#include "rtc_time.h"
#include "protection.h"

/**
 * Выводит текущие данные системы в Serial.
 */
void printData(void) {
    Serial.print("Время: "); Serial.print(get_time());
    Serial.print(" | T_amb: "); Serial.print(data.temp_amb_current);
    Serial.print(" | T_box: "); Serial.print(data.temp_box_current);
    Serial.print(" | T_cam: "); Serial.print(data.temp_cam_current);
    Serial.print(" | Err: "); Serial.print(data.temp_cam_error);
    Serial.print(" | T_ten: "); Serial.print(data.temp_ten_current);
    Serial.print(" | PID: "); Serial.print(data.pid_output);
    Serial.print(" | PWM: "); Serial.print((int)data.pwm_output);
    Serial.print(" | ТЭН: "); Serial.println(tenStateName(data.ten_state));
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
 * Читает результаты уже запущенного преобразования и обновляет data.
 * Вызывается из loop() после того, как DS18B20 закончит преобразование.
 */
void readSensorsValues(void) {
    data.temp_cam_current = sensorsT.getTempC(sensor_cam);
    data.temp_ten_current = sensorsT.getTempC(sensor_ten);
    data.temp_box_current = sensorsT.getTempC(sensor_box);
    data.temp_amb_current = sensorsT.getTempC(sensor_amb);
    data.temp_cam_error = data.temp_cam_current - data.temp_cam_target;

    if (isSensorError(data.temp_cam_current)) sensorFaultCount++;
}

/**
 * Блокирующий опрос (резерв): запуск преобразования и чтение через 100 мс.
 * В основном цикле используется неблокирующая схема в loop().
 */
void readSensors(void) {
    sensorsT.requestTemperatures();
    delay(100);
    readSensorsValues();
}

/**
 * Один шаг регулирования: ПИД по температуре камеры,
 * ограничение защитой ТЭНа и выдача ШИМ на нагреватель.
 */
void controlStep(void) {
    int pwm = 0;
    if (pusk) {
        PID.input = data.temp_cam_current;
        PID.setpoint = data.temp_cam_target;
        PID.getResult();
        data.pid_output = PID.output;
        pwm = tenLimitPwm(PID.output);
    } else {
        data.pid_output = 0;
    }
    analogWrite(TEN_PIN, pwm);
    data.pwm_output = pwm;
    data.ten_state = tenState();
    data.ten_avg = tenAverage();

    if (graph) {
        printGraghData();
    } else {
        printData();
    }
}
