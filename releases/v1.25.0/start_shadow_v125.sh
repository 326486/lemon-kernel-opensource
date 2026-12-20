#!/system/bin/sh
D=/data/小柠檬资源/_tmp_lc/v125/shadow
S=/data/小柠檬资源/_tmp_lc/v125/shadow_state
mkdir -p $D/plugins $D/legacy $D/mem $D/tasks $D/logs $S
[ -f $S/.l1_admin_token ] || { printf 'adm-v125\n' > $S/.l1_admin_token; chmod 600 $S/.l1_admin_token; }
[ -f $S/.l1_client_tokens ] || { printf 'dev=tokdev125\nother=tokother125\n' > $S/.l1_client_tokens; chmod 600 $S/.l1_client_tokens; }
export LEMON_PLUGIN_DIR=$D/plugins
export LEMON_LEGACY_DIR=$D/legacy
export LEMON_MEM_DIR=$D/mem
export LEMON_TASKS_DIR=$D/tasks
export LEMON_WATCH_INTERVAL_MS=1600
export LEMON_WATCH_BPF=1
export LEMON_WATCH_AUDIT=$D/watch_audit.jsonl
export LEMON_STATE_DIR=$S
export LEMON_L1_ADMIN_FILE=$S/.l1_admin_token
export LEMON_L1_CLIENT_TOKENS_FILE=$S/.l1_client_tokens
export LEMON_L1_SOURCE_AUTH=1
export LEMON_L1_AUDIT=$D/audit.jsonl
export LEMON_CAP_ENFORCE=1
export LEMON_CAP_DEFAULT=readonly
export LEMON_ATCB_FLAGGED_MS=600000
export LEMON_ATCB_EXIT_RETAIN_MS=5000
setsid /data/小柠檬资源/_tmp_lc/v125/lemoncore_v125 8899 8790 0 >>$D/shadow.out 2>>$D/shadow.err </dev/null &
echo $! > $D/shadow.pid
sleep 3
echo PID=$(cat $D/shadow.pid)
curl -s -m 3 http://127.0.0.1:8899/version; echo
