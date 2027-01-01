#!/usr/bin/env bash
set -euo pipefail

OUT="${1:-MalicePlugins/MaliceMedical/audio}"
mkdir -p "$OUT"

make_clip() {
  local name="$1" voice="$2" words="$3"
  espeak -v "$voice" -s 172 -p 38 -a 165 -w "$OUT/$name.raw.wav" "$words"
  ffmpeg -hide_banner -loglevel error -y -i "$OUT/$name.raw.wav" \
    -af "highpass=f=280,lowpass=f=3200,acompressor=threshold=-18dB:ratio=3:attack=8:release=80,volume=1.4" \
    -ar 8000 -ac 1 -c:a pcm_mulaw "$OUT/$name.wav"
  rm "$OUT/$name.raw.wav"
  local duration
  duration=$(ffprobe -v error -show_entries format=duration -of default=noprint_wrappers=1:nokey=1 "$OUT/$name.wav")
  awk -v d="$duration" -v n="$name" 'BEGIN { if (d > 4.8) { printf("%s too long: %.2fs\n", n, d); exit 1 } }'
}

# Two distinct radio voices: dispatcher and field medic.
make_clip incoming en-us+f3 "Dispatch. New medical call. Check your screen."
make_clip dispatch en-us+f3 "EMS unit assigned. Priority one. Proceed to patient."
make_clip on_scene en-us+m3 "EMS unit on scene. Begin patient assessment."
make_clip transport en-us+m3 "Patient loaded. Transporting to hospital."
make_clip hospital en-us+f3 "Hospital arrival. Patient handoff pending."
make_clip backup en-us+m3 "Backup medical unit responding to your location."
make_clip critical en-us+m3 "Patient condition critical. Requesting advanced medical support."

for n in 1 2 3 4 5; do
  if [ "$n" -eq 1 ]; then word="one minute"; else word="$n minutes"; fi
  make_clip "eta_$n" en-us+f3 "Estimated arrival, $word."
done
