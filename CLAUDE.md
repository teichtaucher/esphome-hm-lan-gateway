# HomeMatic-LAN-Gateway (ESPHome)

ESP32 D1 Mini + HM-MOD-RPI-PCB als zusaetzliches BidCos-RF-Gateway fuer OpenCCU, ueber WLAN.
OpenCCU laeuft als Add-on in Home Assistant. Mit dem Nutzer Deutsch sprechen.

## Stand (25.12.2026)
- Laeuft mit echtem Funkmodul (Firmware 1.4.1 war schon drauf): von OpenCCU verbunden, ein Geraet fest
  zugeordnet und erfolgreich bedient. Dauerbetrieb noch nicht erprobt.
- `homematic-gateway.yaml` entspricht der laufenden Installation (ESPHome 2026.12.2, ESP-IDF).
- Das Flashen des Funkmoduls ist NOCH NIE mit echter Hardware gelaufen.
- Zweck: Dachfenster. Die Gartenbewaesserung haengt an einem eigenen Pi Zero, nicht hier.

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
1. Dauertest mit unkritischem Geraet, Verbindungsabbrueche beobachten
2. Dachfenster zuordnen, vorher pruefen: nur Aktoren `HM-...`, kein `HmIP-...`
3. Flashen auf 1.4.1 nur mit einem entbehrlichen Modul testen
