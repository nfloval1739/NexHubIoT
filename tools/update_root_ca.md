# Updating the trusted root certificates

The library trusts the roots listed in `tools/update_root_ca.py` (`ROOTS`). Check them once a year, and whenever NexHub's certificate authority changes (Cloudflare may switch between Google Trust Services, Let's Encrypt and SSL.com).

1. See which roots the servers use now:
   `echo | openssl s_client -connect my.govalid.org:443 -servername my.govalid.org -showcerts | grep -E "s:|i:"`
2. If a new root appears, add it to `ROOTS`.
3. Run `python3 tools/update_root_ca.py` (macOS trust store) or `--pem-dir` with PEM files. It refuses to write anything unless the full and light sets both verify the live servers.
4. Build `examples/ConnectionCheck` for ESP32, ESP8266 and Pico W, flash one board, bump the version and release.

Roots expire between 2035 and 2046, so expiry is not the urgent risk: Cloudflare switching to a root that is not in the list is. That is why all three of its authorities are bundled.
