# OpenAgent Mini

Dual-screen AI robot board (OpenAgent firmware fork). Lite variant: core pack
only — INMP441 mic, MAX98357A amp, one GC9A01 240x240 round face display,
BOOT button. The second (info) display and servo/motor motion pack are
reserved in the pin contract and land in later firmware phases.

Pin contract and validation order: `docs/robot/OPENAGENT_MINI_BOARD.md` in the
OpenAgent repository. Never reassign pins here without updating that spec —
board identity affects OTA compatibility.

Build: `python3 scripts/build.py openagent-mini`
