#!/system/bin/sh
# build.sh — lemon-a11y v15.21.0-sock（合并 15.20-flow + LocalSocket 旁路）
# 仓库脱敏版：keystore 路径与口令用环境变量传入：KS=/path/a11y.keystore KS_PASS=*** sh build.sh
# 新增（均默认关闭、Bundle 灰度，fail-closed）：
#   fb=orb 第四档兜底（FAST+旋转rBRIEF+汉明+简易RANSAC，仅树/模板/环投影全失败且显式开启）；
#   waituntil 事件驱动等待（事件门即时唤醒，复用 matches/idle，250ms 保守回退）；
#   vg=1 局域网 grounding 侧车（短超时，不可用静默回退，本机执行/审计不变）；
#   wd 自愈心跳看门狗（主线程 ping/ack + 软/硬恢复，不碰定时回归）；
#   winshot 按窗截屏 takeScreenshotOfWindow(API34)，失败回退全屏，保守共用 ShotGate；
#   style=minjerk 拟人手势 / fling style=phys 弹道物理化。
# 已具备不重造：do/doSteps 脚本流（repeat/until/when/unless/subgoal/budget/escalate）。
# 零行为变化：不新增权限（INTERNET/cleartext 已在 manifest）、不改动 96 op 语义与 OK/ERR/WARN/BLOCK/NONE 前缀。
set -e
cd /data/local/tmp/a11y7/build_vc93
T=/data/adb/lemon_kernel/toolchain/bin
AJAR=/data/local/tmp/p35/android-35/android.jar
grep -o 'versionCode="[^"]*"' AndroidManifest.xml
grep -o 'versionName="[^"]*"' AndroidManifest.xml
rm -rf out cls res.zip unsigned.apk aligned.apk classes.dex a11y93.apk
mkdir -p out cls
$T/aapt2 compile --dir res -o res.zip >/dev/null
$T/aapt2 link -o unsigned.apk -I $AJAR --manifest AndroidManifest.xml -R res.zip --java out --min-sdk-version 26 --target-sdk-version 28 >/dev/null
$T/javac -encoding UTF-8 -source 8 -target 8 -bootclasspath $AJAR -classpath $AJAR -d cls $(cat srcs.txt) 2>&1 | tail -40
$T/d8 --lib $AJAR --min-api 26 --output . cls/com/lemon/a11y/*.class 2>&1 | tail -10
$T/zip -j unsigned.apk classes.dex >/dev/null 2>&1 || zip -j unsigned.apk classes.dex >/dev/null
$T/zipalign -f 4 unsigned.apk aligned.apk
: "${KS:?set KS=keystore path}" ; : "${KS_PASS:?set KS_PASS=keystore password}"
$T/apksigner sign --ks "$KS" --ks-pass "pass:$KS_PASS" --key-pass "pass:$KS_PASS" --out a11y93.apk aligned.apk
ls -la a11y93.apk
echo BUILD93_OK

