# Emulation core

The Nintendo 64 hardware model lives here. Keep it independent of Qt and frontend code. Hardware communication should flow through explicit buses, registers, and scheduled device events; avoid direct mutation of unrelated device internals.
