#!/bin/sh
# Restarts the FluidSynth service, and connects Linthesia
# to the new instance if it was connected to the old one.

service=$1

pid() {
  systemctl --user show -p MainPID --value "$service"
}

# ALSA client number of a process
client_of() {
  aconnect -l | sed -n "s/^client \([0-9]*\):.*,pid=$1\].*/\1/p" | head -n 1
}

# Linthesia clients connected to client $1
connected_to() {
  aconnect -l | awk -v to="$1" '
    /^client / { id = $2; sub(":", "", id); ours = /\047Linthesia\047/ }
    /Connecting To:/ && ours {
      sub(/.*Connecting To: /, "")
      n = split($0, targets, /, /)
      for (i = 1; i <= n; i++) if (targets[i] ~ "^" to ":") print id
    }' | sort -u
}

linthesia=
if command -v aconnect >/dev/null; then
  old=$(client_of "$(pid)")
  [ -n "$old" ] && linthesia=$(connected_to "$old")
fi

systemctl --user reset-failed "$service" 2>/dev/null
systemctl --user restart "$service" || exit 1

# Loading the soundfont takes a moment
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
  sleep 1
  systemctl --user is-active --quiet "$service" || continue

  # Without aconnect we can't tell when it's ready
  command -v aconnect >/dev/null || { echo "FluidSynth was restarted."; exit 0; }

  new=$(client_of "$(pid)")
  if [ -n "$new" ]; then
    echo "FluidSynth is running."
    for client in $linthesia; do
      aconnect "$client:0" "$new:0" && echo "Linthesia was reconnected."
    done

    others=$(pgrep -x fluidsynth -u "$(id -u)" | grep -vx "$(pid)")
    [ -z "$others" ] || echo "Another FluidSynth is also running (process" $others"). You may want to stop it."
    exit 0
  fi
done

echo "FluidSynth didn't start. See: journalctl --user -u $service"
exit 1
