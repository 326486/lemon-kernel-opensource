#!/bin/sh
# 回归测试：贾爷V5 2026-12-10 反馈的三个问题（MT帖 tid=176840）
# 用法: 在已部署内核的设备上以 root 运行:  sh regression_261210_jiaye.sh [端口，默认8791]
# 1) shell_exec_root 退出码不被 head 管道吃掉
# 2) dumpsys_list / pm_list_pkg 空 filter 不报 "no REGEX"
# 3) 热重载：备用标志路径 /data/adb/lemon_kernel/.reload_req 可触发，
#    且插件目录文件变化被主循环自动感知（需 1.4.0+ 重编译版内核）
PORT=${1:-8791}
BASE="http://127.0.0.1:$PORT"
PASS=0; FAIL=0
ok(){ echo "[PASS] $1"; PASS=$((PASS+1)); }
bad(){ echo "[FAIL] $1"; FAIL=$((FAIL+1)); }

call(){  # call <tool-name> <json-args> —— 走 MCP tools/call
  curl -s -m 60 -X POST "$BASE/" -H 'Content-Type: application/json' \
    -d "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"$1\",\"arguments\":$2}}"
}

echo "== 1) shell_exec_root 退出码 =="
r=$(call shell_exec_root '{"cmd":"exit 7"}' | grep -o '\[exit=[0-9]*\]' | head -1)
[ "$r" = "[exit=7]" ] && ok "退出码保留 ($r)" || bad "退出码丢失或错误: got='$r' want='[exit=7]'"

echo "== 2) 空过滤参数 =="
r=$(call dumpsys_list '{"filter":""}')
echo "$r" | grep -q 'no REGEX' && bad "dumpsys_list 空 filter 报 no REGEX" || ok "dumpsys_list 空 filter 正常"
r=$(call pm_list_pkg '{"filter":""}')
echo "$r" | grep -q 'no REGEX' && bad "pm_list_pkg 空 filter 报 no REGEX" || ok "pm_list_pkg 空 filter 正常"

echo "== 3) 热重载标志路径 =="
# 3a. 备用路径标志应被内核主循环消费（1.4.0+ 重编译版）
: > /data/adb/lemon_kernel/.reload_req
sleep 3
[ -f /data/adb/lemon_kernel/.reload_req ] && bad "备用标志未被消费（内核需更新到含 dir_stamp 监视的版本）" || ok "备用标志被内核消费"
# 3b. 插件目录变化自动重载：新增一个探针插件后 tools/list 应出现
probe=/data/adb/lemon_kernel/plugins/zz_probe_regression.json
echo '{"name":"zz_probe_regression","desc":"回归探针","params":"","required":"","timeoutMs":5000,"cmd":"echo probe_ok"}' > "$probe"
sleep 3
if call zz_probe_regression '{}' | grep -q 'probe_ok'; then
  ok "插件目录变化自动重载生效"
else
  bad "新增插件未被自动加载（内核需更新到含 dir_stamp 监视的版本）"
fi
rm -f "$probe"
sleep 3

echo "----"
echo "pass=$PASS fail=$FAIL"
[ "$FAIL" -eq 0 ]
