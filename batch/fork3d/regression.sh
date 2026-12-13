#!/bin/bash
# Determinism / regression test for the 3D fork.
#
# Records an AI-only game with the reference dedicated server, then plays the
# recording back with the reference and with the candidate server and compares
# the exact death fingerprints (HEADLESS_TRACE lines). With identical game
# logic, all three runs produce the same deaths.
#
# usage: regression.sh REF_BUILD REF_SRC CAND_BUILD CAND_SRC [SECONDS] [BOTS] [EXTRA_CFG]
#   *_BUILD: build directories configured with --enable-dedicated
#   *_SRC:   matching source directories
#   EXTRA_CFG: optional file with more settings (for example a 3D arena)
#
# To test only determinism of one build, pass the same build twice.

set -e

REF_BUILD=$(realpath "$1")
REF_SRC=$(realpath "$2")
CAND_BUILD=$(realpath "$3")
CAND_SRC=$(realpath "$4")
SECONDS_TO_RUN=${5:-60}
BOTS=${6:-6}
EXTRA_CFG=${7:-}

WORK=$(mktemp -d /tmp/fork3d-regression.XXXXXX)
echo "work directory: $WORK"

# prepares data and configuration directories for one build
prepare() {
    local name=$1 build=$2 src=$3
    local dir=$WORK/$name
    mkdir -p "$dir/data/language" "$dir/config" "$dir/userconfig" "$dir/var" "$dir/userdata"
    for entry in "$src"/*; do
        base=$(basename "$entry")
        [ "$base" = language ] && continue
        ln -s "$entry" "$dir/data/$base"
    done
    cp "$src"/language/*.txt "$dir/data/language/"
    cp "$build"/language/languages.txt "$dir/data/language/"
    cp "$src"/config/*.cfg "$dir/config/"
    cp "$build"/config/aiplayers.cfg "$build"/config/rc.config "$dir/config/"
    cat > "$dir/config/autoexec.cfg" <<CFG
NUM_AIS $BOTS
MIN_PLAYERS $BOTS
AI_IQ 80
LIMIT_ROUNDS 1000
LIMIT_SCORE 100000
HEADLESS_AI_ONLY 1
HEADLESS_TRACE 1
CFG
    if [ -n "$EXTRA_CFG" ]; then
        cat "$EXTRA_CFG" >> "$dir/config/autoexec.cfg"
    fi
}

# runs one build; extra arguments go to the server
run() {
    local name=$1 build=$2 limit=$3
    shift 3
    local dir=$WORK/$name
    ( cd "$build" && timeout "$limit" src/armagetronad_main \
        --datadir "$dir/data" --configdir "$dir/config" --userconfigdir "$dir/userconfig" \
        --vardir "$dir/var" --userdatadir "$dir/userdata" "$@" < /dev/null ) > "$WORK/$name.log" 2>&1 || true
    grep '^TRACE' "$WORK/$name.log" > "$WORK/$name.trace" || true
}

prepare ref "$REF_BUILD" "$REF_SRC"
prepare cand "$CAND_BUILD" "$CAND_SRC"

echo "recording $SECONDS_TO_RUN seconds with the reference build..."
run ref "$REF_BUILD" "$SECONDS_TO_RUN" --record "$WORK/game.aarec"
cp "$WORK/ref.trace" "$WORK/record.trace"

echo "playing back with the reference build..."
run ref "$REF_BUILD" $(( SECONDS_TO_RUN + 15 )) --playback "$WORK/game.aarec"
cp "$WORK/ref.trace" "$WORK/playback-ref.trace"

echo "playing back with the candidate build..."
run cand "$CAND_BUILD" $(( SECONDS_TO_RUN + 15 )) --playback "$WORK/game.aarec"
cp "$WORK/cand.trace" "$WORK/playback-cand.trace"

# after the recording ends, playback goes on as a live game; only compare the recorded part
deaths=$(wc -l < "$WORK/record.trace")
head -n "$deaths" "$WORK/playback-ref.trace" > "$WORK/tmp" && mv "$WORK/tmp" "$WORK/playback-ref.trace"
head -n "$deaths" "$WORK/playback-cand.trace" > "$WORK/tmp" && mv "$WORK/tmp" "$WORK/playback-cand.trace"
echo "deaths: record $deaths, reference playback $(wc -l < "$WORK/playback-ref.trace"), candidate playback $(wc -l < "$WORK/playback-cand.trace")"

status=0
if [ "$deaths" -lt 3 ]; then
    echo "FAIL: too few deaths recorded"
    status=1
fi
if ! diff -q "$WORK/record.trace" "$WORK/playback-ref.trace" > /dev/null; then
    echo "FAIL: reference playback differs from the recording"
    status=1
fi
if ! diff "$WORK/playback-ref.trace" "$WORK/playback-cand.trace" > "$WORK/diff.txt"; then
    echo "FAIL: candidate differs from reference, see $WORK/diff.txt"
    head -5 "$WORK/diff.txt"
    status=1
fi
[ $status = 0 ] && echo "PASS"
exit $status
