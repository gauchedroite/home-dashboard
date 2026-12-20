#!/bin/bash
# Runs the API (api/) as a launchd daemon on the Mac mini: starts at boot, with or without
# anyone logged in, restarts if it stops, and runs as the user who installed it (not root).
#
#   sudo ./scripts/api-service.sh install     write the plist and start it (again: updates it)
#   sudo ./scripts/api-service.sh uninstall   stop it and remove the plist (keeps the database)
#   sudo ./scripts/api-service.sh restart     after a git pull or a Node upgrade
#        ./scripts/api-service.sh status      running? last exit code? answering on the port?
#        ./scripts/api-service.sh logs        follow the log
set -euo pipefail

LABEL=local.home-dashboard.api
PLIST=/Library/LaunchDaemons/$LABEL.plist
PORT=8080
REPO=$(cd "$(dirname "$0")/.." && pwd)
API_DIR=$REPO/api

# The user the service runs as: whoever ran sudo, else the current user.
RUN_USER=${SUDO_USER:-$(id -un)}
RUN_HOME=$(dscl . -read "/Users/$RUN_USER" NFSHomeDirectory | awk '{print $2}')
LOG=$RUN_HOME/Library/Logs/home-dashboard-api.log

need_root() {
    if [ "$(id -u)" -ne 0 ]; then
        echo "Run with sudo: sudo $0 $1" >&2
        exit 1
    fi
}

find_node() {
    # sudo's PATH usually lacks Homebrew: look where it installs, then in the user's PATH.
    for n in /opt/homebrew/bin/node /usr/local/bin/node; do
        [ -x "$n" ] && { echo "$n"; return; }
    done
    sudo -u "$RUN_USER" -i command -v node 2>/dev/null || true
}

install() {
    need_root install
    local node
    node=$(find_node)
    if [ -z "$node" ]; then
        echo "Node not found. Install it (brew install node), then run this again." >&2
        exit 1
    fi
    local major
    major=$("$node" -p 'process.versions.node.split(".")[0]')
    if [ "$major" -lt 24 ]; then
        echo "Node $("$node" -v) at $node: the API needs Node 24 or newer." >&2
        exit 1
    fi
    if [ ! -f "$API_DIR/src/server.ts" ]; then
        echo "No $API_DIR/src/server.ts: run this from the home-dashboard repo." >&2
        exit 1
    fi

    # launchd opens the log before switching user: create it as the user so they can read it.
    sudo -u "$RUN_USER" mkdir -p "$(dirname "$LOG")"
    sudo -u "$RUN_USER" touch "$LOG"

    cat > "$PLIST" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key>
    <string>$LABEL</string>
    <key>UserName</key>
    <string>$RUN_USER</string>
    <key>WorkingDirectory</key>
    <string>$API_DIR</string>
    <key>ProgramArguments</key>
    <array>
        <string>$node</string>
        <string>src/server.ts</string>
    </array>
    <key>EnvironmentVariables</key>
    <dict>
        <key>PORT</key>
        <string>$PORT</string>
        <key>HOME</key>
        <string>$RUN_HOME</string>
    </dict>
    <key>RunAtLoad</key>
    <true/>
    <key>KeepAlive</key>
    <true/>
    <key>ThrottleInterval</key>
    <integer>10</integer>
    <key>StandardOutPath</key>
    <string>$LOG</string>
    <key>StandardErrorPath</key>
    <string>$LOG</string>
</dict>
</plist>
EOF
    chown root:wheel "$PLIST"
    chmod 644 "$PLIST"
    plutil -lint "$PLIST" >/dev/null

    launchctl bootout "system/$LABEL" 2>/dev/null || true
    launchctl bootstrap system "$PLIST"
    echo "Installed $LABEL: $node src/server.ts in $API_DIR, as $RUN_USER, port $PORT."
    echo "Log: $LOG"
    sleep 2
    status
}

uninstall() {
    need_root uninstall
    launchctl bootout "system/$LABEL" 2>/dev/null || true
    rm -f "$PLIST"
    echo "Removed $LABEL. The database in $API_DIR/data/ and the log are kept."
}

restart() {
    need_root restart
    launchctl kickstart -k "system/$LABEL"
    sleep 2
    status
}

status() {
    if ! launchctl print "system/$LABEL" >/dev/null 2>&1; then
        echo "$LABEL is not installed."
        return 1
    fi
    launchctl print "system/$LABEL" | grep -E "^\s+(state|pid|last exit code|runs) =" || true
    if curl -s -m 3 -o /dev/null "http://localhost:$PORT/dashboard"; then
        echo "Answering on http://localhost:$PORT (admin: http://localhost:$PORT/admin)."
    else
        echo "Not answering on port $PORT. Last lines of $LOG:"
        tail -n 15 "$LOG" 2>/dev/null || true
        return 1
    fi
}

case "${1:-}" in
    install) install ;;
    uninstall) uninstall ;;
    restart) restart ;;
    status) status ;;
    logs) tail -n 50 -f "$LOG" ;;
    *)
        sed -n '2,9p' "$0" | sed 's/^# \{0,1\}//'
        exit 1
        ;;
esac
