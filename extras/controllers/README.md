# Controller profiles

Jumbo64 controller profiles are stored in this directory as JSON files.

A profile records the selected input API, controller extension, device selection,
button/axis expression strings, and calibration thresholds. Profiles are intended
to be portable between machines; device instance identifiers should be treated as
optional hints rather than stable hardware identities.

The current settings window exposes the profile-related controls and mapping
expression editor. Loading/saving individual profile files and live device polling
will be connected when the XInput, DirectInput, and SDL input backends are implemented.
