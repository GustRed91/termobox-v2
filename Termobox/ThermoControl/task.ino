

#define BUTTON_PIN_BITMASK 0x800008000//gpio15 and gpio35
// Variables will button change:
const int SHORT_PRESS_TIME  = 1000; // milliseconds    сон, повторное нажатие  пробуждение
const int LONG_PRESS_TIME  = 10000; // milliseconds полное выключение питания
//const int LONG_LONG_PRESS_TIME  = 10000; // milliseconds вход в режим точко доступа

int lastState = HIGH;  // the previous state from the input pin
int currentState;     // the current reading from the input pin
unsigned long pressedTime  = 0;
bool isPressing = false;
bool isShortDetected = false;
bool isLongDetected = false;


void Task1code( void * pvParameters ){
  Serial.print("Task1 running on core ");
  Serial.println(xPortGetCoreID());

  static long time_delay = millis(); 
 
  for(;;){




   

if((millis() - time_delay) > (1000 * 60))//опрос раз в минуту
{

//????????????????????????????????????????


   time_delay = millis(); 
}



vTaskDelay(1);
  } 
}

