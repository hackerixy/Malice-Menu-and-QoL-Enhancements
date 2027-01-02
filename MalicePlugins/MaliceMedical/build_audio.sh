#!/usr/bin/env bash
set -euo pipefail

OUT="${1:-MalicePlugins/MaliceMedical/audio}"
mkdir -p "$OUT"

# Keep the native Malice-supported 8 kHz mono mu-law format, but shorten
# spoken prompts and remove leading/trailing silence to reduce the ZIP.
make_clip() {
  local name="$1" voice="$2" words="$3"
  espeak -v "$voice" -s 205 -p 38 -a 165 -w "$OUT/$name.raw.wav" "$words"
  ffmpeg -hide_banner -loglevel error -y -i "$OUT/$name.raw.wav" \
    -af "silenceremove=start_periods=1:start_duration=0.08:start_threshold=-45dB:stop_periods=-1:stop_duration=0.12:stop_threshold=-45dB" \
    -ar 8000 -ac 1 -c:a pcm_mulaw "$OUT/$name.wav"
  rm "$OUT/$name.raw.wav"
  local bytes
  bytes=$(wc -c < "$OUT/$name.wav")
  if [ "$bytes" -gt 38444 ]; then
    printf '%s too large: %s bytes (maximum 38444)\n' "$name" "$bytes" >&2
    exit 1
  fi
}

# Preserve every radio event and ETA cue with shorter, clear spoken wording.
make_clip incoming en-us+f3 "Dispatch. New medical call."
make_clip dispatch en-us+f3 "EMS assigned. Priority one. Respond."
make_clip on_scene en-us+m3 "EMS on scene. Assess patient."
make_clip transport en-us+m3 "Patient loaded. Hospital transport."
make_clip hospital en-us+f3 "Hospital arrival. Handoff pending."
make_clip backup en-us+m3 "Medical backup responding."
make_clip critical en-us+m3 "Critical patient. Request advanced support."

for n in 1 2 3 4 5; do
  if [ "$n" -eq 1 ]; then word="one minute"; else word="$n minutes"; fi
  make_clip "eta_$n" en-us+f3 "ETA, $word."
done

echo "Generated $(find "$OUT" -maxdepth 1 -name '*.wav' | wc -l) EMS clips."
du -ch "$OUT"/*.wav | tail -n 1
