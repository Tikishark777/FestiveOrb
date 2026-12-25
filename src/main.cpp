/*
 * FestiveOrb - Every Season. Every Celebration. Every Moment.
 * v0.1.0 PROTOTYPE - independent holiday clock by John Christensen (@Tikishark777).
 * Compatible with original SkyOrb dual GC9A01 hardware pinout (GulfCoastMaker).
 * Holiday dates are calendar dates, not authoritative public-holiday schedules.
 * SPDX-License-Identifier: MIT
 */
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <Preferences.h>
#include <SPI.h>
#include <time.h>
#include <math.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include "web_ui.h"

static constexpr int CLK_CS=16, CLK_DC=17, CLK_RST=21;
static constexpr int HOL_CS=5, HOL_DC=2, HOL_RST=4;
static constexpr uint16_t BLACK=0x0000, WHITE=0xffff, DIM=0x7390, GOLD=0xfe29;
static constexpr uint32_t TZ_PERIOD=6UL*3600000UL, AP_GRACE=15UL*60000UL;
static constexpr int REG_US=0,REG_UK=1,REG_IE=2,REG_CA=3,REG_AU=4,REG_EU=5;
static constexpr uint8_t ALL_REGIONS=63;

struct CustomDay {String title="";uint8_t month=0,day=0;};
struct Settings {
  String ssid="",password="",site="",timezone="UTC",tzAbbr="UTC";
  float lat=0,lon=0;
  int utcOffset=0,region=0,holiday=0,view=4,rotateSeconds=20,dateFormat=0;
  bool autoHoliday=true,clock24=false,showSeconds=false,locationSet=false;
  CustomDay custom[3];
};
struct CalendarDate {
  int year,month,day;
  CalendarDate(int y=0,int m=0,int d=0):year(y),month(m),day(d){}
};
struct HolidayDef {const char *name;uint8_t theme,regions;const char *fact;};
// The list is deliberately calendar-based. Bank-holiday substitute dates vary by jurisdiction.
enum HolidayId {
  H_CHRISTMAS,H_BOXING,H_STSTEPHEN,H_NEWYEAR,H_VALENTINE,H_EASTER,
  H_GOODFRIDAY,H_EASTERMONDAY,H_WHITMONDAY,H_HALLOWEEN,H_THANKSGIVING,
  H_INDEPENDENCE,H_STPATRICK,H_MOTHERS,H_FATHERS,H_REMEMBRANCE,
  H_CANADADAY,H_AUSTRALIADAY,H_BONFIRE,H_NEWYEARSEVE,H_EARTHDAY,
  H_COUNT
};
static const HolidayDef HOLIDAYS[H_COUNT]={
  {"Christmas Day",0,ALL_REGIONS,"Decorated evergreens became a popular Christmas custom in the 1800s."},
  {"Boxing Day",0,(1<<REG_UK)|(1<<REG_CA)|(1<<REG_AU),"Boxing Day is traditionally associated with gifts and giving."},
  {"St. Stephen's Day",7,(1<<REG_IE)|(1<<REG_EU),"St. Stephen's Day is observed on December 26 in many countries."},
  {"New Year's Day",4,ALL_REGIONS,"A fresh calendar year begins on January 1."},
  {"Valentine's Day",3,ALL_REGIONS,"Valentine's Day is celebrated on February 14."},
  {"Easter Sunday",2,ALL_REGIONS,"The date of Western Easter changes each year."},
  {"Good Friday",7,ALL_REGIONS,"Good Friday occurs two days before Easter Sunday."},
  {"Easter Monday",2,ALL_REGIONS,"Easter Monday is the day after Easter Sunday."},
  {"Whit Monday",7,ALL_REGIONS,"Whit Monday falls 50 days after Easter Sunday."},
  {"Halloween",1,ALL_REGIONS,"Jack-o'-lanterns have roots in older lantern traditions."},
  {"Thanksgiving",6,(1<<REG_US)|(1<<REG_CA),"Thanksgiving dates differ in the United States and Canada."},
  {"Independence Day",4,(1<<REG_US),"The United States celebrates Independence Day on July 4."},
  {"St. Patrick's Day",5,ALL_REGIONS,"The shamrock is a familiar St. Patrick's Day symbol."},
  {"Mother's Day",3,ALL_REGIONS,"Mother's Day is observed on different dates around the world."},
  {"Father's Day",4,ALL_REGIONS,"Father's Day dates vary by region."},
  {"Remembrance Day",7,ALL_REGIONS,"November 11 marks remembrance observances in many countries."},
  {"Canada Day",4,(1<<REG_CA),"Canada Day is celebrated on July 1."},
  {"Australia Day",4,(1<<REG_AU),"Australia Day is marked on January 26."},
  {"Bonfire Night",1,(1<<REG_UK),"Bonfire Night is observed in the UK on November 5."},
  {"New Year's Eve",4,ALL_REGIONS,"Many places welcome the new year at midnight on December 31."},
  {"Earth Day",5,ALL_REGIONS,"Earth Day is marked on April 22."}
};
static constexpr int CUSTOM_START=H_COUNT, TOTAL_HOLIDAYS=H_COUNT+3;

Adafruit_GC9A01A clockTft(CLK_CS,CLK_DC,CLK_RST);
Adafruit_GC9A01A holidayTft(HOL_CS,HOL_DC,HOL_RST);
WebServer server(80);
Preferences prefs;
SemaphoreHandle_t guard;
Settings cfg;
volatile bool needTimezone=true,refreshClock=true,refreshHoliday=true;
bool apActive=false,everConnected=false;
uint32_t apStart=0,lastTZ=0;
Settings snapshot(){xSemaphoreTake(guard,portMAX_DELAY);Settings c=cfg;xSemaphoreGive(guard);return c;}
int clampI(int v,int a,int b){return v<a?a:(v>b?b:v);}

// Proleptic Gregorian calendar, local calendar days since 1970-01-01.
// This avoids timegm() (unavailable on some ESP32 Arduino toolchains).
int32_t daysFromCivil(int y,unsigned m,unsigned d){
  y-=m<=2;
  int era=(y>=0?y:y-399)/400;
  unsigned yoe=(unsigned)(y-era*400);
  unsigned doy=(153*(unsigned)((int)m+(m>2?-3:9))+2)/5+d-1;
  unsigned yoc=yoe*365+yoe/4-yoe/100+doy;
  return era*146097+(int)yoc-719468;
}
CalendarDate civilFromDays(int32_t z){
  z+=719468;
  const int era=(z>=0?z:z-146096)/146097;
  const unsigned doe=(unsigned)(z-era*146097);
  const unsigned yoe=(doe-doe/1460+doe/36524-doe/146096)/365;
  int y=(int)yoe+era*400;
  const unsigned doy=doe-(365*yoe+yoe/4-yoe/100);
  const unsigned mp=(5*doy+2)/153;
  const unsigned d=doy-(153*mp+2)/5+1;
  const unsigned m=mp+(mp<10?3:-9);
  y+=(m<=2);
  return {y,(int)m,(int)d};
}
CalendarDate addDays(CalendarDate c,int delta){return civilFromDays(daysFromCivil(c.year,c.month,c.day)+delta);}
int weekDay(CalendarDate c){int r=(daysFromCivil(c.year,c.month,c.day)+4)%7;return r<0?r+7:r;} // Sun=0
CalendarDate nthWeekday(int y,int m,int weekday,int n){
  CalendarDate d={y,m,1};return {y,m,1+((weekday-weekDay(d)+7)%7)+7*(n-1)};
}
CalendarDate westernEaster(int y){
  // Gregorian computus (Meeus/Jones/Butcher); not the Orthodox Easter calendar.
  int a=y%19,b=y/100,c=y%100,d=b/4,e=b%4,f=(b+8)/25,g=(b-f+1)/3;
  int h=(19*a+b-d-g+15)%30,i=c/4,k=c%4,l=(32+2*e+2*i-h-k+7)%7;
  int m=(a+11*h+22*l)/451,month=(h+l-7*m+114)/31;
  return {y,month,((h+l-7*m+114)%31)+1};
}
CalendarDate holidayDate(int id,int year,const Settings &c){
  if(id>=CUSTOM_START&&id<TOTAL_HOLIDAYS){const CustomDay &v=c.custom[id-CUSTOM_START];return {year,v.month,v.day};}
  CalendarDate easter=westernEaster(year);
  switch(id){
    case H_CHRISTMAS:return {year,12,25};case H_BOXING:case H_STSTEPHEN:return {year,12,26};
    case H_NEWYEAR:return {year,1,1};case H_VALENTINE:return {year,2,14};
    case H_EASTER:return easter;case H_GOODFRIDAY:return addDays(easter,-2);
    case H_EASTERMONDAY:return addDays(easter,1);case H_WHITMONDAY:return addDays(easter,50);
    case H_HALLOWEEN:return {year,10,31};
    case H_THANKSGIVING:return c.region==REG_CA?nthWeekday(year,10,1,2):nthWeekday(year,11,4,4);
    case H_INDEPENDENCE:return {year,7,4};case H_STPATRICK:return {year,3,17};
    case H_MOTHERS:return (c.region==REG_UK||c.region==REG_IE)?addDays(easter,-21):nthWeekday(year,5,0,2);
    case H_FATHERS:return c.region==REG_AU?nthWeekday(year,9,0,1):nthWeekday(year,6,0,3);
    case H_REMEMBRANCE:return {year,11,11};case H_CANADADAY:return {year,7,1};
    case H_AUSTRALIADAY:return {year,1,26};case H_BONFIRE:return {year,11,5};
    case H_NEWYEARSEVE:return {year,12,31};case H_EARTHDAY:return {year,4,22};
    default:return {year,0,0};
  }
}
String holidayName(int id,const Settings &c){
  if(id>=CUSTOM_START&&id<TOTAL_HOLIDAYS)return c.custom[id-CUSTOM_START].title;
  if(id==H_REMEMBRANCE&&c.region==REG_US)return "Veterans Day";
  return (id>=0&&id<H_COUNT)?String(HOLIDAYS[id].name):String("Holiday");
}
uint8_t holidayTheme(int id){return id>=CUSTOM_START?8:((id>=0&&id<H_COUNT)?HOLIDAYS[id].theme:4);}
String holidayGreeting(int id,const Settings &c){
  switch(id){
    case H_CHRISTMAS:return "MERRY CHRISTMAS!";
    case H_BOXING:return "HAPPY BOXING DAY!";
    case H_STSTEPHEN:return "HAPPY ST. STEPHEN'S DAY";
    case H_NEWYEAR:return "HAPPY NEW YEAR!";
    case H_VALENTINE:return "HAPPY VALENTINE'S DAY!";
    case H_EASTER:return "HAPPY EASTER!";
    case H_HALLOWEEN:return "HAPPY HALLOWEEN!";
    case H_STPATRICK:return "HAPPY ST. PATRICK'S DAY";
    case H_MOTHERS:return "HAPPY MOTHER'S DAY!";
    case H_FATHERS:return "HAPPY FATHER'S DAY!";
    case H_THANKSGIVING:return "HAPPY THANKSGIVING!";
    case H_EARTHDAY:return "HAPPY EARTH DAY!";
    default:return id>=CUSTOM_START?"HAPPY CELEBRATION!":"ENJOY THE HOLIDAY!";
  }
}
String holidayFact(int id){
  if(id>=CUSTOM_START)return "A day worth remembering and celebrating.";
  return id>=0&&id<H_COUNT?String(HOLIDAYS[id].fact):String("Celebrate today.");
}
bool validCustom(const CustomDay &v){
  if(!v.title.length()||v.month<1||v.month>12||v.day<1||v.day>31)return false;
  return civilFromDays(daysFromCivil(2024,v.month,v.day)).month==v.month &&
    civilFromDays(daysFromCivil(2024,v.month,v.day)).day==v.day;
}
bool eventAvailable(int id,const Settings &c,bool autoMode){
  if(id>=CUSTOM_START&&id<TOTAL_HOLIDAYS)return validCustom(c.custom[id-CUSTOM_START]);
  if(id<0||id>=H_COUNT)return false;
  return !autoMode || ((HOLIDAYS[id].regions&(1<<c.region))!=0);
}
CalendarDate nextEventDate(int id,CalendarDate today,const Settings &c){
  CalendarDate event=holidayDate(id,today.year,c);
  if(event.month==0)return event;
  // Feb 29 custom celebrations are shown on Feb 29 in leap years and
  // otherwise skipped to the next leap year (never silently moved).
  for(int k=0;k<8;k++){
    event=holidayDate(id,today.year+k,c);
    CalendarDate valid=civilFromDays(daysFromCivil(event.year,event.month,event.day));
    if(valid.month!=event.month||valid.day!=event.day)continue;
    if(daysFromCivil(event.year,event.month,event.day)>=daysFromCivil(today.year,today.month,today.day))return event;
  }
  return {0,0,0};
}
struct HolidayPick {
  int id,days;CalendarDate date;
  HolidayPick(int i=-1,int d=999999,CalendarDate dt=CalendarDate()):id(i),days(d),date(dt){}
};
HolidayPick nextHoliday(CalendarDate today,const Settings &c,int mode){
  HolidayPick best;
  int first=mode==0?0:clampI(c.holiday,0,TOTAL_HOLIDAYS-1);
  int last=mode==0?TOTAL_HOLIDAYS:first+1;
  for(int id=first;id<last;id++){
    if(!eventAvailable(id,c,mode==0))continue;
    CalendarDate date=nextEventDate(id,today,c);
    if(date.year==0)continue;
    int distance=daysFromCivil(date.year,date.month,date.day)-daysFromCivil(today.year,today.month,today.day);
    if(distance<best.days){best={id,distance,date};}
  }
  return best;
}
CalendarDate localDate(time_t utc,const Settings &c){
  time_t local=utc+c.utcOffset;struct tm t;gmtime_r(&local,&t);
  return {t.tm_year+1900,t.tm_mon+1,t.tm_mday};
}

void savePrefs(){
  Settings c=snapshot();
  prefs.putString("ssid",c.ssid);prefs.putString("pass",c.password);
  prefs.putBool("loc",c.locationSet);prefs.putFloat("lat",c.lat);prefs.putFloat("lon",c.lon);
  prefs.putString("site",c.site);prefs.putString("tz",c.timezone);prefs.putString("abbr",c.tzAbbr);
  prefs.putInt("offset",c.utcOffset);prefs.putInt("region",c.region);prefs.putInt("holiday",c.holiday);
  prefs.putBool("automatic",c.autoHoliday);prefs.putInt("view",c.view);prefs.putInt("period",c.rotateSeconds);
  prefs.putBool("24h",c.clock24);prefs.putBool("seconds",c.showSeconds);prefs.putInt("date",c.dateFormat);
  for(int i=0;i<3;i++){
    prefs.putString((String("custom")+i).c_str(),c.custom[i].title);
    prefs.putInt((String("cm")+i).c_str(),c.custom[i].month);
    prefs.putInt((String("cd")+i).c_str(),c.custom[i].day);
  }
}
void loadPrefs(){
  prefs.begin("festiveorb",false);
  cfg.ssid=prefs.getString("ssid","");cfg.password=prefs.getString("pass","");
  cfg.locationSet=prefs.getBool("loc",false);cfg.lat=prefs.getFloat("lat",0);
  cfg.lon=prefs.getFloat("lon",0);cfg.site=prefs.getString("site","");
  cfg.timezone=prefs.getString("tz","UTC");cfg.tzAbbr=prefs.getString("abbr","UTC");
  cfg.utcOffset=prefs.getInt("offset",0);cfg.region=clampI(prefs.getInt("region",REG_US),0,5);
  cfg.holiday=clampI(prefs.getInt("holiday",H_CHRISTMAS),0,TOTAL_HOLIDAYS-1);
  cfg.autoHoliday=prefs.getBool("automatic",true);cfg.view=clampI(prefs.getInt("view",4),0,4);
  cfg.rotateSeconds=clampI(prefs.getInt("period",20),10,60);
  cfg.clock24=prefs.getBool("24h",false);cfg.showSeconds=prefs.getBool("seconds",false);
  cfg.dateFormat=clampI(prefs.getInt("date",0),0,2);
  for(int i=0;i<3;i++){
    cfg.custom[i].title=prefs.getString((String("custom")+i).c_str(),"");
    cfg.custom[i].month=(uint8_t)clampI(prefs.getInt((String("cm")+i).c_str(),0),0,12);
    cfg.custom[i].day=(uint8_t)clampI(prefs.getInt((String("cd")+i).c_str(),0),0,31);
  }
}
void startAP(){
  if(apActive)return;
  WiFi.mode(WIFI_AP_STA);
  if(WiFi.softAP("FestiveOrb-Setup","Festive2026!")){
    apActive=true;apStart=millis();Serial.println("[Setup] FestiveOrb-Setup / http://192.168.4.1/");
  }
}
void connectHome(){Settings c=snapshot();if(!c.ssid.length())return;
  WiFi.mode(WIFI_AP_STA);WiFi.begin(c.ssid.c_str(),c.password.c_str());}
bool fetchTimezone(){
  Settings c=snapshot();if(WiFi.status()!=WL_CONNECTED||!c.locationSet)return false;
  String url="https://api.open-meteo.com/v1/forecast?latitude="+String(c.lat,5)+
    "&longitude="+String(c.lon,5)+"&current=temperature_2m&timezone=auto&forecast_days=1";
  WiFiClientSecure ssl;ssl.setInsecure();ssl.setTimeout(10);
  HTTPClient http;http.setTimeout(11000);
  if(!http.begin(ssl,url))return false;
  http.addHeader("User-Agent","FestiveOrb/0.1.0 (https://github.com/Tikishark777/FestiveOrb)");
  int code=http.GET();bool ok=false;
  if(code==HTTP_CODE_OK){JsonDocument d;
    DeserializationError err=deserializeJson(d,http.getStream());
    if(!err){String zone=d["timezone"]|"";String abbr=d["timezone_abbreviation"]|"UTC";
      if(zone.length()){
        xSemaphoreTake(guard,portMAX_DELAY);cfg.timezone=zone;cfg.tzAbbr=abbr;
        cfg.utcOffset=d["utc_offset_seconds"]|0;xSemaphoreGive(guard);ok=true;
        refreshClock=true;refreshHoliday=true;
      }
    }
  }
  http.end();if(ok)savePrefs();
  Serial.printf("[Timezone] %s (%d)\n",ok?"updated":"unavailable",code);return ok;
}
void timezoneWorker(void*){
  for(;;){
    if(time(nullptr)>1700000000 && WiFi.status()==WL_CONNECTED && snapshot().locationSet &&
       (needTimezone||!lastTZ||millis()-lastTZ>=TZ_PERIOD)){
      needTimezone=false;lastTZ=millis();fetchTimezone();
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

uint16_t primaryColor(uint8_t theme){
  const uint16_t colors[]={0xFCE0,0xFC40,0xFD8A,0xF894,0xFE48,0x47C9,0xC4C6,0xD64B,0xAEBF};
  return colors[min((int)theme,8)];
}
uint16_t secondaryColor(uint8_t theme){
  const uint16_t colors[]={0x3FCB,0xA2BB,0xAF86,0xD9F8,0x4E1F,0x7EE5,0xB408,0x8E19,0x5D9F};
  return colors[min((int)theme,8)];
}
String shorten(String text,int maxChars){
  if((int)text.length()<=maxChars)return text;
  text.remove(max(0,maxChars-3));return text+"...";
}
void center(Adafruit_GFX &t,String text,int y,int sz,uint16_t color,int maxWidth=190){
  int maxChars=max(1,maxWidth/(6*sz));text=shorten(text,maxChars);
  t.setTextSize(sz);t.setTextColor(color);t.setCursor((240-(int)text.length()*6*sz)/2,y);t.print(text);
}
void fillStar(Adafruit_GFX &t,int cx,int cy,int s,uint16_t c){
  t.drawFastHLine(cx-s,cy,s*2+1,c);t.drawFastVLine(cx,cy-s,s*2+1,c);
  if(s>3){t.drawLine(cx-s/2,cy-s/2,cx+s/2,cy+s/2,c);t.drawLine(cx-s/2,cy+s/2,cx+s/2,cy-s/2,c);}
}
void heart(Adafruit_GFX &t,int cx,int cy,int scale,uint16_t c){
  t.fillCircle(cx-scale/2,cy-scale/3,scale/2,c);t.fillCircle(cx+scale/2,cy-scale/3,scale/2,c);
  t.fillTriangle(cx-scale,cy-scale/5,cx+scale,cy-scale/5,cx,cy+scale,c);
}
void festiveArt(Adafruit_GFX &t,uint8_t theme,uint32_t phase){
  uint16_t main=primaryColor(theme),accent=secondaryColor(theme);
  const int cx=120,cy=105;
  if(theme==0){ // Christmas tree, lights, gifts
    t.fillRect(116,143,9,17,0x8A45);
    t.fillTriangle(cx,62,80,139,160,139,accent);
    t.fillTriangle(cx,75,88,125,152,125,0x1DE6);
    for(int j=0;j<3;j++)t.drawLine(96+j*7,109+j*12,144-j*6,118+j*10,main);
    fillStar(t,cx,62,8,main);
    for(int i=0;i<7;i++){int x=98+(i*19)%45,y=99+(i*31)%39;t.fillCircle(x,y,2,(i+(int)phase)%2?GOLD:WHITE);}
    t.fillRoundRect(78,147,26,16,2,0xD1E2);t.drawFastVLine(90,147,16,WHITE);
    t.fillRoundRect(135,149,27,14,2,main);t.drawFastVLine(146,149,14,WHITE);
  }else if(theme==1){ // Jack o lantern
    for(int y=-46;y<=46;y++){int span=(int)(53.0f*sqrtf(1.0f-(y*y)/(46.0f*46.0f)));t.drawFastHLine(cx-span,cy+10+y,span*2+1,0xFBE0);}
    t.fillRect(115,57,12,16,0x3485);
    t.fillTriangle(93,94,100,108,86,108,BLACK);
    t.fillTriangle(147,94,154,108,140,108,BLACK);
    t.fillTriangle(118,106,126,119,113,119,BLACK);
    t.drawLine(91,131,101,141,BLACK);t.drawFastHLine(101,141,38,BLACK);t.drawLine(139,141,149,131,BLACK);
    for(int i=0;i<3;i++){int x=68+i*53;int y=57+(i%2)*13;t.drawLine(x-9,y,x,y+3,accent);t.drawLine(x,y+3,x+9,y,accent);}
  }else if(theme==2){ // Easter eggs and spring grass
    for(int y=-35;y<=35;y++){int span=(int)(23.0f*sqrtf(1.0f-(y*y)/(35.0f*35.0f)));t.drawFastHLine(98-span,112+y,span*2+1,0xD9DF);t.drawFastHLine(142-span,109+y,span*2+1,0x8ADF);}
    for(int i=0;i<3;i++){
      int y=98+i*12;t.drawFastHLine(77,y,43,main);t.drawFastHLine(121,y,42,0xFFE0);
    }
    for(int x=72;x<173;x+=10)t.drawLine(x,151,x-4,142,accent);
    fillStar(t,120,60,5,main);
  }else if(theme==3){ // Hearts
    heart(t,120,105,41,0xF957);heart(t,78,68,17,main);heart(t,164,77,16,accent);
    fillStar(t,87,136,7,GOLD);fillStar(t,156,134,6,GOLD);
  }else if(theme==4){ // New year / fireworks
    for(int i=0;i<12;i++){
      float a=(2*PI*i)/12.0f+(phase%10)*0.05f;
      t.drawLine(cx+(int)(26*cosf(a)),cy+(int)(26*sinf(a)),cx+(int)(51*cosf(a)),cy+(int)(51*sinf(a)),i%2?main:accent);
    }
    t.fillCircle(cx,cy,7,GOLD);fillStar(t,73,69,5,WHITE);fillStar(t,166,76,6,main);
  }else if(theme==5){ // Shamrock / spring
    t.fillCircle(105,86,21,0x3E8B);t.fillCircle(135,86,21,0x3E8B);
    t.fillCircle(105,112,21,0x3E8B);t.fillCircle(135,112,21,0x3E8B);
    t.drawLine(121,114,130,157,main);fillStar(t,165,74,5,GOLD);
  }else if(theme==6){ // Autumn leaves
    t.fillTriangle(120,69,87,113,120,152,main);
    t.fillTriangle(120,69,153,113,120,152,0xEA21);
    t.drawFastVLine(120,93,66,accent);t.drawLine(94,116,120,126,accent);
    t.drawLine(144,107,120,120,accent);
  }else if(theme==7){ // Candle / remembrance
    t.fillRoundRect(106,92,28,58,5,0xA553);t.fillRect(111,101,18,49,WHITE);
    t.fillTriangle(120,62,108,89,132,89,GOLD);
    t.fillCircle(120,85,8,GOLD);t.drawFastHLine(84,156,72,accent);
    fillStar(t,88,72,4,main);fillStar(t,158,76,5,main);
  }else{ // Custom celebration: confetti and cake
    t.fillRoundRect(93,120,54,30,4,0xA25F);
    t.fillRect(94,118,52,7,WHITE);
    for(int i=0;i<3;i++){int x=106+i*14;t.drawFastVLine(x,88,26,main);t.fillCircle(x,85,4,GOLD);}
    for(int i=0;i<9;i++)t.fillCircle(66+(i*29)%106,66+(i*17)%94,2,i%2?main:accent);
  }
}
void ring(Adafruit_GFX &t,uint16_t outer,uint16_t inner){
  t.drawCircle(120,120,114,outer);t.drawCircle(120,120,109,inner);
}
String formatDay(CalendarDate d){
  char out[24];snprintf(out,sizeof(out),"%02d/%02d/%04d",d.month,d.day,d.year);return String(out);
}
void renderClock(const Settings &c,int holidayTheme){
  time_t now=time(nullptr);uint16_t accent=primaryColor(holidayTheme),second=secondaryColor(holidayTheme);
  clockTft.fillScreen(BLACK);ring(clockTft,accent,second);
  if(now<1700000000){center(clockTft,"SYNCING TIME",102,2,WHITE);return;}
  now+=c.utcOffset;struct tm t;gmtime_r(&now,&t);
  int h=t.tm_hour;bool pm=h>=12;if(!c.clock24){h%=12;if(h==0)h=12;}
  char buf[48];snprintf(buf,sizeof(buf),c.clock24?"%02d:%02d":"%d:%02d",h,t.tm_min);
  center(clockTft,String(buf),81,4,WHITE,200);
  if(c.showSeconds){snprintf(buf,sizeof(buf),":%02d",t.tm_sec);center(clockTft,String(buf),124,2,accent);}
  String zone=c.tzAbbr;
  if(zone.length()>9){int off=c.utcOffset/3600;zone=String("UTC")+(off>=0?String("+"):String(""))+String(off);}
  String sub=(c.clock24?String(""):(pm?String("PM "):String("AM ")))+zone;
  center(clockTft,sub,143,sub.length()>13?1:2,accent,180);
  static const char* week[]={"SUN","MON","TUE","WED","THU","FRI","SAT"};
  center(clockTft,String(week[t.tm_wday]),171,2,second);
  if(c.dateFormat==0)snprintf(buf,sizeof(buf),"%02d/%02d/%04d",t.tm_mon+1,t.tm_mday,t.tm_year+1900);
  else if(c.dateFormat==1)snprintf(buf,sizeof(buf),"%02d/%02d/%04d",t.tm_mday,t.tm_mon+1,t.tm_year+1900);
  else snprintf(buf,sizeof(buf),"%04d-%02d-%02d",t.tm_year+1900,t.tm_mon+1,t.tm_mday);
  center(clockTft,String(buf),195,1,second);
  if(WiFi.status()==WL_CONNECTED&&(millis()<30000UL||!c.locationSet)){
    center(clockTft,WiFi.localIP().toString(),215,1,DIM);
  }
}
void rightFrame(uint16_t main,uint16_t alt){
  holidayTft.fillScreen(BLACK);ring(holidayTft,main,alt);
}
String dateShort(CalendarDate d){static const char *months[]={"","JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"};char b[20];snprintf(b,sizeof(b),"%s %d",months[clampI(d.month,1,12)],d.day);return String(b);}
void viewHoliday(const Settings &c,const HolidayPick &pick,int view,uint32_t phase){
  int id=pick.id;uint8_t theme=holidayTheme(id);uint16_t main=primaryColor(theme),alt=secondaryColor(theme);
  rightFrame(main,alt);
  String title=holidayName(id,c);
  center(holidayTft,shorten(title,24),28,1,main,176);
  if(view==2){
    center(holidayTft,"DID YOU KNOW?",61,2,WHITE);
    String fact=holidayFact(id);fact.trim();
    // Wrap into 2-4 centered lines in the broad central portion of the dial.
    int y=95;
    while(fact.length()&&y<=157){int n=min(24,(int)fact.length());
      if((int)fact.length()>n){int space=fact.lastIndexOf(' ',n);if(space>=10)n=space;}
      String line=fact.substring(0,n);line.trim();center(holidayTft,line,y,1,WHITE,168);
      fact.remove(0,n);fact.trim();y+=17;
    }
    center(holidayTft,"FESTIVEORB FACTS",199,1,alt);
    return;
  }
  festiveArt(holidayTft,theme,phase);
  if(view==1){
    center(holidayTft,pick.days==0?holidayGreeting(id,c):String("CELEBRATE WITH US"),177,1,main);
    center(holidayTft,pick.days==0?"TODAY IS THE DAY!":dateShort(pick.date),198,2,WHITE,170);
    center(holidayTft,"FESTIVEORB",216,1,alt);
  }else{
    if(pick.days==0){center(holidayTft,"TODAY IS THE DAY!",175,2,WHITE,178);
      center(holidayTft,holidayGreeting(id,c),207,1,main);
    }else{
      center(holidayTft,String(pick.days),167,4,WHITE,160);
      center(holidayTft,pick.days==1?"DAY TO GO":"DAYS TO GO",206,1,main);
    }
  }
}
void viewUpcoming(const Settings &c,CalendarDate today){
  rightFrame(0x6EFB,0x28C8);
  center(holidayTft,"UPCOMING HOLIDAYS",35,1,0x6EFB);
  int32_t origin=daysFromCivil(today.year,today.month,today.day);
  // Select three chronological entries; identical calendar dates are allowed
  // only for separate manual selection, not in automatic regional listings.
  bool used[TOTAL_HOLIDAYS]={};
  for(int row=0;row<3;row++){
    int best=-1,days=99999;CalendarDate dt;
    for(int i=0;i<TOTAL_HOLIDAYS;i++){
      if(used[i]||!eventAvailable(i,c,true))continue;
      CalendarDate next=nextEventDate(i,today,c);
      if(next.year==0)continue;
      int distance=daysFromCivil(next.year,next.month,next.day)-origin;
      if(distance<days){best=i;days=distance;dt=next;}
    }
    if(best==-1)break;
    used[best]=true;
    int y=74+row*48;
    center(holidayTft,holidayName(best,c),y,1,row==0?WHITE:0xBDB7,175);
    center(holidayTft,days==0?"TODAY":String(days)+" DAYS  /  "+dateShort(dt),y+18,1,row==0?GOLD:0x6EFB,180);
  }
  center(holidayTft,"REGIONAL CALENDAR",217,1,DIM);
}
void renderRight(const Settings &c,CalendarDate today){
  int mode=c.view;
  if(mode==4)mode=(millis()/((uint32_t)c.rotateSeconds*1000UL))%4;
  if(mode==3){viewUpcoming(c,today);return;}
  HolidayPick pick=nextHoliday(today,c,c.autoHoliday?0:1);
  if(pick.id<0){rightFrame(0x6EFB,0x2452);center(holidayTft,"ADD A HOLIDAY",103,2,WHITE);return;}
  viewHoliday(c,pick,mode,millis()/4000UL);
}
void jsonReply(JsonDocument &d,int code=200){String out;serializeJson(d,out);server.send(code,"application/json",out);}
void bad(const String &s){JsonDocument d;d["error"]=s;jsonReply(d,400);}
void getConfig(){
  Settings c=snapshot();JsonDocument d;
  d["wifi"]=WiFi.status()==WL_CONNECTED?"connected":"not connected";
  d["homeIp"]=WiFi.status()==WL_CONNECTED?WiFi.localIP().toString():"";
  d["setupActive"]=apActive;d["site"]=c.site;d["lat"]=c.lat;d["lon"]=c.lon;
  d["locationSet"]=c.locationSet;d["timezone"]=c.timezone;d["tzAbbr"]=c.tzAbbr;
  d["clock24"]=c.clock24;d["seconds"]=c.showSeconds;d["dateFormat"]=c.dateFormat;
  d["region"]=c.region;d["holiday"]=c.holiday;d["autoHoliday"]=c.autoHoliday;
  d["view"]=c.view;d["rotateSeconds"]=c.rotateSeconds;
  JsonArray list=d["holidays"].to<JsonArray>();
  for(int i=0;i<TOTAL_HOLIDAYS;i++){
    JsonObject h=list.add<JsonObject>();h["id"]=i;h["name"]=holidayName(i,c);
    h["available"]=eventAvailable(i,c,false);
  }
  JsonArray custom=d["custom"].to<JsonArray>();
  for(int i=0;i<3;i++){JsonObject o=custom.add<JsonObject>();o["name"]=c.custom[i].title;
    o["month"]=c.custom[i].month;o["day"]=c.custom[i].day;}
  const time_t now=time(nullptr);
  if(now>1700000000){
    CalendarDate today=localDate(now,c);HolidayPick h=nextHoliday(today,c,c.autoHoliday?0:1);
    if(h.id>=0){d["nextName"]=holidayName(h.id,c);d["daysLeft"]=h.days;
      d["nextDate"]=formatDay(h.date);}else d["nextName"]="No selected holiday";
  }
  jsonReply(d);
}
void saveWifi(){
  String ssid=server.arg("ssid"),pw=server.arg("password");ssid.trim();
  if(!ssid.length()||ssid.length()>32||pw.length()>63){bad("Invalid Wi-Fi details");return;}
  xSemaphoreTake(guard,portMAX_DELAY);cfg.ssid=ssid;cfg.password=pw;xSemaphoreGive(guard);
  savePrefs();WiFi.disconnect(false,false);connectHome();needTimezone=true;refreshClock=true;
  JsonDocument d;d["message"]="Wi-Fi saved. Reconnect your phone to your home network.";jsonReply(d);
}
void saveLocation(){
  if(!server.hasArg("lat")||!server.hasArg("lon")){bad("Coordinates required");return;}
  float lat=server.arg("lat").toFloat(),lon=server.arg("lon").toFloat();
  if(!isfinite(lat)||!isfinite(lon)||lat<-90||lat>90||lon<-180||lon>180){bad("Coordinates out of range");return;}
  String site=server.arg("site");site.trim();if(site.length()>30)site.remove(30);
  xSemaphoreTake(guard,portMAX_DELAY);cfg.lat=lat;cfg.lon=lon;cfg.site=site;
  cfg.locationSet=true;cfg.timezone="UTC";cfg.tzAbbr="UTC";cfg.utcOffset=0;
  xSemaphoreGive(guard);savePrefs();needTimezone=true;refreshClock=true;refreshHoliday=true;
  JsonDocument d;d["message"]="Location saved. Time zone will update automatically.";jsonReply(d);
}
void saveDisplay(){
  if(!server.hasArg("region")||!server.hasArg("holiday")||!server.hasArg("view")||
     !server.hasArg("rotateSeconds")||!server.hasArg("dateFormat")){bad("Missing settings");return;}
  int region=server.arg("region").toInt(),id=server.arg("holiday").toInt();
  int view=server.arg("view").toInt(),period=server.arg("rotateSeconds").toInt();
  int date=server.arg("dateFormat").toInt();
  if(region<0||region>5||id<0||id>=TOTAL_HOLIDAYS||view<0||view>4||period<10||period>60||date<0||date>2){bad("Invalid screen preference");return;}
  Settings c=snapshot();
  c.region=region;c.holiday=id;c.autoHoliday=server.arg("autoHoliday")=="1";
  c.view=view;c.rotateSeconds=period;c.dateFormat=date;
  c.clock24=server.arg("clock24")=="1";c.showSeconds=server.arg("seconds")=="1";
  for(int i=0;i<3;i++){
    String n=server.arg(String("name")+String(i));n.trim();if(n.length()>24)n.remove(24);
    int month=server.arg(String("month")+String(i)).toInt(),day=server.arg(String("day")+String(i)).toInt();
    if(month<0||month>12||day<0||day>31){bad("Custom date out of range");return;}
    CustomDay custom;custom.title=n;custom.month=month;custom.day=day;
    if((n.length()||month||day)&&!validCustom(custom)){bad("Each custom event needs a title and valid month/day");return;}
    c.custom[i]=custom;
  }
  if(!c.autoHoliday && c.holiday>=CUSTOM_START && !validCustom(c.custom[c.holiday-CUSTOM_START])){
    bad("Please complete the selected custom holiday first");return;
  }
  xSemaphoreTake(guard,portMAX_DELAY);
  cfg.region=c.region;cfg.holiday=c.holiday;cfg.autoHoliday=c.autoHoliday;
  cfg.view=c.view;cfg.rotateSeconds=c.rotateSeconds;cfg.dateFormat=c.dateFormat;
  cfg.clock24=c.clock24;cfg.showSeconds=c.showSeconds;
  for(int i=0;i<3;i++)cfg.custom[i]=c.custom[i];
  xSemaphoreGive(guard);
  savePrefs();refreshClock=true;refreshHoliday=true;
  JsonDocument d;d["message"]="FestiveOrb settings saved. No restart needed.";jsonReply(d);
}
void initWeb(){
  server.on("/",HTTP_GET,[](){server.send_P(200,"text/html",FESTIVE_UI);});
  server.on("/setup",HTTP_GET,[](){server.sendHeader("Location","/",true);server.send(302,"text/plain","");});
  server.on("/api/config",HTTP_GET,getConfig);
  server.on("/api/scan",HTTP_GET,[](){
    int n=WiFi.scanNetworks(false,true);JsonDocument d;JsonArray a=d["networks"].to<JsonArray>();
    if(n>=0){for(int i=0;i<n&&i<30;i++){
      JsonObject o=a.add<JsonObject>();o["ssid"]=WiFi.SSID(i);o["rssi"]=WiFi.RSSI(i);
    }}WiFi.scanDelete();jsonReply(d);
  });
  server.on("/api/wifi",HTTP_POST,saveWifi);
  server.on("/api/location",HTTP_POST,saveLocation);
  server.on("/api/display",HTTP_POST,saveDisplay);
  server.onNotFound([](){server.send(404,"text/plain","Page not found");});
  server.begin();
}
void setup(){
  Serial.begin(115200);delay(250);
  guard=xSemaphoreCreateMutex();loadPrefs();
  SPI.begin(18,19,23,-1);
  pinMode(CLK_CS,OUTPUT);pinMode(HOL_CS,OUTPUT);
  digitalWrite(CLK_CS,HIGH);digitalWrite(HOL_CS,HIGH);
  clockTft.begin(27000000);holidayTft.begin(27000000);
  clockTft.setRotation(0);holidayTft.setRotation(0);
  clockTft.fillScreen(BLACK);holidayTft.fillScreen(BLACK);
  center(clockTft,"FestiveOrb",94,2,GOLD);center(holidayTft,"HOLIDAY CLOCK",94,2,GOLD);
  startAP();connectHome();initWeb();
  configTime(0,0,"pool.ntp.org","time.google.com");
  xTaskCreatePinnedToCore(timezoneWorker,"timezone",10240,nullptr,1,nullptr,0);
}
void loop(){
  server.handleClient();
  const uint32_t now=millis();
  static uint32_t prevClockPoll=0,prevRight=0,prevWifi=0,reconnectAt=0;
  static int64_t lastMinute=-1;static bool ipShown=false;
  static int previousMode=-1,previousId=-1;static int32_t previousDate=-1;
  Settings c=snapshot();time_t utc=time(nullptr);
  CalendarDate today=utc>1700000000?localDate(utc,c):CalendarDate{2026,1,1};
  HolidayPick chosen=nextHoliday(today,c,c.autoHoliday?0:1);
  int theme=chosen.id>=0?holidayTheme(chosen.id):4;
  if(now-prevClockPoll>=1000){
    prevClockPoll=now;
    int64_t minute=utc>1700000000?((int64_t)utc+c.utcOffset)/60:-1;
    bool showIp=WiFi.status()==WL_CONNECTED&&(now<30000UL||!c.locationSet);
    if(c.showSeconds||minute!=lastMinute||showIp!=ipShown||refreshClock){
      lastMinute=minute;ipShown=showIp;refreshClock=false;
      renderClock(c,theme);
    }
  }
  int mode=c.view==4?(int)((now/((uint32_t)c.rotateSeconds*1000UL))%4):c.view;
  int32_t dnum=daysFromCivil(today.year,today.month,today.day);
  // A four-second illustration refresh provides subtle sparkle without full-frame flashing.
  uint32_t minimum=mode==0||mode==1?30000UL:60000UL;
  if(refreshHoliday||mode!=previousMode||chosen.id!=previousId||dnum!=previousDate||now-prevRight>=minimum){
    previousMode=mode;previousId=chosen.id;previousDate=dnum;prevRight=now;
    refreshHoliday=false;
    if(utc<=1700000000){rightFrame(0x6EFB,0x2452);center(holidayTft,"SYNCING TIME",106,2,WHITE);}
    else renderRight(c,today);
  }
  if(now-prevWifi>=5000){
    prevWifi=now;
    bool connected=WiFi.status()==WL_CONNECTED;
    if(!connected){
      if(!reconnectAt||now-reconnectAt>20000UL){WiFi.reconnect();reconnectAt=now;}
      if(!apActive)startAP();
    }else{
      if(!everConnected){everConnected=true;refreshClock=true;needTimezone=true;
        Serial.printf("[WiFi] Home IP %s\n",WiFi.localIP().toString().c_str());}
      reconnectAt=0;
      if(apActive && c.locationSet && now-apStart>AP_GRACE){
        WiFi.softAPdisconnect(true);WiFi.mode(WIFI_STA);apActive=false;
      }
    }
  }
  delay(5);
}
