#!/system/bin/sh
D=/data/小柠檬资源/_tmp_lc/v125
S=$D/shadow_state
mkdir -p $D/shadow/plugins $D/shadow/legacy $D/shadow/mem $D/shadow/tasks $D/shadow/logs $S
export LEMON_PLUGIN_DIR=$D/shadow/plugins
export LEMON_LEGACY_DIR=$D/shadow/legacy
export LEMON_MEM_DIR=$D/shadow/mem
export LEMON_TASKS_DIR=$D/shadow/tasks
export LEMON_WATCH_INTERVAL_MS=1600
export LEMON_WATCH_BPF=1
export LEMON_WATCH_AUDIT=$D/shadow/watch_audit.jsonl
export LEMON_STATE_DIR=$S
export LEMON_L1_ADMIN_FILE=$S/.l1_admin_token
export LEMON_L1_CLIENT_TOKENS_FILE=$S/.l1_client_tokens
export LEMON_L1_SOURCE_AUTH=1
export LEMON_L1_AUDIT=$D/shadow/audit.jsonl
export LEMON_CAP_ENFORCE=1
export LEMON_CAP_DEFAULT=readonly
export LEMON_ATCB_FLAGGED_MS=600000
export LEMON_ATCB_EXIT_RETAIN_MS=5000
setsid $D/lemoncore_v125 8899 8790 0 >>$D/shadow/shadow.out 2>>$D/shadow/shadow.err </dev/null &
echo $! > $D/shadow/shadow.pid
echo "$(date '+%Y-%m-%d %H:%M:%S') started pid=$(cat $D/shadow/shadow.pid)"
