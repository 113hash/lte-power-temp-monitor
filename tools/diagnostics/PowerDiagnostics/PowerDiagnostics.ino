// PowerDiagnostics (Claude, 20.12.2026).
// Changes: compiles on ESP32 core 4.0.0 (RX/TX names clashed); GPIO21 used as modem SUPPLY switch per
// schematic (DIP "4G" must be OFF); phases 0-1 = modem fully unpowered instead of flight mode
// (board floor); new CSV /powerdiag_v11.csv and NVS namespace powerdiag11.
// Phases 1-7 are 3 h 20 min each (24 h in total, then phase 7 open end). DIP: 4G OFF, HUB OFF, CAM OFF.
#include <Arduino.h>
#include <Wire.h>
#include <SD_MMC.h>
#include <Preferences.h>
#include <DHT.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <driver/rtc_io.h>
#include <esp_task_wdt.h>

// GPIO21 is the modem SUPPLY switch on board (schematic: GPIO21 -> FDC6333C VBAT->VVBAT,
// PWRKEY auto-pressed when powered). Needs DIP '4G' OFF. HIGH = modem powered.
constexpr int M_RX=17, M_TX=18, MPWR=21;
constexpr uint32_t MAGIC=0x50443131, LOG_S=600, WORK_S=300;
constexpr int STOP_MV=3550;
constexpr char PATH[]="/powerdiag_v11.csv";
HardwareSerial lte(1);
DHT dht(3,DHT22);
OneWire ow(7);
DallasTemperature ds(&ow);
const uint8_t shortID[8]={0x28,0x8B,0x59,0x59,0x75,0x25,0x0B,0xE5};
const uint8_t longID[8] ={0x28,0x7B,0x74,0xFC,0x74,0x25,0x0B,0x00};
Preferences nv;
// Status: 0 = wait, 1 = active, 2 = done (latched until explicit NVS reset).
struct State {
  uint32_t magic,run,status,phase,seq,wakes,resets,errors,reason;
  uint32_t nextLog,nextSensor,nextPoll,nextRetry;
  uint32_t lastSleep,invalidGauge,sdErrors,modemErrors;
  uint64_t elapsedMs,awakeMs,sleepMs,atMs;
  bool modeOK,registered,mpwr;
};
RTC_DATA_ATTR State s{};
bool uartOpen=false, sdOpen=false, wd=false, gaugeOK=false;
uint32_t thisAtMs=0;
int headMv=0, vbMv=-1, socRaw=-1, rateRaw=-99999, verRaw=-1, vcRaw=-1;
int csq=-1, netReg=-1, smsCount=-1;
float air=NAN,rh=NAN,tShort=NAN,tLong=NAN;

void feed(){ if(wd) esp_task_wdt_reset(); }
void watchdog(){
  esp_task_wdt_config_t c{};
  c.timeout_ms=120000; c.idle_core_mask=0; c.trigger_panic=true;
  esp_err_t e=esp_task_wdt_reconfigure(&c);
  if(e==ESP_ERR_INVALID_STATE) e=esp_task_wdt_init(&c);
  if(e==ESP_OK){ e=esp_task_wdt_add(nullptr); wd=(e==ESP_OK || esp_task_wdt_status(nullptr)==ESP_OK); }
}
uint32_t age(){return (uint32_t)((s.elapsedMs+esp_timer_get_time()/1000)/1000);}
constexpr uint32_t PHASE_S=12000; // 3 h 20 min per phase, phases 1-7 end after 24 h
int phaseAt(uint32_t t){return t<1800?0:min(7,1+(int)((t-1800)/PHASE_S));}
uint32_t phaseEnd(int p){return p==0?1800:1800+p*PHASE_S;}
bool save(){
  if(!nv.begin("powerdiag11",false)) return false;
  bool ok=nv.putBytes("state",&s,sizeof(s))==sizeof(s); nv.end(); return ok;
}
void restore(){
  bool deep=esp_reset_reason()==ESP_RST_DEEPSLEEP;
  if(deep && s.magic==MAGIC){
    s.elapsedMs+=uint64_t(s.lastSleep)*1000; s.sleepMs+=uint64_t(s.lastSleep)*1000;
  }else{
    State x{}; bool valid=false;
    if(nv.begin("powerdiag11",true)){
      valid=nv.getBytesLength("state")==sizeof(x) && nv.getBytes("state",&x,sizeof(x))==sizeof(x) && x.magic==MAGIC;
      nv.end();
    }
    if(valid){s=x; s.resets++; s.modeOK=false; s.lastSleep=0;} // gap since checkpoint is unknown
    else {s={};s.magic=MAGIC;s.run=esp_random();s.phase=255;}
  }
  s.wakes++;
}
int regRead(uint8_t r){
  Wire.beginTransmission((uint8_t)0x36); Wire.write(r);
  if(Wire.endTransmission(true)!=0) return -1;
  delay(2);
  if(Wire.requestFrom((uint8_t)0x36,(size_t)2,true)!=2 || Wire.available()<2) return -1;
  int hi=Wire.read(),lo=Wire.read(); return (hi<<8)|lo;
}
void powerRead(){
  pinMode(2,INPUT);analogReadResolution(12);analogSetPinAttenuation(2,ADC_11db);
  analogReadMilliVolts(2); uint32_t sum=0;
  for(int i=0;i<16;i++){sum+=analogReadMilliVolts(2);delay(3);}
  headMv=(sum*2+8)/16;
  gaugeOK=false; vbMv=-1;
  for(int i=0;i<3;i++){
    if(Wire.begin(15,16,100000)){
      Wire.setTimeOut(50);
      verRaw=regRead(0x08);vcRaw=regRead(0x02);socRaw=regRead(0x04);int rate=regRead(0x16);
      rateRaw=rate<0?-99999:(int16_t)rate;
      int v=vcRaw<0?-1:(int)lroundf(vcRaw*0.078125f);
      bool repeat=vcRaw>=0 && vcRaw==socRaw && vcRaw==rate;
      gaugeOK=verRaw>=0 && (verRaw&0xfff0)==0x0010 && !repeat && v>=2500 && v<=5000;
      Wire.end(); if(gaugeOK){vbMv=v;break;}
    }else Wire.end();
    delay(50);feed();
  }
}
int supply(){ // 0 unknown, 1 mains, 2 battery
  if(!gaugeOK){return headMv>=4500?1:headMv<=4300?2:0;}
  int d=headMv-vbMv;
  return (headMv>=4400 && d>=320)?1:(headMv<4400 || d<=300)?2:0;
}
void openUART(){
  if(uartOpen)return;
  rtc_gpio_hold_dis((gpio_num_t)M_TX);rtc_gpio_deinit((gpio_num_t)M_TX);
  lte.begin(115200,SERIAL_8N1,M_RX,M_TX);uartOpen=true;
}
void parkUART(){
  if(uartOpen){lte.flush();lte.end();uartOpen=false;}
  pinMode(M_RX,INPUT);
  rtc_gpio_init((gpio_num_t)M_TX);rtc_gpio_set_direction((gpio_num_t)M_TX,RTC_GPIO_MODE_OUTPUT_ONLY);
  rtc_gpio_set_level((gpio_num_t)M_TX,1);rtc_gpio_hold_en((gpio_num_t)M_TX);
}
String at(const char *cmd,uint32_t timeout=1500){
  openUART();while(lte.available())lte.read();
  uint32_t t=millis();lte.print(cmd);lte.print('\r');String r; r.reserve(512);
  while(millis()-t<timeout){
    while(lte.available()){
      char c=lte.read();r+=c;
      // Retain a bounded tail, including final response even for long SMS lists.
      if(r.length()>4096)r.remove(0,1024);
    }
    if(r.endsWith("\r\nOK\r\n")||r.endsWith("\r\nERROR\r\n")||r.indexOf("+CME ERROR:")>=0||r.indexOf("+CMS ERROR:")>=0)break;
    delay(5);feed();
  }
  thisAtMs+=millis()-t; return r;
}
bool ok(const String &r){return r.endsWith("\r\nOK\r\n");}
// Modem supply via GPIO21, held through deep sleep (RTC hold). s.mpwr remembers the level.
void modemPower(bool on){
  rtc_gpio_hold_dis((gpio_num_t)MPWR);rtc_gpio_init((gpio_num_t)MPWR);
  rtc_gpio_set_direction((gpio_num_t)MPWR,RTC_GPIO_MODE_OUTPUT_ONLY);
  rtc_gpio_set_level((gpio_num_t)MPWR,on?1:0);rtc_gpio_hold_en((gpio_num_t)MPWR);
  s.mpwr=on;
}
bool wakeModem(){
  if(!s.mpwr){modemPower(true);}               // switch supply on; module boots by itself
  uint32_t t=millis();
  while(millis()-t<35000){if(ok(at("AT",1000)))return ok(at("AT+CSCLK=0"));feed();}
  return false;
}
bool network(){
  String r=at("AT+CEREG?");int i=r.indexOf("+CEREG:");int c=i<0?-1:r.indexOf(',',i);
  netReg=c<0?-1:r.substring(c+1).toInt();
  r=at("AT+CSQ");i=r.indexOf("+CSQ:");csq=i<0?-1:r.substring(i+5).toInt();
  return netReg==1||netReg==5;
}
bool sleepMode(bool sleep){return ok(at(sleep?"AT+CSCLK=2":"AT+CSCLK=0"));}
bool configureModem(int p){
  if(p<=1){ // phases 0-1 = modem fully unpowered (board floor)
    if(s.mpwr && ok(at("AT",800))){at("AT+CPOF",3000);delay(3000);}
    parkUART();modemPower(false);s.registered=false;return true;
  }
  if(!wakeModem()){parkUART();return false;}
  bool flight=false;bool a=ok(at("AT+CFUN=1",5000));
  String q=at("AT+CFUN?");a=a && q.indexOf(flight?"+CFUN: 4":"+CFUN: 1")>=0;
  s.registered=false;
  if(!flight){
    uint32_t t=millis();
    do {s.registered=network();if(s.registered)break;delay(1000);feed();}while(millis()-t<30000);
  }
  bool b=sleepMode(p!=3);parkUART();return a&&b&&(flight||s.registered);
}
void pollSMS(){
  bool a=wakeModem();
  if(a){
    s.registered=network();
    a=s.registered && ok(at("AT+CMGF=1")) && ok(at("AT+CPMS=\"SM\",\"SM\",\"SM\""));
    if(a){
      // Non-destructive list mode (if supported); never log message bodies or execute commands.
      String r=at("AT+CMGL=\"ALL\",1",5000);a=ok(r);
      // Count only if response fits retained buffer. Use -1 otherwise.
      smsCount=-1; // deliberately not inferred from a potentially truncated SMS response
    }
    bool b=sleepMode(true);s.modeOK=s.modeOK&&b;
    if(!b)s.nextRetry=age()+LOG_S;
  }
  if(!a){s.modemErrors++;s.errors++; if(!s.registered){s.modeOK=false;s.nextRetry=age()+LOG_S;}}
  parkUART();
}
void temperatures(){
  dht.begin();ds.begin();ds.setResolution(12);delay(2100);feed();
  air=dht.readTemperature();rh=dht.readHumidity();ds.requestTemperatures();
  tShort=ds.getTempC(shortID);tLong=ds.getTempC(longID);
  if(tShort==85||tShort<-55||tShort>125)tShort=NAN;
  if(tLong==85||tLong<-55||tLong>125)tLong=NAN;
}
bool mountSD(){
  if(sdOpen)return true;
  SD_MMC.setPins(5,4,6);sdOpen=SD_MMC.begin("/sdcard",true,false)&&SD_MMC.cardType()!=CARD_NONE;
  if(!sdOpen){SD_MMC.end();s.sdErrors++;s.errors++;}return sdOpen;
}
void closeSD(){if(sdOpen){SD_MMC.end();sdOpen=false;}}
bool logRow(const char *event,int p,int src){
  if(!mountSD())return false;
  File f=SD_MMC.open(PATH,FILE_APPEND);if(!f){s.sdErrors++;s.errors++;return false;}
  if(f.size()==0)f.println("run,seq,event,phase,elapsed_s,header_mv,vbat_mv,version_raw,vcell_raw,soc_raw,rate_raw,gauge_ok,supply,mode_ok,registered,cereg,csq,sms_count,air_c,rh_pct,short_c,long_c,wakes,resets,awake_ms_prior,sleep_ms,at_ms_total,at_ms_this_wake,sd_errors,modem_errors,reset_reason,wakeup_cause,status,stop_reason");
  char line[512];
  int n=snprintf(line,sizeof(line),"%lu,%lu,%s,%d,%lu,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.2f,%.2f,%.2f,%.2f,%lu,%lu,%llu,%llu,%llu,%lu,%lu,%lu,%d,%d,%lu,%lu\n",
    (unsigned long)s.run,(unsigned long)++s.seq,event,p,(unsigned long)age(),headMv,vbMv,verRaw,vcRaw,socRaw,rateRaw,gaugeOK,src,s.modeOK,s.registered,netReg,csq,smsCount,air,rh,tShort,tLong,
    (unsigned long)s.wakes,(unsigned long)s.resets,(unsigned long long)s.awakeMs,(unsigned long long)s.sleepMs,(unsigned long long)(s.atMs+thisAtMs),(unsigned long)thisAtMs,(unsigned long)s.sdErrors,(unsigned long)s.modemErrors,(int)esp_reset_reason(),(int)esp_sleep_get_wakeup_causes(),(unsigned long)s.status,(unsigned long)s.reason);
  bool a=n>0 && n<(int)sizeof(line) && f.write((const uint8_t*)line,n)==(size_t)n;
  f.flush();f.close();if(!a){s.sdErrors++;s.errors++;}return a;
}
void nap(uint32_t seconds,bool checkpoint){
  closeSD();feed();
  s.atMs+=thisAtMs;
  uint64_t awake=esp_timer_get_time()/1000;
  if(s.status==1){s.elapsedMs+=awake;s.awakeMs+=awake;}
  s.lastSleep=seconds;
  if(checkpoint && !save()){s.errors++;Serial.println("NVS checkpoint failed");}
  Serial.flush();esp_sleep_enable_timer_wakeup(uint64_t(seconds)*1000000ULL);esp_deep_sleep_start();
}
void stopTest(uint32_t reason,int src){
  s.status=2;s.reason=reason;
  // Finalize diagnostics: no modem shutdown/restart loop; request flight + sleep.
  s.modeOK=configureModem(1);if(!s.modeOK){s.modemErrors++;s.errors++;}
  logRow("STOP",s.phase,src);nap(1800,true);
}
void setup(){
  Serial.begin(115200);watchdog();restore();powerRead();int src=supply();
  if(s.status==2){ // do not run the discharge test again after completion
    if(!s.modeOK && src==1){s.modeOK=configureModem(1);if(!s.modeOK)s.modemErrors++;}
    nap(1800,false);return;
  }
  if(s.status==0){
    if(src!=2){nap(30,false);return;}
    s.status=1;s.elapsedMs=0;s.awakeMs=0;s.sleepMs=0;s.lastSleep=0;s.phase=255;
    s.nextLog=0;s.nextSensor=0;s.nextPoll=0;s.nextRetry=0;
    logRow("START",-1,src);
  }
  if(src==1){delay(2000);powerRead();src=supply();if(src==1)stopTest(1,src);}
  if(gaugeOK && vbMv<=STOP_MV){delay(2000);powerRead();src=supply();if(gaugeOK&&vbMv<=STOP_MV&&src!=1)stopTest(2,src);}
  s.invalidGauge=gaugeOK?0:s.invalidGauge+1;
  if(s.invalidGauge>=3)stopTest(3,src);
  uint32_t t=age();int p=phaseAt(t);bool change=s.phase!=(uint32_t)p;
  bool logDue=t>=s.nextLog;bool openEnd=p==7&&t>=phaseEnd(7);
  if(change){
    if(s.phase!=255)logRow("PHASE_END",s.phase,src);
    s.phase=p;s.modeOK=false;s.nextRetry=0;s.nextSensor=t;s.nextPoll=t;
  }
  if(!s.modeOK && t>=s.nextRetry){
    s.modeOK=configureModem(p);s.nextRetry=t+LOG_S;
    if(!s.modeOK){s.modemErrors++;s.errors++;}
  }
  if(p>=5 && t>=s.nextSensor){temperatures();s.nextSensor=t+WORK_S;}
  if(p>=6 && t>=s.nextPoll){pollSMS();s.nextPoll=t+WORK_S;}
  if(p==7){ // approximate extra initialization at every wake
    mountSD();openUART();parkUART();
  }
  if(change || logDue || (s.resets>0 && esp_reset_reason()!=ESP_RST_DEEPSLEEP)){
    const char *event=change?"PHASE_START":openEnd?"OPEN_END":"SAMPLE";
    logRow(event,p,src);s.nextLog=(t/LOG_S+1)*LOG_S;
  }
  if(p<7 && age()>=phaseEnd(p)){nap(1,true);return;}
  uint32_t now=age(), period=p<=3?LOG_S:60;
  uint32_t due=(now/period+1)*period;
  if(p<7)due=min(due,phaseEnd(p));
  // Phase progression is based on accumulated scheduled sleep + measured wake time.
  nap(due>now?due-now:1,change||logDue);
}
void loop(){} // all work in setup, then deep sleep
