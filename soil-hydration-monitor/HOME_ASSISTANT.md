# Home Assistant firmware

The `home-assistant` branch adds local MQTT discovery to the existing firmware.
`main` retains the standalone release. This is custom Arduino firmware, not an
ESPHome build; ESPHome Device Builder and its API encryption key are not needed.

## Connect

1. Set up an MQTT broker and add the MQTT integration in Home Assistant. Home
   Assistant OS can install Mosquitto through its app store. A Home Assistant
   Container installation needs a separate broker container or server.
2. Create dedicated MQTT logins for the monitor and Home Assistant. Do not use an
   administrator's Home Assistant account password as the device credential.
3. In the monitor's existing dashboard, open **Wi-Fi & status LED**. Select
   **Join Wi-Fi**, enter a 2.4 GHz network and its password, and save. Use the
   joined IP shown there to open the dashboard from your normal network.
4. Open **Home Assistant** in the monitor dashboard. Enable the connection,
   enter the broker's hostname/IP, port (normally 1883), MQTT username and
   password, and save. Passwords stay in device Preferences and are not returned
   by its status API. A blank password retains the saved password only for the
   same host, port, and username; use the explicit checkbox to clear it.
5. Under Home Assistant **Settings > Devices & services > MQTT**, find
   **Soil Monitor**. Assign an area and add its entities to a dashboard.

Join mode disables the device hotspot two minutes after a successful router
connection. It restores the recovery hotspot if the home network is lost.
Anyone with access to the trusted local device network can view the HTTP
dashboard and operate its controls. MQTT is authenticated, unencrypted TCP;
this version does not support MQTT TLS. Keep it on a trusted LAN, with no
internet port forwarding. Network/client isolation can prevent HA access.

## Entities and behavior

- Relative moisture, raw probe reading, battery voltage, estimated battery
  charge, Wi-Fi signal, watering guidance, water-needed status, and probe-valid
  status.
- A **Sampling mode** select accepts `monitor` or `watering`; a **Sample now**
  button takes an immediate sample. Portal changes and the ten-minute watering
  timeout update the HA mode too. Mode defaults to Monitor after a reboot.
- With MQTT enabled, Monitor samples every 60 seconds. Watering samples every
  five seconds and returns to Monitor after ten minutes. With MQTT disabled,
  the original 15-minute awake-monitor interval applies.
- The device stays awake for live control unless its physical button is held
  for two seconds and released. Deep sleep deliberately disconnects MQTT,
  turns off Wi-Fi/LED, and retains the original 15-minute local logging cycle.
  Press the button to wake it for Home Assistant again. There is no remote
  wake while sleeping, and timer wakes do not transmit data.
- This branch is intended for continuous USB power. The existing board manages
  battery charging; voltage-derived charge is still an estimate, not a charger
  status detector. Continuous Wi-Fi consumes more battery than deep sleep.
- Numeric sensors are marked as measurements for HA history/statistics.
  Discovery is retained; measurements are not retained. A fresh payload is
  published after broker reconnection or HA's `homeassistant/status=online`
  birth message. Sensors expire after 180 seconds without an update. The
  broker's Last Will marks the device unavailable after an unexpected loss;
  intentional sleep/disconnect publishes offline first. Keep MQTT discovery
  enabled with the default `homeassistant` prefix and default birth topic.
- Commands are non-retained. Old retained command topics are cleared before
  subscribing after a reconnect; do not publish retained commands yourself.
  Reconnect attempts are limited to one every 30 seconds. TCP/DNS or MQTT
  failures may briefly delay the main loop while connecting.
- Alert logic and calibration are unchanged. Relative moisture is a
  plant-calibrated scale, not volumetric soil-water content. A displaced probe
  may still look like dry soil. Invalid input is reported rather than made into
  a valid moisture or battery measurement.

## Existing history

The partition layout, Preferences namespace, calibration keys, 16-byte record
format, and CSV columns are unchanged. Upload only firmware, never an erase or
filesystem image. Existing on-device history remains available through CSV;
HA records newly received samples and does not import old CSV automatically.
Its recorder retention is configured separately from the device log.

The existing rotating files still hold roughly 4096–8192 samples. Minute-by-minute
recording uses that capacity in roughly 2.8–5.7 days; watering shortens it. Export
CSV for permanent archives. The existing phone-supplied clock behavior remains:
open the dashboard after a full power loss to anchor the new session's CSV time.
Home Assistant timestamps incoming data independently.

## Optional USB provisioning

`tools/provision.py` can provision either or both connections without printing
credentials. Use PlatformIO's Python, which includes pyserial. Create an ignored
`connection.local.json` containing `wifi` (`ssid`, `password`) and/or `mqtt`
(`host`, `port`, `username`, `password`) objects. Do not commit that file.

```sh
~/.platformio/penv/bin/python tools/provision.py \
  --port /dev/cu.usbmodem2101 --config connection.local.json
```

The device must be awake on USB. Wi-Fi provisioning selects Join mode. Raw USB
commands use tab-separated fields, `W` for Wi-Fi and `M` for MQTT; passwords are
not echoed. The script rejects control characters and checks device confirmation.
Sending `?` alone still prints diagnostics, including the recovery hotspot
password, so keep full serial logs private.

## Build and validation

```sh
pio run
pio run -t upload --upload-port /dev/cu.usbmodem2101
clang++ -std=c++11 -Wall -Wextra -I tests/host tests/home_assistant_test.cpp -o /tmp/soil-ha-test
/tmp/soil-ha-test
```

Run the existing battery, guidance, mode, and network tests too. MQTT host tests
exercise settings validation, secret-free status/discovery, unique device/entity
IDs, Last Will/offline behavior, retry cadence including timer wrap, mode and
sample commands, HA restart discovery, failed-publication retry, and invalid
measurements. These tests mock the transport; verify real broker/router
connection and HA controls on hardware after provisioning.

## Protocol references

- [Home Assistant MQTT discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery)
- [MQTT sensor](https://www.home-assistant.io/integrations/sensor.mqtt/)
- [MQTT select](https://www.home-assistant.io/integrations/select.mqtt/)
- [Official Eclipse Mosquitto container](https://hub.docker.com/_/eclipse-mosquitto)
- [PubSubClient](https://github.com/knolleary/pubsubclient)
