# HomeMatic-LAN-Gateway (ESPHome)

ESP32 D1 Mini + HM-MOD-RPI-PCB als zusaetzliches BidCos-RF-Gateway fuer OpenCCU, ueber WLAN.
OpenCCU laeuft als Add-on in Home Assistant. Mit dem Nutzer Deutsch sprechen.

## Stand (23.12.2026)
- Kern, ESPHome-Huelle und Tests fertig. ESP32-Build mit ESPHome 2026.12.2 / ESP-IDF lief durch,
  dabei waren mdns und captive_portal abgeschaltet (Server in der Testumgebung gesperrt).
- NOCH NIE mit echtem Funkmodul gelaufen, auch das Flashen nicht.

## Aufbau
- `components/hm_lan_gateway/gateway_core.*`: Protokoll und Zustandsautomat, ohne ESPHome-Includes.
  Laeuft unveraendert auf ESP32 und PC. Logik gehoert hierher.
- `components/hm_lan_gateway/hm_lan_gateway.*`, `__init__.py`: duenne ESPHome-Huelle.
- `tests/`: `setup.sh`, dann `test_gateway.py` (simuliertes Modul) und `test_rfd.py` (echter rfd).
  Nach jeder Aenderung am Kern beide laufen lassen. Haengt ein Test an belegten Ports:
  `pkill -9 -x rfd; pkill -9 gw_host` (rfd reagiert nicht auf SIGTERM).

## Protokollwissen
- Port 2000 = Daten, 2001 = Keepalive. Begruessung `H01,...` und `S02,...`, OpenCCU antwortet
  `>02,0000`, danach laufen auf Port 2000 rohe Modul-Frames (FD, Laenge, Ziel, Zaehler, Befehl, CRC16).
- rfd wartet nur 2 s auf die Begruessung und fragt das Modul sofort danach. Deshalb erst begruessen,
  wenn das Modul nach dem Reset wieder gestartet ist.
- rfd vergleicht die Keepalive-Antwort als Text, daher die Ziffern unveraendert zurueckgeben.
- Eine neue Verbindung ersetzt die alte, sonst sperrt eine tote WLAN-Verbindung OpenCCU aus.
- rfd setzt die Funkadresse der Zentrale nach einer Wiederverbindung NICHT neu. Das Gateway merkt sie
  sich dauerhaft und setzt sie nach jedem Start der Modul-Anwendung selbst.
- In OpenCCU muss die IP eingetragen sein: Die UDP-Suche von OpenCCU wird nicht beantwortet.
- Das Modul braucht die reine HomeMatic-Firmware 1.4.1. Mit DualCoPro (2.8.6) geht es nicht, das
  muesste multimacd nachbilden. Der Bootloader meldet sich auch bei DualCoPro als `Co_CPU_BL`.
- Beim Flashen die letzten 2 Bytes jedes eq3-Blocks weglassen (CRC der Datei).

## Lizenz
Eigener Code MIT, Protokoll nach hmlangw (MIT). Quellcode von eQ-3 (OpenCCU-Base) steht unter HMSL:
nur zum Nachlesen, nichts daraus uebernehmen. eQ-3-Firmware nicht ins Repo legen.

## Offen
1. Erster Start mit echtem Modul, Log auswerten
2. Flashen auf 1.4.1 mit einem entbehrlichen Modul
3. Dauertest mit unkritischem Geraet, erst danach die Gartenbewaesserung
