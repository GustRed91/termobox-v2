
#ifndef _SNTP_h
#define _SNTP_h

#include "lwip/err.h"
#include "lwip/apps/sntp.h"

char* ntpServers[] = { "nl.pool.ntp.org", "be.pool.ntp.org", "de.pool.ntp.org"};



/*

String datetimeString() 
{

time_t now;
now = time(nullptr);

struct tm *timeinfo = localtime(&now); 


        String str;
        String year_short = String(timeinfo->tm_year + 1900);
        year_short.remove(0,2);  
       
        if (timeinfo->tm_mday < 10) str += '0';
        str += timeinfo->tm_mday;
      //  str += '.';
        if (timeinfo->tm_mon + 1 < 10) str += '0';
        str += timeinfo->tm_mon + 1;
      //  str += '.';
       // str += year();   
        str += year_short;    

        str += "_";    


        if (timeinfo->tm_hour < 10) str += '0';
        str += timeinfo->tm_hour;
        //str += '-';
        if (timeinfo->tm_min < 10) str += '0';
        str += timeinfo->tm_min;
       // str += '-';
        if (timeinfo->tm_sec < 10) str += '0';
        str += timeinfo->tm_sec;


        return str;
    }


String fulldatetimeString() 
{

time_t now;
now = time(nullptr);

struct tm *timeinfo = localtime(&now); 


        String str;
       
        if (timeinfo->tm_mday < 10) str += '0';
        str += timeinfo->tm_mday;
        str += '.';
        if (timeinfo->tm_mon + 1 < 10) str += '0';
        str += timeinfo->tm_mon + 1;
        str += '.';
        str += (timeinfo->tm_year + 1900);   
        

        str += " ";    


        if (timeinfo->tm_hour < 10) str += '0';
        str += timeinfo->tm_hour;
        str += ':';
        if (timeinfo->tm_min < 10) str += '0';
        str += timeinfo->tm_min;
        str += ':';
        if (timeinfo->tm_sec < 10) str += '0';
        str += timeinfo->tm_sec;


        return str;
}




String timeString() 
{

time_t now;
now = time(nullptr);

struct tm *timeinfo = localtime(&now); 


        String str;
       // String year_short = String(timeinfo->tm_year + 1900);
       // year_short.remove(0,2);  
       
       // if (timeinfo->tm_mday < 10) str += '0';
      //  str += timeinfo->tm_mday;
      //  str += '.';
       // if (timeinfo->tm_mon + 1 < 10) str += '0';
       // str += timeinfo->tm_mon + 1;
      //  str += '.';
       // str += year();   
       // str += year_short;    

       // str += "_";    


        if (timeinfo->tm_hour < 10) str += '0';
        str += timeinfo->tm_hour;
        str += ':';
        if (timeinfo->tm_min < 10) str += '0';
        str += timeinfo->tm_min;
        str += ':';
        if (timeinfo->tm_sec < 10) str += '0';
        str += timeinfo->tm_sec;


        return str;
    }




*/



int time_to_jurassic(void )
{
  int            result;
 
  time_t         new_time;
  struct tm      trex;
  struct timeval ptero;

  trex.tm_sec =0;
  trex.tm_min =0;
  trex.tm_hour=0;
  trex.tm_mday=30;
  trex.tm_mon =8;          
  trex.tm_year=1993-1900; // set time to release date of Jurassic Park

  new_time=mktime(&trex);

  ptero.tv_sec =new_time;
  ptero.tv_usec=0;

  result=settimeofday(&ptero,NULL);
  return result;

}

/*--------------------------------------------------------------*/

void ntp_waitforsync(){
time_t  rawt;
struct tm *tinfo;
struct tm  linfo, ginfo;
int y;
int count = 0;
    
   for(;;){
     time( &rawt );
     tinfo = localtime( &rawt );
     
     Serial.printf( "Waiting for ntp sync, time is now " );
     Serial.print(ctime(&rawt));

     y = tinfo->tm_year + 1900;
     if ( y > 2000 ) break;
     if(++ count > 30) break;
     
     delay(500); 
   }


gmtime_r( &rawt, &ginfo);
localtime_r( &rawt, &linfo);
 
//Serial.printf(" localtime hour       %d\n", linfo.tm_hour);
//Serial.printf(" gmtime hour          %d\n", ginfo.tm_hour);

time_t g = mktime(&ginfo);
time_t l = mktime(&linfo);

double offsetSeconds = difftime( l, g );
int    offsetHours   = (int)offsetSeconds /(60*60);

//Assuming DST is always + 1 hour, which apparently is not always true.

Serial.printf("Timezone offset is %d hour%s, %s, current offset is %d hour%s\n\n", 
          offsetHours, 
          (offsetHours>1 || offsetHours < -1)?"s":"",
          linfo.tm_isdst?"DST in effect": "DST not in effect", 
          linfo.tm_isdst?offsetHours+1:offsetHours,
          ( (offsetHours+1)>1 || (offsetHours+1) < -1)?"s":""); 



      
    
}



/*--------------------------------------------------------------*/

void ntp_setup(bool waitforsync){ 
  // sometimes the esp boots with a time in the future. This defeats the
  // test. The settimeofday_cb function is not available on the ESP32 AFAIK
  
  if ( waitforsync && time_to_jurassic() ) Serial.println( "Error setting time to long long ago");
  
  // set timezone
  setenv("TZ", "MSK-3", 1);
  tzset();

  // configTime on the ESP32 does not honor the TZ env, unlike the ESP8266
  
  sntp_stop(); 
  sntp_setoperatingmode(SNTP_OPMODE_POLL); 

  sntp_setservername(0, ntpServers[0]); 
  sntp_setservername(1, ntpServers[1]); 
  sntp_setservername(2, ntpServers[2]); 

  sntp_init(); 
  
  // A new NTP request will be done every hour (hopefully, to be verified 
  // with tcpdump one day.
  
  if( waitforsync )ntp_waitforsync();



 
 
}




#endif





















/*
#include <WiFi.h>
#include "time.h"


#include <ESP32Time.h>

//ESP32Time rtc;
ESP32Time rtc(3600);  // offset in seconds GMT+1
RTC_DATA_ATTR int bootCount = 0;

// deep sleep 
#define TIME_TO_SLEEP  30       // sleep delay (in seconds)
#define uS_TO_S_FACTOR 1000000  // factor to convert ms to s

// Wifi credentials
const char* ssid       = "HH42CV2_B5C6";
const char* password   = "20039259";

// time server and time settings
//const char* ntpServer = "pool.ntp.org";     // NTP pool international
const char* ntpServer = "de.pool.ntp.org";  // NTP pool DE 
// define timezone see https://www.gnu.org/software/libc/manual/html_node/TZ-Variable.html and https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv
//const char* timeZone = "CET-1CEST,M3.5.0,M10.5.0/3";  // Central European Time (CET) / Europe/Berlin
const char* timeZone = "UTC";  // UTC

struct tm timeinfo;  // time struct

  
// functions
void getNtpTime(){
  //connect to WiFi
  Serial.printf("connecting to %s ", ssid);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println(" connected");
  
  // init, get NTP time, set RTC
  configTzTime(timeZone,  ntpServer);

  // debug 
  Serial.print("get NTP time, RTC set to: ");
  printLocalTime();
  Serial.println();

  //disconnect WiFi as it's no longer needed
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

void setTimezone(){
  Serial.print("set timezone to ");
  Serial.println(timeZone);
  setenv("TZ",timeZone,1);  //  set timezone 
  tzset();
}

void printLocalTime(){ 
  if(!getLocalTime(&timeinfo)){
    Serial.println("failed to obtain time");
    return;
  }

  // print time human readable
//  Serial.println(&timeinfo, "%A, %B %d %Y %H:%M:%S");
  Serial.println(&timeinfo, "%Y-%m-%d %H:%M:%S");

  // print epoch time 
  time_t epoch_ts = mktime(&timeinfo);  // get epoch time from struct
  Serial.println("epoch time is " + String(epoch_ts));
}


void setup(){
  Serial.begin(115200);
  Serial.println();


  bootCount++;

  if(bootCount > 1)
  return;




  // check if RTC is set 
  if (!getLocalTime(&timeinfo)) {
    Serial.println("RTC is not set");
    // set time via NTP 
    getNtpTime();    
  }

  // after deep sleep and without getNtpTime() / configTzTime() we have to set the timezone manually again see https://esp32-server.de/ntp/
  setTimezone(); 




   rtc.setTime(30, 24, 15, 17, 1, 2021);  // 17th Jan 2021 15:24:30
  //rtc.setTime(1609459200);  // 1st Jan 2021 00:00:00
  //rtc.offset = 7200; // change offset value




}

void loop(){
  Serial.print("current time: ");
 /// printLocalTime();

  // delay(5 * 1000);





  //  Serial.println(rtc.getTime());          //  (String) 15:24:38
//  Serial.println(rtc.getDate());          //  (String) Sun, Jan 17 2021
//  Serial.println(rtc.getDate(true));      //  (String) Sunday, January 17 2021
//  Serial.println(rtc.getDateTime());      //  (String) Sun, Jan 17 2021 15:24:38
//  Serial.println(rtc.getDateTime(true));  //  (String) Sunday, January 17 2021 15:24:38
//  Serial.println(rtc.getTimeDate());      //  (String) 15:24:38 Sun, Jan 17 2021
//  Serial.println(rtc.getTimeDate(true));  //  (String) 15:24:38 Sunday, January 17 2021
//
//  Serial.println(rtc.getMicros());        //  (long)    723546
//  Serial.println(rtc.getMillis());        //  (long)    723
//  Serial.println(rtc.getEpoch());         //  (long)    1609459200
//  Serial.println(rtc.getSecond());        //  (int)     38    (0-59)
//  Serial.println(rtc.getMinute());        //  (int)     24    (0-59)
//  Serial.println(rtc.getHour());          //  (int)     3     (1-12)
//  Serial.println(rtc.getHour(true));      //  (int)     15    (0-23)
//  Serial.println(rtc.getAmPm());          //  (String)  pm
//  Serial.println(rtc.getAmPm(true));      //  (String)  PM
//  Serial.println(rtc.getDay());           //  (int)     17    (1-31)
//  Serial.println(rtc.getDayofWeek());     //  (int)     0     (0-6)
//  Serial.println(rtc.getDayofYear());     //  (int)     16    (0-365)
//  Serial.println(rtc.getMonth());         //  (int)     0     (0-11)
//  Serial.println(rtc.getYear());          //  (int)     2021

//  Serial.println(rtc.getLocalEpoch());         //  (long)    1609459200 epoch without offset
  Serial.println(rtc.getTime("%A, %B %d %Y %H:%M:%S"));   // (String) returns time with specified format 







  



  

  Serial.println("deep sleep for " + String(TIME_TO_SLEEP) + " s");
  Serial.flush(); 
  esp_sleep_enable_timer_wakeup(TIME_TO_SLEEP * uS_TO_S_FACTOR);
  esp_deep_sleep_start();
}

*/