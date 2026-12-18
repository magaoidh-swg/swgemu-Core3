#!/bin/bash
# A throwaway Core3 test server in WSL: the core3 built in this checkout, run
# against its own MariaDB container, with its own databases and logs. Nothing
# here touches the live galaxy on Tower.
#
#   utils/local_test_server/run.sh            start (the console is this terminal)
#   utils/local_test_server/run.sh --reset    wipe the test world and database first
#   utils/local_test_server/run.sh --stop     stop the database container
#
# Needs: core3 built in MMOCoreORB/bin (see docs/building.md), Docker in the distro,
# and the client's .tre files in $SWG_TEST/tre (not redistributable, not in git).
# Inside the build container (utils/local_test_server/dev.sh server) there is no Docker:
# dev.sh starts the database beside it and names it in SWG_TEST_DB_HOST.
# Connect a game client to 127.0.0.1:44453; accounts are created on first login.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
bin=$(cd "$here/../../bin" && pwd)
sqldir=$(cd "$here/../../sql" && pwd)
SWG_TEST=${SWG_TEST:-$HOME/swg-test}
run=$SWG_TEST/bin
db_container=swg-test-db
db_port=${SWG_TEST_DB_PORT:-3307}
db_host=${SWG_TEST_DB_HOST:-}   # set: a database someone else runs, reached over the network
zones=${SWG_TEST_ZONES:-tutorial tatooine}

say() { printf '[test-server] %s\n' "$*"; }
die() { say "FATAL: $*" >&2; exit 1; }

if [ "${1:-}" = "--stop" ]; then
  [ -z "$db_host" ] || die "the database is not this script's: stop it where it was started"
  docker stop "$db_container" >/dev/null 2>&1 && say "database stopped" || say "database was not running"
  exit 0
fi

[ -x "$bin/core3" ] || die "no $bin/core3: build it first"
[ "$(ls "$SWG_TEST/tre"/*.tre 2>/dev/null | wc -l)" -gt 40 ] || die "copy the client .tre files to $SWG_TEST/tre"

mkdir -p "$SWG_TEST" "$run/conf" "$run/databases" "$run/log" "$run/navmeshes" "$SWG_TEST/mysql"

if [ "${1:-}" = "--reset" ]; then
  [ -z "$db_host" ] || die "the database is not this script's: reset it where it was started"
  say "wiping the test world and database"
  docker rm -f "$db_container" >/dev/null 2>&1 || true
  rm -rf "$run/databases"/* "$run/log"/* "$SWG_TEST/mysql"
  mkdir -p "$SWG_TEST/mysql"
fi

# Secrets for this throwaway server only, made once, never in git.
umask 077
[ -s "$SWG_TEST/.db-password" ] || head -c 24 /dev/urandom | od -An -tx1 | tr -d ' \n' > "$SWG_TEST/.db-password"
[ -s "$SWG_TEST/.db-secret" ] || head -c 24 /dev/urandom | od -An -tx1 | tr -d ' \n' > "$SWG_TEST/.db-secret"
umask 022
dbpass=$(cat "$SWG_TEST/.db-password")
dbsecret=$(cat "$SWG_TEST/.db-secret")

# ── database ────────────────────────────────────────────────────────────────────
if [ -n "$db_host" ]; then
  say "using the database at $db_host:$db_port"
elif ! docker ps --format '{{.Names}}' | grep -qx "$db_container"; then
  if docker ps -a --format '{{.Names}}' | grep -qx "$db_container"; then
    docker start "$db_container" >/dev/null
  else
    docker run -d --name "$db_container" -p "127.0.0.1:$db_port:3306" \
      -e MARIADB_ROOT_PASSWORD="$dbpass" -e MARIADB_DATABASE=swgemu \
      -e MARIADB_USER=swgemu -e MARIADB_PASSWORD="$dbpass" \
      -v "$SWG_TEST/mysql:/var/lib/mysql" mariadb:10.11 >/dev/null
  fi
  say "database container started on 127.0.0.1:$db_port"
fi

if [ -n "$db_host" ]; then
  sql() { MYSQL_PWD="$dbpass" mariadb -h "$db_host" -P "$db_port" -u swgemu "$@"; }
else
  sql() { docker exec -i -e MYSQL_PWD="$dbpass" "$db_container" mariadb -u swgemu "$@"; }
fi

for i in $(seq 1 60); do
  sql -e 'SELECT 1' swgemu >/dev/null 2>&1 && break
  [ "$i" -eq 60 ] && die "the database did not come up"
  sleep 2
done

if [ "$(sql -N -e "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema='swgemu' AND table_name='galaxy'")" = 0 ]; then
  say "empty database: importing sql/swgemu.sql"
  sql < "$sqldir/swgemu.sql"
fi

sql swgemu -e "UPDATE galaxy SET name='Test', address='127.0.0.1', port=44463 WHERE galaxy_id=2"

# ── run directory ───────────────────────────────────────────────────────────────
# Scripts and the binary come from the checkout, so a rebuild or a Lua edit is
# picked up on the next start. Databases and logs stay in $SWG_TEST.
for item in core3 scripts custom_scripts terrain; do
  [ -e "$bin/$item" ] && ln -sfn "$bin/$item" "$run/$item"
done

for f in "$bin"/conf/*; do
  name=$(basename "$f")
  [ "$name" = config-local.lua ] || ln -sfn "$f" "$run/conf/$name"
done

zone_list=$(for z in $zones; do printf '"%s", ' "$z"; done)

cat > "$run/conf/config-local.lua" <<EOF
-- Written by utils/local_test_server/run.sh. Test server only.
Core3.DBHost = "${db_host:-127.0.0.1}"
Core3.DBPort = $db_port
Core3.DBName = "swgemu"
Core3.DBUser = "swgemu"
Core3.DBPass = "$dbpass"
Core3.DBSecret = "$dbsecret"
Core3.MantisHost = ""
Core3.ZoneGalaxyID = 2
Core3.TrePath = "$SWG_TEST/tre"
Core3.ProgressMonitors = "false"
Core3.AutoReg = 1
Core3.ZonesEnabled = { $zone_list}
Core3.SpaceZonesEnabled = {}
Core3.RESTServerPort = 0
EOF

# Extra settings for a test, for example a server profile's Core3.Rates block
# (docs/systems/server-rates.md): appended when the file exists.
if [ -f "$SWG_TEST/config-extra.lua" ]; then
  cat "$SWG_TEST/config-extra.lua" >> "$run/conf/config-local.lua"
  say "appended $SWG_TEST/config-extra.lua to config-local.lua"
fi

say "zones: $zones (SWG_TEST_ZONES to change)"
say "starting core3 in $run; type 'shutdown 0' at the console to save and stop"
cd "$run"
exec ./core3
