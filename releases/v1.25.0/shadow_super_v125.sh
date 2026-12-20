#!/system/bin/sh
# v1.25 shadow supervisor: observes pid file, restarts 8899 child if dead, logs restart audit
D=/data/小柠檬资源/_tmp_lc/v125
LOG=$D/shadow/supervisor_audit.log
while true; do
  PIDF=/data/小柠檬资源/_tmp_lc/v125/shadow/shadow.pid
  PID=$(cat $PIDF 2>/dev/null)
  ALIVE=0
  if [ -n "$PID" ] && kill -0 $PID 2>/dev/null; then ALIVE=1; fi
  if [ "$ALIVE" = "0" ]; then
    printf '%s restart detected pid=%s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$PID" >> $LOG
    sh $D/shadow_super_start_v125.sh >> $LOG 2>&1
  fi
  sleep 2
done
