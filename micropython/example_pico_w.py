"""Raspberry Pi Pico W MicroPython example for NexHubIoT v1.3.2 (NexHub or RoomHub)."""
import time
from machine import Pin
from nexhub_iot import NexHubIoT, DEFAULT_ENDPOINT, ROOMHUB_ENDPOINT

led = Pin("LED", Pin.OUT)

# Swap DEFAULT_ENDPOINT for ROOMHUB_ENDPOINT when connecting to roomhub.me.
hub = NexHubIoT(
    "nxh_dev_REPLACE_WITH_YOUR_TOKEN",
    endpoint=DEFAULT_ENDPOINT,
    firmware_version="1.0.0",
)
hub.connect_wifi("YOUR_WIFI_SSID", "YOUR_WIFI_PASSWORD")
if not hub.ensure_time():  # certificates need the real date
    print("Could not set the clock over NTP")
elif hub.ping():
    print("Connected (%d ms), MAC %s" % (hub.last_latency_ms, hub.mac_address()))

hub.on_toggle("led", lambda on: led.value(1 if on else 0))

while True:
    if hub.ensure_wifi():
        hub.set("temp", 25.1)
        hub.set("led", bool(led.value()))
        if not hub.sync():
            print("Sync failed:", hub.last_error)
    # Normally the interval the server asked for; shorter when something is waiting,
    # longer after errors.
    time.sleep(hub.next_delay_ms / 1000)
