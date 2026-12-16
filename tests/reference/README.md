# Fremde Filtermodelle zum Vergleich

Diese Dateien gehören nicht zum Plugin. Sie werden nur von `tests/compare_test.cpp` eingebunden und sind unverändert übernommen.

Quelle: https://github.com/ddiakopoulos/MoogLadders, Stand a968ec6ddfe1cf9b228faea277cb0e66a060639a (13.06.2026), Ordner `src`.

| Datei | Inhalt | Lizenz |
| --- | --- | --- |
| `ImprovedModel.h` | Modell nach D'Angelo und Välimäki (ICASSP 2013) | ISC, Copyright 2012 Stefano D'Angelo (siehe Dateikopf) |
| `RKSimulationModel.h` | Runge-Kutta-Simulation aus bob~ | BSD, Copyright 2015 Miller Puckette (siehe Dateikopf) |
| `LadderFilterBase.h`, `MoogUtils.h` | Basisklasse und Hilfsfunktionen der Sammlung | Unlicense (siehe `LICENSE-Sammlung.txt`) |

Bewusst nicht übernommen: die Huovilainen-Fassung (LGPL) und die DAFX-Fassung (nicht für Closed Source freigegeben).

Der Markenname in Dateinamen, Klassennamen und Makros stammt aus der Quelle. Er gelangt nicht ins Plugin, weil nichts davon zum Plugin-Target gehört.
