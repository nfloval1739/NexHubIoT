"""
NexHubIoT — single-file MicroPython & Python client for NexHub and RoomHub IoT.

Targets:
  - Raspberry Pi Pico W / Pico 2 W and ESP32 (MicroPython 1.23 or newer)
  - Raspberry Pi / Linux / desktop (CPython 3)

Speaks the NexHub IoT Sync Protocol v1.3 (PROTOCOL.md) against both NexHub
(my.govalid.org) and RoomHub (roomhub.me).

Every HTTPS connection checks the server certificate against the root
certificates below (Google Trust Services, Let's Encrypt, SSL.com), so the
board only ever talks to the real server. Certificate checks need the real
date, so on MicroPython the clock is set over NTP before the first sync.
"""
import json
import time

try:
    import ssl
except ImportError:  # very old MicroPython
    import ussl as ssl  # type: ignore

try:
    import socket
except ImportError:
    import usocket as socket  # type: ignore

__version__ = "1.3.2"

DEFAULT_ENDPOINT = "https://my.govalid.org/api/v1/iot/sync/"
ROOMHUB_ENDPOINT = "https://roomhub.me/api/v1/iot/sync/"

# Root certificates, kept in step with src/NexHubIoTCerts.h (tools/update_root_ca.md).
ROOT_CA_PEM = """-----BEGIN CERTIFICATE-----
MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw
MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp
Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA
A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo
27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w
Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw
TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl
qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH
szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8
Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk
MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92
wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p
aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN
VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID
AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E
FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb
C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe
QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy
h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4
7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J
ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef
MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/
Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT
6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ
0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm
2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb
bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICCTCCAY6gAwIBAgINAgPlwGjvYxqccpBQUjAKBggqhkjOPQQDAzBHMQswCQYD
VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG
A1UEAxMLR1RTIFJvb3QgUjQwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw
WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz
IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjQwdjAQBgcqhkjOPQIBBgUrgQQAIgNi
AATzdHOnaItgrkO4NcWBMHtLSZ37wWHO5t5GvWvVYRg1rkDdc/eJkTBa6zzuhXyi
QHY7qca4R9gq55KRanPpsXI5nymfopjTX15YhmUPoYRlBtHci8nHc8iMai/lxKvR
HYqjQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW
BBSATNbrdP9JNqPV2Py1PsVq8JQdjDAKBggqhkjOPQQDAwNpADBmAjEA6ED/g94D
9J+uHXqnLrmvT/aDHQ4thQEd0dlq7A/Cr8deVl5c1RxYIigL9zC2L7F8AjEA8GE8
p/SgguMh1YQdc4acLa/KNJvxn7kjNuK8YAOdgLOaVsjh4rsUecrNIdSUtUlD
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICGzCCAaGgAwIBAgIQQdKd0XLq7qeAwSxs6S+HUjAKBggqhkjOPQQDAzBPMQsw
CQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJuZXQgU2VjdXJpdHkgUmVzZWFyY2gg
R3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBYMjAeFw0yMDA5MDQwMDAwMDBaFw00
MDA5MTcxNjAwMDBaME8xCzAJBgNVBAYTAlVTMSkwJwYDVQQKEyBJbnRlcm5ldCBT
ZWN1cml0eSBSZXNlYXJjaCBHcm91cDEVMBMGA1UEAxMMSVNSRyBSb290IFgyMHYw
EAYHKoZIzj0CAQYFK4EEACIDYgAEzZvVn4CDCuwJSvMWSj5cz3es3mcFDR0HttwW
+1qLFNvicWDEukWVEYmO6gbf9yoWHKS5xcUy4APgHoIYOIvXRdgKam7mAHf7AlF9
ItgKbppbd9/w+kHsOdx1ymgHDB/qo0IwQDAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0T
AQH/BAUwAwEB/zAdBgNVHQ4EFgQUfEKWrt5LSDv6kviejM9ti6lyN5UwCgYIKoZI
zj0EAwMDaAAwZQIwe3lORlCEwkSHRhtFcP9Ymd70/aTSVaYgLXTWNLxBo1BfASdW
tL4ndQavEi51mI38AjEAi/V3bNTIZargCyzuFJ0nN6T5U6VR5CmD1/iQMVtCnwr1
/q4AaOeMSQ+2b1tbFfLn
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICOjCCAcCgAwIBAgIQFAP1q/s3ixdAW+JDsqXRxDAKBggqhkjOPQQDAzBOMQsw
CQYDVQQGEwJVUzEYMBYGA1UECgwPU1NMIENvcnBvcmF0aW9uMSUwIwYDVQQDDBxT
U0wuY29tIFRMUyBFQ0MgUm9vdCBDQSAyMDIyMB4XDTIyMDgyNTE2MzM0OFoXDTQ2
MDgxOTE2MzM0N1owTjELMAkGA1UEBhMCVVMxGDAWBgNVBAoMD1NTTCBDb3Jwb3Jh
dGlvbjElMCMGA1UEAwwcU1NMLmNvbSBUTFMgRUNDIFJvb3QgQ0EgMjAyMjB2MBAG
ByqGSM49AgEGBSuBBAAiA2IABEUpNXP6wrgjzhR9qLFNoFs27iosU8NgCTWyJGYm
acCzldZdkkAZDsalE3D07xJRKF3nzL35PIXBz5SQySvOkkJYWWf9lCcQZIxPBLFN
SeR7T5v15wj4A4j3p8OSSxlUgaNjMGEwDwYDVR0TAQH/BAUwAwEB/zAfBgNVHSME
GDAWgBSJjy+j6CugFFR781a4Jl9nOAuc0DAdBgNVHQ4EFgQUiY8vo+groBRUe/NW
uCZfZzgLnNAwDgYDVR0PAQH/BAQDAgGGMAoGCCqGSM49BAMDA2gAMGUCMFXjIlbp
15IkWE8elDIPDAI2wv2sdDJO4fscgIijzPvX6yv/N33w7deedWo1dlJF4AIxAMeN
b0Igj762TVntd00pxCAgRWSGOlDGxK0tk/UYfXLtqc/ErFc2KAhl3zx5Zn6g6g==
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFiTCCA3GgAwIBAgIQb77arXO9CEDii02+1PdbkTANBgkqhkiG9w0BAQsFADBO
MQswCQYDVQQGEwJVUzEYMBYGA1UECgwPU1NMIENvcnBvcmF0aW9uMSUwIwYDVQQD
DBxTU0wuY29tIFRMUyBSU0EgUm9vdCBDQSAyMDIyMB4XDTIyMDgyNTE2MzQyMloX
DTQ2MDgxOTE2MzQyMVowTjELMAkGA1UEBhMCVVMxGDAWBgNVBAoMD1NTTCBDb3Jw
b3JhdGlvbjElMCMGA1UEAwwcU1NMLmNvbSBUTFMgUlNBIFJvb3QgQ0EgMjAyMjCC
AiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBANCkCXJPQIgSYT41I57u9nTP
L3tYPc48DRAokC+X94xI2KDYJbFMsBFMF3NQ0CJKY7uB0ylu1bUJPiYYf7ISf5OY
t6/wNr/y7hienDtSxUcZXXTzZGbVXcdotL8bHAajvI9AI7YexoS9UcQbOcGV0ins
S657Lb85/bRi3pZ7QcacoOAGcvvwB5cJOYF0r/c0WRFXCsJbwST0MXMwgsadugL3
PnxEX4MN8/HdIGkWCVDi1FW24IBydm5MR7d1VVm0U3TZlMZBrViKMWYPHqIbKUBO
L9975hYsLfy/7PO0+r4Y9ptJ1O4Fbtk085zx7AGL0SDGD6C1vBdOSHtRwvzpXGk3
R2azaPgVKPC506QVzFpPulJwoxJF3ca6TvvC0PeoUidtbnm1jPx7jMEWTO6Af77w
dr5BUxIzrlo4QqvXDz5BjXYHMtWrifZOZ9mxQnUjbvPNQrL8VfVThxc7wDNY8VLS
+YCk8OjwO4s4zKTGkH8PnP2L0aPP2oOnaclQNtVcBdIKQXTbYxE3waWglksejBYS
d66UNHsef8JmAOSqg+qKkK3ONkRN0VHpvB/zagX9wHQfJRlAUW7qglFA35u5CCoG
AtUjHBPW6dvbxrB6y3snm/vg1UYk7RBLY0ulBY+6uB0rpvqR4pJSvezrZ5dtmi2f
gTIFZzL7SAg/2SW4BCUvAgMBAAGjYzBhMA8GA1UdEwEB/wQFMAMBAf8wHwYDVR0j
BBgwFoAU+y437uOEeicuzRk1sTN8/9REQrkwHQYDVR0OBBYEFPsuN+7jhHonLs0Z
NbEzfP/UREK5MA4GA1UdDwEB/wQEAwIBhjANBgkqhkiG9w0BAQsFAAOCAgEAjYlt
hEUY8U+zoO9opMAdrDC8Z2awms22qyIZZtM7QbUQnRC6cm4pJCAcAZli05bg4vsM
QtfhWsSWTVTNj8pDU/0quOr4ZcoBwq1gaAafORpR2eCNJvkLTqVTJXojpBzOCBvf
R4iyrT7gJ4eLSYwfqUdYe5byiB0YrrPRpgqU+tvT5TgKa3kSM/tKWTcWQA673vWJ
DPFs0/dRa1419dvAJuoSc06pkZCmF8NsLzjUo3KUQyxi4U5cMj29TH0ZR6LDSeeW
P4+a0zvkEdiLA9z2tmBVGKaBUfPhqBVq6+AL8BQx1rmMRTqoENjwuSfr98t67wVy
lrXEj5ZzxOhWc5y8aVFjvO9nHEMaX3cZHxj4HCUp+UmZKbaSPaKDN7EgkaibMOlq
bLQjk2UEqxHzDh1TJElTHaE/nUiSEeJ9DU/1172iWD54nR4fK/4huxoTtrEoZP2w
AgDHbICivRZQIA9ygV/MlP+7mea6kMvq+cYMwq7FGc4zoWtcu358NFcXrfA/rs3q
r5nsLFR+jM4uElZI7xc7P0peYNLcdDa8pUNjyw9bowJWCZ4kLOGGgYz+qxcs+sji
Mho6/4UIyYOf8kpIEFR3N+2ivEC+5BB09+Rbu7nzifmPQdjH5FCQNYA+HLhNkNPU
98OwoX6EyneSMSy4kLGCenROmxMmtNVQZlR4rmA=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICjTCCAhSgAwIBAgIIdebfy8FoW6gwCgYIKoZIzj0EAwIwfDELMAkGA1UEBhMC
VVMxDjAMBgNVBAgMBVRleGFzMRAwDgYDVQQHDAdIb3VzdG9uMRgwFgYDVQQKDA9T
U0wgQ29ycG9yYXRpb24xMTAvBgNVBAMMKFNTTC5jb20gUm9vdCBDZXJ0aWZpY2F0
aW9uIEF1dGhvcml0eSBFQ0MwHhcNMTYwMjEyMTgxNDAzWhcNNDEwMjEyMTgxNDAz
WjB8MQswCQYDVQQGEwJVUzEOMAwGA1UECAwFVGV4YXMxEDAOBgNVBAcMB0hvdXN0
b24xGDAWBgNVBAoMD1NTTCBDb3Jwb3JhdGlvbjExMC8GA1UEAwwoU1NMLmNvbSBS
b290IENlcnRpZmljYXRpb24gQXV0aG9yaXR5IEVDQzB2MBAGByqGSM49AgEGBSuB
BAAiA2IABEVuqVDEpiM2nl8ojRfLliJkP9x6jh3MCLOicSS6jkm5BBtHllirLZXI
7Z4INcgn64mMU1jrYor+8FsPazFSY0E7ic3s7LaNGdM0B9y7xgZ/wkWV7Mt/qCPg
CemB+vNH06NjMGEwHQYDVR0OBBYEFILRhXMw5zUE044CkvvlpNHEIejNMA8GA1Ud
EwEB/wQFMAMBAf8wHwYDVR0jBBgwFoAUgtGFczDnNQTTjgKS++Wk0cQh6M0wDgYD
VR0PAQH/BAQDAgGGMAoGCCqGSM49BAMCA2cAMGQCMG/n61kRpGDPYbCWe+0F+S8T
kdzt5fxQaxFGRrMcIQBiu77D5+jNB5n5DQtdcj7EqgIwH7y6C+IwJPt8bYBVCpk+
gA0z5Wajs6O7pdWLjwkspl1+4vAHCGht0nxpbl/f5Wpl
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIF3TCCA8WgAwIBAgIIeyyb0xaAMpkwDQYJKoZIhvcNAQELBQAwfDELMAkGA1UE
BhMCVVMxDjAMBgNVBAgMBVRleGFzMRAwDgYDVQQHDAdIb3VzdG9uMRgwFgYDVQQK
DA9TU0wgQ29ycG9yYXRpb24xMTAvBgNVBAMMKFNTTC5jb20gUm9vdCBDZXJ0aWZp
Y2F0aW9uIEF1dGhvcml0eSBSU0EwHhcNMTYwMjEyMTczOTM5WhcNNDEwMjEyMTcz
OTM5WjB8MQswCQYDVQQGEwJVUzEOMAwGA1UECAwFVGV4YXMxEDAOBgNVBAcMB0hv
dXN0b24xGDAWBgNVBAoMD1NTTCBDb3Jwb3JhdGlvbjExMC8GA1UEAwwoU1NMLmNv
bSBSb290IENlcnRpZmljYXRpb24gQXV0aG9yaXR5IFJTQTCCAiIwDQYJKoZIhvcN
AQEBBQADggIPADCCAgoCggIBAPkP3aMrfcvQKv7sZ4Wm5y4bunfh4/WvpOz6Sl2R
xFdHaxh3a3by/ZPkPQ/CFp4LZsNWlJ4Xg4XOVu/yFv0AYvUiCVToZRdOQbngT0aX
qhvIuG5iXmmxX9sqAn78bMrzQdjt0Oj8P2FI7bADFB0QDksZ4LtO7IZl/zbzXmcC
C52GVWH9ejjt/uIZALdvoVBidXQ8oPrIJZK0bnoix/geoeOy3ZExqysdBP+lSgQ3
6YWkMyv94tZVNHwZpEpox7Ko07fKoZOI68GXvIz5HdkihCR0xwQ9aqkpk8zruFvh
/l8lqjRYyMEjVJ0bmBHDOJx+PYZspQ9AhnwC9FwCTyjLrnGfDzrIM/4RJTXq/LrF
YD3ZfBjVsqnTdXgDciLKOsMf7yzlLqn6niy2UUb9rwPW6mBo6oUWNmuF6R7As93E
JNyAKoFBbZQ+yODJgUEAnl6/f8UImKIYLEJAs/lvOCdLToD0PYFH4Ih86hzOtXVc
US4cK38acijnALXRdMbX5J+tB5O2UzU1/Dfkw/ZdFr4hc96SCvigY2q8lpJqPvi8
ZVWb3vUNiSYE/CUapiVpy8JtynziWV+XrOvvLsi81xtZPCvM8hnIk2snYxnP/Okm
+Mpxm3+T/jRnhE6Z6/yzeAkzcLpmpnbtG3PrGqUNxCITIJRWCk4sbE6x/c+cCbqi
M+2HAgMBAAGjYzBhMB0GA1UdDgQWBBTdBAkHovV6fVJTEpKV7jiAJQ2mWTAPBgNV
HRMBAf8EBTADAQH/MB8GA1UdIwQYMBaAFN0ECQei9Xp9UlMSkpXuOIAlDaZZMA4G
A1UdDwEB/wQEAwIBhjANBgkqhkiG9w0BAQsFAAOCAgEAIBgRlCn7Jp0cHh5wYfGV
cpNxJK1ok1iOMq8bs3AD/CUrdIWQPXhq9LmLpZc7tRiRux6n+UBbkflVma8eEdBc
Hadm47GUBwwyOabqG7B52B2ccETjit3E+ZUfijhDPwGFpUenPUayvOUiaPd7nNgs
PgohyC0zrL/FgZkxdMF1ccW+sfAjRfSda/wZY52jvATGGAslu1OJD7OAUN5F7kR/
q5R4ZJjT9ijdh9hwZXT7DrkT66cPYakylszeu+1jTBi7qUD3oFRuIIhxdRjqerQ0
cuAjJ3dctpDqhiVAq+8zD8ufgr6iIPv2tS0a5sKFsXQP+8hlAqRSAUfdSSLBv9jr
a6x+3uxjMxW3IwiPxg+NQVrdjsW5j+VFP3jbutIbQLH+cU0/4IGiul607BXgk90I
H37hVZkLId6Tngr75qNJvTYw/ud3sqB1l7UtgYgXZSD32pAAn8lSzDLKNXz1PQ/Y
K9f1JmzJBjSWFupwWRoyeXkLtoh/D1JIPb9s2KJELtFOt3JY04kTlf5Eq/jXixtu
nLwsoFvVagCvXzfh1foQC5ichucmj87w7G6KVwuA406ywKBjYZC6VWg3dGq2ktuf
oYYitmUnDuy2n0Jg5GfCtdpBC8TTi2EbvPofkSvXRAdeuims2cXp71NIWuuA8ShY
Ic2wBlX7Jz9TkHCpBB5XJ7k=
-----END CERTIFICATE-----
"""

_MICROPYTHON = hasattr(time, "ticks_ms")
# MicroPython on ESP32/RP2040 uses 2000-01-01 as epoch; CPython uses 1970-01-01.
_EPOCH_OFFSET = 946684800 if time.gmtime(0)[0] == 2000 else 0
_MAX_RECENT_COMMANDS = 24  # more than a server hands over in one reply (20)
_MAX_HISTORY_PER_SYNC = 20
_MAX_ACKS_PER_SYNC = 20
_MAX_CHANNELS = 16  # per board (PROTOCOL.md 2.1)
_MAX_TEXT = 160
# Events: a few may go out 2 s apart, after that one every 5 s. RoomHub allows 20
# syncs a minute; beyond that an ongoing alarm would be refused (HTTP 429) and go quiet.
_EVENT_GAP_MS = 2000
_EVENT_BURST = 5
_EVENT_REFILL_MS = 5000


class NexHubError(Exception):
    pass


def _ticks_ms():
    if _MICROPYTHON:
        return time.ticks_ms()
    return int(time.monotonic() * 1000)


def _ticks_diff(newer, older):
    if _MICROPYTHON:
        return time.ticks_diff(newer, older)
    return newer - older


def _ticks_add(ticks, delta):
    if _MICROPYTHON:
        return time.ticks_add(ticks, delta)
    return ticks + delta


def _is_finite(value):
    return value - value == 0  # False for NaN and both infinities


def _wire_value(value):
    """What goes into the request: a number, boolean, text of at most 160 characters or None."""
    if value is None or isinstance(value, (bool, int)):
        return value
    if isinstance(value, float):
        # NaN (a failed sensor read) is not valid JSON: one would make the server refuse the
        # whole request. None means "no reading this time".
        return value if _is_finite(value) else None
    if not isinstance(value, str):
        try:  # number types of other libraries, such as Decimal or numpy
            number = float(value)
            return number if _is_finite(number) else None
        except (TypeError, ValueError):
            value = str(value)
    return value[:_MAX_TEXT]


def _clock_is_set():
    return time.localtime()[0] >= 2024


def _unix_time():
    return int(time.time()) + _EPOCH_OFFSET


def as_bool(value):
    """Interpret booleans, 1/0, and 'ON'/'OFF'/'true'/'false'/'yes' strings."""
    if isinstance(value, bool):
        return value
    if isinstance(value, str):
        return value.strip().lower() in ("on", "true", "1", "yes")
    if isinstance(value, (int, float)):
        return value != 0
    return False


def _client_header():
    runtime = "NexHubIoT-MicroPython" if _MICROPYTHON else "NexHubIoT-Python"
    return "%s/%s" % (runtime, __version__)


def _split_url(url):
    if not url.startswith("https://"):
        raise NexHubError("Endpoint must start with https://")
    rest = url[8:]
    slash = rest.find("/")
    host, path = (rest, "/") if slash < 0 else (rest[:slash], rest[slash:])
    port = 443
    if ":" in host:
        host, port_s = host.split(":", 1)
        port = int(port_s)
    return host, port, path


def _tls_context(ca_pem, insecure):
    if not hasattr(ssl, "SSLContext"):
        raise NexHubError("This MicroPython has no ssl.SSLContext; update to 1.23 or newer.")
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    if insecure:
        if hasattr(ctx, "check_hostname"):
            ctx.check_hostname = False
        ctx.verify_mode = ssl.CERT_NONE
        return ctx
    ctx.verify_mode = ssl.CERT_REQUIRED
    try:
        ctx.load_verify_locations(cadata=ca_pem)
    except Exception as exc:  # e.g. the ESP8266 port cannot check certificates
        raise NexHubError("This board cannot check certificates (%s). Use the Arduino library, "
                          "or insecure=True for local testing only." % exc)
    return ctx


def https_request(method, url, body=None, headers=None, ca_pem=ROOT_CA_PEM, insecure=False, timeout=10):
    """Send GET/POST over HTTPS with a verified certificate. Returns (status, body_bytes)."""
    host, port, path = _split_url(url)
    ctx = _tls_context(ca_pem, insecure)
    addr = socket.getaddrinfo(host, port, 0, socket.SOCK_STREAM)[0][-1]
    raw = socket.socket()
    try:
        raw.settimeout(timeout)
        raw.connect(addr)
        sock = ctx.wrap_socket(raw, server_hostname=host)  # handshake checks the certificate
    except Exception:
        raw.close()
        raise
    try:
        is_get = method.upper() == "GET"
        data = b""
        if not is_get and body is not None:
            data = body.encode("utf-8") if isinstance(body, str) else body
        host_header = host if port == 443 else "%s:%d" % (host, port)
        lines = ["%s %s HTTP/1.0" % (method.upper(), path), "Host: %s" % host_header, "Connection: close"]
        if not is_get:
            lines.append("Content-Length: %d" % len(data))
        for k, v in (headers or {}).items():
            lines.append("%s: %s" % (k, v))
        request = ("\r\n".join(lines) + "\r\n\r\n").encode("utf-8") + data
        if hasattr(sock, "sendall"):
            sock.sendall(request)
        else:
            sock.write(request)
        chunks = []
        while True:
            chunk = sock.recv(1024) if hasattr(sock, "recv") else sock.read(1024)
            if not chunk:
                break
            chunks.append(chunk)
    finally:
        sock.close()
    response = b"".join(chunks)
    head, _, payload = response.partition(b"\r\n\r\n")
    status_line = head.split(b"\r\n", 1)[0]
    parts = status_line.split(b" ")
    status = int(parts[1]) if len(parts) > 1 and parts[1].isdigit() else -1
    return status, payload


def https_post(url, body, headers, ca_pem=ROOT_CA_PEM, insecure=False, timeout=10):
    """POST over HTTPS with a verified certificate. Returns (status, body_bytes)."""
    return https_request("POST", url, body=body, headers=headers, ca_pem=ca_pem, insecure=insecure, timeout=timeout)


class NexHubIoT:
    def __init__(self, device_token, endpoint=DEFAULT_ENDPOINT, firmware_version="1.0.0",
                 ca_pem=None, insecure=False, ntp_host="pool.ntp.org", restore_desired=True,
                 report_network=True, history_size=24, history_interval_s=60):
        """
        endpoint:           DEFAULT_ENDPOINT (NexHub) or ROOMHUB_ENDPOINT (RoomHub).
        ca_pem:             trust these PEM roots instead of the bundled ones.
        insecure:           switch the certificate check off. Local testing only:
                            anyone on the network path could read the device token.
        restore_desired:    after start-up, apply the switch/slider/text values last
                            set from the server once (via your callbacks).
        report_network:     attach Wi-Fi RSSI, MAC and IP on MicroPython (default True).
        history_size:       maximum offline snapshots kept in RAM (0 disables).
        history_interval_s: minimum seconds between offline snapshots (0 disables).
        """
        self.token = device_token
        self.endpoint = endpoint
        self.firmware_version = firmware_version
        self.ca_pem = ca_pem or ROOT_CA_PEM
        self.insecure = insecure
        self.ntp_host = ntp_host
        self.restore_desired = restore_desired
        self.report_network = report_network
        self.history_size = max(0, int(history_size))
        self.history_interval_s = 0 if history_interval_s <= 0 else max(10, int(history_interval_s))
        self.sync_interval_ms = 5000
        self.state = {}
        self.desired = {}
        self.features = ()
        self.max_body = 4096
        self.push_config = None
        self.last_error = ""
        self.last_status = 0
        self.last_latency_ms = 0
        self.retry_after_ms = 0
        self.history_pending = False
        self._last_sync_ms = None
        self._wifi_ssid = ""
        self._wifi_pass = ""
        self._wifi_down_since = 0
        self._last_wifi_attempt = 0
        self._handlers = {}
        self._pending_acks = []
        self._recent_commands = []
        self._history = []
        self._history_batch = _MAX_HISTORY_PER_SYNC
        self._last_snapshot_s = 0
        self._failures = 0
        self._event_tokens = _EVENT_BURST
        self._event_token_ms = 0
        self._dispatching = False
        self._warned_channels = False
        self._boot_sync_done = False
        self._event_pending = False
        self._ack_sync_pending = False
        self._desired_restored = False
        if insecure:
            print("[NexHubIoT] WARNING: certificate check is OFF (insecure=True). Use only for local testing.")

    @property
    def history_count(self):
        return len(self._history)

    @property
    def next_delay_ms(self):
        """
        How long to sleep before the next round of the loop. Shorter when something is
        waiting (saved readings, results of commands, an event), longer after errors
        (doubling up to 60 s) or when the server asked for a pause.
        """
        if self._wifi_down_since:
            return min(self.sync_interval_ms, 5000)  # come back soon for ensure_wifi()
        wait = self._wait_ms()
        if self._failures:
            if (self._event_pending or self._ack_sync_pending) and not self.retry_after_ms:
                wait = min(wait, 60000, 5000 << min(self._failures - 1, 4))
        elif self.history_pending or self._ack_sync_pending:
            wait = min(wait, 1000)
        elif self._event_pending:
            wait = min(wait, _EVENT_GAP_MS)
        if self._last_sync_ms is not None:
            elapsed = _ticks_diff(_ticks_ms(), self._last_sync_ms)
            if elapsed > 0:
                wait -= elapsed
        return max(100, wait)

    def _wait_ms(self):
        wait = self.sync_interval_ms
        if self._failures:
            # HTTP 429 with a time is only a request to wait, not an outage: no doubling.
            if not (self.last_status == 429 and self.retry_after_ms):
                wait = max(wait, min(60000, wait << min(self._failures, 4)))
            wait = max(wait, self.retry_after_ms)
        return wait

    def _failed(self):
        self._failures = min(self._failures + 1, 255)
        return False

    def server_supports(self, feature):
        """Return True when the server announced `feature` ('events', 'history' or 'push')."""
        return feature in self.features

    def _join_wifi(self, wlan):
        try:
            wlan.disconnect()
        except Exception:
            pass
        try:
            if self._wifi_pass:
                wlan.connect(self._wifi_ssid, self._wifi_pass)
            else:
                wlan.connect(self._wifi_ssid)  # network without a password
        except OSError as exc:  # e.g. the ESP32 is still busy with an earlier attempt
            self.last_error = "Wi-Fi: %s" % exc

    def connect_wifi(self, ssid, password="", timeout_s=15):
        """Connect to Wi-Fi on MicroPython boards (no-op on CPython)."""
        self._wifi_ssid = ssid or ""
        self._wifi_pass = password or ""
        try:
            import network
        except ImportError:
            return True
        wlan = network.WLAN(network.STA_IF)
        wlan.active(True)
        if not wlan.isconnected():
            self._join_wifi(wlan)
            start = _ticks_ms()
            while not wlan.isconnected() and _ticks_diff(_ticks_ms(), start) < timeout_s * 1000:
                time.sleep(0.25)
        if wlan.isconnected():
            self._wifi_down_since = 0
            return True
        self._wifi_down_since = time.time()
        return False

    def ensure_wifi(self, reconnect_interval_s=15):
        """Non-blocking Wi-Fi check and auto-reconnect for MicroPython loops (True on CPython)."""
        try:
            import network
        except ImportError:
            return True
        wlan = network.WLAN(network.STA_IF)
        wlan.active(True)
        if wlan.isconnected():
            if self._wifi_down_since:
                self._wifi_down_since = 0
                self._failures = 0  # back online: no need to wait any longer
            return True
        self.record_history()
        now = time.time()
        if not self._wifi_down_since:
            self._wifi_down_since = now
        if self._wifi_ssid and (now - self._wifi_down_since) >= reconnect_interval_s and (now - self._last_wifi_attempt) >= reconnect_interval_s:
            self._last_wifi_attempt = now
            self._join_wifi(wlan)
        return False

    def mac_address(self):
        """Return the Wi-Fi MAC address as 'AA:BB:CC:DD:EE:FF' on MicroPython, or '' on CPython."""
        try:
            import network
            wlan = network.WLAN(network.STA_IF)
            raw = wlan.config("mac")
            if raw and len(raw) == 6:
                return ":".join("%02X" % b for b in raw)
        except Exception:
            pass
        return ""

    def _collect_network(self):
        if not self.report_network:
            return None
        try:
            import network
            wlan = network.WLAN(network.STA_IF)
            if not wlan.isconnected():
                return None
            net = {}
            try:
                rssi = wlan.status("rssi")
                if isinstance(rssi, (int, float)) and -130 <= rssi <= 0:
                    net["rssi"] = int(rssi)
            except Exception:
                pass
            mac = self.mac_address()
            if mac:
                net["mac"] = mac
            try:
                ip = wlan.ifconfig()[0]
                if ip and ip != "0.0.0.0":
                    net["ip"] = ip
            except Exception:
                pass
            return net or None
        except ImportError:
            return None

    def _ping_url(self):
        if self.endpoint.endswith("/sync/"):
            return self.endpoint[:-6] + "/ping/"
        if self.endpoint.endswith("/sync"):
            return self.endpoint[:-5] + "/ping"
        # Any other endpoint: stay on the same server, so the token never goes to another host.
        scheme_end = self.endpoint.find("://")
        host_start = scheme_end + 3 if scheme_end >= 0 else 0
        slash = self.endpoint.find("/", host_start)
        origin = self.endpoint if slash < 0 else self.endpoint[:slash]
        return origin + "/api/v1/iot/ping/"

    def ping(self):
        """Verify TLS connection and token against /api/v1/iot/ping/ without changing sensor state."""
        if not self.insecure and not self.ensure_time():
            self.last_error = "Waiting for network time (NTP); certificates cannot be checked without the date."
            return False
        headers = {
            "Authorization": "Bearer " + self.token,
            "X-NexHub-Client": _client_header(),
        }
        url = self._ping_url()
        if self.firmware_version:
            url += ("&" if "?" in url else "?") + "fw=" + self.firmware_version
        t0 = time.monotonic() if hasattr(time, "monotonic") else time.time()
        try:
            status, _body = https_request("GET", url, None, headers, ca_pem=self.ca_pem, insecure=self.insecure)
        except NexHubError as exc:
            self.last_error = str(exc)
            return False
        except Exception as exc:
            self.last_error = "TLS or network error (certificate check failed?): %s" % exc
            return False
        elapsed = (time.monotonic() if hasattr(time, "monotonic") else time.time()) - t0
        self.last_latency_ms = max(0, int(round(elapsed * 1000)))
        self.last_status = status
        if not (200 <= status < 300):
            self.last_error = "HTTP %d" % status
            return False
        self.last_error = ""
        return True

    def ensure_time(self):
        """Set the clock over NTP if it is not set (needed to check certificates)."""
        if _clock_is_set():
            return True
        try:
            import ntptime
        except ImportError:
            return _clock_is_set()  # CPython: the OS keeps the time
        if self.ntp_host:
            ntptime.host = self.ntp_host
        for _ in range(3):
            try:
                ntptime.settime()
                if _clock_is_set():
                    return True
            except Exception:
                time.sleep(1)
        return False

    def set(self, key, value):
        """Buffer a sensor reading or state value for the next sync (at most 16 channels per board)."""
        self.state[key] = value
        if len(self.state) > _MAX_CHANNELS and not self._warned_channels:
            self._warned_channels = True
            print("[NexHubIoT] WARNING: more than %d channels; the server may refuse the whole request." % _MAX_CHANNELS)

    def event(self, key, value):
        """Set a critical value and sync straight away with reason='event'."""
        self.set(key, value)
        return self.send_now()

    def send_now(self):
        """
        Sync straight away with reason='event'. Up to 5 in a row may go out 2 s apart (a
        sooner call first waits out the rest of those 2 s), after that one every 5 s.
        Returns True when sent. Otherwise (offline, too many events, the server asked for
        a pause, or called from inside a control callback) the event stays pending and
        the next sync() sends it with reason='event'.
        """
        self._event_pending = True
        if self._dispatching:
            return False
        now = _ticks_ms()
        elapsed = None if self._last_sync_ms is None else _ticks_diff(now, self._last_sync_ms)
        if elapsed is not None and 0 <= elapsed < self.retry_after_ms:
            return False
        since = _ticks_diff(now, self._event_token_ms)
        if self._event_tokens >= _EVENT_BURST or since < 0 or since >= _EVENT_BURST * _EVENT_REFILL_MS:
            self._event_tokens = _EVENT_BURST
            self._event_token_ms = now
        else:
            earned = since // _EVENT_REFILL_MS
            self._event_tokens = min(_EVENT_BURST, self._event_tokens + earned)
            self._event_token_ms = _ticks_add(self._event_token_ms, earned * _EVENT_REFILL_MS)
        if self._event_tokens <= 0:
            return False
        self._event_tokens -= 1
        if elapsed is not None and 0 <= elapsed < _EVENT_GAP_MS:
            time.sleep((_EVENT_GAP_MS - elapsed) / 1000)
        return self.sync(reason="event")

    def on_control(self, channel, callback):
        """Register a callback `fn(value)` for toggle, button, slider, or text commands."""
        self._handlers[channel] = ("raw", callback)

    def on_toggle(self, channel, callback):
        """Register a boolean switch callback `fn(is_on)` (accepts bool, 1/0, 'ON'/'OFF')."""
        self._handlers[channel] = ("toggle", callback)

    def on_trigger(self, channel, callback):
        """Register a momentary trigger callback `fn()` (e.g. open gate)."""
        self._handlers[channel] = ("trigger", callback)

    def record_history(self, force=False):
        """Save a timestamped snapshot of numeric/bool state while offline."""
        if self.history_size <= 0 or (not force and self.history_interval_s <= 0):
            return False
        if not self.state or not _clock_is_set():
            return False
        now_s = _unix_time()
        if not force and self._last_snapshot_s and (now_s - self._last_snapshot_s) < self.history_interval_s:
            return False
        snap = {}
        for k, v in self.state.items():
            if isinstance(v, (bool, int)) or (isinstance(v, float) and _is_finite(v)):
                snap[k] = v
        if not snap:
            return False
        self._last_snapshot_s = now_s
        if len(self._history) >= self.history_size:
            self._history.pop(0)
        self._history.append({"t": now_s, "state": snap})
        return True

    def _already_ran(self, cmd_id):
        return bool(cmd_id) and cmd_id in self._recent_commands

    def _remember_command(self, cmd_id):
        if not cmd_id or cmd_id in self._recent_commands:
            return
        if len(self._recent_commands) >= _MAX_RECENT_COMMANDS:
            self._recent_commands.pop(0)
        self._recent_commands.append(cmd_id)

    def _queue_ack(self, cmd_id, ok, error=""):
        if not cmd_id:
            return
        for existing in self._pending_acks:
            if existing["id"] == cmd_id:
                return
        entry = {"id": cmd_id, "ok": bool(ok)}
        if not ok and error:
            entry["error"] = str(error)[:200]
        self._pending_acks.append(entry)

    def handle_commands(self, commands):
        """
        Dispatch a list of protocol commands at most once each and queue their acks.
        Safe to call from both sync() responses and an MQTT push subscriber.
        """
        ran = 0
        if not isinstance(commands, (list, tuple)):
            return ran
        outer = self._dispatching
        self._dispatching = True
        try:
            for cmd in commands:
                if isinstance(cmd, dict) and self._run_command(cmd):
                    ran += 1
        finally:
            self._dispatching = outer
        if self._pending_acks:
            self._ack_sync_pending = True
        return ran

    def _run_command(self, cmd):
        cmd_id = cmd.get("id", "")
        channel = cmd.get("channel", "")
        if not channel:
            return False
        if self._already_ran(cmd_id):
            self._queue_ack(cmd_id, True)
            return False
        # Before running it: the callback itself may cause the same command to arrive again.
        self._remember_command(cmd_id)
        entry = self._handlers.get(channel)
        if entry is None:
            self._queue_ack(cmd_id, False, "No handler registered")
            return False
        kind, handler = entry
        try:
            if kind == "trigger":
                handler()
            elif cmd.get("mode") == "trigger" and kind == "raw":
                handler(cmd.get("value"))
            else:
                self._apply_value(channel, kind, handler, cmd.get("value"))
        except Exception as exc:
            self._queue_ack(cmd_id, False, str(exc)[:180])
            return False
        self._queue_ack(cmd_id, True)
        return True

    def _apply_value(self, channel, kind, handler, value):
        """
        Record the new value, then run the callback. In this order a callback that refuses
        the command (tank already full) can report the real value with set().
        """
        if kind == "toggle":
            value = as_bool(value)
        known = channel in self.state
        before = self.state.get(channel)
        self.state[channel] = value
        try:
            handler(value)
        except Exception:
            if known:
                self.state[channel] = before
            else:
                self.state.pop(channel, None)
            raise

    def _pack_payload(self, reason, net_override=None):
        """Returns (body, history entries sent, acks sent)."""
        payload = {"fw": self.firmware_version, "state": {k: _wire_value(v) for k, v in self.state.items()}}
        if reason and reason != "interval":
            payload["reason"] = reason
        acks_sent = 0
        if self._pending_acks:
            payload["acks"] = self._pending_acks[:_MAX_ACKS_PER_SYNC]
            acks_sent = len(payload["acks"])
        net = net_override if net_override is not None else self._collect_network()
        if net:
            payload["net"] = net

        history_sent = 0
        if self.server_supports("history") and self._history:
            budget = max(512, self.max_body - 256)
            # The rest of the request is too big this time: keep history for later.
            if len(json.dumps(payload).encode("utf-8")) + 16 <= budget:
                limit = min(self._history_batch, _MAX_HISTORY_PER_SYNC, len(self._history))
                batch = []
                for item in self._history[:limit]:
                    batch.append(item)
                    payload["history"] = batch
                    if len(json.dumps(payload).encode("utf-8")) > budget:
                        batch.pop()
                        break
                if batch:
                    payload["history"] = batch
                    history_sent = len(batch)
                else:
                    payload.pop("history", None)
                    # Without acks the request is as small as it gets, so a reading
                    # that does not fit now never will: drop it. With acks on board,
                    # keep it and try again once they are delivered.
                    if not acks_sent:
                        self._history.pop(0)
        return json.dumps(payload), history_sent, acks_sent

    def sync(self, reason=None, net=None):
        """
        Send buffered state, acks, network info and offline history; dispatch incoming commands.
        After it returns, `history_pending` is True when more saved readings are
        waiting and it is worth calling sync() again straight away; `next_delay_ms`
        says how long to sleep. Inside a control callback it does nothing and returns
        False: the result of the command goes out right after the callback instead.
        """
        if self._dispatching:
            self._ack_sync_pending = True
            return False
        self.history_pending = False
        if not self.insecure and not self.ensure_time():
            self.last_error = "Waiting for network time (NTP); certificates cannot be checked without the date."
            self._last_sync_ms = _ticks_ms()
            return self._failed()

        if reason is None:
            if not self._boot_sync_done:
                reason = "boot"
            elif self._event_pending:
                reason = "event"
            elif self._ack_sync_pending:
                reason = "ack"
            else:
                reason = "interval"

        history_known = self.server_supports("history")  # before this reply updates it
        body_str, history_sent, acks_sent = self._pack_payload(reason, net_override=net)
        headers = {
            "Authorization": "Bearer " + self.token,
            "Content-Type": "application/json",
            "X-NexHub-Client": _client_header(),
        }
        self.retry_after_ms = 0
        self._last_sync_ms = _ticks_ms()
        try:
            status, body = https_post(self.endpoint, body_str, headers,
                                      ca_pem=self.ca_pem, insecure=self.insecure)
        except NexHubError as exc:
            self.last_error = str(exc)
            self.last_status = 0
            self.record_history()
            return self._failed()
        except Exception as exc:
            self.last_error = "TLS or network error (certificate check failed?): %s" % exc
            self.last_status = 0
            self.record_history()
            return self._failed()

        self.last_status = status
        if not (200 <= status < 300):
            self.last_error = "HTTP %d" % status
            try:
                err_doc = json.loads(body)
                if isinstance(err_doc, dict):
                    if err_doc.get("error"):
                        self.last_error = "HTTP %d: %s" % (status, err_doc["error"])
                    if isinstance(err_doc.get("retry_after_ms"), int):
                        self.retry_after_ms = max(0, min(3600000, err_doc["retry_after_ms"]))
            except Exception:
                pass
            if status == 413 and history_sent > 0:
                if self._history_batch > 1:
                    self._history_batch = max(1, self._history_batch // 2)
                else:
                    # The server refuses even one saved reading, so it never will take it.
                    del self._history[:history_sent]
            elif status >= 500 or status < 0:
                self.record_history()
            return self._failed()

        # The server accepted the request, so what it carried is delivered, even if the
        # reply cannot be read (cut off on the way).
        self.last_error = ""
        self._failures = 0
        self._boot_sync_done = True
        self._event_pending = False
        del self._pending_acks[:acks_sent]  # only the ones this request carried
        self._ack_sync_pending = bool(self._pending_acks)
        self._last_snapshot_s = 0
        if history_sent > 0:
            del self._history[:history_sent]
        if not self._history:
            self._history_batch = _MAX_HISTORY_PER_SYNC  # backlog sent: back to full batches

        try:
            data = json.loads(body)["data"]
        except (ValueError, TypeError, KeyError):
            data = None
        if not isinstance(data, dict):
            self.last_error = "Unexpected reply from the server"
            return True
        if data.get("ignored_keys"):
            print("[NexHubIoT] The server ignored channels with an invalid name:", data["ignored_keys"])

        next_ms = data.get("next_sync_ms")
        if isinstance(next_ms, int) and 1000 <= next_ms <= 3600000:
            self.sync_interval_ms = next_ms

        raw_features = data.get("features")
        if isinstance(raw_features, list):
            self.features = tuple(str(f) for f in raw_features)
        else:
            self.features = ()

        max_body = data.get("max_body")
        if isinstance(max_body, int):
            self.max_body = max(1024, min(65535, max_body))

        push = data.get("push")
        self.push_config = push.get("mqtt") if isinstance(push, dict) and isinstance(push.get("mqtt"), dict) else None

        if self._history and not self.server_supports("history"):
            self._history = []
        # Send the next part straight away only when this request carried some (or
        # did not yet know the server takes history), so a backlog that does not
        # fit cannot make the board sync every second.
        self.history_pending = bool(self._history) and (history_sent > 0 or not history_known)

        desired = data.get("desired")
        self.desired = desired if isinstance(desired, dict) else {}
        self.handle_commands(data.get("commands"))

        if self.restore_desired and not self._desired_restored:
            self._desired_restored = True  # once per start-up, so local changes are never overridden
            self._dispatching = True
            try:
                self._restore_desired()
            finally:
                self._dispatching = False
        return True

    def _restore_desired(self):
        for channel, value in self.desired.items():
            entry = self._handlers.get(channel)
            if entry is None:
                continue
            kind, handler = entry
            if kind == "trigger":
                continue
            resolved = as_bool(value) if kind == "toggle" else value
            if self.state.get(channel) != resolved:
                try:
                    self._apply_value(channel, kind, handler, resolved)
                except Exception:
                    pass
