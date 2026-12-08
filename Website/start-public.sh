#!/data/data/com.termux/files/usr/bin/bash

set -e

WEBROOT="$HOME/Hydro/Website/html"
PIDFILE="$HOME/Hydro/Website/.webserver.pid"
LOGFILE="$HOME/Hydro/Website/webserver.log"

if [ ! -f "$WEBROOT/index.html" ]; then
    echo "ERROR: Website index.html not found:"
    echo "$WEBROOT/index.html"
    exit 1
fi

if [ -f "$PIDFILE" ] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
    echo "Web server is already running."
else
    cd "$WEBROOT"
    nohup python -m http.server 8080 \
      --bind 127.0.0.1 \
      > "$LOGFILE" 2>&1 &
    echo $! > "$PIDFILE"
fi

sleep 2

echo ""
echo "================================"
echo " HYDRO PUBLIC WEBSITE"
echo "================================"
echo "Local: http://127.0.0.1:8080"
echo ""
echo "Creating public link..."
echo "Keep this Termux session running."
echo "Press CTRL+C to stop the tunnel."
echo ""

cloudflared tunnel --url http://127.0.0.1:8080
