"""Raspberry Pi Pico W MicroPython example for NexHubIoT."""
import time
from machine import Pin
from nexhub_iot import NexHubIoT

led = Pin("LED", Pin.OUT)
hub = NexHubIoT("nxh_dev_REPLACE_WITH_YOUR_TOKEN")
hub.connect_wifi("YOUR_WIFI_SSID", "YOUR_WIFI_PASSWORD")

hub.on_control("led", lambda on: led.value(1 if on else 0))

while True:
    hub.set("temp", 25.1)
    hub.set("led", bool(led.value()))
    hub.sync()
    time.sleep_ms(hub.sync_interval_ms)
