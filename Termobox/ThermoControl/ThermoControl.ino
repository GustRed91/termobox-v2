

//программа управления термо-боксом для камеры

#define FASTLED_INTERNAL //remove annoying pragma messages
#include <FastLED.h>
#include "SNTP.h"
#include <OneWire.h>
#include <DallasTemperature.h> //DS18B20
#include <MPU9250_WE.h>
#include <Wire.h>
#define MPU9250_ADDR 0x68
#include <FS.h>
#include <SD.h>
#include <SPI.h>
#include <Adafruit_INA219.h>
#include "Ds1302.h"//time
#include <ArduinoJson.h>
#include <PID_v1_bc.h> 


#define DEBUG 0
#define DEMO 0

#ifdef FLAG_WIFI
#include <WiFi.h>
#include <WebServer.h>
#else
#include <Ethernet.h>
#endif





 

#if CONFIG_FREERTOS_UNICORE
#define ARDUINO_RUNNING_CORE 0
#else
#define ARDUINO_RUNNING_CORE 1
#endif








  byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED};
  IPAddress ip(192, 168, 1, 111);



#ifdef FLAG_WIFI
WebServer server(80);
#else
EthernetServer server(80);
boolean newInfo = 0;        //!!!переменная для новой информации для тригера
#endif




const char* ssid = "HH42CV2_B5C6";
const char* password = "20039259";

const char* PARAM_MESSAGE = "message";



  typedef struct DATA {
  double angle_x;
  double angle_y;
  double angle_z;
  double pitch;
  double roll;
  double temp_box_current;//box
  double temp_ten_current;//box
  double temp_cam_current;//box
  double busVoltage;
};
DATA data = {0.0};



Adafruit_INA219 ina219;

CRGB leds[1];


const size_t capacity = 1024;
DynamicJsonDocument doc(capacity);
const char *filename = "/config.json";//json add date!!!!!!!!!!!!!!!!!!!!!!!


  //MPU9250
  //I2C
  //GPIO_NUM_21   //I2C SDA
  //GPIO_NUM_22   //I2C SCL
  //SD card
  //MISO                    19
  //MOSI                    23
  //SCK                     18
  //#define SD_CS            5       // chip select
  #define LAN_CS         GPIO_NUM_4  // chip select

 // Пины для подключения DS1302
  #define RST_PIN        GPIO_NUM_26  // RST на DS1302
  #define DAT_PIN        GPIO_NUM_27  // DAT на DS1302
  #define CLK_PIN        GPIO_NUM_13  // CLK на DS1302

  #define FUN_PIN        GPIO_NUM_32//fun
  #define TEN_PIN        GPIO_NUM_15//ten
  #define THERMO_PIN     GPIO_NUM_25   //in dallas temp
  #define THERMO_PIN_2   GPIO_NUM_33   //in dallas temp
  #define BATT_PIN       GPIO_NUM_34   //adc batt IN
  #define LED_PIN        GPIO_NUM_2 //rgb led



#define TEMPERATURE_PRECISION 9
OneWire oneWire(THERMO_PIN);
OneWire oneWire_2(THERMO_PIN_2);


DallasTemperature sensor_box(&oneWire);
DallasTemperature sensors(&oneWire_2);
DeviceAddress thermometer, thermometer2, thermometer3;



// DS1302 RTC instance
Ds1302 rtc1302(RST_PIN, CLK_PIN, DAT_PIN);//clock


MPU9250_WE myMPU9250 = MPU9250_WE(MPU9250_ADDR);


//*********************
TaskHandle_t Task1;
//*********************

//Define input/output variables for PID
double Input; 
double Output;  // 0-WindowSize, Part of PWM window where output is ACTIVE.
double temp_box_max;//max temper
double temp_box_target;//box
int fun_speed;
//Specify the links and initial tuning parameters
double Kp = 10; // Proportional Constant: Active 10 milliseconds for each degree low
double Ki = 1;  // Integral Constant: Increase to prevent offset (Input settles too high or too low)
double Kd = 0.5;  // Differential Constant:  Increase to prevent overshoot (Input goes past Setpoint)

// Note: "DIRECT" means Higher Output -> Higher Input. (like a heater raises temperature)
//       "REVERSE" means Higher Output -> Lower Input. (like a cooler lowers temperature)
PID myPID(&Input, &Output, &temp_box_target, Kp, Ki, Kd, DIRECT);

const float WindowSize = 5000.0;
unsigned long WindowStartTime = 0;





void setup() {

    Serial.begin(115200);

    Serial.println("START");

    Wire.begin();
 
    pinMode(FUN_PIN, OUTPUT);
    pinMode(TEN_PIN, OUTPUT);

    fun_speed = 180;  // 0 - 255
    temp_box_target = 45.0;//t  target
    temp_box_max = 60.0;//t  max



    analogWrite(FUN_PIN, fun_speed);
    //digitalWrite(FUN_PIN,1);



#ifdef FLAG_WIFI

    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);

    while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");

    //if()///
    // WiFi.mode(WIFI_AP);
  }

    Serial.println("");
    Serial.println("WiFi connected!");
    Serial.print("Local IP: ");  Serial.println(WiFi.localIP());
    server.on("/", handle_OnConnect);
    server.onNotFound(handle_NotFound);
    server.begin();
    Serial.println("HTTP server started");

#else

    Ethernet.init(LAN_CS);
    // initialize the Ethernet shield using DHCP:
    if (Ethernet.begin(mac) == 0) {
    Serial.println("Failed to obtaining an IP address");

    // check for Ethernet hardware present
    if (Ethernet.hardwareStatus() == EthernetNoHardware)
    Serial.println("Ethernet shield was not found");

    // check for Ethernet cable
    if (Ethernet.linkStatus() == LinkOFF)
    Serial.println("Ethernet cable is not connected.");
    }

    Serial.print("Ethernet Local IP: ");   Serial.println(Ethernet.localIP());



  server.begin();
  Serial.print("ESP32 - Web Server IP Address: ");
 

#endif







   // initialize the RTC
    Serial.println("initialize the RTC");
    rtc1302.init();
    

 ////////Serial.println("set time");//temp
 ///////rtc1302.halt();
    if(rtc1302.isHalted())
    {
        Serial.println("RTC is halted. Setting time...");

        Ds1302::DateTime dt = {
            .year = 25,
            .month = Ds1302::MONTH_JUL,
            .day = 13,
            .hour = 22,
            .minute =22,
            .second = 30,
            .dow = Ds1302::DOW_SUN
        };

        rtc1302.setDateTime(&dt);
    }

     
    //INA
    if(!ina219.begin()) 
    {
    while(1)
    { 
    Serial.println("Failed to find INA219 chip");
    delay(10); 
    }
    }


    //micro SD
    if(!SD.begin())
    {
    while(1)
    {
    Serial.println("Failed to mount SD file system");
    delay(10); 
    }
    }
    else
    {
    Serial.println("mount SD ok");
    ///readJson(filename);//config
    delay(500); 
    }
    uint8_t cardType = SD.cardType(); 

    if (cardType == CARD_NONE) {
      while(1)
      {
      Serial.println("No SD card attached");
      delay(10); 
      }
    }

    uint64_t cardSize = SD.cardSize() / (1024 * 1024);
    Serial.printf("SD Card Size: %lluMB\n", cardSize);


//******************************************************


    FastLED.addLeds<NEOPIXEL, LED_PIN>(leds, 1);
    FastLED.setBrightness(70);
    leds[0] = CRGB::Black;//disable led
    FastLED.show();


    // locate devices on the bus
    Serial.print("Locating devices...");
    sensor_box.begin();
    sensors.begin();
    Serial.print("Found ");
    Serial.print(sensors.getDeviceCount(), DEC);
    Serial.println(" devices.");

    if (!sensors.getAddress(thermometer, 0)) Serial.println("Unable to find address for Device 1");
    if (!sensors.getAddress(thermometer2, 1)) Serial.println("Unable to find address for Device 2");
    if (!sensors.getAddress(thermometer3, 2)) Serial.println("Unable to find address for Device 3");



    Serial.print("Device 1 Address: ");
    printAddress(thermometer);
    Serial.println();

    Serial.print("Device 2 Address: ");
    printAddress(thermometer2);
    Serial.println();

    Serial.print("Device 3 Address: ");
    printAddress(thermometer3);
    Serial.println();


    // set the resolution to 9 bit per device

    sensors.setResolution(thermometer, TEMPERATURE_PRECISION);
    sensors.setResolution(thermometer2, TEMPERATURE_PRECISION);
    sensors.setResolution(thermometer3, TEMPERATURE_PRECISION);


//*********************

  xTaskCreatePinnedToCore(
                    Task1code,   // Функция задачи. 
                    "Task1",     // Ее имя. 
                    10000,       // Размер стека функции 
                    NULL,        // Параметры 
                    1,           // Приоритет 
                    &Task1,      // Дескриптор задачи для отслеживания 
                    ARDUINO_RUNNING_CORE);          // Указываем пин для данного ядра                  
  delay(500); 
//*********************


  
    mpu_init();

    myPID.SetOutputLimits(0, WindowSize);
    myPID.SetMode(AUTOMATIC);
  
}



void loop() {


unsigned long currentTime = millis();

   wifi();
   ethernet();

  sensor_box.requestTemperatures();

  Input = sensor_box.getTempCByIndex(0);
 
  
  myPID.Compute();


  if(Input > temp_box_max)//alarm
  {
  Serial.println("HOT!!!");
  digitalWrite(TEN_PIN, LOW);  // OFF
  return;
  }

  if (currentTime - WindowStartTime > WindowSize)
  {
    //time to shift the Relay Window
    WindowStartTime += WindowSize;
  }

 if (Output < (currentTime - WindowStartTime))
    digitalWrite(TEN_PIN, LOW);  // OFF
  else
    digitalWrite(TEN_PIN, HIGH);  // ON



  // Display the current state every ten seconds
  const unsigned long updateInterval = 5000;
  static unsigned long updateTimer = 0;
  if (currentTime - updateTimer >= updateInterval)
  {

   
    updateTimer = millis();
    Serial.print("Setpoint: ");
    Serial.println(temp_box_target, 1);
    Serial.print("°C, Box:");

    data.temp_box_current = Input;
    Serial.println(data.temp_box_current, 1);


    Serial.println(digitalRead(TEN_PIN) ? "ON" : "OFF");


  sensors.requestTemperatures();

  data.temp_ten_current = sensors.getTempC(thermometer);
  data.temp_cam_current = sensors.getTempC(thermometer2);



    Serial.print("°C, Ten:");
    Serial.println(data.temp_ten_current, 1);
    Serial.print("°C, Cam:");
    Serial.println(data.temp_cam_current, 1);


  print_ina(); //INA

  Serial.print("time "); Serial.println(get_time());

  mpu_print();

  write_json(&data);
  }




}

void write_json(DATA *data)
{
  String name = get_file_name() + ".json";
  
  appendFile(SD, name.c_str(), data);
}



String get_time()
{
String str;
// get the current time
    Ds1302::DateTime now;
    rtc1302.getDateTime(&now);

    //static uint8_t last_second = 0;
   // if (last_second != now.second)
   // {
      //  last_second = now.second;

        //str += "20";
        //str += now.year;    // 00-99
        //str += '-';
       // if (now.month < 10) Serial.print('0');
      //  str += now.month;   // 01-12
      //  str += '-';
       // if (now.day < 10) Serial.print('0');
      //  str += now.day;     // 01-31
      //  str += ' ';
      //  str += WeekDays[now.dow - 1]; // 1-7
      //  str += ' ';
        if (now.hour < 10) str += "0" + String(now.hour);
        else str += String(now.hour);    // 00-23
        str += ':';
        if (now.minute < 10) str += "0" + String(now.minute);
        else str += String(now.minute);  // 00-59
        str += ':';
        if (now.second < 10) str += "0" + String(now.second);
        else str += String(now.second);  // 00-59
     //   Serial.println();
  //  }


return str;
}


String get_file_name()
{
  String str = "/";
  // get the current time
    Ds1302::DateTime now;
    rtc1302.getDateTime(&now);



if (now.day < 10) str += "0" + String(now.day);
else str += String(now.day);     // 01-31

if (now.month < 10) str += "0" + String(now.month);
else  str += String(now.month);   // 01-12

str += "20";
str += String(now.year);    // 00-99

  return str;

}

void get_data(DATA *data)
{
}







void wifi()
{
#ifdef FLAG_WIFI
server.handleClient();
#endif
}

void ethernet()
{
  #ifndef FLAG_WIFI
  // прослушивание входящих клиентов / прием данных посылаемые клиентом
  EthernetClient client = server.available();
  if (client) 
  { // если запрос оканчивается пустой строкой
    //Serial.println("new client"); //вывод в порт надписи о подключении нового клиента
    // HTTP-запрос заканчивается пустой строкой
    bool currentLineIsBlank = true; // ставим метку об окончании запроса
    while (client.connected()) { // если клиент подключен
      if (client.available()) { // если клиент активен
        char c = client.read();// считываем посланную информацию и записываем в переменную С
       
          if(newInfo && c == ' ')
          {                                           //если переменная новой информации = 1 и "с", в которой записан запрос, равен пустой строке
          newInfo = 0;                                //то обнуляем переменную поступления новой информации
          }
        
          if(c == '$')
          {                                           //если переменная "с", несущая отправленный нам запрос, содержит символ $ 
                                                      //(все новые запросы) - "$" подразумевает разделение получаемой информации (символов)
          newInfo = 1;                                //то пришла новая информация, ставим метку новой информации в 1
          }

                                                //Проверяем содержание URL - присутствует $ и число после него
          
          if(newInfo == 1)
          {                              //если есть новая информация
            Serial.println(c);
            
            if (c == '1') 
            {                              //если "с" = 1 , то темпеература статирования становить 30 град
              Serial.print("30");
              //pid.setpoint = 30;
              temp_box_target = 30;

              writeJson(filename);
            } 
          
            if (c == '2') 
            {                              //если "с" = 2 , то темпеература статирования становить 50 град
              Serial.print("50");
             // pid.setpoint = 50;
              temp_box_target = 50;
              writeJson(filename);
            } 
          }

          /*
            if(newInfo == 1){                              //если есть новая информация
                Serial.println(c);
                pid.setpoint = c;
                }
            if (c == '\n') {                              //если "с" равен символу новой строки
              Serial.print("\n");
              currentLineIsBlank = true;                  //то начинаем новую строку
            } 
            else if (c != '\r') {                         //иначе, если "с" не равен символу возврата курсора на начало строки
              currentLineIsBlank = false;                 //то получаем символ на текущей строке
            }
          */
        

       Serial.write(c);
        // если вы дошли до конца строки (получили символ новой строки) и строка пустая, HTTP-запрос завершен,
        // поэтому вы можете отправить ответ
        if (c == '\n' && currentLineIsBlank)
        { //выводим HTML страницу

          // отправить стандартный заголовок HTTP-ответа
          //client.println("HTTP/1.1 200 OK");
          //client.println("Content-Type: text/html");
          //client.println("Connection: close");  // соединение будет закрыто после завершения ответа
          //client.println("Refresh: 60");  // обновлять страницу автоматически каждые 60 секунд
          //client.println();
          //client.println("<!DOCTYPE HTML>");


client.print(HTML_string());
//client.print(SendHTML(1, 1));

/*
          //С ЭТОГО места прописывается код HTMLстраницы
          client.println("<html>");      
           
            //client.print("<title>My web Server</title>");  //название страницы  
            //client.print("<H1>My web Server</H1>");  //заголовок страницы


            // Вывести значения с датчиков
            client.print("digital box_current - "); // подпись
            client.print(data.temp_box_current);       // вывод температуры на страницу в боксе
            client.println("<br />");           // переход на следующую строк

            client.print("digital cam_current - ");     // подпись
            client.print(data.temp_cam_current);           // вывод температуры на страницу в камере
            client.println("<br />");               // переход на следующую строк

            client.print("setpoint - ");            // подпись
            client.print(temp_box_target);             //вывод установленной температуры термостатирования
            client.println("<br />");               // переход на следующую строк

            client.print("pid.output [%] - ");     // подпись
            client.print(Output);         //вывод на мосфет
            client.println("<br />");              // переход на следующую строк

          client.println("</html>");
          */
          break;
        }
        
        if (c == '\n') {
          // вы начинаете новую строку
          currentLineIsBlank = true;
        } else if (c != '\r') {
          // вы получили символ на текущей строке
          currentLineIsBlank = false;
        }
        
      }
    }
    // дайте веб-браузеру время получить данные
    delay(1);
    // закрываем соединение:
    client.stop();
    //Serial.println("client disconnected");
  }
  #endif
}




//wifi
void handle_OnConnect() {

#ifdef FLAG_WIFI
  Serial.println("GPIO4 Status: ON | GPIO5 Status: ON");
  server.send(200, "text/html", SendHTML(1, 1)); 
#endif
}



void handle_NotFound(){
  #ifdef FLAG_WIFI
  server.send(404, "text/plain", "Not found");
  #endif
}

String SendHTML(uint8_t led1stat,uint8_t led2stat){
  String ptr = "<!DOCTYPE html> <html>\n";
  ptr +="<meta http-equiv=\"Content-type\" content=\"text/html; charset=utf-8\"><head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0, user-scalable=no\">\n";
  ptr +="<title>Управление светодиодом</title>\n";
  ptr +="<style>html { font-family: Helvetica; display: inline-block; margin: 0px auto; text-align: center;}\n";
  ptr +="body{margin-top: 50px;} h1 {color: #444444;margin: 50px auto 30px;} h3 {color: #444444;margin-bottom: 50px;}\n";
  ptr +=".button {display: block;width: 80px;background-color: #3498db;border: none;color: white;padding: 13px 30px;text-decoration: none;font-size: 25px;margin: 0px auto 35px;cursor: pointer;border-radius: 4px;}\n";
  ptr +=".button-on {background-color: #3498db;}\n";
  ptr +=".button-on:active {background-color: #2980b9;}\n";
  ptr +=".button-off {background-color: #34495e;}\n";
  ptr +=".button-off:active {background-color: #2c3e50;}\n";
  ptr +="p {font-size: 14px;color: #888;margin-bottom: 10px;}\n";
  ptr +="</style>\n";
  ptr +="</head>\n";
  ptr +="<body>\n";
  ptr +="<h1>ESP32 Веб сервер</h1>\n";
    ptr +="<h3>Режим станции (STA)</h3>\n";
   if(led1stat)
  {ptr +="<p>Состояние LED1: ВКЛ.</p><a class=\"button button-off\" href=\"/led1off\">ВЫКЛ.</a>\n";}
  else
  {ptr +="<p>Состояние LED1: ВЫКЛ.</p><a class=\"button button-on\" href=\"/led1on\">ВКЛ.</a>\n";}
  if(led2stat)
  {ptr +="<p>Состояние LED2: ВКЛ.</p><a class=\"button button-off\" href=\"/led2off\">ВЫКЛ.</a>\n";}
  else
  {ptr +="<p>Состояние LED2: ВЫКЛ.</p><a class=\"button button-on\" href=\"/led2on\">ВКЛ.</a>\n";}
  ptr +="</body>\n";
  ptr +="</html>\n";
  return ptr;
}


void printAddress(DeviceAddress deviceAddress)
{
  for (uint8_t i = 0; i < 8; i++)
  {
    // zero pad the address if necessary
    if (deviceAddress[i] < 16) Serial.print("0");
    Serial.print(deviceAddress[i], HEX);
  }
}

void printTemperature(DeviceAddress deviceAddress)
{
  float tempC = sensors.getTempC(deviceAddress);
  if (tempC == DEVICE_DISCONNECTED_C)
  {
    Serial.println("Error: Could not read temperature data");
    return;
  }
  Serial.print("Temp C: ");
  Serial.print(tempC);
 // Serial.print(" Temp F: ");
 // Serial.print(DallasTemperature::toFahrenheit(tempC));
}

void printData(DeviceAddress deviceAddress)
{
  Serial.print("Device Address: ");
  printAddress(deviceAddress);
  Serial.print(" ");
  printTemperature(deviceAddress);
  Serial.println();
}



void print_ina() 
{
  float shuntvoltage = 0;
  float busvoltage = 0;
  float current_mA = 0;
  float loadvoltage = 0;
  float power_mW = 0;

  shuntvoltage = ina219.getShuntVoltage_mV();
  busvoltage = ina219.getBusVoltage_V();
  current_mA = ina219.getCurrent_mA();
  power_mW = ina219.getPower_mW();
  loadvoltage = busvoltage + (shuntvoltage / 1000);
    
  Serial.print("Bus Voltage:   "); Serial.print(busvoltage); Serial.println(" V");
  Serial.print("Shunt Voltage: "); Serial.print(shuntvoltage); Serial.println(" mV");
  Serial.print("Load Voltage:  "); Serial.print(loadvoltage); Serial.println(" V");
  Serial.print("Current:       "); Serial.print(current_mA); Serial.println(" mA");
  Serial.print("Power:         "); Serial.print(power_mW); Serial.println(" mW");
  //Serial.println("");
}



void appendFile(fs::FS &fs, const char *path, DATA *data) {
 // Serial.printf("Appending to file: %s\n", path);

  File file = fs.open(path, FILE_WRITE);
  //File file = fs.open(path, FILE_APPEND);
  if (!file) {
    Serial.println("Failed to open file for appending");
    return;
  }

  JsonObject sensorData = doc.createNestedObject(get_time().c_str());
  sensorData["V"] = data->busVoltage;
  sensorData["tb"] = data->temp_box_current;
  sensorData["tn"] = data->temp_ten_current;
  sensorData["tc"] = data->temp_cam_current;
  sensorData["PID"] = Output;
  sensorData["X"] = data->angle_x;
  sensorData["Y"] = data->angle_y;
  sensorData["Z"] = data->angle_z;
  sensorData["P"] = data->pitch;
  sensorData["R"] = data->roll;


   if (serializeJson(doc, file) == 0) {
    Serial.println(F("Failed to write to file"));
  }

  file.close();


  //readFile(fs, path);
}


void readFile(fs::FS &fs, const char *path) {
  Serial.printf("Reading file: %s\n", path);

  File file = fs.open(path);
  if (!file) {
    Serial.println("Failed to open file for reading");
    return;
  }

  Serial.print("Read from file: ");
  while (file.available()) {
    Serial.write(file.read());
  }
  file.close();
}

