#pragma once
#include "WiFi.h"
#include <functional>
#include <vector>
struct MockPublish { String topic, payload; bool retained; };
class PubSubClient {
public:
 static PubSubClient *instance;
 bool connectedValue = false, connectResult = true, publishResult = true;
 int attempts = 0;
 std::vector<MockPublish> published;
 std::vector<String> subscribed;
 String host, user, password, willTopic, willPayload;
 std::function<void(char *, uint8_t *, unsigned)> callback;
 explicit PubSubClient(WiFiClient &) {instance=this;}
 bool setBufferSize(unsigned){return true;}
 void setKeepAlive(unsigned){}
 void setSocketTimeout(unsigned){}
 void setCallback(std::function<void(char *, uint8_t *, unsigned)> cb){callback=cb;}
 void setServer(const char *h,unsigned){host=h;}
 bool connected(){return connectedValue;}
 int state(){return connectedValue?0:-2;}
 bool connect(const char *,const char *u,const char *p,const char *w,unsigned,bool,const char *v){
   ++attempts;user=u?u:"";password=p?p:"";willTopic=w;willPayload=v;return connectedValue=connectResult;
 }
 bool publish(const char *t,const char *v,bool r){published.push_back({t,v,r});return publishResult;}
 bool subscribe(const char *t){subscribed.push_back(t);return true;}
 void disconnect(){connectedValue=false;}
 bool loop(){return connectedValue;}
 void receive(const String &topic,const String &value){String t=topic,v=value;callback(&t[0],reinterpret_cast<uint8_t *>(&v[0]),v.size());}
};
