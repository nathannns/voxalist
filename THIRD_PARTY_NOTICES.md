# Third-party notices

## EQ 1A network topology

`Source/DSP/PultecModule.h` uses the EQP-1A passive network topology from:

Alberto Barrera, "Pultec EQP-1A Modeling with Wave Digital Filters", master thesis, Universitat Pompeu Fabra,
2023. https://zenodo.org/records/8382764 — licensed under Creative Commons Attribution 4.0 International
(https://creativecommons.org/licenses/by/4.0/).

Changes: the circuit is solved by nodal analysis instead of wave digital filters, and every component value,
pot law and the surrounding unit's response are refitted to black-box measurements (Tools/PultecReference).
