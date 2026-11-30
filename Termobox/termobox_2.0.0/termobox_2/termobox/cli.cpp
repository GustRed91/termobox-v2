#include "cli.h"
#include "types.h"
#include "storage.h"
#include "sensors.h"
#include "control.h"
#include "mpu9250.h"

void serialMonitorTask(void* pvParameters) {
    String cmd = "";
    Serial.println("\n=== Serial Monitor Ready ===");
    Serial.println("Commands:");
    Serial.println("  on/off       - Start/stop control");
    Serial.println("  graph        - Enable graph mode");
    Serial.println("  monitor      - Disable graph mode");
    Serial.println("  set X.X      - Set temperature setpoint");
    Serial.println("  pid K K K    - Set PID coefficients (KP KI KD)");
    Serial.println("  heap         - Show free heap memory");
    Serial.println("  status       - Show full status");
    Serial.println("  web_reset    - Force restart Web Server/Ethernet");
    Serial.println("  save_config  - Force save config to SD");
    Serial.println("  reset_config - Reset config to defaults");
    Serial.println("  list_files   - List all files on SD");
    Serial.println("  sensors      - Show sensor validation status");
    Serial.println("  reset_sensors- Reset all temperature sensors");
    Serial.println("  mpu_status   - Show MPU9250 status (all params)");
    Serial.println("  mpu_print    - Print MPU data to serial");
    Serial.println("  help         - Show all commands");
    Serial.println("==========================\n");
    
    while(1) {
        if (Serial.available()) {
            cmd = Serial.readStringUntil('\n');
            cmd.trim();
            if (cmd.length() > 0) {
                Serial.printf("[CMD] Received: %s\n", cmd.c_str());
                if (cmd == "on") {
                    pusk = 1;
                    saveConfigToSD();
                    Serial.println("✅ Control: ON (saved)");
                }
                else if (cmd == "off") {
                    pusk = 0;
                    saveConfigToSD();
                    Serial.println("⏸️ Control: OFF (saved)");
                }
                else if (cmd == "graph") {
                    graph = 1;
                    saveConfigToSD();
                    Serial.println("📊 Graph mode: ON (saved)");
                }
                else if (cmd == "monitor") {
                    graph = 0;
                    saveConfigToSD();
                    Serial.println("📝 Monitor mode: ON (saved)");
                }
                else if (cmd == "heap") {
                    Serial.printf("💾 Free heap: %u bytes\n", esp_get_free_heap_size());
                    Serial.printf("💾 Min free heap: %u bytes\n", esp_get_minimum_free_heap_size());
                    Serial.printf("🌐 Web Requests: %u, Errors: %u\n", webRequestCount, webErrorCount);
                }
                else if (cmd == "web_reset") {
                    Serial.println("🔄 Force Web Reset...");
                    webForceReset = true;
                }
                else if (cmd == "save_config") {
                    Serial.println("💾 Saving config...");
                    saveConfigToSD();
                    Serial.println("✅ Config saved");
                }
                else if (cmd == "reset_config") {
                    Serial.println("⚠️ Resetting config to defaults...");
                    SD.remove("/config.json");
                    initConfig();
                    Serial.println("✅ Config reset to defaults");
                }
                else if (cmd == "list_files") {
                    Serial.println("\n=== FILES ON SD ===");
                    File root = SD.open("/");
                    if (root) {
                        File file = root.openNextFile();
                        while (file) {
                            if (!file.isDirectory()) {
                                Serial.printf("  📄 %s (%u bytes)\n", file.name(), file.size());
                            }
                            file = root.openNextFile();
                        }
                        root.close();
                    }
                    Serial.println("===================\n");
                }
                else if (cmd == "status") {
                    if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                        Serial.println("\n=== SYSTEM STATUS ===");
                        Serial.printf("Uptime: %lu sec\n", currentTime/1000);
                        Serial.printf("T_ambient: %.1f°C\n", data.temp_amb_current);
                        Serial.printf("T_box: %.1f°C\n", data.temp_box_current);
                        Serial.printf("T_camera: %.1f°C\n", data.temp_cam_current);
                        Serial.printf("T_heater: %.1f°C\n", data.temp_ten_current);
                        Serial.printf("Setpoint: %.1f°C\n", data.temp_cam_target);
                        Serial.printf("Error: %.1f°C\n", data.temp_cam_error);
                        Serial.printf("PID output: %.1f\n", data.pid_output);
                        Serial.printf("PID gains: KP=%.1f, KI=%.2f, KD=%.1f\n", KP, KI, KD);
                        Serial.printf("Control: %s\n", pusk ? "ON" : "OFF");
                        Serial.printf("Graph mode: %s\n", graph ? "ON" : "OFF");
                        Serial.printf("ETH IP: %s\n", Ethernet.localIP().toString().c_str());
                        Serial.printf("Config: %s\n", configLoaded ? "Loaded" : "Not loaded");
                        // MPU данные
                        Serial.printf("\n--- MPU9250 ---\n");
                        Serial.printf("Status: %s\n", flag_mpu ? "✅ OK" : "❌ Error");
                        Serial.printf("Angles: X=%.2f°, Y=%.2f°, Z=%.2f°\n", data.angle_x, data.angle_y, data.angle_z);
                        Serial.printf("Pitch/Roll: Pitch=%.2f°, Roll=%.2f°\n", data.pitch, data.roll);
                        Serial.printf("Accel: X=%.3fg, Y=%.3fg, Z=%.3fg\n", data.acc_x, data.acc_y, data.acc_z);
                        Serial.printf("Gyro: X=%.2f°/s, Y=%.2f°/s, Z=%.2f°/s\n", data.gyro_x, data.gyro_y, data.gyro_z);
                        Serial.println("=====================\n");
                        xSemaphoreGive(xMutex);
                    } else {
                        Serial.println("⚠️ Cannot access shared data (mutex timeout)");
                    }
                }
                else if (cmd == "mpu_status") {
                    printMPUData();
                }
                else if (cmd == "mpu_print") {
                    printMPUData();
                }
                else if (cmd.startsWith("pid ")) {
                    String args = cmd.substring(4);
                    float k1 = args.toFloat();
                    int p1 = args.indexOf(' ');
                    if (p1 >= 0) {
                        String rest = args.substring(p1 + 1);
                        float k2 = rest.toFloat();
                        int p2 = rest.indexOf(' ');
                        if (p2 >= 0) {
                            float k3 = rest.substring(p2 + 1).toFloat();
                            if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                                KP = k1; KI = k2; KD = k3;
                                PID.Kp = KP;
                                PID.Ki = KI;
                                PID.Kd = KD;
                                xSemaphoreGive(xMutex);
                                saveConfigToSD();
                                Serial.printf("✅ PID set: KP=%.1f, KI=%.2f, KD=%.1f (saved)\n", KP, KI, KD);
                            }
                        }
                    }
                }
                else if (cmd.startsWith("set ")) {
                    float val = cmd.substring(4).toFloat();
                    if (val >= TEMP_MIN && val <= TEMP_MAX) {
                        if (xMutex != NULL && xSemaphoreTake(xMutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
                            data.temp_cam_target = val;
                            PID.setpoint = val;
                            xSemaphoreGive(xMutex);
                            saveConfigToSD();
                            Serial.printf("✅ Setpoint set: %.1f°C (saved)\n", val);
                        } else {
                            Serial.println("⚠️ Failed to update setpoint (mutex timeout)");
                        }
                    } else {
                        Serial.printf("❌ Invalid setpoint: %.1f (range: %.1f to %.1f)\n", val, TEMP_MIN, TEMP_MAX);
                    }
                }
                else if (cmd == "sensors") {
                    Serial.println("\n=== SENSOR VALIDATION STATUS ===");
                    Serial.printf("CAM: Last=%.1f°C, Current=%.1f°C, Invalid=%u, Resets=%u, Error=%s\n",
                        sensor_cam_val.lastValidTemp, sensor_cam_val.currentTemp,
                        sensor_cam_val.invalidCount, sensor_cam_val.resetCount,
                        sensor_cam_val.sensorError ? "YES" : "NO");
                    Serial.printf("TEN: Last=%.1f°C, Current=%.1f°C, Invalid=%u, Resets=%u, Error=%s\n",
                        sensor_ten_val.lastValidTemp, sensor_ten_val.currentTemp,
                        sensor_ten_val.invalidCount, sensor_ten_val.resetCount,
                        sensor_ten_val.sensorError ? "YES" : "NO");
                    Serial.printf("BOX: Last=%.1f°C, Current=%.1f°C, Invalid=%u, Resets=%u, Error=%s\n",
                        sensor_box_val.lastValidTemp, sensor_box_val.currentTemp,
                        sensor_box_val.invalidCount, sensor_box_val.resetCount,
                        sensor_box_val.sensorError ? "YES" : "NO");
                    Serial.printf("AMB: Last=%.1f°C, Current=%.1f°C, Invalid=%u, Resets=%u, Error=%s\n",
                        sensor_amb_val.lastValidTemp, sensor_amb_val.currentTemp,
                        sensor_amb_val.invalidCount, sensor_amb_val.resetCount,
                        sensor_amb_val.sensorError ? "YES" : "NO");
                    Serial.println("==============================\n");
                }
                else if (cmd == "reset_sensors") {
                    Serial.println("\n🔄 Resetting all temperature sensors...");
                    resetTemperatureSensor(&DS_Cam, &sensor_cam, "CAM");
                    resetTemperatureSensor(&DS_Ten, &sensor_ten, "TEN");
                    resetTemperatureSensor(&DS_Box, &sensor_box, "BOX");
                    resetTemperatureSensor(&DS_Amb, &sensor_amb, "AMB");
                    sensor_cam_val.invalidCount = 0;
                    sensor_ten_val.invalidCount = 0;
                    sensor_box_val.invalidCount = 0;
                    sensor_amb_val.invalidCount = 0;
                    sensor_cam_val.sensorError = false;
                    sensor_ten_val.sensorError = false;
                    sensor_box_val.sensorError = false;
                    sensor_amb_val.sensorError = false;
                    Serial.println("✅ All sensors reset successfully\n");
                }
                else if (cmd == "ota_status") {
                    Serial.println("\n=== OTA STATUS ===");
                    Serial.printf("In Progress: %s\n", otaInProgress ? "YES" : "NO");
                    Serial.printf("Progress: %lu%%\n", otaProgress);
                    Serial.printf("Total Size: %lu bytes\n", otaTotalSize);
                    Serial.printf("Last Success: %s\n", otaSuccess ? "YES" : "NO");
                    Serial.println("==================\n");
                }
                else if (cmd == "help") {
                    Serial.println("\n=== Available Commands ===");
                    Serial.println("on/off       - Start/stop control");
                    Serial.println("graph        - Enable graph mode (CSV output)");
                    Serial.println("monitor      - Disable graph mode");
                    Serial.println("set X.X      - Set temperature setpoint (-20 to 50)");
                    Serial.println("pid K K K    - Set PID coefficients (KP KI KD)");
                    Serial.println("heap         - Show free heap memory");
                    Serial.println("status       - Show full system status");
                    Serial.println("web_reset    - Restart Ethernet interface");
                    Serial.println("save_config  - Force save config to SD");
                    Serial.println("reset_config - Reset config to defaults");
                    Serial.println("list_files   - List all files on SD card");
                    Serial.println("sensors      - Show sensor validation status");
                    Serial.println("reset_sensors- Reset all temperature sensors");
                    Serial.println("mpu_status   - Show MPU9250 all parameters");
                    Serial.println("mpu_print    - Print MPU data to serial");
                    Serial.println("ota_status   - Show OTA update status");
                    Serial.println("help         - Show this help");
                    Serial.println("=========================\n");
                }
                else {
                    Serial.printf("⚠️ Unknown command: %s (type 'help' for list)\n", cmd.c_str());
                }
            }
            cmd = "";
        }
        vTaskDelay(pdMS_TO_TICKS(SERIAL_CHECK_DELAY_MS));
    }
}