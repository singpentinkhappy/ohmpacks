#!/bin/sh
# One command: voice → events → picture → mix → master.   sh build.sh
set -e
LIB=${LIB:-/root/lemo-opuscar}
HERE=$(cd "$(dirname "$0")" && pwd)
export LIB
[ -f "$LIB/core/render/video.mjs" ] || { echo "set LIB to the Lemo-Opuscar library folder"; exit 1; }
PY="$LIB/.venv/bin/python"
# Indonesian VO: Google AI Studio (Gemini TTS, voice Kore). Needs GEMINI_API_KEY in the environment; cached in voice/.cache
# (the earlier edge-tts version: tools/tts_id.py lines.json voice --rate +6%)
"$PY" "$HERE/tools/tts_gemini.py" "$HERE/lines.json" "$HERE/voice"
"$PY" "$HERE/tools/cues.py"
"$PY" "$LIB/core/render/srt.py" "$HERE/cues.json" "$HERE/subtitles_id.srt"
cd "$LIB"
node core/render/events.mjs "$HERE" --size 1080x1920
node core/render/readcheck.mjs "$HERE" --size 1080x1920
node core/render/video.mjs "$HERE" --fps 24 --workers 4 --size 1080x1920 --out "$HERE/out/video.mp4"
"$PY" "$HERE/mix.py"
sh core/render/mux.sh "$HERE/out/video.mp4" "$HERE/out/mix.wav" "$HERE/trend-design-2027.mp4" 24 0
ffmpeg -y -loglevel error -ss 46.5 -i "$HERE/trend-design-2027.mp4" -frames:v 1 -q:v 2 "$HERE/poster.jpg"
