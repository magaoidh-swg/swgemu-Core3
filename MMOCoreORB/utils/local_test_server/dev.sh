#!/bin/bash
# Build Core3 and run the local test server in Docker: no compiler, no library and no
# sudo on the machine. Works from Git Bash on Windows, from WSL and from Linux.
#
#   dev.sh image                  build the toolchain image (once, and after docker/Dockerfile changes)
#   dev.sh sync [<commit>]        put a commit of this checkout into the build volume (default HEAD)
#   dev.sh build [<target>...]    configure once, then ninja (default: core3 core3client)
#   dev.sh sh [<command>...]      a shell, or one command, in the build container
#   dev.sh server [--reset]       start the database and the test server in the background
#   dev.sh console "<command>"    send a console command to the test server
#   dev.sh log [<lines>]          the end of the test server's console log
#   dev.sh qa <args...>           qa.py, the headless client (stdin: the steps): in the test server's
#                                 container, or in one of its own when QA_ENV or QA_LOGIN_HOST names
#                                 another server
#   dev.sh sql "<statement>"      a statement on the test server's database
#   dev.sh stop [--now]           save the test world, then stop the server and the database
#                                 (--now: do not save; what happened since the last save is lost)
#   dev.sh clean [--build] [--world]   remove the containers; --build also the checkout, the build and
#                                 the compiler cache; --world also the test world and its secrets
#
# Only committed work is built: commit (a WIP commit will do), then `dev.sh sync`.
# Inside the container the paths are the ones the skills name: the checkout is
# ~/magaoidh-swg/swgemu-Core3 and the test server's data is ~/swg-test.
#
# Settings (environment):
#   SWG_TRE     folder with the client's .tre files, for `server` (not redistributable, not in git)
#   JOBS        ninja jobs (default 6: each clang job can hold 1 to 2 GB)
#   SWG_TEST_ZONES, and for `qa` the QA_* variables of qa.py: passed through
#   QA_ENV      for `qa`: a file in ~/swg-test of the test volume that sets the QA_* variables
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
image=core3-dev
net=core3-dev
db=core3-dev-db
server=core3-dev-server
vol_src=core3-dev-src
vol_cache=core3-dev-ccache
vol_test=core3-dev-test
home=/home/dev
checkout=$home/magaoidh-swg/swgemu-Core3
jobs=${JOBS:-6}

say() { printf '[dev] %s\n' "$*"; }
die() { say "FATAL: $*" >&2; exit 1; }

case "${1:-help}" in help|-h|--help) ;; *) command -v docker >/dev/null 2>&1 || die "docker is not on PATH" ;; esac
# Git Bash rewrites /paths in arguments into Windows paths: off for docker calls only
# (git and ls still need it for this checkout's own path).
docker() { MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*' command docker "$@"; }
# A host path as Docker wants it (C:\... under Git Bash, unchanged elsewhere).
hostpath() { if command -v cygpath >/dev/null 2>&1; then cygpath -w "$1"; else printf '%s' "$1"; fi; }

mounts=(-v "$vol_src:$home/magaoidh-swg" -v "$vol_cache:/ccache" -v "$vol_test:$home/swg-test")

in_build() { docker run --rm -i "${mounts[@]}" "$@"; }

need_image() { docker image inspect "$image" >/dev/null 2>&1 || die "no image $image: run '$0 image' first"; }

cmd=${1:-help}
[ $# -gt 0 ] && shift

case "$cmd" in
image)
  docker build -t "$image" "$(hostpath "$here/docker")"
  ;;

sync)
  need_image
  ref=${1:-HEAD}
  sha=$(git -C "$here" rev-parse --verify "$ref^{commit}") || die "no commit $ref in this checkout"
  # A worktree's .git is a file that names a path of the host: mount the real git directory.
  common=$(cd "$here" && cd "$(git rev-parse --git-common-dir)" && pwd)
  say "putting $sha ($(git -C "$here" log -1 --format=%s "$sha")) into volume $vol_src"
  in_build -v "$(hostpath "$common"):/host.git:ro" -e SHA="$sha" "$image" bash -euc '
    cd ~/magaoidh-swg
    [ -d swgemu-Core3/.git ] || git init -q swgemu-Core3
    cd swgemu-Core3
    # Any commit of the host checkout, not only a branch tip.
    # No submodule recursion: engine3 is fetched below, from its own remote.
    git fetch -q --no-recurse-submodules --upload-pack "git -c uploadpack.allowAnySHA1InWant=true upload-pack" /host.git "$SHA"
    git checkout -q -f --detach FETCH_HEAD
    # engine3 at the commit this revision records, fetched by SHA: it is on the
    # fork branch, not on the default branch a plain submodule update would clone.
    sub=MMOCoreORB/utils/engine3
    url=$(git config -f .gitmodules --get "submodule.$sub.url")
    want=$(git rev-parse "HEAD:$sub")
    [ -d "$sub/.git" ] || { rm -rf "$sub"; git init -q "$sub"; git -C "$sub" remote add origin "$url"; }
    if [ "$(git -C "$sub" rev-parse -q --verify HEAD 2>/dev/null)" != "$want" ]; then
      git -C "$sub" fetch -q --depth 1 origin "$want"
      git -C "$sub" checkout -q -f FETCH_HEAD
    fi
    git log -1 --format="%H %cI %s" > MMOCoreORB/bin/conf/rev.txt
    echo "checkout: $(git rev-parse --short HEAD), engine3 $(git -C "$sub" rev-parse --short HEAD)"
  '
  ;;

build)
  need_image
  targets=${*:-core3 core3client}
  in_build -e TARGETS="$targets" -e JOBS="$jobs" "$image" bash -euc '
    [ -d ~/magaoidh-swg/swgemu-Core3/MMOCoreORB ] || { echo "no checkout in the volume: run dev.sh sync first" >&2; exit 1; }
    cd ~/magaoidh-swg/swgemu-Core3/MMOCoreORB
    mkdir -p build/unix/ninja; cd build/unix/ninja
    if [ ! -f build.ninja ]; then
      cmake -G Ninja ../../.. \
        -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_NATIVE=OFF \
        -DENABLE_ERROR_ON_WARNINGS=OFF -DENABLE_REST_SERVER=ON -DENABLE_BUILD_CLIENT=ON \
        -DCOMPILE_TESTS=OFF -DRUN_GIT=OFF -DENABLE_CCACHE=ON
    else
      cmake . >/dev/null    # files added or removed since the last build
    fi
    ninja -j"$JOBS" $TARGETS
    ccache -s 2>/dev/null | grep -E "Hits|Misses|Cache size" || true
  '
  ;;

sh)
  need_image
  if [ $# -eq 0 ]; then docker run --rm -it "${mounts[@]}" -w "$checkout" "$image" bash
  else in_build -w "$checkout" "$image" "$@"; fi
  ;;

server)
  need_image
  [ -n "${SWG_TRE:-}" ] || die "set SWG_TRE to the folder with the client's .tre files"
  [ "$(ls "$SWG_TRE"/*.tre 2>/dev/null | wc -l)" -gt 40 ] || die "$SWG_TRE does not hold the client's .tre files"
  docker network inspect "$net" >/dev/null 2>&1 || docker network create "$net" >/dev/null
  docker rm -f "$server" >/dev/null 2>&1 || true
  if [ "${1:-}" = "--reset" ]; then
    say "wiping the test world and database"
    docker rm -f "$db" >/dev/null 2>&1 || true
    in_build "$image" bash -euc 'rm -rf ~/swg-test/bin/databases/* ~/swg-test/bin/log/* ~/swg-test/mysql'
  fi
  # The database's password: made once in the volume, read by MariaDB from the file.
  in_build "$image" bash -euc '
    umask 077; cd ~/swg-test; mkdir -p mysql
    [ -s .db-password ] || head -c 24 /dev/urandom | od -An -tx1 | tr -d " \n" > .db-password
    chmod 644 .db-password'
  if ! docker ps --format '{{.Names}}' | grep -qx "$db"; then
    if docker ps -a --format '{{.Names}}' | grep -qx "$db"; then docker start "$db" >/dev/null
    else
      docker run -d --name "$db" --network "$net" -v "$vol_test:/swg-test" \
        -e MARIADB_ROOT_PASSWORD_FILE=/swg-test/.db-password -e MARIADB_DATABASE=swgemu \
        -e MARIADB_USER=swgemu -e MARIADB_PASSWORD_FILE=/swg-test/.db-password \
        mariadb:10.11 --datadir=/swg-test/mysql >/dev/null
    fi
    say "database container $db started"
  fi
  # The console is a pipe, so `dev.sh console` can write to it. Ports on 127.0.0.1
  # only: a game client on this machine can log in, nothing else can.
  docker run -d --name "$server" --network "$net" "${mounts[@]}" \
    -v "$(hostpath "$SWG_TRE"):$home/swg-test/tre:ro" \
    -p 127.0.0.1:44453:44453/udp -p 127.0.0.1:44462:44462/udp -p 127.0.0.1:44463:44463/udp \
    -e SWG_TEST_DB_HOST="$db" -e SWG_TEST_DB_PORT=3306 \
    ${SWG_TEST_ZONES:+-e SWG_TEST_ZONES="$SWG_TEST_ZONES"} \
    "$image" bash -c '
      cd ~/swg-test; rm -f console.in; mkfifo console.in
      tail -f console.in | ~/magaoidh-swg/swgemu-Core3/MMOCoreORB/utils/local_test_server/run.sh > console.log 2>&1' >/dev/null
  say "test server starting in $server: ready when '$0 log' shows READY (about 3 minutes)"
  ;;

console)
  [ $# -gt 0 ] || die "console needs a command"
  # A write to the pipe blocks for ever when nothing reads it: check, and give up after 5 s.
  docker exec -e LINE="$*" "$server" bash -c 'pgrep -x core3 >/dev/null || { echo "core3 is not running" >&2; exit 1; }; printf "%s\n" "$LINE" | timeout 5 tee ~/swg-test/console.in >/dev/null'
  ;;

log)
  docker exec "$server" tail -n "${1:-40}" "$home/swg-test/console.log"
  ;;

qa)
  envs=()
  for v in QA_ENV QA_LOGIN_HOST QA_LOGIN_PORT QA_USERNAME QA_PWFILE QA_TAG; do
    [ -n "${!v:-}" ] && envs+=(-e "$v=${!v}")
  done
  # QA_ENV names a settings file in the test volume (another server's host, account and
  # password file), read inside the container so none of it is on a command line here.
  run='if [ -n "${QA_ENV:-}" ]; then set -a; . "$HOME/swg-test/$QA_ENV"; set +a; fi
       exec python3 "$HOME/magaoidh-swg/swgemu-Core3/MMOCoreORB/utils/local_test_server/qa.py" "$@"'
  if [ -n "${QA_ENV:-}${QA_LOGIN_HOST:-}" ]; then
    need_image
    in_build ${envs[@]+"${envs[@]}"} -w "$home/swg-test" "$image" bash -c "$run" qa "$@"
  else
    docker exec -i ${envs[@]+"${envs[@]}"} -w "$home/swg-test" "$server" bash -c "$run" qa "$@"
  fi
  ;;

sql)
  [ $# -gt 0 ] || die "sql needs a statement"
  docker exec -i -e SQL="$*" "$db" sh -c 'MYSQL_PWD=$(cat /swg-test/.db-password) mariadb -u swgemu swgemu -e "$SQL"'
  ;;

stop)
  # core3 writes the world on a timer and on `save`: a character made a minute ago is
  # gone after a kill. So save first, unless the server never became ready.
  log=$home/swg-test/console.log
  if [ "${1:-}" != "--now" ] && docker exec "$server" grep -q '^READY' "$log" 2>/dev/null; then
    say "saving the test world ('stop --now' skips this)"
    before=$(docker exec "$server" grep -c 'backup finished' "$log" || true)
    docker exec "$server" bash -c 'printf "save\n" | timeout 5 tee ~/swg-test/console.in >/dev/null' || true
    now=$before
    for _ in $(seq 90); do
      now=$(docker exec "$server" grep -c 'backup finished' "$log" || true)
      [ "${now:-0}" -gt "${before:-0}" ] && break
      sleep 1
    done
    [ "${now:-0}" -gt "${before:-0}" ] || say "WARNING: no 'backup finished' after 90 s: the world may not be saved"
  fi
  docker rm -f "$server" >/dev/null 2>&1 && say "test server stopped" || say "test server was not running"
  docker stop "$db" >/dev/null 2>&1 && say "database stopped" || say "database was not running"
  ;;

clean)
  docker rm -f "$server" "$db" >/dev/null 2>&1 || true
  docker network rm "$net" >/dev/null 2>&1 || true
  say "containers and network removed"
  for opt in "$@"; do
    case "$opt" in
    --build) docker volume rm "$vol_src" "$vol_cache" >/dev/null 2>&1 || true; say "volumes $vol_src and $vol_cache removed" ;;
    --world) docker volume rm "$vol_test" >/dev/null 2>&1 || true; say "volume $vol_test removed: the test world and its secrets are gone" ;;
    *) die "clean: unknown option $opt" ;;
    esac
  done
  ;;

*)
  sed -n '2,/^set -euo/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'
  ;;
esac
