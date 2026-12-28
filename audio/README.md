# Announcements / Ansagen

Ready-made call announcements in AMR-NB (8 kHz, telephone quality). Each file: 2 s silence, then the
message three times with 3 s pauses.

| Folder | Language | Voice | Used in the firmware |
|---|---|---|---|
| `en/` | English | Piper "Amy" (en_US-amy-low), female | **yes, default** (`audio_data.h`) |
| `de/` | German / Deutsch | Piper "Thorsten" (de_DE-thorsten-low), male | alternative |

Texts:

- `en/strom.amr`: "Attention! Power failure detected. The mains supply has been off for one hour. The monitor is running on battery. Please check your messages."
- `en/temp.amr`: "Attention! Low temperature detected. There is a risk of frost. Please check your messages."
- `de/strom.amr`: „Achtung! Stromausfall festgestellt. Die Stromversorgung ist seit einer Stunde ausgefallen. Der Monitor läuft mit Akku. Bitte prüfen Sie Ihre Nachrichten.“
- `de/temp.amr`: „Achtung! Niedrige Temperatur festgestellt. Es besteht Frostgefahr. Bitte prüfen Sie Ihre Nachrichten.“

"One hour" matches the default `POWER_CALL_MIN = 60`.

## Switch to German / Auf Deutsch umstellen

```
python3 tools/amr_to_header.py audio/de/strom.amr audio/de/temp.amr > PowerTempMonitor/audio_data.h
```

Then reflash. The files in the modem are replaced automatically. New texts, other voices or own
recordings: `tools/make_announcements.sh` (see docs/installation).

## Credits and licenses

The audio was generated with the [Piper](https://github.com/rhasspy/piper) neural text-to-speech
system (MIT license, by Michael Hansen / Rhasspy), voice models from the
[Piper voices v0.0.2 release](https://github.com/rhasspy/piper/releases/tag/v0.0.2)
(also at [huggingface.co/rhasspy/piper-voices](https://huggingface.co/rhasspy/piper-voices)).

- **Amy** (`en/` and the default `audio_data.h`): Piper voice `en_US-amy-low`, trained on a dataset from
  [MycroftAI/mimic3-voices](https://github.com/MycroftAI/mimic3-voices), which is published under
  [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). The `en/` files and the default
  `audio_data.h` are therefore shared under **CC BY-SA 4.0**, not under the MIT license of the code.
- **Thorsten** (`de/`): Piper voice `de_DE-thorsten-low`, trained on the
  [Thorsten-Voice](https://github.com/thorstenMueller/Thorsten-Voice) dataset by Thorsten Müller,
  [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).
