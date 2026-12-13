#include "../src/home_assistant.h"
#include <cassert>
#include <iostream>
#include <limits>
uint32_t mockMillis = 0;
MockEsp ESP; MockWifi WiFi; MockMdns MDNS;
PubSubClient *PubSubClient::instance = nullptr;
int main() {
  MqttSettings cfg;
  assert(validMqttSettings(cfg));
  cfg.enabled=true;assert(!validMqttSettings(cfg));
  std::strcpy(cfg.host,"192.168.1.10");assert(validMqttSettings(cfg));
  cfg.port=0;assert(!validMqttSettings(cfg));cfg.port=1883;
  std::strcpy(cfg.host,"mqtt://bad-host");assert(!validMqttSettings(cfg));
  std::memset(cfg.host,'x',sizeof(cfg.host));assert(!validMqttSettings(cfg));
  std::strcpy(cfg.host,"broker.local");
  std::strcpy(cfg.username,"test-user");std::strcpy(cfg.password,"test-private-password");
  HomeAssistant ha;ha.begin("soil-monitor-test");
  auto &mqtt=*PubSubClient::instance;
  ha.tick(true);assert(mqtt.attempts==0);
  ha.settings=cfg;ha.reconfigure();
  ha.tick(false);assert(mqtt.attempts==0);
  mqtt.connectResult=false;ha.tick(true);assert(mqtt.attempts==1);
  mockMillis=29999;ha.tick(true);assert(mqtt.attempts==1);
  mockMillis=30000;mqtt.connectResult=true;ha.tick(true);assert(mqtt.attempts==2);
  assert(mqtt.willPayload=="offline" && mqtt.willTopic=="soil_monitor/soil-monitor-test/availability");
  assert(mqtt.subscribed.size()==6);
  assert(mqtt.published[0].payload.empty() && mqtt.published[0].retained);
  assert(mqtt.published[1].payload.empty() && mqtt.published[1].retained);
  unsigned configs=0;
  for(const auto &p:mqtt.published) {
    assert(p.payload.find("test-private-password")==String::npos);
    if(p.topic.find("/config")!=String::npos){++configs;assert(p.retained);std::cout<<p.payload<<"\n";}
  }
  assert(configs==18);
  assert(ha.statusJson().find("test-private-password")==String::npos);
  assert(ha.publishState(2800,41.3f,3822,false,"moisture_okay",false,true,-55,100));
  assert(!mqtt.published[mqtt.published.size()-2].retained);
  assert(mqtt.published.back().payload=="online");
  std::cout<<mqtt.published[mqtt.published.size()-2].payload<<"\n";
  unsigned before=mqtt.published.size();
  assert(!ha.publishState(2800,41.3f,3822,false,"moisture_okay",false,true,-55,100));
  assert(mqtt.published.size()==before);
  mqtt.receive("soil_monitor/soil-monitor-test/mode/set","watering");assert(ha.takeMode()==1);assert(ha.takeMode()==-1);
  mqtt.receive("soil_monitor/soil-monitor-test/mode/set","monitor");assert(ha.takeMode()==0);
  mqtt.receive("soil_monitor/soil-monitor-test/mode/set","wateringgarbage");assert(ha.takeMode()==-1);
  mqtt.receive("soil_monitor/soil-monitor-test/sample/set","PRESS");assert(ha.takeSample());assert(!ha.takeSample());
  mqtt.receive("homeassistant/status","online");ha.tick(true);
  assert(ha.publishState(0,0,0,false,"check_sensor",false,false,-55,101));
  std::cout<<mqtt.published[mqtt.published.size()-2].payload<<"\n";
  assert(mqtt.published[mqtt.published.size()-2].payload.find("\"moisture\":null")!=String::npos);
  assert(mqtt.published[mqtt.published.size()-2].payload.find("\"battery_voltage\":null")!=String::npos);
  ha.changed();mqtt.publishResult=false;
  assert(!ha.publishState(2800,40,3800,false,"moisture_okay",false,true,-55,102));
  mqtt.publishResult=true;
  assert(ha.publishState(2800,40,3800,false,"moisture_okay",false,true,-55,102));
  // A successful socket write is not proof of broker receipt.
  assert(!ha.delivered());
  String lastPayload = mqtt.published[mqtt.published.size()-2].payload;
  mqtt.receive("soil_monitor/soil-monitor-test/state", "{invalid}");assert(!ha.delivered());
  mqtt.receive("soil_monitor/soil-monitor-test/state", lastPayload);assert(!ha.delivered());
  mqtt.receive("soil_monitor/soil-monitor-test/availability","online");assert(ha.delivered());
  mqtt.receive("soil_monitor/soil-monitor-test/calibration/set","dry=2650");
  assert(ha.calibrationCommand=="dry=2650");
  ha.setSleeping(true);
  mqtt.receive("soil_monitor/soil-monitor-test/calibration/set","save_calibration");
  assert(!ha.calibrationCommand.length());
  assert(!ha.delivered());
  assert(ha.publishState(2800,40,3800,false,"moisture_okay",false,true,-55,103));
  assert(mqtt.published.back().payload=="sleeping");
  mqtt.receive("soil_monitor/soil-monitor-test/mode/set","watering");assert(ha.takeMode()==-1);
  mqtt.receive("soil_monitor/soil-monitor-test/sample/set","PRESS");assert(!ha.takeSample());
  mqtt.receive("soil_monitor/soil-monitor-test/state",lastPayload);assert(!ha.delivered());
  mqtt.receive("soil_monitor/soil-monitor-test/state",mqtt.published[mqtt.published.size()-2].payload);assert(!ha.delivered());
  mqtt.receive("soil_monitor/soil-monitor-test/availability","sleeping");assert(ha.delivered());
  ha.stop(true);assert(mqtt.published.back().payload=="sleeping");assert(!mqtt.connected());
  ha.setSleeping(false);
  ha.reconfigure();ha.tick(true);ha.stop();assert(mqtt.published.back().payload=="offline");assert(!mqtt.connected());
  // Unsigned subtraction still bounds retries when millis wraps.
  mockMillis=std::numeric_limits<uint32_t>::max()-1000;ha.reconfigure();mqtt.connectResult=false;ha.tick(true);
  int attempts=mqtt.attempts;mockMillis=2000;ha.tick(true);assert(mqtt.attempts==attempts);
  mockMillis=30000;ha.tick(true);assert(mqtt.attempts==attempts+1);
}
