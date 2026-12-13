#pragma once
#include <PubSubClient.h>
#include "networking.h"
#include "battery.h"

struct MqttSettings {
  uint8_t version = 1;
  bool enabled = false;
  uint16_t port = 1883;
  char host[128] = {};
  char username[65] = {};
  char password[129] = {};
};
inline bool validMqttSettings(const MqttSettings &s) {
  if (s.version != 1 || !s.port) return false;
  if (!memchr(s.host, 0, sizeof(s.host)) || !memchr(s.username, 0, sizeof(s.username)) ||
      !memchr(s.password, 0, sizeof(s.password))) return false;
  if (s.enabled && !s.host[0]) return false;
  for (const char *p = s.host; *p; ++p)
    if (!( (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
           (*p >= '0' && *p <= '9') || *p == '.' || *p == '-')) return false;
  return true;
}

// All device data uses a device-specific topic. Credentials stay in Preferences.
// MQTT is local TCP (1883), not TLS; use only a trusted home LAN.
class HomeAssistant {
public:
  MqttSettings settings;
  uint16_t draftDry = 0, draftWet = 0;
  const char *calStatus = "Saved";
  String calibrationCommand;
  void resetDraft(uint16_t dry, uint16_t wet) {
    draftDry = dry; draftWet = wet;
    calibrationCommand = ""; calStatus = "Saved"; changed();
  }
  HomeAssistant() : client(socket) {}
  void begin(const String &hostname, uint32_t nonce = 0) {
    id = hostname;
    base = "soil_monitor/" + id;
    sessionNonce = nonce;
    client.setBufferSize(2048);
    client.setKeepAlive(30);
    client.setSocketTimeout(2);
    socket.setTimeout(2000);
    client.setCallback([this](char *topic, uint8_t *payload, unsigned length) {
      if (String(topic) == "homeassistant/status" && length == 6 && !memcmp(payload, "online", 6)) {
        discoveryPending = true;
      } else if (String(topic) == base + "/state") {
        // A matching broker echo confirms the publish reached the broker,
        // unlike a successful QoS-0 socket write alone. It is not an HA ack.
        if (pendingEcho.length() == length && length && !memcmp(payload, pendingEcho.c_str(), length)) {
          stateEchoConfirmed = true;
        }
      } else if (String(topic) == base + "/availability") {
        const char *expected = sleeping ? "sleeping" : "online";
        if (stateEchoConfirmed && length == strlen(expected) && !memcmp(payload, expected, length)) {
          deliveryConfirmed = true; pendingEcho = "";
        }
      } else if (!sleeping && String(topic) == base + "/mode/set") {
        if (length == 8 && !memcmp(payload, "watering", 8)) requestedMode = 1;
        else if (length == 7 && !memcmp(payload, "monitor", 7)) requestedMode = 0;
      } else if (!sleeping && String(topic) == base + "/sample/set" && length == 5 && !memcmp(payload, "PRESS", 5)) {
        sampleRequested = true;
      } else if (!sleeping && String(topic) == base + "/calibration/set" && length && length <= 20) {
        calibrationCommand = "";
        for (unsigned i = 0; i < length; ++i) calibrationCommand += char(payload[i]);
      }
    });
  }
  void reconfigure() {
    stop();
    client.setServer(settings.host, settings.port);
    attempted = false;
  }
  void stop(bool plannedSleep = false) {
    if (client.connected()) {
      if (!(plannedSleep && deliveryConfirmed)) client.publish((base + "/availability").c_str(), plannedSleep ? "sleeping" : "offline", true);
      client.disconnect();
      // Let the queued DISCONNECT/FIN leave the radio before Wi-Fi is disabled.
      // Otherwise the broker can emit the old session's Will on the next wake.
      if (plannedSleep) delay(250);
    }
    socket.stop();
    requestedMode = -1; sampleRequested = false;
    pendingEcho = "";
  }
  void tick(bool joined) {
    if (!settings.enabled || !joined) { if (client.connected()) stop(); return; }
    if (!client.connected()) {
      if (attempted && uint32_t(millis() - lastAttempt) < 30000) return;
      attempted = true; lastAttempt = millis();
      client.setServer(settings.host, settings.port);
      bool connected = client.connect(id.c_str(), settings.username[0] ? settings.username : nullptr,
                                      settings.username[0] ? settings.password : nullptr,
                                      (base + "/availability").c_str(), 1, true, "offline");
      if (!connected) return;
      // Commands are transient: clear any old retained commands before subscribing.
      client.publish((base + "/mode/set").c_str(), "", true);
      client.publish((base + "/sample/set").c_str(), "", true);
      client.publish((base + "/calibration/set").c_str(), "", true);
      client.subscribe((base + "/calibration/set").c_str());
      client.subscribe((base + "/mode/set").c_str());
      client.subscribe((base + "/sample/set").c_str());
      client.subscribe("homeassistant/status");
      client.subscribe((base + "/state").c_str());
      client.subscribe((base + "/availability").c_str());
      discoveryPending = true; dirty = true;
    }
    client.loop();
    if (discoveryPending) {
      if (discover()) { discoveryPending = false; dirty = true; }
    }
  }
  int takeMode() { int result = requestedMode; requestedMode = -1; return result; }
  bool takeSample() { bool result = sampleRequested; sampleRequested = false; return result; }
  void changed() { dirty = true; deliveryConfirmed = false; stateEchoConfirmed = false; }
  void setSleeping(bool value) { sleeping = value; calibrationCommand = ""; requestedMode = -1; sampleRequested = false; changed(); }
  bool delivered() const { return deliveryConfirmed; }
  bool publishState(uint16_t raw, float moisture, uint16_t batteryMv, bool watering,
                    const char *advice, bool needsWater, bool soilValid, int rssi, uint32_t sequence) {
    if (!client.connected() || discoveryPending || !dirty) return false;
    stateEchoConfirmed = false;
    deliveryConfirmed = false;
    String s = "{\"raw\":" + String(raw) + ",\"moisture\":" + (soilValid ? String(moisture, 1) : String("null"));
    s += ",\"battery_voltage\":" + (validBatteryMv(batteryMv) ? String(batteryMv / 1000.0f, 3) : String("null"));
    s += ",\"battery_percent\":" + (validBatteryMv(batteryMv) ? String(batteryPercent(batteryMv), 0) : String("null"));
    s += ",\"mode\":\"" + String(watering ? "watering" : "monitor") + "\",\"advice\":" + jsonQuote(advice);
    s += ",\"needs_water\":" + String(needsWater ? "true" : "false");
    s += ",\"soil_valid\":" + String(soilValid ? "true" : "false") + ",\"rssi\":" + String(rssi);
    s += ",\"draft_dry\":" + String(draftDry) + ",\"draft_wet\":" + String(draftWet);
    s += ",\"calibration_status\":" + jsonQuote(calStatus);
    s += ",\"sequence\":" + String(sequence);
    s += ",\"session\":" + String(sessionNonce) + ",\"transmission\":" + String(++transmissions) + "}";
    // Non-retained readings prevent an old sample being presented as fresh on HA restart.
    if (!client.publish((base + "/state").c_str(), s.c_str(), false)) return false;
    pendingEcho = s;
    if (!client.publish((base + "/availability").c_str(), sleeping ? "sleeping" : "online", true)) return false;
    dirty = false;
    return true;
  }
  String statusJson() {
    String s = "{\"enabled\":" + String(settings.enabled ? "true" : "false");
    s += ",\"host\":" + jsonQuote(settings.host) + ",\"port\":" + String(settings.port);
    s += ",\"username\":" + jsonQuote(settings.username) + ",\"passwordSaved\":" + String(settings.password[0] ? "true" : "false");
    s += ",\"connected\":" + String(client.connected() ? "true" : "false");
    s += ",\"state\":" + String(client.state()) + ",\"deviceId\":" + jsonQuote(id) + "}";
    return s;
  }
private:
  WiFiClient socket;
  PubSubClient client;
  String id, base;
  bool attempted = false, discoveryPending = false, dirty = true, sampleRequested = false;
  bool sleeping = false, deliveryConfirmed = false, stateEchoConfirmed = false;
  String pendingEcho;
  uint32_t sessionNonce = 0, transmissions = 0;
  int requestedMode = -1;
  uint32_t lastAttempt = 0;
  bool entity(const char *domain, const char *key, const char *name, const String &options) {
    String stateTopic = base + "/state";
    String s = "{\"name\":" + jsonQuote(name) + ",\"unique_id\":" + jsonQuote(id + "_" + key);
    s += ",\"state_topic\":" + jsonQuote(stateTopic) + ",\"availability_topic\":" + jsonQuote(base + "/availability");
    if (String(domain) == "select" || String(domain) == "number") s += ",\"availability_template\":\"{{ 'online' if value == 'online' else 'offline' }}\"";
    else s += ",\"availability_template\":\"{{ 'online' if value in ['online','sleeping'] else 'offline' }}\"";
    s += ",\"device\":{\"identifiers\":[" + jsonQuote(id) + "],\"name\":\"Soil Monitor\",\"manufacturer\":\"Seeed Studio\",\"model\":\"XIAO ESP32C3 soil monitor\",\"sw_version\":\"home-assistant-3\",\"configuration_url\":" + jsonQuote("http://" + WiFi.localIP().toString()) + "}";
    s += options + "}";
    return client.publish((String("homeassistant/") + domain + "/" + id + "/" + key + "/config").c_str(), s.c_str(), true);
  }
  bool sensor(const char *key, const char *name, const char *extra = "") {
    return entity("sensor", key, name, String(",\"value_template\":\"{{ value_json.") + key + " }}\",\"expire_after\":3600" + extra);
  }
  bool discover() {
    bool ok = sensor("moisture", "Relative moisture", ",\"unit_of_measurement\":\"%\",\"state_class\":\"measurement\",\"icon\":\"mdi:water-percent\"");
    ok = sensor("raw", "Soil raw", ",\"state_class\":\"measurement\",\"entity_category\":\"diagnostic\"") && ok;
    ok = sensor("battery_voltage", "Battery voltage", ",\"device_class\":\"voltage\",\"unit_of_measurement\":\"V\",\"state_class\":\"measurement\",\"suggested_display_precision\":2") && ok;
    ok = sensor("battery_percent", "Estimated battery charge", ",\"device_class\":\"battery\",\"unit_of_measurement\":\"%\",\"state_class\":\"measurement\"") && ok;
    ok = sensor("rssi", "Wi-Fi signal", ",\"device_class\":\"signal_strength\",\"unit_of_measurement\":\"dBm\",\"state_class\":\"measurement\",\"entity_category\":\"diagnostic\"") && ok;
    ok = entity("sensor", "advice", "Watering guidance",
      ",\"value_template\":\"{{ {'moisture_okay':'Moisture looks good','water_soon':'Water soon','confirm_dry':'Checking moisture','water_needed':'Water your plant','check_sensor':'Check the probe'}.get(value_json.advice, 'Checking moisture') }}\",\"expire_after\":3600,\"icon\":\"mdi:flower\"") && ok;
    ok = entity("binary_sensor", "needs_water", "Water needed", ",\"value_template\":\"{{ 'ON' if value_json.needs_water else 'OFF' }}\",\"expire_after\":3600,\"icon\":\"mdi:watering-can\"") && ok;
    ok = entity("binary_sensor", "soil_valid", "Probe valid", ",\"value_template\":\"{{ 'ON' if value_json.soil_valid else 'OFF' }}\",\"expire_after\":3600,\"entity_category\":\"diagnostic\"") && ok;
    ok = entity("select", "sampling_mode", "Sampling mode", ",\"value_template\":\"{{ value_json.mode }}\",\"command_topic\":" + jsonQuote(base + "/mode/set") + ",\"options\":[\"monitor\",\"watering\"],\"retain\":false") && ok;
    ok = sensor("calibration_status", "Calibration status") && ok;
    for (const char *side : {"dry", "wet"}) {
      String key = String("draft_") + side;
      ok = entity("number", key.c_str(), key == "draft_dry" ? "Dry reference" : "Wet reference",
        ",\"min\":0,\"max\":4095,\"step\":1,\"mode\":\"box\",\"entity_category\":\"config\",\"retain\":false,\"command_topic\":" +
        jsonQuote(base + "/calibration/set") + ",\"command_template\":\"" + side +
        "={{ value | int }}\",\"value_template\":\"{{ value_json." + key + " }}\"") && ok;
    }
    auto action = [&](const char *key, const char *name) {
      String config = "{\"name\":" + jsonQuote(name) + ",\"unique_id\":" + jsonQuote(id + "_" + key) +
        ",\"command_topic\":" + jsonQuote(base + "/calibration/set") + ",\"availability_topic\":" + jsonQuote(base + "/availability") +
        ",\"availability_template\":\"{{ 'online' if value == 'online' else 'offline' }}\",\"payload_press\":" + jsonQuote(key) +
        ",\"retain\":false,\"entity_category\":\"config\",\"device\":{\"identifiers\":[" + jsonQuote(id) + "]}}";
      return client.publish(("homeassistant/button/" + id + "/" + key + "/config").c_str(), config.c_str(), true);
    };
    ok = action("capture_dry", "Capture dry") && ok;
    ok = action("capture_wet", "Capture wet") && ok;
    ok = action("save_calibration", "Save calibration") && ok;
    ok = action("discard_changes", "Discard changes") && ok;
    // Buttons have no state_topic; construct the button separately below.
    String button = "{\"name\":\"Sample now\",\"unique_id\":" + jsonQuote(id + "_sample_now") +
      ",\"command_topic\":" + jsonQuote(base + "/sample/set") + ",\"availability_topic\":" + jsonQuote(base + "/availability") +
      ",\"availability_template\":\"{{ 'online' if value == 'online' else 'offline' }}\",\"payload_press\":\"PRESS\",\"retain\":false,\"device\":{\"identifiers\":[" + jsonQuote(id) + "]}}";
    ok = client.publish(("homeassistant/button/" + id + "/sample_now/config").c_str(), button.c_str(), true) && ok;
    String activity = "{\"name\":\"Device status\",\"unique_id\":" + jsonQuote(id + "_device_status") +
      ",\"state_topic\":" + jsonQuote(base + "/availability") +
      ",\"value_template\":\"{{ {'online':'Awake','sleeping':'Sleeping','offline':'Offline'}.get(value,'Offline') }}\",\"icon\":\"mdi:power-sleep\",\"device\":{\"identifiers\":[" + jsonQuote(id) + "]}}";
    ok = client.publish(("homeassistant/sensor/" + id + "/device_status/config").c_str(), activity.c_str(), true) && ok;
    return ok;
  }
};
