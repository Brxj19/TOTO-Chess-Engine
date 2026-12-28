#!/usr/bin/env bash
# Runs TOTO as a bot on Lichess. docs/LICHESS_BOT.md explains every step.

set -euo pipefail

TOTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
HERE="$TOTO/tools/lichess"
BOT="$TOTO/data/lichess-bot"
CONFIG="$TOTO/data/lichess-config.yml"
TOKEN_FILE="${TOTO_LICHESS_TOKEN_FILE:-$HOME/.config/toto/lichess-token}"

# The bot program at a version that was tried with TOTO
BOT_URL="https://github.com/lichess-bot-devs/lichess-bot.git"
BOT_COMMIT="7992cf74482974c86be6873cb18326286cc77cea"

usage() {
    cat <<'TEXT'
Usage: tools/lichess/bot.sh COMMAND

  setup                    install the bot program and try it with TOTO (needs no account)
  token                    save the token of the bot's Lichess account
  upgrade                  turn the account into a bot account. This can't be undone!
  start                    go online and wait for challenges (Ctrl+C stops)
  start --find-opponents   the same, and challenge other bots when there is no game
TEXT
}

fail() {
    echo "$*" >&2
    exit 1
}

find_python() {
    for name in python3.13 python3.12 python3.11 python3.14 python3; do
        if command -v "$name" >/dev/null && "$name" -c 'import sys; sys.exit(sys.version_info < (3, 11))'; then
            command -v "$name"
            return
        fi
    done
    fail "Python 3.11 or newer is needed. On a Mac: brew install python"
}

write_config() {
    # "|" and "&" have a meaning in sed
    local folder
    folder="$(printf '%s' "$TOTO" | sed 's/[&|\\]/\\&/g')"
    sed -e "s|{TOTO}|$folder|g" -e "s|{FIND_OPPONENTS}|$1|g" "$HERE/config.yml" > "$CONFIG"
}

setup() {
    local python
    python="$(find_python)"
    make -C "$TOTO"
    mkdir -p "$TOTO/data"
    [ -d "$BOT/.git" ] || git clone --quiet "$BOT_URL" "$BOT"
    git -C "$BOT" cat-file -e "$BOT_COMMIT" 2>/dev/null || git -C "$BOT" fetch --quiet origin
    git -C "$BOT" checkout --quiet "$BOT_COMMIT"
    [ -x "$BOT/venv/bin/python" ] || "$python" -m venv "$BOT/venv"
    "$BOT/venv/bin/python" -m pip install --quiet --disable-pip-version-check -r "$BOT/requirements.txt"
    write_config false
    "$BOT/venv/bin/python" "$HERE/check.py" "$CONFIG"
    echo "TOTO is ready. Next: tools/lichess/bot.sh token"
}

save_token() {
    local token
    echo "Paste the token and press Enter. It stays invisible."
    read -rs token
    token="$(printf '%s' "$token" | tr -d '[:space:]')"
    [ -n "$token" ] || fail "That was empty, nothing is saved."
    mkdir -p "$(dirname "$TOKEN_FILE")"
    (umask 077 && printf '%s\n' "$token" > "$TOKEN_FILE")
    chmod 600 "$TOKEN_FILE"
    echo "Saved in $TOKEN_FILE. Only your user can read it."
}

run() {
    [ -x "$BOT/venv/bin/python" ] || fail "Run this first: tools/lichess/bot.sh setup"
    [ -s "$TOKEN_FILE" ] || fail "Run this first: tools/lichess/bot.sh token"
    [ -x "$TOTO/tce" ] || fail "Run this first: make"
    export LICHESS_BOT_TOKEN
    LICHESS_BOT_TOKEN="$(cat "$TOKEN_FILE")"
    cd "$BOT"
    # A Mac that falls asleep would lose its game. This ends together with the bot, which keeps the number of this process.
    if command -v caffeinate >/dev/null; then caffeinate -i -w $$ & fi
    exec "$BOT/venv/bin/python" lichess-bot.py --config "$CONFIG" "$@"
}

upgrade() {
    echo "This turns the account of your token into a bot account for ever."
    echo "People can't play on it any more. It only works if the account has never played a game."
    echo "TOTO goes online right after it and takes challenges. Ctrl+C stops it."
    local answer
    read -rp "Type yes to go on: " answer
    [ "$answer" = "yes" ] || fail "Nothing was changed."
    write_config false
    run -u
}

case "${1:-}" in
    setup) setup ;;
    token) save_token ;;
    upgrade) upgrade ;;
    start)
        case "${2:-}" in
            "") write_config false ;;
            --find-opponents) write_config true ;;
            *) usage; exit 1 ;;
        esac
        run
        ;;
    *) usage; [ "${1:-help}" = "help" ] || exit 1 ;;
esac
