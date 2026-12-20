#!/system/bin/sh
D=/data/小柠檬资源/_tmp_lc/v124/shadow
mkdir -p $D/plugins $D/legacy $D/mem $D/tasks $D/logs
export LEMON_PLUGIN_DIR=$D/plugins
export LEMON_LEGACY_DIR=$D/legacy
export LEMON_MEM_DIR=$D/mem
export LEMON_TASKS_DIR=$D/tasks
export LEMON_WATCH_INTERVAL_MS=1600
export LEMON_WATCH_BPF=1
export LEMON_WATCH_AUDIT=$D/watch_audit.jsonl
export LEMON_STATE_DIR=/data/小柠檬资源/_tmp_lc/v124/shadow_state
export LEMON_L1_CLIENT_TOKENS_FILE=/data/小柠檬资源/_tmp_lc/v124/shadow_state/.l1_client_tokens
export LEMON_L1_AUDIT=$D/audit.jsonl
export LEMON_ATCB_FLAGGED_MS=600000
setsid /data/小柠檬资源/_tmp_lc/v124/lemoncore_v124 8899 8790 0 >>$D/shadow.out 2>>$D/shadow.err </dev/null &
echo $! > $D/shadow.pid
sleep 3
echo PID=$(cat $D/shadow.pid)
curl -s -m 3 http://127.0.0.1:8899/version; echo
tail -3 $D/shadow.err
