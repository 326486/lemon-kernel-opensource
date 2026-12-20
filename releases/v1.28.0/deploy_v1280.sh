#!/system/bin/sh
# LemonCore v1.28.0 deploy · pause supervisor -> double backup(v1.9.0) -> kill -> in-place write -> start -> health -> resume -> source sync
# 演练：sh deploy_v1280.sh ；真部署：FORCE=1 sh deploy_v1280.sh
B=/data/adb/lemon_core
SUP=$B/lemoncore_super.sh
NEW=/data/小柠檬资源/_tmp_lc/v128/lemoncore_v128
NEW_MD5=10b2e9ad09332faca6ac0468d849172e
NEW_SRC=/data/小柠檬资源/_tmp_lc/v128/LemonCore_v128.c
NEW_SRC_MD5=dea88166f73bd8cf1c46f65b6449ad29
LOG=/data/小柠檬资源/_tmp_lc/v128/deploy1280.log
log(){ echo "[$(date '+%F %T')] $*" >>"$LOG"; }
ver(){ curl -s -m 3 http://127.0.0.1:8788/version 2>/dev/null; }
curpid(){ cat "$B/.core.pid" 2>/dev/null; }
livepid(){ ss -ltnp 2>/dev/null | grep -E '127\.0\.0\.1:8788|\[::1\]:8788' | grep -o 'pid=[0-9]*' | head -1 | cut -d= -f2; }
start_core(){ (setsid "$B/lemoncore" 8788 8790 1 >/dev/null 2>&1 </dev/null &); }
wait_down(){ i=0; while [ "$i" -lt 15 ]; do v=$(ver); [ -z "$v" ] && return 0; i=$((i+1)); sleep 1; done; return 1; }
# pause 会让 super daemon 自己 exit（防抢跑）；resume 后必须手动重新拉起守护
resume_sup(){
  rm -f "$B/.paused" "$B/.circuit_open" 2>/dev/null
  (setsid sh "$SUP" daemon >>"$B/super.log" 2>&1 </dev/null &)
  sleep 2
  if pgrep -f "lemoncore_super.sh daemon" >/dev/null 2>&1; then log "supervisor daemon relaunched"; echo "SUP=relaunched"; else log "WARN supervisor daemon NOT found after relaunch"; echo "SUP=missing"; fi
}

log "=== deploy v1.28.0 requested ==="
[ -f "$NEW" ] || { echo "NO_NEW_BIN $NEW"; exit 1; }
nm=$(md5sum "$NEW" | cut -d' ' -f1)
[ "$nm" = "$NEW_MD5" ] || { echo "NEW_MD5_MISMATCH $nm"; exit 1; }
[ -f "$NEW_SRC" ] || { echo "NO_NEW_SRC $NEW_SRC"; exit 1; }
sm=$(md5sum "$NEW_SRC" | cut -d' ' -f1)
[ "$sm" = "$NEW_SRC_MD5" ] || { echo "NEW_SRC_MD5_MISMATCH $sm"; exit 1; }

CURV=$(ver)
CURMD5=$(md5sum "$B/lemoncore" | cut -d' ' -f1)
SRCMD5=$(md5sum "$B/LemonCore.c" 2>/dev/null | cut -d' ' -f1)
echo "current: $CURV md5=$CURMD5 src_md5=$SRCMD5 pid=$(curpid)"
if [ "$FORCE" != "1" ]; then
  echo "DRY_RUN（未覆盖）。确认覆盖请：FORCE=1 sh $0"
  exit 0
fi

# ---- 双备份当前生产字节（固定名 + 历史目录）+ 源码备份 ----
cp -f "$B/lemoncore" "$B/lemoncore.bak.261220_pre_v128f" 2>/dev/null
mkdir -p "$B/backup_bin_history/261220_pre_v128f" 2>/dev/null
cp -f "$B/lemoncore" "$B/backup_bin_history/261220_pre_v128f/lemoncore.bak" 2>/dev/null
cp -f "$B/LemonCore.c" "$B/LemonCore.c.bak_261220_pre_v128f" 2>/dev/null
PREV="$B/lemoncore.bak.261220_pre_v128f"
[ -s "$PREV" ] || { echo "NO_PREV_BACKUP"; exit 1; }
[ "$(md5sum "$PREV" | cut -d' ' -f1)" = "$CURMD5" ] || { echo "PREV_BACKUP_MD5_MISMATCH"; exit 1; }
[ "$(md5sum "$B/backup_bin_history/261220_pre_v128f/lemoncore.bak" | cut -d' ' -f1)" = "$CURMD5" ] || { echo "HIST_BACKUP_MD5_MISMATCH"; exit 1; }
log "prev md5=$CURMD5 src_md5=$SRCMD5 ver=$CURV -> backups OK ($PREV, backup_bin_history/261220_pre_v128f, LemonCore.c.bak_261220_pre_v128f)"

# 双备份配置（l2_exec.conf / sandbox.conf 若存在）
cp -f "$B/l2_exec.conf" "$B/l2_exec.conf.bak_261220_pre_v128f" 2>/dev/null
[ -f "$B/sandbox.conf" ] && cp -f "$B/sandbox.conf" "$B/sandbox.conf.bak_261220_pre_v128f" 2>/dev/null
log "config backups: l2=$([ -f "$B/l2_exec.conf.bak_261220_pre_v128f" ] && echo YES || echo NO) sandbox=$([ -f "$B/sandbox.conf.bak_261220_pre_v128f" ] && echo YES || echo NO)"

GP=/sys/module/lemon_guard_v6/parameters/protect_self
echo N > "$GP" 2>/dev/null
sh "$SUP" pause >/dev/null 2>&1
sleep 1
P=$(curpid); LP=$(livepid)
if [ -n "$LP" ] && [ "$LP" != "$P" ]; then log "stale pidfile=$P livepid=$LP"; P="$LP"; fi
log "paused, pid=$P"
[ -n "$P" ] && kill "$P" 2>/dev/null
if ! wait_down; then
  P=$(livepid); [ -n "$P" ] && kill "$P" 2>/dev/null
  wait_down || { log "PORT STILL UP -> abort"; echo "PORT_STILL_UP"; echo N > "$GP" 2>/dev/null; sh "$SUP" resume >/dev/null 2>&1; echo Y > "$GP" 2>/dev/null; exit 1; }
fi

ok=0
i=0
while [ "$i" -lt 5 ]; do
  i=$((i+1))
  if cat "$NEW" > "$B/lemoncore"; then ok=1; break; fi
  log "write attempt $i failed, retry"
  P=$(curpid); [ -n "$P" ] && kill "$P" 2>/dev/null
  sleep 1
done
if [ "$ok" != "1" ]; then
  log "write FAIL -> rollback"
  cat "$PREV" > "$B/lemoncore"; chmod 700 "$B/lemoncore"; start_core
  echo N > "$GP" 2>/dev/null; sh "$SUP" resume >/dev/null 2>&1; echo Y > "$GP" 2>/dev/null
  echo "WRITE_FAIL_ROLLED_BACK"; exit 1
fi
chmod 700 "$B/lemoncore"
if [ ! -s "$B/.l1_admin_token" ]; then
  head -c 32 /dev/urandom | od -An -tx1 | tr -d ' \n' > "$B/.l1_admin_token"
  chmod 600 "$B/.l1_admin_token"
  log "admin token file created 0600"
fi
chmod 600 "$B/.l1_admin_token" 2>/dev/null
# v1.21 service hardening: client token file (0600); generated once, rotated by rewriting file
if [ ! -s "$B/.l1_client_tokens" ]; then
  printf 'ops=%s\n' "$(head -c 24 /dev/urandom | od -An -tx1 | tr -d ' \n')" > "$B/.l1_client_tokens"
  chmod 600 "$B/.l1_client_tokens"
  log "client token file created 0600"
fi
chmod 600 "$B/.l1_client_tokens" 2>/dev/null
log "installed md5=$(md5sum "$B/lemoncore" | cut -d' ' -f1) token_file=$(ls -l "$B/.l1_admin_token" | awk '{print $1}') client_file=$(ls -l "$B/.l1_client_tokens" | awk '{print $1}')"
start_core
sleep 2

GOOD=0
i=0
while [ "$i" -lt 10 ]; do
  sleep 2; i=$((i+1))
  case "$(ver)" in *'"version":"1.28.0"'*) log "HEALTH OK v1.28.0 after $((i*2))s"; GOOD=1; break;; esac
done
if [ "$GOOD" = "1" ]; then
  # 同步源码回写 LemonCore.c（已备份旧源码）
  cat "$NEW_SRC" > "$B/LemonCore.c" && chmod 600 "$B/LemonCore.c"
  log "source synced md5=$(md5sum "$B/LemonCore.c" | cut -d' ' -f1)"
  echo N > "$GP" 2>/dev/null
  sh "$SUP" resume >/dev/null 2>&1
  resume_sup
  echo Y > "$GP" 2>/dev/null
  log "protect_self=$(cat "$GP" 2>/dev/null) paused_flag=$([ -f $B/.paused ] && echo YES || echo no)"
  log "=== deploy done v1.28.0 (supervisor resumed) ==="
  echo "DEPLOY_OK"
  ver; echo
  curl -s -m 3 http://127.0.0.1:8788/readyz; echo
  curl -s -m 4 http://127.0.0.1:8788/healthz; echo
  echo "protect_self=$(cat "$GP" 2>/dev/null) bin_md5=$(md5sum "$B/lemoncore" | cut -d' ' -f1) src_md5=$(md5sum "$B/LemonCore.c" | cut -d' ' -f1) pid=$(curpid)"
  exit 0
fi

log "HEALTH FAIL -> rollback"
P=$(curpid); [ -n "$P" ] && kill "$P" 2>/dev/null
wait_down
cat "$PREV" > "$B/lemoncore"
chmod 700 "$B/lemoncore"
start_core
echo N > "$GP" 2>/dev/null; sh "$SUP" resume >/dev/null 2>&1; echo Y > "$GP" 2>/dev/null
sleep 6
echo "ROLLBACK_PROBE: $(ver)"