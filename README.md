# HomeMatic-LAN-Gateway mit ESP32 D1 Mini und HM-MOD-RPI-PCB

Nur klassisches HomeMatic (BidCos-RF), kein Homematic IP.

## Verdrahtung
| ESP32 | Funkmodul | Funktion |
|---|---|---|
| 3V3 | Pin 1 | Versorgung, niemals 5 V |
| GND | Pin 6 | Masse |
| IO17 | Pin 8 | ESP sendet |
| IO16 | Pin 10 | ESP empfaengt |
| IO22 | Pin 12 | Reset |

## Installation
1. `homematic-gateway.yaml` nach `/config/esphome/` kopieren. Die Komponente laedt ESPHome selbst
   aus diesem GitHub-Repo. Alternativ unter `external_components` den lokalen Ordner `components` waehlen.
2. In `secrets.yaml` muessen `wifi_ssid` und `wifi_password` stehen.
3. Im ESPHome-Dashboard installieren, beim ersten Mal per USB.
4. In der FritzBox eine feste IP vergeben.
5. In Home Assistant die Entitaet "Status" ansehen:
   - "Bereit, warte auf OpenCCU": weiter mit Schritt 6
   - "Falsche Modul-Firmware": Knopf "Funkmodul auf 1.4.1 flashen", Strom nicht trennen
   - "Funkmodul antwortet nicht": Verdrahtung pruefen, meist TX/RX vertauscht
6. OpenCCU: Einstellungen > Systemsteuerung > LAN Gateway. Seriennummer (Entitaet
   "Seriennummer") und IP-Adresse eintragen. Die IP nicht weglassen, das Gateway
   antwortet nicht auf die automatische Suche. Ein Zugriffscode wird nicht benutzt.
7. Dort die entfernten Geraete dem neuen Gateway zuordnen.

## Lizenz
MIT. Protokoll nach hmlangw (Oliver Kastl, Jens Maus, Jerome Pech), siehe LICENSE.
Die Modul-Firmware laedt der Build direkt von eQ-3 (github.com/eq-3/occu, Lizenz HMSL).

## Tests
```
sh tests/setup.sh               # einmalig: laedt rfd und Firmware, baut den Testhost
python3 tests/test_gateway.py  # Fehlerfaelle gegen ein simuliertes Funkmodul
python3 tests/test_rfd.py      # echter rfd aus OpenCCU-Base, nur Linux x86_64
```
