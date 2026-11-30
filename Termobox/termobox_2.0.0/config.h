




// ==================== КОНФИГУРАЦИЯ GPIO ====================
#define W5500_CS    5   
#define W5500_RST   34  
#define SD_CS       15   
#define TEN_PIN     GPIO_NUM_2

#define THERMO_PIN_TEN  GPIO_NUM_14
#define THERMO_PIN_AMB  GPIO_NUM_27
#define THERMO_PIN_CAM  GPIO_NUM_26
#define THERMO_PIN_BOX  GPIO_NUM_25

#define MPU9250_ADDR 0x69

// Интервалы обновления (мс)
#define UPDATE_INTERVAL_CONTROL  1000
#define UPDATE_INTERVAL_SD       1000
#define UPDATE_INTERVAL_TEMP     1000
#define MUTEX_TIMEOUT_MS         20
#define TASK_DELAY_MS            10
#define SERIAL_CHECK_DELAY_MS    50

// Limits для уставки температуры
#define TEMP_MIN  -20.0
#define TEMP_MAX   50.0

// ==================== ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ ====================
typedef struct {
  double angle_x;
  double angle_y;
  double angle_z;
  double pitch;
  double roll;
  double temp_box_current;
  double temp_ten_current;
  double temp_cam_current;
  double temp_amb_current;
  double temp_cam_error;
  double temp_cam_target;
  double pid_output;
  double busVoltage;
} DATA_t;