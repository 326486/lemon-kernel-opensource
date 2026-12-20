#!/system/bin/sh
D=/data/小柠檬资源/_tmp_lc/v128
S=$D/shadow
ST=$D/shadow_state
mkdir -p $S/plugins $S/legacy $S/mem $S/tasks $S/logs $ST
cp -f $D/*.json $S/plugins/ 2>/dev/null
rm -rf $ST
mkdir -p $ST
printf 'ADMINV128SHADOW\n' > $ST/admin.tok; chmod 600 $ST/admin.tok
printf 'client:cl_shadow=CLIENTV128SHADOW\nreadonly:ro_shadow=READONLYV128SHADOW\n' > $ST/client.tok; chmod 600 $ST/client.tok
export LEMON_PLUGIN_DIR=$S/plugins LEMON_LEGACY_DIR=$S/legacy LEMON_MEM_DIR=$S/mem LEMON_TASKS_DIR=$S/tasks LEMON_LOG_DIR=$S/logs
export LEMON_BLTIN=0 LEMON_EXECD=1 LEMON_WATCH=0 LEMON_WATCH_BPF=0
export LEMON_STATE_DIR=$ST LEMON_L1_AUDIT=$S/audit.jsonl
export LEMON_L1_ADMIN_FILE=$ST/admin.tok LEMON_L1_CLIENT_TOKENS_FILE=$ST/client.tok LEMON_L1_SOURCE_AUTH=1
export LEMON_CAP_ENFORCE=1 LEMON_CAP_DEFAULT=readonly
export LEMON_SBX_MODE=off LEMON_SBX_CLIENT_MODE=standard LEMON_SBX_READONLY_MODE=standard
unset LEMON_L1_ADMIN_TOKEN LEMON_L1_CLIENT_TOKENS
setsid $D/lemoncore_v128 8899 8790 0 >>$S/shadow.out 2>>$S/shadow.err </dev/null &
echo $! > $S/shadow.pid
sleep 2
echo PID=$(cat $S/shadow.pid)
curl -s -m 3 http://127.0.0.1:8899/version; echo
