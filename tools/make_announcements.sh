#!/bin/bash
# Builds the two call announcements (strom.amr = power failure, temp.amr = low temperature) and
# rewrites audio_data.h in the sketch folder.
#   Synthetic voice, English:  tools/make_announcements.sh en
#   Synthetic voice, German:   tools/make_announcements.sh de
#   Own recordings:            tools/make_announcements.sh strom_neu.wav temp_neu.wav
# Ready-made announcements are in audio/en and audio/de (see audio/README.md), so this script is only
# needed for new texts, another voice or own recordings.
# Needs: ffmpeg, amrnb-enc from opencore-amr (https://sourceforge.net/projects/opencore-amr/,
# build: ./configure && make; the encoder is test/amrnb-enc). For the synthetic voice also Piper
# (https://github.com/rhasspy/piper) and a voice model (.onnx + .onnx.json).
# Layout of each file: 2 s silence, then the message three times with 3 s pauses.
# The power text says "one hour": it matches the default POWER_CALL_MIN = 60. Change the text if you
# change that setting.
set -e
AMRNB_ENC=${AMRNB_ENC:-amrnb-enc}
PIPER=${PIPER:-piper}
DIR=$(cd "$(dirname "$0")/.." && pwd)
SKETCH=$(ls -d "$DIR"/*/ | while read d; do [ -f "$d/audio_data.h" ] && echo "$d"; done | head -1)
W=$(mktemp -d)
EN_STROM="Attention! Power failure detected. The mains supply has been off for one hour. The monitor is running on battery. Please check your messages."
EN_TEMP="Attention! Low temperature detected. There is a risk of frost. Please check your messages."
DE_STROM="Achtung! Stromausfall festgestellt. Die Stromversorgung ist seit einer Stunde ausgefallen. Der Monitor läuft mit Akku. Bitte prüfen Sie Ihre Nachrichten."
DE_TEMP="Achtung! Niedrige Temperatur festgestellt. Es besteht Frostgefahr. Bitte prüfen Sie Ihre Nachrichten."
TRIM=""
if [ $# -eq 2 ]; then
  cp "$1" "$W/strom_raw.wav"; cp "$2" "$W/temp_raw.wav"
  TRIM="silenceremove=start_periods=1:start_threshold=-45dB,areverse,silenceremove=start_periods=1:start_threshold=-45dB,areverse,"
elif [ "$1" = en ] || [ "$1" = de ]; then
  if [ "$1" = en ]; then V=${PIPER_VOICE:-en_US-amy-low.onnx}; TS=$EN_STROM; TT=$EN_TEMP
  else V=${PIPER_VOICE:-de_DE-thorsten-low.onnx}; TS=$DE_STROM; TT=$DE_TEMP; fi
  echo "$TS" | "$PIPER" -m "$V" --length_scale 1.1 --sentence_silence 0.5 -f "$W/strom_raw.wav" 2>/dev/null
  echo "$TT" | "$PIPER" -m "$V" --length_scale 1.1 --sentence_silence 0.5 -f "$W/temp_raw.wav" 2>/dev/null
else
  echo "usage: $0 en | de | strom.wav temp.wav   (env: AMRNB_ENC, PIPER, PIPER_VOICE)"; exit 1
fi
ffmpeg -loglevel error -y -f lavfi -i anullsrc=r=8000:cl=mono -t 2 "$W/lead.wav"
ffmpeg -loglevel error -y -f lavfi -i anullsrc=r=8000:cl=mono -t 3 "$W/gap.wav"
for n in strom temp; do
  ffmpeg -loglevel error -y -i "$W/${n}_raw.wav" -af "${TRIM}highpass=f=120,lowpass=f=3400,loudnorm=I=-18:TP=-1.5:LRA=11" -ar 8000 -ac 1 "$W/${n}_take.wav"
  ffmpeg -loglevel error -y -i "$W/lead.wav" -i "$W/${n}_take.wav" -i "$W/gap.wav" -i "$W/${n}_take.wav" -i "$W/gap.wav" -i "$W/${n}_take.wav" \
    -filter_complex "[0][1][2][3][4][5]concat=n=6:v=0:a=1" -ar 8000 -ac 1 -c:a pcm_s16le "$W/${n}_full.wav"
  "$AMRNB_ENC" "$W/${n}_full.wav" "$W/${n}.amr" >/dev/null
done
python3 "$DIR/tools/amr_to_header.py" "$W/strom.amr" "$W/temp.amr" > "$SKETCH/audio_data.h"
cp "$W/strom.amr" "$W/temp.amr" "$W/strom_full.wav" "$W/temp_full.wav" .
rm -rf "$W"
echo "audio_data.h written to $SKETCH; strom/temp .amr and _full.wav (to listen) are in $(pwd)"
