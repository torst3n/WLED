# Grosser Baum - 3D-Layout (300 LEDs)

Messdaten: `weihnachtsbaum2026_led_map_3d.csv` (MariMapper-Export, 273 von 300 LEDs gemessen,
fehlende Indizes werden linear nach Index interpoliert).

Generierte Dateien:

| Datei | Zweck |
|---|---|
| `layout3d.json` | 3D-Koordinaten fuer das Usermod `layout3d` (uint8 x,y,z je LED, y = Hoehe, Stamm bei x=z=128) |
| `ledmap-front.json` | 2D-LED-Map "Baum vorne" (24x32, Frontansicht) |
| `ledmap-cylinder.json` | 2D-LED-Map "Baum Zylinder" (32x30, abgerollt: Winkel x Hoehe) |

## Auf den ESP laden

1. Im Browser `http://<ip>/edit` oeffnen.
2. Hochladen als:
   - `layout3d.json` -> `/layout3d.json`
   - `ledmap-front.json` -> `/ledmap1.json`
   - `ledmap-cylinder.json` -> `/ledmap2.json`
3. Neu laden: Einstellungen > Usermods > layout3d > "Layout neu laden" ankreuzen und speichern,
   oder per API `curl -X POST http://<ip>/json/state -d '{"layout3d":{"reload":true}}'`.
   (Die LED-Maps werden von WLED beim Wechsel/Neustart eingelesen: Einstellungen > LED-Einstellungen
   > "Reload LED map" bzw. Preset mit `"ledmap":1`.)

Die 3D-Effekte arbeiten mit der 1D-Strip-Ansicht (LED-Map 0) am besten: Segment 0..299,
Gruppierung 1, Abstand 0.

## Neu erzeugen

```
python3 tools/layout3d/csv_to_layout3d.py layouts/grosser-baum/weihnachtsbaum2026_led_map_3d.csv \
        --count 300 --out layouts/grosser-baum --preview
```

Nur Python 3 + numpy (matplotlib optional fuer `--preview`, schreibt `preview.png`).
