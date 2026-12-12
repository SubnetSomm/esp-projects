"""Provision saved Wi-Fi/MQTT settings over USB without compiling credentials.

Run with PlatformIO's Python (which includes pyserial). Credentials are read from
a local JSON file, never command-line arguments, and are not echoed to stdout.
"""
import argparse
import getpass
import json
import time
from pathlib import Path

import serial


def field(value, maximum, name):
    if not isinstance(value, str) or len(value.encode("utf-8")) > maximum:
        raise ValueError(f"Invalid {name}")
    if any(ord(char) < 32 or ord(char) == 127 for char in value):
        raise ValueError(f"Control characters are not supported in {name}")
    return value


def commands(config):
    result = []
    if "wifi" in config:
        wifi = config["wifi"]
        ssid = field(wifi["ssid"], 32, "SSID")
        password = field(wifi["password"], 63, "Wi-Fi password")
        if not ssid or (password and len(password.encode("utf-8")) < 8):
            raise ValueError("Invalid Wi-Fi settings")
        result.append(("W\t" + ssid + "\t" + password, "Wi-Fi settings saved"))
    if "mqtt" in config:
        mqtt = config["mqtt"]
        host = field(mqtt["host"], 127, "broker host")
        port = int(mqtt.get("port", 1883))
        if not host or not 1 <= port <= 65535:
            raise ValueError("Invalid broker address or port")
        username = field(mqtt.get("username", ""), 64, "MQTT username")
        password = field(mqtt.get("password", ""), 128, "MQTT password")
        result.append((f"M\t{host}\t{port}\t{username}\t{password}", "Home Assistant MQTT settings saved"))
    if not result:
        raise ValueError("Supply wifi and/or mqtt settings")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--config", type=Path)
    source.add_argument("--wifi-ssid", help="Prompt privately for this Wi-Fi network's password")
    args = parser.parse_args()
    config = json.loads(args.config.read_text()) if args.config else {
        "wifi": {"ssid": args.wifi_ssid, "password": getpass.getpass("Wi-Fi password: ")}
    }
    pending = commands(config)
    with serial.Serial(args.port, 115200, timeout=0.25) as device:
        device.reset_input_buffer()
        for command, expected in pending:
            device.write((command + "\n").encode("utf-8"))
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                line = device.readline().decode("utf-8", errors="replace")
                if expected in line:
                    print(expected + ".")
                    break
                if "Provisioning failed:" in line:
                    raise RuntimeError("Device rejected settings; check the local configuration file")
            else:
                raise TimeoutError("No confirmation from device; settings may not have been saved")


if __name__ == "__main__":
    main()
