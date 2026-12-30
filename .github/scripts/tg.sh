#!/usr/bin/env bash
# Post / update a single Telegram progress message for the current job.
#
#   tg.sh "<html text>"   send a new status message (or edit the existing one)
#   tg.sh --delete        remove the status message (final result was posted)
#
# Env: BOT_TOKEN, GROUP_CHAT_ID, [THREAD_ID]  (workflow-level env)
# The message id is kept in $RUNNER_TEMP so every step of the job edits the
# same message instead of spamming the chat.
set -u

[ -n "${BOT_TOKEN:-}" ] && [ -n "${GROUP_CHAT_ID:-}" ] || exit 0

api="https://api.telegram.org/bot${BOT_TOKEN}"
state="${RUNNER_TEMP:-/tmp}/tg_status_msg"

if [ "${1:-}" = "--delete" ]; then
  [ -s "$state" ] || exit 0
  mid=$(cat "$state")
  curl -s -F "chat_id=${GROUP_CHAT_ID}" -F "message_id=${mid}" \
    "${api}/deleteMessage" >/dev/null || true
  rm -f "$state"
  exit 0
fi

[ -n "${1:-}" ] || exit 0

args=(-F "chat_id=${GROUP_CHAT_ID}" -F parse_mode=HTML -F "disable_web_page_preview=true")
if [ -n "${THREAD_ID:-}" ]; then
  args+=(-F "message_thread_id=${THREAD_ID}")
fi

if [ -s "$state" ]; then
  mid=$(cat "$state")
  curl -s "${args[@]}" -F "message_id=${mid}" --form-string "text=$1" \
    "${api}/editMessageText" >/dev/null || true
else
  resp=$(curl -s "${args[@]}" --form-string "text=$1" "${api}/sendMessage" || true)
  mid=$(printf '%s' "$resp" | sed -n 's/.*"message_id":\([0-9][0-9]*\).*/\1/p' | head -1)
  [ -n "$mid" ] && printf '%s' "$mid" > "$state"
fi
exit 0
