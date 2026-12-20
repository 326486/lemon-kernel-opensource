#!/system/bin/sh
D=/data/小柠檬资源/_tmp_lc/v126
S=$D/shadow
mkdir -p $S/plugins $S/legacy $S/mem $S/tasks $S/logs $D/shadow_state
cp -f $D/plugins_src/*.json $S/plugins/ 2>/dev/null
cp -f $D/t_sandbox.json $S/plugins/ 2>/dev/null
[ -f $D/shadow_state/sandbox.conf ] || rm -f $D/shadow_state/sandbox.conf
export LEMON_PLUGIN_DIR=$S/plugins LEMON_LEGACY_DIR=$S/legacy LEMON_MEM_DIR=$S/mem LEMON_TASKS_DIR=$S/tasks LEMON_LOG_DIR=$S/logs
export LEMON_BLTIN=0 LEMON_EXECD=1 LEMON_WATCH=0 LEMON_WATCH_BPF=0
export LEMON_STATE_DIR=$D/shadow_state LEMON_L1_AUDIT=$S/audit.jsonl
export LEMON_L1_ADMIN_FILE=$D/shadow_state/.no_admin LEMON_L1_CLIENT_TOKENS_FILE=$D/shadow_state/.no_clients LEMON_CAP_ENFORCE=0
unset LEMON_L1_ADMIN_TOKEN LEMON_L1_CLIENT_TOKENS LEMON_L1_SOURCE_AUTH
export LEMON_SBX_MODE=strict
setsid $D/lemoncore_v126 8899 8790 0 >>$S/shadow.out 2>>$S/shadow.err </dev/null &
echo $! > $S/shadow.pid
sleep 2
echo PID=$(cat $S/shadow.pid)
curl -s -m 3 http://127.0.0.1:8899/version; echo
