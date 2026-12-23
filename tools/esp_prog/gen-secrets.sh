#!/bin/bash
# Tworzy include/secrets.h z ~/.config/u7-prog/secrets.env (plik poza repo, git-ignored).
set -euo pipefail
cd "$(dirname "$0")"
ENV="${U7PROG_SECRETS:-$HOME/.config/u7-prog/secrets.env}"
set -a; . "$ENV"; set +a
esc() { printf '%s' "$1" | sed 's/\\/\\\\/g; s/"/\\"/g'; }
umask 077
mkdir -p include
cat > include/secrets.h <<H
// wygenerowane przez gen-secrets.sh z $ENV — nie commitować
#define WIFI_SSID  "$(esc "$WIFI_SSID")"
#define WIFI_PASS  "$(esc "$WIFI_PASS")"
#define ADMIN_USER "$(esc "$ADMIN_USER")"
#define ADMIN_PASS "$(esc "$ADMIN_PASS")"
#define AP_PASS    "$(esc "$AP_PASS")"
H
echo "zapisano include/secrets.h"
