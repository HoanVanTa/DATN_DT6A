#line 1 "D:\\hoan datn\\AC_Chat_Local\\firmware\\ESP32_Link_Test\\ESP32_Link_Test.ino"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include "private_config.h"

WebServer server(8080);
String bootId, lastId, lastBody, lastReply;
uint32_t count = 0, ledUntil = 0;
bool started = false;
constexpr int kLed = 7;

#line 13 "D:\\hoan datn\\AC_Chat_Local\\firmware\\ESP32_Link_Test\\ESP32_Link_Test.ino"
void reply(int code, JsonDocument &doc);
#line 18 "D:\\hoan datn\\AC_Chat_Local\\firmware\\ESP32_Link_Test\\ESP32_Link_Test.ino"
bool auth();
#line 22 "D:\\hoan datn\\AC_Chat_Local\\firmware\\ESP32_Link_Test\\ESP32_Link_Test.ino"
void state(JsonDocument &d);
#line 29 "D:\\hoan datn\\AC_Chat_Local\\firmware\\ESP32_Link_Test\\ESP32_Link_Test.ino"
void setup();
#line 65 "D:\\hoan datn\\AC_Chat_Local\\firmware\\ESP32_Link_Test\\ESP32_Link_Test.ino"
void loop();
#line 13 "D:\\hoan datn\\AC_Chat_Local\\firmware\\ESP32_Link_Test\\ESP32_Link_Test.ino"
void reply(int code, JsonDocument &doc) {
  String data; serializeJson(doc,data);
  server.sendHeader("Cache-Control","no-store");
  server.send(code,"application/json; charset=utf-8",data);
}
bool auth() {
  if(server.header("X-AC-Key")==TEST_KEY) return true;
  JsonDocument d;d["message"]="Wrong API key";reply(401,d);return false;
}
void state(JsonDocument &d) {
  d["firmware"]="ac-chat-link-test-1";d["boot_id"]=bootId;
  d["uptime_ms"]=millis();d["test_count"]=count;
  d["capabilities"]["link_test"]=true;
  d["state"]["power"]=nullptr;d["state"]["temperature"]=nullptr;
  d["state"]["profile"]="link_test";d["state"]["paired"]=false;
}
void setup() {
  Serial.begin(115200);pinMode(kLed,OUTPUT);digitalWrite(kLed,LOW);
  bootId=String(esp_random(),HEX)+String(esp_random(),HEX);
  WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(true);WiFi.setSleep(false);
  WiFi.begin(TEST_SSID,TEST_PASSWORD);
  const char *headers[]={"X-AC-Key"};server.collectHeaders(headers,1);
  server.on("/api/status",HTTP_GET,[]{if(!auth())return;JsonDocument d;state(d);reply(200,d);});
  server.on("/api/command",HTTP_POST,[]{
    if(!auth())return;
    String body=server.arg("plain");JsonDocument d;
    if(body.length()>512 || deserializeJson(d,body) || !d.is<JsonObject>()) {
      JsonDocument e;e["message"]="Invalid JSON";return reply(400,e);
    }
    String id=d["request_id"]|"";
    if(!id.length() || id.length()>48 || String(d["boot_id"]|"")!=bootId) {
      JsonDocument e;e["message"]="Invalid session/id";return reply(409,e);
    }
    if(id==lastId) {
      if(body!=lastBody){JsonDocument e;e["message"]="ID reused";return reply(409,e);}
      server.send(200,"application/json",lastReply);return;
    }
    if(String(d["action"]|"")!="test") {
      JsonDocument e;e["message"]="Link-test firmware accepts TEST only";return reply(400,e);
    }
    digitalWrite(kLed,HIGH);ledUntil=millis()+2000;++count;
    int readback=digitalRead(kLed);
    Serial.printf("[LINK_TEST] received id=%s action=test; executed count=%lu GPIO%d=%d\n",id.c_str(),(unsigned long)count,kLed,readback);
    JsonDocument r;state(r);
    r["request_id"]=id;r["ok"]=(readback==HIGH);r["status"]="tested";
    r["received"]=true;r["executed"]=(readback==HIGH);
    r["gpio"]=kLed;r["gpio_readback"]=readback;r["ir_sent"]=false;
    lastId=id;lastBody=body;serializeJson(r,lastReply);
    reply(200,r);
  });
  Serial.println("[LINK_TEST] boot; Wi-Fi connecting");
}
void loop() {
  if(ledUntil && (int32_t)(millis()-ledUntil)>=0){digitalWrite(kLed,LOW);ledUntil=0;Serial.println("[LINK_TEST] GPIO7=0 after test");}
  if(WiFi.status()==WL_CONNECTED && WiFi.localIP()!=IPAddress(0,0,0,0)) {
    if(!started){server.begin();started=true;Serial.printf("[LINK_TEST] API http://%s:8080\n",WiFi.localIP().toString().c_str());}
    server.handleClient();
  }
  delay(2);
}

