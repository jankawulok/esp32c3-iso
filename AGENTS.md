# Working context

This repository is the active source of the ESP32-C3 ISO implementation. The original ESP-IDF investigation tree is a historical reference; make receiver and player changes here.

- Component: `components/c3_cis_re`; example: `examples/bis_player`.
- Public application interface: the pinned ESP-IDF `esp_ble_iso_common_api.h`. Keep undocumented declarations and controller reconstruction inside the component.
- Pin compatibility to the IDF/controller commit recorded in README. Never guess undocumented ABIs or transplant H4 layouts/addresses by symbol name alone.
- Plain C; fixed state, packet pools and tracing rings; no heap allocation or logging in controller callbacks/ISRs. Decode and drain logs in tasks.
- Preserve RF calibration, PHY, encryption services, controller ownership and queue retirement guards. Stop and analyze instability; never force reuse after unconfirmed retirement.
- Current priority: stable BIS reception and reusable official API integration. Optional two-BIS public channels, stereo and three-copy recovery passed a bounded live test; consult status for profile restrictions and startup limitations.
- Record evidence and confidence in documentation. Keep logs, captures, vendor blobs, firmware images and build products outside commits.
- Read `docs/status.md`, `docs/integration.md` and `docs/validation.md` before continuing implementation. Hardware results and remaining blockers are summarized there.
