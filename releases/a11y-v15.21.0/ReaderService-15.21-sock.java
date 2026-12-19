package com.lemon.a11y;

import android.accessibilityservice.AccessibilityService;
import android.accessibilityservice.GestureDescription;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorSpace;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.hardware.HardwareBuffer;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Display;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityWindowInfo;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FileWriter;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.regex.Pattern;
import org.json.JSONArray;
import org.json.JSONObject;

public class ReaderService extends AccessibilityService {
  public static final String VERSION = "15.21.0-sock";
  private static String zeroPkg = "";
  private static long zeroAt = 0;
  public static final String CAPS = "dump,tsv,compact,windows,text,find,wait,click,longclick,doubleclick,settext,focus,clear,tap,longpress,doubletap,swipe,pinch,scroll,global,nodeaction,screenshot,passive,selftest,clip,admin,tapnode,scrollfind,open,current,skipad,human,settle,fling,type,flick,inertia,waitstable,dismiss,batch,tapfind,sig,screen,paste,imeenter,wake,verify,grid,boxes,hash,waitchange,at,tapidx,doctor,macro,guard,observe,pasteat,dismissperm,guardat,waitgone,dismissad,redact,entities,brief,scan,tapent,vistap,visinfo,unblock,waitfor,do,trace,stats,deeplink,policy,snapshot,shotom,omni,visfind,visclick,tplsave,pixsig,viswait,visloop,visself,tplbatch,vismap,tapx,tplcheck,pagesig,probe,loopguard,aim,delta,collect,tplmeta,ntap,waituntil,wd,vg,waitquiet,sock,sem";
  private static ReaderService inst;
  private Handler main;
  private volatile boolean passive = false;
  private volatile long lastEventAt = 0;
  private volatile long eventCount = 0;
  private volatile long serviceStartAt = 0;
  private volatile java.util.List<AccessibilityNodeInfo> annotated = new ArrayList<AccessibilityNodeInfo>();
  private volatile int[] annotatedVis = null;   // v15.16：截图绘框时的视觉框快照（编号叠层回点对齐）
  private volatile long annotatedAt = 0;
  private volatile long lastPassiveAt = 0;
  private volatile String lastPkg = "";
  private volatile int lastEventType = 0;
  private volatile long seq = 0;
  private volatile boolean compactMode = false;
  private final java.util.Random rnd = new java.util.Random();
  private volatile boolean human = true;
  private volatile int sigNodes = 0;
  private volatile long sigMs = 0;
  private volatile long sigAt = 0;
  private volatile int sigLast = 0;
  private volatile int sigCap = 500;
  private volatile int lastEntSig = 0;
  private volatile boolean guardOn = true;
  private volatile int settleBudget = 350;
  private volatile boolean safeTap = false;
  // ===== v15.18-base 批次A：四项能力灰度开关，默认全部关闭（fail-closed），按请求 Bundle 开启，不持久化 =====
  private volatile boolean shotPace = false;    // 截图主动 pacing 门控（333ms 前置节流）
  private volatile boolean frameCache = false;  // 跨消费者单帧缓存（替代重复 JPEG 落盘解码）
  private volatile boolean gestRetry = false;   // 手势三分类 + 瞬态有限重试
  private volatile boolean realCut = false;     // visualDetect 用真实 insets 替换硬编码 26/28dp
  private final ShotGate shotGate = new ShotGate();
  private static final int GEST_COMPLETED = 0, GEST_CANCELLED = 1, GEST_TRANSIENT = 2;
  private volatile long sigCacheAt = 0;
  private volatile int sigCacheVal = 0;
  private final Object gestureLock = new Object();
  // v15.3-safe：ACT 每条广播一个线程并发进 act()，共享缓存字段互踩 → 可重入监视器串行化（do/batch 同线程嵌套调 act 不会自锁）
  private static final Object actLock = new Object();
  private volatile long lastGestureAt = 0;
  private volatile long lastPixPh = 0;
  private final Object lgLock = new Object();
  private final String[] lgSigs = new String[16];
  private final String[] lgPkgs = new String[16];
  private final long[] lgTs = new long[16];
  private int lgHead = 0, lgCount = 0;
  private volatile String visPkg = "";
  private volatile long idleTrimAt = 0;
  private Runnable idleTrimR = null;

  // ===== v15.20-flow 批次C：全部默认关闭/空，fail-closed =====
  // waituntil 事件驱动等待门：onAccessibilityEvent 每次自增并 notifyAll，等待方据此即时唤醒
  private final Object evGate = new Object();
  private volatile long evGateSeq = 0;
  // 自愈心跳看门狗（默认不启动，wd=1 才启动并持久化）
  private Watchdog watchdog = null;
  private volatile boolean wdOn = false;
  // vg 局域网 grounding 侧车：默认空串=关闭；仅 vg=1 且配置了 url 才发请求，任何失败静默回退本机
  private volatile String vgUrl = "";

  public static ReaderService get() { return inst; }
  public boolean isPassive() { return passive; }

  @Override protected void onServiceConnected() {
    inst = this;
    serviceStartAt = System.currentTimeMillis();
    main = new Handler(Looper.getMainLooper());
    startHeartbeat();
    writeCaps();
    startSock();
    ttlSweep();
    // v15.5-fix：重新绑定（无障碍被系统 kill/重连）后清掉上一代会话的缓存，避免拿旧树/旧框/旧热区做判断
    try {
      entCache = new java.util.ArrayList<AccessibilityNodeInfo>();
      entSig = -1; entPkg = ""; entEvt = -1;
      visBoxes = null; visAt = 0;
      annotated = new java.util.ArrayList<AccessibilityNodeInfo>(); annotatedAt = 0; annotatedVis = null;
      sigCacheAt = 0;
      synchronized (hotSpot) { hotSpot.clear(); }
    } catch (Throwable t) {}
    // v15.20-flow：恢复持久化的看门狗/侧车设置（默认关闭，文件不存在即保持关闭）
    try {
      String wds = readFile(new File(getFilesDir(), "wd.state"));
      wdOn = "on".equals(wds == null ? "" : wds.trim());
      String vgs = readFile(new File(getFilesDir(), "vg.url"));
      vgUrl = vgs == null ? "" : vgs.trim();
      if (wdOn) startWatchdog();
    } catch (Throwable t) {}
  }

  /** v15.8-tap：最近 16 条无障碍事件环形缓冲（type/pkg/ts）→ observe.events */
  private static final int EVRING = 16;
  private final int[] evRingType = new int[EVRING];
  private final String[] evRingPkg = new String[EVRING];
  private final long[] evRingTs = new long[EVRING];
  private int evRingHead = 0, evRingCount = 0;
  private final Object evRingLock = new Object();

  @Override public void onAccessibilityEvent(android.view.accessibility.AccessibilityEvent e) {
    long evNow = System.currentTimeMillis();
    lastEventAt = evNow;
    sigCacheAt = 0;
    eventCount++;
    // v15.20-flow：事件门信号，唤醒 waituntil 的事件驱动等待（带超时，等待方仍会保守复核条件）
    synchronized (evGate) { evGateSeq++; evGate.notifyAll(); }
    if (e != null) {
      int evType = e.getEventType();
      String evPkg = e.getPackageName() != null ? e.getPackageName().toString() : "";
      lastEventType = evType;
      if (evPkg.length() > 0) lastPkg = evPkg;
      synchronized (evRingLock) {
        evRingType[evRingHead] = evType;
        evRingPkg[evRingHead] = evPkg;
        evRingTs[evRingHead] = evNow;
        evRingHead = (evRingHead + 1) % EVRING;
        if (evRingCount < EVRING) evRingCount++;
      }
    }
    if (!passive) return;
    long now = System.currentTimeMillis();
    if (now - lastPassiveAt < 300) return;
    lastPassiveAt = now;
    final long mySeq = ++seq;
    new Thread(new Runnable() { public void run() { writePassive(mySeq); } }).start();
  }

  @Override public void onInterrupt() {}
  @Override public void onDestroy() {
    passive = false;
    stopSock();
    // v15.10-harden：注销心跳链/空闲清理回调，旧实例不再被 Handler 残留引用继续调度
    try {
      if (main != null) {
        if (idleTrimR != null) main.removeCallbacks(idleTrimR);
        main.removeCallbacks(heartbeatR);
      }
    } catch (Throwable t) {}
    hbStarted = false;
    inst = null;
    super.onDestroy();
  }

  public void setPassive(boolean on) {
    passive = on;
    writeFile(new File(getFilesDir(), "passive.state"), on ? "on" : "off");
    if (on) { final long s = ++seq; new Thread(new Runnable() { public void run() { writePassive(s); } }).start(); }
  }

  private boolean hbStarted = false;
  private final Runnable heartbeatR = new Runnable() {
    public void run() {
      try {
        String s = "ts=" + System.currentTimeMillis() + " pid=" + android.os.Process.myPid()
            + " ver=" + VERSION + " passive=" + (passive ? 1 : 0)
            + " lastEvent=" + lastEventAt + " seq=" + seq;
        writeFile(new File(getFilesDir(), "heartbeat"), s);
      } catch (Throwable t) {}
      try { main.postDelayed(this, 30000); } catch (Throwable t) {}
    }
  };
  private void startHeartbeat() {
    if (hbStarted) return;
    hbStarted = true;
    main.post(heartbeatR);
  }

  private void writeCaps() {
    try { writeFile(new File(getFilesDir(), "capabilities"), CAPS + "\nversion=" + VERSION + "\n"); } catch (Throwable t) {}
  }

  // ---------------- dump ----------------

  public static class Row {
    String pkg = "", cls = "", text = "", desc = "", rid = "";
    int x1, y1, x2, y2;
    boolean clickable, editable, enabled, visible, selected, checked, scrollable, focused;
    int clickDist = -1, depth = 0, winId = -1, winType = -1;
    String winPkg = "";
  }

  private static String esc(String s) {
    if (s == null) return "";
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;");
  }
  private static String tsv(String s) {
    if (s == null) return "";
    s = s.replace('\t', ' ').replace('\n', ' ').replace('\r', ' ');
    if (s.length() > 300) s = s.substring(0, 300);
    return s;
  }
  private static String s(CharSequence c) { return c == null ? "" : c.toString(); }

  private static int clickDist(AccessibilityNodeInfo n) {
    int up = 0; AccessibilityNodeInfo c = n;
    while (c != null && up <= 6) { if (c.isClickable()) return up; c = c.getParent(); up++; }
    return -1;
  }

  private void walk(AccessibilityNodeInfo n, StringBuilder x, StringBuilder t, int d,
                    int winId, int winType, String winPkg) {
    if (n == null || d > 40) return;
    Rect r = new Rect(); n.getBoundsInScreen(r);
    String cls = s(n.getClassName()), tx = s(n.getText()), de = s(n.getContentDescription()), rid = s(n.getViewIdResourceName());
    boolean ck = n.isClickable(), ed = n.isEditable(), en = n.isEnabled(), vis = n.isVisibleToUser();
    boolean sel = n.isSelected(), chk = n.isChecked(), sc = n.isScrollable(), fo = n.isFocused();
    int cd = clickDist(n);
    boolean meaningful = tx.length() > 0 || de.length() > 0 || ck || ed || sc || chk;
    if (compactMode && !meaningful) {
      for (int i = 0; i < n.getChildCount(); i++) walk(n.getChild(i), x, t, d + 1, winId, winType, winPkg);
      return;
    }
    x.append("<node c=\"").append(esc(cls)).append("\" t=\"").append(esc(tx))
      .append("\" d=\"").append(esc(de)).append("\" r=\"").append(esc(rid))
      .append("\" ck=\"").append(ck).append("\" cd=\"").append(cd)
      .append("\" ed=\"").append(ed).append("\" en=\"").append(en)
      .append("\" vis=\"").append(vis).append("\" sel=\"").append(sel)
      .append("\" chk=\"").append(chk).append("\" sc=\"").append(sc)
      .append("\" f=\"").append(fo).append("\" dep=\"").append(d)
      .append("\" b=\"[").append(r.left).append(",").append(r.top).append("][").append(r.right).append(",").append(r.bottom).append("]\"/>\n");
    t.append(winId).append('\t').append(tsv(winPkg)).append('\t')
      .append(r.left).append('\t').append(r.top).append('\t').append(r.right).append('\t').append(r.bottom).append('\t')
      .append(tsv(cls)).append('\t').append(tsv(tx)).append('\t').append(tsv(de)).append('\t').append(tsv(rid)).append('\t')
      .append(ck ? 1 : 0).append('\t').append(cd).append('\t').append(ed ? 1 : 0).append('\t').append(en ? 1 : 0).append('\t')
      .append(vis ? 1 : 0).append('\t').append(sel ? 1 : 0).append('\t').append(chk ? 1 : 0).append('\t').append(sc ? 1 : 0)
      .append('\t').append(d).append('\t').append(tsv(s(n.getPackageName()))).append('\n');
    for (int i = 0; i < n.getChildCount(); i++) walk(n.getChild(i), x, t, d + 1, winId, winType, winPkg);
  }

  public boolean dump(File xmlOut, File tsvOut, String mode) {
    try {
      compactMode = "compact".equals(mode);
      List<AccessibilityWindowInfo> ws = getWindows();
      if (ws == null || ws.isEmpty()) return false;
      StringBuilder x = new StringBuilder("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<windows>\n");
      StringBuilder t = new StringBuilder("win\twpkg\tx1\ty1\tx2\ty2\tcls\ttext\tdesc\trid\tclickable\tclickdist\teditable\tenabled\tvisible\tselected\tchecked\tscrollable\tdepth\tnpkg\n");
      int n = 0;
      for (AccessibilityWindowInfo win : ws) {
        AccessibilityNodeInfo root = win.getRoot();
        if (root == null) continue;
        Rect wr = new Rect(); win.getBoundsInScreen(wr);
        String wp = s(root.getPackageName());
        x.append("<window id=\"").append(win.getId()).append("\" type=\"").append(win.getType())
         .append("\" layer=\"").append(win.getLayer()).append("\" active=\"").append(win.isActive())
         .append("\" pkg=\"").append(esc(wp)).append("\" b=\"[").append(wr.left).append(",").append(wr.top)
         .append("][").append(wr.right).append(",").append(wr.bottom).append("]\">\n");
        walk(root, x, t, 0, win.getId(), win.getType(), wp);
        x.append("</window>\n");
        n++;
      }
      x.append("</windows>\n");
      if (n == 0) return false;
      atomic(xmlOut, x.toString());
      atomic(tsvOut, t.toString());
      return true;
    } catch (Throwable e) { return false; }
  }

  // ===== v15.18：常驻 LocalSocket 只读旁路（abstract AF_UNIX，JSON line 协议；白名单只读 op）=====
  public static final String SOCK_NAME = "lemon.a11y";
  private volatile Thread sockThread;
  private volatile android.net.LocalServerSocket sockSrv;
  private volatile String sockToken = "";
  private volatile int sockReq = 0, sockErr = 0;

  private void startSock() {
    stopSock();
    sockThread = new Thread(new Runnable() { public void run() {
      android.net.LocalServerSocket ss = null;
      Throwable lastErr = null;
      for (int a = 0; a < 3 && ss == null; a++) {
        try { ss = new android.net.LocalServerSocket(SOCK_NAME); }
        catch (Throwable t) { lastErr = t; try { Thread.sleep(180); } catch (Throwable e) {} }
      }
      if (ss == null) {
        try { writeFile(new File(getFilesDir(), "sock.status"), "err=" + (lastErr == null ? "null" : lastErr.getClass().getSimpleName() + ":" + lastErr.getMessage()) + " ts=" + System.currentTimeMillis()); } catch (Throwable t) {}
        return;
      }
      sockSrv = ss;
      sockToken = Long.toHexString(new java.util.Random().nextLong()) + Long.toHexString(System.nanoTime());
      try { writeFile(new File(getFilesDir(), "sock.token"), sockToken); } catch (Throwable t) {}
      try { writeFile(new File(getFilesDir(), "sock.status"), "listen=" + SOCK_NAME + " pid=" + android.os.Process.myPid() + " ts=" + System.currentTimeMillis()); } catch (Throwable t) {}
      try {
        while (true) {
          final android.net.LocalSocket cli = ss.accept();
          if (cli == null) continue;
          Thread ct = new Thread(new Runnable() { public void run() { serveSock(cli); } }, "lemon-sock-conn");
          ct.setDaemon(true);
          ct.start();
        }
      } catch (Throwable t) {
        if (sockSrv == ss) {
          try { writeFile(new File(getFilesDir(), "sock.status"), "err=" + t.getClass().getSimpleName() + ":" + t.getMessage() + " ts=" + System.currentTimeMillis()); } catch (Throwable t2) {}
        }
      }
    } }, "lemon-sock");
    sockThread.setDaemon(true);
    sockThread.start();
  }

  private void stopSock() {
    try { if (sockSrv != null) sockSrv.close(); } catch (Throwable t) {}
    sockSrv = null;
    Thread t = sockThread;
    sockThread = null;
    if (t != null) t.interrupt();
  }

  private static boolean sockReadOnly(String op) {
    return "ping".equals(op) || "sock".equals(op) || "find".equals(op) || "entities".equals(op) || "brief".equals(op)
        || "windows".equals(op) || "pagesig".equals(op) || "screen".equals(op) || "doctor".equals(op)
        || "stats".equals(op) || "probe".equals(op) || "waitquiet".equals(op) || "observe".equals(op)
        || "at".equals(op) || "visinfo".equals(op) || "sem".equals(op) || "waituntil".equals(op);
  }

  private void serveSock(android.net.LocalSocket cli) {
    java.io.BufferedReader br = null;
    java.io.PrintWriter pw = null;
    try {
      br = new java.io.BufferedReader(new java.io.InputStreamReader(cli.getInputStream(), "UTF-8"));
      pw = new java.io.PrintWriter(new java.io.OutputStreamWriter(cli.getOutputStream(), "UTF-8"), true);
      String line;
      while ((line = br.readLine()) != null) {
        line = line.trim();
        if (line.length() == 0) continue;
        JSONObject req;
        try { req = new JSONObject(line); } catch (Throwable t) { pw.println("{\"ok\":0,\"err\":\"bad json\"}"); continue; }
        String op = req.optString("op", "");
        sockReq++;
        if ("ping".equals(op)) {
          pw.println("{\"ok\":1,\"pong\":1,\"ver\":\"" + jesc(VERSION) + "\",\"pid\":" + android.os.Process.myPid() + "}");
          continue;
        }
        if (!sockReadOnly(op)) { sockErr++; pw.println("{\"ok\":0,\"err\":\"readonly op not allowed\"}"); continue; }
        if (sockToken.length() > 0 && !sockToken.equals(req.optString("token", ""))) { sockErr++; pw.println("{\"ok\":0,\"err\":\"unauthorized\"}"); continue; }
        Bundle b = new Bundle();
        b.putString("op", op);
        java.util.Iterator<String> it = req.keys();
        while (it.hasNext()) {
          String k = it.next();
          if ("op".equals(k)) continue;
          Object v = req.opt(k);
          if (v != null && !JSONObject.NULL.equals(v)) b.putString(k, String.valueOf(v));
        }
        java.io.StringWriter sw = new java.io.StringWriter();
        long t0 = System.currentTimeMillis();
        boolean ok = false;
        try { ok = act(b, sw); } catch (Throwable t) { try { sw.write("ERR: " + t.getClass().getSimpleName()); } catch (Throwable t2) {} }
        String out = sw.toString();
        JSONObject resp = new JSONObject();
        resp.put("ok", ok ? 1 : 0);
        resp.put("op", op);
        resp.put("ms", System.currentTimeMillis() - t0);
        resp.put("out", out);
        pw.println(resp.toString());
      }
    } catch (Throwable t) {
      sockErr++;
    } finally {
      try { if (pw != null) pw.close(); } catch (Throwable t) {}
      try { if (br != null) br.close(); } catch (Throwable t) {}
      try { cli.close(); } catch (Throwable t) {}
    }
  }

  // ===== v15.18：Android 16 无障碍语义读取（反射兼容 API 36，旧系统静默降级）=====
  private static Object reflCall(Object obj, String name) {
    try {
      java.lang.reflect.Method m = obj.getClass().getMethod(name);
      m.setAccessible(true);
      return m.invoke(obj);
    } catch (Throwable t) { return null; }
  }

  private String semReport() {
    StringBuilder sb = new StringBuilder("OK sdk=").append(Build.VERSION.SDK_INT);
    String[] probes = new String[] {"getChecked", "isFieldRequired", "getExpandedState", "getSupplementalDescription", "getLabeledByList"};
    StringBuilder api = new StringBuilder();
    for (int i = 0; i < probes.length; i++) {
      boolean ok = false;
      try { AccessibilityNodeInfo.class.getMethod(probes[i]); ok = true; } catch (Throwable t) {}
      if (i > 0) api.append(',');
      api.append(probes[i]).append('=').append(ok ? 1 : 0);
    }
    sb.append(" api=").append(api);
    List<AccessibilityNodeInfo> nodes = new ArrayList<AccessibilityNodeInfo>();
    try {
      List<AccessibilityWindowInfo> ws = getWindows();
      if (ws != null) {
        List<AccessibilityNodeInfo> roots = new ArrayList<AccessibilityNodeInfo>();
        for (AccessibilityWindowInfo win : ws) {
          if (win == null) continue;
          boolean act = false; AccessibilityNodeInfo r = null;
          try { act = win.isActive(); r = win.getRoot(); } catch (Throwable t) {}
          if (r != null && act) roots.add(r);
        }
        if (roots.isEmpty()) for (AccessibilityWindowInfo win : ws) { try { AccessibilityNodeInfo r = win.getRoot(); if (r != null) roots.add(r); } catch (Throwable t) {} }
        for (int ri = 0; ri < roots.size() && nodes.size() < 400; ri++) {
          ArrayList<AccessibilityNodeInfo> st = new ArrayList<AccessibilityNodeInfo>();
          st.add(roots.get(ri));
          while (!st.isEmpty() && nodes.size() < 400) {
            AccessibilityNodeInfo n = st.remove(st.size() - 1);
            if (n == null) continue;
            nodes.add(n);
            int cc = 0; try { cc = n.getChildCount(); } catch (Throwable t) {}
            for (int ci = 0; ci < cc && nodes.size() < 400; ci++) { try { AccessibilityNodeInfo c = n.getChild(ci); if (c != null) st.add(c); } catch (Throwable t) {} }
          }
        }
      }
    } catch (Throwable t) {}
    int nChecked = 0, nReq = 0, nExp = 0, nSupp = 0, nLbl = 0;
    StringBuilder lines = new StringBuilder();
    for (int i = 0; i < nodes.size(); i++) {
      AccessibilityNodeInfo n = nodes.get(i);
      StringBuilder fl = new StringBuilder();
      Object ck = reflCall(n, "getChecked");
      if (ck instanceof Integer) { int cv = (Integer) ck; if (cv != 0) { nChecked++; fl.append("chk=").append(cv).append(' '); } }
      else if (ck instanceof Boolean && (Boolean) ck) { nChecked++; fl.append("chk=1 "); }
      Object rq = reflCall(n, "isFieldRequired");
      if (rq instanceof Boolean && (Boolean) rq) { nReq++; fl.append("req=1 "); }
      Object ex = reflCall(n, "getExpandedState");
      if (ex instanceof Integer) { int ev = (Integer) ex; if (ev != 0) { nExp++; fl.append("exp=").append(ev).append(' '); } }
      Object sd = reflCall(n, "getSupplementalDescription");
      if (sd != null && sd.toString().length() > 0) { nSupp++; String ss = sd.toString(); if (ss.length() > 40) ss = ss.substring(0, 40); fl.append("supp=").append(ss).append(' '); }
      Object lb = reflCall(n, "getLabeledByList");
      if (lb instanceof List) { int lc = ((List) lb).size(); if (lc > 1) { nLbl++; fl.append("lbl=").append(lc).append(' '); } }
      if (fl.length() > 0 && lines.length() < 1800) {
        Rect b = new Rect(); try { n.getBoundsInScreen(b); } catch (Throwable t) {}
        String tx = s(n.getText()); if (tx.length() > 30) tx = tx.substring(0, 30);
        String de = s(n.getContentDescription()); if (de.length() > 30) de = de.substring(0, 30);
        lines.append("\n").append(i).append('|').append(b.left).append(',').append(b.top).append(',').append(b.right).append(',').append(b.bottom)
            .append('|').append(tx).append('|').append(de).append('|').append(s(n.getClassName())).append('|').append(fl.toString().trim());
      }
    }
    sb.append(" nodes=").append(nodes.size()).append(" checked=").append(nChecked).append(" required=").append(nReq)
      .append(" expanded=").append(nExp).append(" supp=").append(nSupp).append(" multiLabel=").append(nLbl);
    if (lines.length() > 0) sb.append(lines);
    return sb.toString();
  }

  private void writePassive(long mySeq) {
    try {
      List<AccessibilityWindowInfo> ws = getWindows();
      if (ws == null) return;
      StringBuilder x = new StringBuilder("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<windows seq=\"" + mySeq + "\" ts=\"" + System.currentTimeMillis() + "\" pkg=\"" + esc(lastPkg) + "\">\n");
      StringBuilder t = new StringBuilder("win\twpkg\tx1\ty1\tx2\ty2\tcls\ttext\tdesc\trid\tclickable\tclickdist\teditable\tenabled\tvisible\tselected\tchecked\tscrollable\tdepth\tnpkg\n");
      int n = 0;
      for (AccessibilityWindowInfo win : ws) {
        AccessibilityNodeInfo root = win.getRoot();
        if (root == null) continue;
        String wp = s(root.getPackageName());
        x.append("<window id=\"").append(win.getId()).append("\" type=\"").append(win.getType())
         .append("\" active=\"").append(win.isActive()).append("\" pkg=\"").append(esc(wp)).append("\">\n");
        walk(root, x, t, 0, win.getId(), win.getType(), wp);
        x.append("</window>\n"); n++;
      }
      x.append("</windows>\n");
      if (n > 0) {
        File f = getFilesDir();
        atomic(new File(f, "latest.xml"), x.toString());
        atomic(new File(f, "latest.tsv"), t.toString());
        writeFile(new File(f, "latest.stats"), "seq=" + mySeq + " ts=" + System.currentTimeMillis() + " pkg=" + lastPkg + " type=" + lastEventType);
      }
    } catch (Throwable e) {}
  }

  /** v15.10-harden：写失败不覆盖原文件；writer finally 关闭；rename 失败（跨挂载/锁）手动复制兜底 */
  private void atomic(File f, String data) {
    File t = new File(f.getParentFile(), f.getName() + ".tmp");
    FileWriter w = null;
    boolean wrote = false;
    try { w = new FileWriter(t); w.write(data); wrote = true; }
    catch (Throwable e) {}
    finally { if (w != null) try { w.close(); } catch (Throwable e) {} }
    if (!wrote) return;
    try {
      if (f.exists()) f.delete();
      if (!t.renameTo(f)) {
        java.io.FileInputStream in = null; java.io.FileOutputStream fo = null;
        try {
          in = new java.io.FileInputStream(t); fo = new java.io.FileOutputStream(f);
          byte[] buf = new byte[8192]; int r;
          while ((r = in.read(buf)) > 0) fo.write(buf, 0, r);
          t.delete();
        } finally {
          if (in != null) try { in.close(); } catch (Throwable e2) {}
          if (fo != null) try { fo.close(); } catch (Throwable e2) {}
        }
      }
    } catch (Throwable e) {}
  }
  private void writeFile(File f, String data) { atomic(f, data); }

  // ---------------- selectors ----------------

  /** v15.12 (C2)：entVisit/entSeen 共享计数与集合统一走 entLock，避免被动线程/广播线程并发改写 */
  private final Object entLock = new Object();
  private List<AccessibilityNodeInfo> matches(String text, String desc, String id, boolean regex) {
    synchronized (entLock) { return matchesLocked(text, desc, id, regex); }
  }
  private List<AccessibilityNodeInfo> matchesLocked(String text, String desc, String id, boolean regex) {
    if (text != null && text.isEmpty()) text = null;
    if (desc != null && desc.isEmpty()) desc = null;
    if (id != null && id.isEmpty()) id = null;
    List<AccessibilityNodeInfo> out = new ArrayList<AccessibilityNodeInfo>();
    if (text == null && desc == null && id == null) return out;
    entVisit = 0;
    List<AccessibilityWindowInfo> ws = getWindows();
    if (ws == null) return out;
    Pattern pt = null, pd = null, pi = null;
    try {
      if (regex) {
        if (text != null) pt = Pattern.compile(text);
        if (desc != null) pd = Pattern.compile(desc);
        if (id != null) pi = Pattern.compile(id);
      }
    } catch (Throwable e) { return out; }
    // v15.21：当前活动窗口优先遍历，避免 launcher/后台窗口节点占满 80 上限或抢占 index=0
    List<AccessibilityNodeInfo> activeRoots = new ArrayList<AccessibilityNodeInfo>();
    List<AccessibilityNodeInfo> otherRoots = new ArrayList<AccessibilityNodeInfo>();
    for (AccessibilityWindowInfo win : ws) {
      if (win == null) continue;
      AccessibilityNodeInfo r = null;
      boolean act = false;
      try { r = win.getRoot(); act = win.isActive(); } catch (Throwable t) {}
      if (r == null) continue;
      if (act) activeRoots.add(r); else otherRoots.add(r);
    }
    for (int k = 0; k < activeRoots.size() && out.size() < 80; k++) {
      dfs(activeRoots.get(k), out, text, desc, id, pt, pd, pi);
    }
    for (int k = 0; k < otherRoots.size() && out.size() < 80; k++) {
      dfs(otherRoots.get(k), out, text, desc, id, pt, pd, pi);
    }
    return out;
  }

  private void dfs(AccessibilityNodeInfo n, List<AccessibilityNodeInfo> out, String text, String desc, String id,
                   Pattern pt, Pattern pd, Pattern pi) {
    if (n == null || out.size() >= 80 || ++entVisit > 9000) return;
    boolean any = false, hit = true;
    String tx = s(n.getText()), de = s(n.getContentDescription()), rid = s(n.getViewIdResourceName());
    if (text != null) { any = true; hit = pt != null ? pt.matcher(tx).find() : tx.contains(text); }
    if (hit && desc != null) { any = true; hit = pd != null ? pd.matcher(de).find() : de.contains(desc); }
    if (hit && id != null) { any = true; hit = pi != null ? pi.matcher(rid).find() : rid.contains(id); }
    if (any && hit) out.add(n);
    for (int i = 0; i < n.getChildCount(); i++) dfs(n.getChild(i), out, text, desc, id, pt, pd, pi);
  }

  private AccessibilityNodeInfo pick(String text, String desc, String id, boolean regex, int index) {
    List<AccessibilityNodeInfo> all = matches(text, desc, id, regex);
    if (all.isEmpty()) return null;
    int i = index < 0 ? 0 : index;
    if (i >= all.size()) i = all.size() - 1;
    if (index <= 0) {
      for (int k = 0; k < all.size(); k++) {
        AccessibilityNodeInfo n = all.get(k);
        if (n.isEnabled() && n.isVisibleToUser()) return n;
      }
    }
    return all.get(i);
  }

  /** v15.18：text→desc→id 兜底链 + 短暂等待（页面转场/弹窗动画期间 selector 偶发空树） */
  private AccessibilityNodeInfo pickAny(String text, String desc, String id, boolean regex, int index) {
    AccessibilityNodeInfo n = pick(text, desc, id, regex, index);
    if (n == null && desc == null && text != null) n = pick(null, text, id, regex, index);
    if (n == null && id == null && text != null) n = pick(null, null, text, regex, index);
    return n;
  }

  private AccessibilityNodeInfo pickWait(String text, String desc, String id, boolean regex, int index, long waitMs) {
    long end = System.currentTimeMillis() + Math.max(0, waitMs);
    while (true) {
      AccessibilityNodeInfo n = pickAny(text, desc, id, regex, index);
      if (n != null) return n;
      long now = System.currentTimeMillis();
      if (now >= end) return null;
      try { Thread.sleep(Math.min(60, Math.max(1, end - now))); } catch (Throwable e) { return null; }
    }
  }

  private AccessibilityNodeInfo clickable(AccessibilityNodeInfo n) {
    int up = 0;
    while (n != null && !n.isClickable() && up < 8) { n = n.getParent(); up++; }
    return n != null && n.isClickable() && n.isEnabled() && n.isVisibleToUser() ? n : null;
  }

  /** v15.8-tap：靶点矩形 ∩ 安全区（系统栏/刘海外）；交集过小或为空返回 null */
  private Rect safeIntersect(Rect target) {
    if (target == null || target.isEmpty()) return null;
    Rect inter = new Rect(target);
    if (!inter.intersect(safeBounds())) return null;
    if (inter.width() < 8 || inter.height() < 8) return null;
    return inter;
  }

  /** v15.9-smart：标签归一化（全角→半角 + 小写 + trim），英文/全角变体匹配更稳 */
  private static String normLabel(String t) {
    if (t == null) return "";
    StringBuilder sb = new StringBuilder(t.length());
    for (int i = 0; i < t.length(); i++) {
      char c = t.charAt(i);
      if (c >= '\uFF01' && c <= '\uFF5E') c = (char) (c - 0xFEE0);
      else if (c == '\u3000') c = ' ';
      sb.append(Character.toLowerCase(c));
    }
    return sb.toString().trim();
  }
  /** v15.9-smart：授权同意类词（绝不代点）；"不允许/don't allow" 属拒绝语，先排除 */
  private static final String[] PERM_ALLOW = new String[] {
      "允许", "同意", "始终", "仅在使用中", "仅本次", "询问", "allow", "always", "while using",
      "only this time", "ask every time", "accept", "agree", "授权", "始终允许", "同意并继续" };
  private static boolean permAllow(String nl) {
    if (nl == null || nl.length() == 0) return false;
    if (nl.contains("不允许") || nl.contains("not allow") || nl.contains("don\'t allow") || nl.contains("不允许")) return false;
    for (int i = 0; i < PERM_ALLOW.length; i++) if (nl.contains(PERM_ALLOW[i])) return true;
    return false;
  }

  private String dismissTip() {
    String[] ks = new String[] {"\u77e5\u9053\u4e86", "\u6211\u77e5\u9053\u4e86", "\u4ee5\u540e\u518d\u8bf4", "\u4e0b\u6b21\u518d\u8bf4", "\u6682\u4e0d\u5f00\u542f",
        "\u7a0d\u540e\u518d\u8bf4", "\u6211\u5df2\u4e86\u89e3", "\u6682\u4e0d\u9700\u8981", "not now", "Not now"};
    AccessibilityNodeInfo n = findAnyText(ks);
    if (n == null || !n.isVisibleToUser()) return null;
    String tx = s(n.getText()), matched = null;
    String ntx = normLabel(tx);
    for (int i = 0; i < ks.length; i++) if (ntx.contains(normLabel(ks[i]))) { matched = ks[i]; break; }
    AccessibilityNodeInfo c = clickable(n);
    String gwt = guardWord(c != null ? c : n);
    if (gwt == null) { Rect gr = new Rect(); n.getBoundsInScreen(gr); if (!gr.isEmpty()) gwt = guardAt(gr.centerX(), gr.centerY()); }
    if (gwt != null) return null;
    boolean ok = false;
    if (c != null) ok = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
    if (!ok) {
      Rect r = new Rect(); n.getBoundsInScreen(r);
      if (!r.isEmpty()) ok = tapAt(r.centerX(), r.centerY(), 60);
    }
    if (ok) {
      try { Thread.sleep(160); } catch (Throwable e) {}
      settleUi(240);
      return matched;
    }
    return null;
  }
  private AccessibilityNodeInfo findAnyText(String[] ks) {
    List<AccessibilityWindowInfo> ws = getWindows();
    if (ws == null) return null;
    int[] c = new int[]{0};
    AccessibilityNodeInfo[] first = new AccessibilityNodeInfo[]{null};
    for (AccessibilityWindowInfo win : ws) {
      AccessibilityNodeInfo r = win.getRoot();
      if (r == null) continue;
      AccessibilityNodeInfo h = dfsAnyText(r, ks, c, first);
      if (h != null) return h;
    }
    return first[0];
  }
  private AccessibilityNodeInfo dfsAnyText(AccessibilityNodeInfo o, String[] ks, int[] c, AccessibilityNodeInfo[] first) {
    if (o == null || ++c[0] > 3000) return null;
    String tx = s(o.getText());
    if (tx.length() > 0) for (int i = 0; i < ks.length; i++) if (tx.contains(ks[i])) {
      if (o.isVisibleToUser() && o.isEnabled()) return o;
      if (first[0] == null) first[0] = o;
      break;
    }
    for (int i = 0; i < o.getChildCount(); i++) {
      AccessibilityNodeInfo h = dfsAnyText(o.getChild(i), ks, c, first);
      if (h != null) return h;
    }
    return null;
  }

  private String dismissPerm() {
    String[] ks = new String[] {"\u6682\u4e0d\u5141\u8bb8", "\u4e0d\u5141\u8bb8", "\u62d2\u7edd", "\u7981\u6b62", "\u53d6\u6d88",
        "\u6682\u4e0d\u5f00\u542f", "Don\'t allow", "Deny", "Cancel", "Not now"};
    for (int i = 0; i < ks.length; i++) {
      AccessibilityNodeInfo n = pick(ks[i], null, null, false, 0);
      if (n == null || !n.isVisibleToUser()) continue;
      // v15.9-smart：授权黑名单——候选标签含「允许/始终允许/同意/allow…」一律跳过，宁放过不误授权
      if (permAllow(normLabel((s(n.getText()) + " " + s(n.getContentDescription())).trim()))) continue;
      String gwp = guardWord(n);
      if (gwp == null) { Rect grp = new Rect(); n.getBoundsInScreen(grp); if (!grp.isEmpty()) gwp = guardAt(grp.centerX(), grp.centerY()); }
      if (gwp != null) continue;
      AccessibilityNodeInfo c = clickable(n);
      boolean ok = false;
      if (c != null) ok = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
      if (!ok) {
        Rect r = new Rect(); n.getBoundsInScreen(r);
        if (!r.isEmpty()) ok = tapAt(r.centerX(), r.centerY(), 60);
      }
      if (ok) {
        try { Thread.sleep(160); } catch (Throwable e) {}
        settleUi(240);
        return ks[i];
      }
    }
    return null;
  }

  private boolean sensitiveLabel(String t) {
    if (t == null) return false;
    String v = t.trim();
    if (v.length() == 0 || v.length() > 16) return false;
    for (int i = 0; i < GUARD_WORDS.length; i++) if (v.contains(GUARD_WORDS[i])) return true;
    if (guardOn) for (int i = 0; i < GUARD_EXTRA.length; i++) if (v.contains(GUARD_EXTRA[i])) return true;
    return false;
  }

  private String guardAt(int gx, int gy) {
    AccessibilityNodeInfo hit = nodeAt(gx, gy);
    if (hit == null) return null;
    AccessibilityNodeInfo c = hit;
    int up = 0;
    while (c != null && up < 4) {
      try { if (c.isPassword()) return "password"; } catch (Throwable e) {}
      if (c.isEditable()) { String gw = guardWord(c); if (gw != null) return gw; }
      String tx0 = s(c.getText()), de0 = s(c.getContentDescription());
      if (sensitiveLabel(tx0)) return tx0.trim();
      if (sensitiveLabel(de0)) return de0.trim();
      if (c.isClickable()) break;
      c = c.getParent();
      up++;
    }
    return null;
  }

  private String dismissAd() {
    String[] ks = new String[] {"\u8df3\u8fc7\u5e7f\u544a", "\u8df3\u8fc7\u6b64\u5e7f\u544a", "\u8df3\u8fc7\u5e7f\u544a\u7247",
      "\u5173\u95ed\u5e7f\u544a", "\u5173\u95ed\u6b64\u5e7f\u544a", "\u8df3\u8fc7", "SKIP", "Skip", "skip", "Skip Ad", "Close ad", "Dismiss"};
    for (int i = 0; i < ks.length; i++) {
      List<AccessibilityNodeInfo> cands = matches(ks[i], null, null, false);
      int tried = 0;
      for (AccessibilityNodeInfo n : cands) {
        if (tried >= 3) break;
        tried++;
        if (n == null || !n.isVisibleToUser()) continue;
        Rect r = new Rect(); n.getBoundsInScreen(r);
        if (r.isEmpty()) continue;
        String gwa = guardWord(n);
        if (gwa == null) gwa = guardAt(r.centerX(), r.centerY());
        if (gwa != null) continue;
        AccessibilityNodeInfo c = clickable(n);
        boolean ok = false;
        if (c != null && c.isEnabled()) ok = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
        if (!ok) ok = tapAt(r.centerX(), r.centerY(), 60);
        if (ok) { settleUi(220); return ks[i]; }
      }
    }
    return null;
  }

  private int drawRedaction(Bitmap bmp) {
    final int[] cnt = new int[]{0};
    try {
      android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
      float sc = bmp.getWidth() / (float) Math.max(1, dm.widthPixels);
      Canvas c = new Canvas(bmp);
      Paint p = new Paint(); p.setColor(Color.BLACK); p.setStyle(Paint.Style.FILL);
      List<AccessibilityWindowInfo> ws = getWindows();
      if (ws != null) {
        for (AccessibilityWindowInfo win : ws) {
          AccessibilityNodeInfo root = win.getRoot();
          if (root != null) redactNode(root, c, sc, p, 0, cnt);
        }
      }
    } catch (Throwable e) {}
    return cnt[0];
  }

  private static final String[] MASK_WORDS = new String[] {
    "\u5bc6\u7801", "\u9a8c\u8bc1\u7801", "\u94f6\u884c\u5361", "\u8eab\u4efd\u8bc1",
    "\u5b89\u5168\u7801", "\u4ea4\u6613\u5bc6\u7801", "\u652f\u4ed8\u5bc6\u7801"
  };

  private void redactNode(AccessibilityNodeInfo n, Canvas c, float sc, Paint p, int d, int[] cnt) {
    if (n == null || d > 40) return;
    Rect r = new Rect(); n.getBoundsInScreen(r);
    if (n.isVisibleToUser() && !r.isEmpty() && isMaskNode(n)) {
      c.drawRect(r.left * sc, r.top * sc, r.right * sc, r.bottom * sc, p);
      cnt[0]++;
      return;
    }
    for (int i = 0; i < n.getChildCount(); i++) redactNode(n.getChild(i), c, sc, p, d + 1, cnt);
  }

  private boolean isMaskNode(AccessibilityNodeInfo n) {
    try { if (n.isPassword()) return true; } catch (Throwable e) {}
    String cls = s(n.getClassName());
    String tx = s(n.getText()) + " " + s(n.getContentDescription());
    if (tx.length() > 60) tx = tx.substring(0, 60);
    for (int i = 0; i < MASK_WORDS.length; i++) if (tx.contains(MASK_WORDS[i])) return true;
    return false;
  }

  private String nodeLine(int i, AccessibilityNodeInfo n) {
    Rect r = new Rect(); n.getBoundsInScreen(r);
    return i + "|" + r.left + "," + r.top + "," + r.right + "," + r.bottom + "|"
        + tsv(s(n.getText())) + "|" + tsv(s(n.getContentDescription())) + "|" + tsv(s(n.getViewIdResourceName()))
        + "|" + tsv(s(n.getClassName())) + "|" + (n.isClickable() ? 1 : 0) + "|" + clickDist(n)
        + "|" + (n.isEditable() ? 1 : 0) + "|" + (n.isEnabled() ? 1 : 0) + "|" + (n.isVisibleToUser() ? 1 : 0);
  }

  // ---------------- gestures ----------------

  private boolean runOnMain(final Runnable r) {
    if (Looper.myLooper() == Looper.getMainLooper()) { r.run(); return true; }
    final CountDownLatch l = new CountDownLatch(1);
    main.post(new Runnable() { public void run() { try { r.run(); } finally { l.countDown(); } } });
    // v15.10-harden：await 超时必须返回 false（原实现超时仍 return true → 主线程手势静默丢失）
    try { return l.await(5, TimeUnit.SECONDS); } catch (Throwable e) { return false; }
  }

  private boolean gesture(final GestureDescription g) {
    // 参数钳制：dispatch 边界（1..20 stroke、单 stroke ≤60000ms），超限框架会抛 IllegalStateException，这里 fail-closed
    if (!gestureValid(g)) return false;
    synchronized (gestureLock) {
      long wait = 90 - (System.currentTimeMillis() - lastGestureAt);
      if (wait > 0) { try { Thread.sleep(wait); } catch (Throwable e) {} }
      int cls = gestureOnce(g);
      // v15.18-base：仅对瞬态（未派发/超时）有限重试一次；CANCELLED 属真实打断，不重试
      if (gestRetry && cls == GEST_TRANSIENT) {
        try { Thread.sleep(120 + rnd.nextInt(60)); } catch (Throwable e) {}
        int cls2 = gestureOnce(g);
        if (cls2 != GEST_TRANSIENT) cls = cls2;
      }
      lastGestureAt = System.currentTimeMillis();
      sigCacheAt = 0;
      if (frameCache) shotGate.invalidate();
      return cls == GEST_COMPLETED;
    }
  }

  // 单次派发并三分类：COMPLETED / CANCELLED / TRANSIENT（未派发或等待超时）
  private int gestureOnce(final GestureDescription g) {
    final CountDownLatch l = new CountDownLatch(1);
    final int[] cls = new int[] { GEST_TRANSIENT };
    runOnMain(new Runnable() {
      public void run() {
        boolean sent = dispatchGesture(g, new GestureResultCallback() {
          @Override public void onCompleted(GestureDescription d) { cls[0] = GEST_COMPLETED; l.countDown(); }
          @Override public void onCancelled(GestureDescription d) { cls[0] = GEST_CANCELLED; l.countDown(); }
        }, null);
        if (!sent) l.countDown();
      }
    });
    try { l.await(6, TimeUnit.SECONDS); } catch (Throwable e) {}
    return cls[0];
  }

  // dispatch 边界防御：stroke 数 1..20、单 stroke 时长 0..60000ms
  private boolean gestureValid(GestureDescription g) {
    try {
      int n = g.getStrokeCount();
      if (n <= 0 || n > 20) return false;
      long maxd = 0L;
      for (int i = 0; i < n; i++) {
        GestureDescription.StrokeDescription s = g.getStroke(i);
        if (s == null) return false;
        long d = s.getDuration();
        if (d < 0 || d > 60000L) return false;
        if (d > maxd) maxd = d;
      }
      return true;
    } catch (Throwable t) { return false; }
  }

  private static int clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
  private int jit(int span) { return rnd.nextInt(span * 2 + 1) - span; }

  // v15.17 (R12-7)：手势时长对齐系统 ViewConfiguration（tap=100ms / longPress=400ms / doubleTap=300ms）
  private int sysTapTo() { try { return Math.max(60, android.view.ViewConfiguration.getTapTimeout()); } catch (Throwable t) { return 100; } }
  private int sysLongPress() { try { return Math.max(350, android.view.ViewConfiguration.getLongPressTimeout()); } catch (Throwable t) { return 400; } }
  private int sysDoubleTap() { try { return Math.max(240, android.view.ViewConfiguration.getDoubleTapTimeout()); } catch (Throwable t) { return 300; } }
  private long longPressMs(long dur) { int lp = sysLongPress(); return dur > 0 ? Math.max(lp, dur) : lp + rnd.nextInt(60); }

  private boolean tapAt(int x, int y, long duration) {
    int tapTo = sysTapTo();
    if (human) {
      Rect sb = safeTap ? safeBounds() : screenBounds();
      x = clamp(x + jit(3), sb.left + 2, sb.right - 2);
      y = clamp(y + jit(3), sb.top + 2, sb.bottom - 2);
      if (duration <= 120) duration = tapTo + rnd.nextInt(40);
      if (duration < tapTo - 20) duration = tapTo;
      try { Thread.sleep(30 + rnd.nextInt(70)); } catch (Throwable e) {}
    } else {
      if (duration <= 0) duration = tapTo;
      Rect fb = screenBounds();
      x = clamp(x, fb.left, fb.right - 1);
      y = clamp(y, fb.top, fb.bottom - 1);
    }
    Path p = new Path(); p.moveTo(x, y);
    GestureDescription.Builder b = new GestureDescription.Builder();
    b.addStroke(new GestureDescription.StrokeDescription(p, 0, Math.max(1, duration)));
    return gesture(b.build());
  }

  // v15.16 (报告12-5)：点击闭环三态——HIT(1)=事件/签名变化或目标消失；MISS(0)=无任何变化；INC(-1)=无活动窗口无法判定
  private int verifyTapState(long ev0, int sig0, boolean deep, AccessibilityNodeInfo target) {
    boolean ev = eventCount != ev0;
    boolean sig = deep && sig0 != 0 && scrollSig() != sig0;
    boolean gone = false;
    try { if (target != null) gone = !target.isVisibleToUser(); } catch (Throwable t) {}
    if (ev || sig || gone) return 1;
    AccessibilityNodeInfo rt = null;
    try { rt = getRootInActiveWindow(); if (rt == null) return -1; } catch (Throwable t) {}
    finally { try { if (rt != null) rt.recycle(); } catch (Throwable t) {} }
    return 0;
  }
  private static String verifyLabel(int v) { return v == 1 ? "HIT" : (v == 0 ? "MISS" : "INC"); }
  private boolean verifyParamDeep(Bundle b2) {
    String vv = b2.getString("verify");
    return "2".equals(vv) || "deep".equals(vv) || "sig".equals(vv);
  }

  private boolean tapNodeAt(AccessibilityNodeInfo n, long duration) {
    if (n == null) return false;
    Rect r = new Rect(); n.getBoundsInScreen(r);
    if (r.isEmpty()) return false;
    Rect hit = safeIntersect(r);
    if (hit == null) return false;
    int minPx = (int) (48 * getResources().getDisplayMetrics().density);
    int cx, cy;
    if (hit.width() < minPx || hit.height() < minPx) {
      // 小目标（<48dp）：精确中心，不再随机偏移（避免落到可点 slop 边缘/目标外）
      cx = hit.centerX(); cy = hit.centerY();
    } else {
      cx = hit.left + hit.width() * (40 + rnd.nextInt(21)) / 100;
      cy = hit.top + hit.height() * (40 + rnd.nextInt(21)) / 100;
    }
    return tapAt(cx, cy, duration);
  }

  private boolean swipe(int x1, int y1, int x2, int y2, long dur) {
    Path p = new Path();
    if (human) {
      x1 += jit(5); y1 += jit(5); x2 += jit(5); y2 += jit(5);
      double dx = x2 - x1, dy = y2 - y1;
      double len = Math.sqrt(dx * dx + dy * dy);
      long d = dur > 0 ? dur : (long) (len * 1000.0 / (850 + rnd.nextInt(700)));
      d = Math.max(120, Math.min(650, d));
      d = Math.max(110, (long) (d * (0.90 + rnd.nextDouble() * 0.20)));
      p.moveTo(x1, y1);
      if (len > 40) {
        double bow = (rnd.nextDouble() - 0.5) * Math.min(18, len * 0.04);
        int mx = (int) ((x1 + x2) / 2 - dy / len * bow);
        int my = (int) ((y1 + y2) / 2 + dx / len * bow);
        p.quadTo(mx, my, x2, y2);
      } else p.lineTo(x2, y2);
      GestureDescription.Builder b = new GestureDescription.Builder();
      b.addStroke(new GestureDescription.StrokeDescription(p, 0, d));
      return gesture(b.build());
    }
    p.moveTo(x1, y1); p.lineTo(x2, y2);
    GestureDescription.Builder b = new GestureDescription.Builder();
    b.addStroke(new GestureDescription.StrokeDescription(p, 0, Math.max(20, dur)));
    return gesture(b.build());
  }

  /**
   * v15.20-flow：曲线速度手势。沿两轴按 GestureCurve 布点把加减速编码进路径（StrokeDescription 均匀计时）。
   * @param ballistic true=恒定摩擦弹道（fling 物理化，短时长、初速最大）；false=min-jerk（两端零速、拟人）
   */
  private boolean curvedSwipe(int x1, int y1, int x2, int y2, long dur, boolean ballistic) {
    x1 += jit(5); y1 += jit(5); x2 += jit(5); y2 += jit(5);
    double dx = x2 - x1, dy = y2 - y1;
    double len = Math.sqrt(dx * dx + dy * dy);
    int n = 16;
    int[] xs = GestureCurve.sampleAxis(x1, x2, n, ballistic);
    int[] ys = GestureCurve.sampleAxis(y1, y2, n, ballistic);
    double bow = (rnd.nextDouble() - 0.5) * Math.min(16, len * 0.035);
    Path p = new Path();
    p.moveTo(xs[0], ys[0]);
    for (int i = 1; i <= n; i++) {
      int px = xs[i], py = ys[i];
      if (len > 40 && i < n) {
        double t = (double) i / n;
        double bb = bow * 4.0 * t * (1.0 - t); // 弓形在中段最强、两端归零
        px += (int) (-dy / len * bb);
        py += (int) (dx / len * bb);
      }
      p.lineTo(px, py);
    }
    long d;
    if (ballistic) d = dur > 0 ? dur : (110 + rnd.nextInt(50));
    else {
      d = dur > 0 ? dur : (long) (len * 1000.0 / (850 + rnd.nextInt(700)));
      d = Math.max(120, Math.min(650, d));
    }
    GestureDescription.Builder gb = new GestureDescription.Builder();
    gb.addStroke(new GestureDescription.StrokeDescription(p, 0, d));
    return gesture(gb.build());
  }

  private void settleUi(int budget) {
    if (budget <= 0) return;
    long end = System.currentTimeMillis() + budget;
    int last = scrollSig();
    long ev0 = eventCount;
    long stable = 0;
    while (System.currentTimeMillis() < end) {
      try { Thread.sleep(70); } catch (Throwable e) {}
      long now = System.currentTimeMillis();
      if (now + sigMs > end) return;
      int sig = scrollSig();
      now = System.currentTimeMillis();
      if (sig == last) {
        if (stable == 0) stable = now;
        // v15.4-perf2：无新无障碍事件时去抖窗 110→60ms（签名相等仍是硬条件；有事件流则保持 110ms）
        long need = (eventCount == ev0) ? 60 : 110;
        if (now - stable >= need) return;
      } else { last = sig; stable = 0; }
    }
  }

  private boolean pinch(boolean out) {
    Rect sb = screenBounds(); int w = sb.width(), h = sb.height();
    int cx = w / 2, cy = h / 2; int d1 = out ? 80 : 400; int d2 = out ? 400 : 80;
    Path a = new Path(); a.moveTo(cx - d1, cy); a.lineTo(cx - d2, cy);
    Path b = new Path(); b.moveTo(cx + d1, cy); b.lineTo(cx + d2, cy);
    GestureDescription.Builder g = new GestureDescription.Builder();
    long pd = 260 + rnd.nextInt(120);
    g.addStroke(new GestureDescription.StrokeDescription(a, 0, pd));
    g.addStroke(new GestureDescription.StrokeDescription(b, 0, pd + rnd.nextInt(40)));
    return gesture(g.build());
  }

  // ---------------- actions ----------------

  private static void sweepDir(File d, long ttlMs) {
    try {
      long now = System.currentTimeMillis();
      File[] fs = d.listFiles();
      if (fs == null) return;
      for (int i = 0; i < fs.length; i++) {
        File f = fs[i];
        if (now - f.lastModified() <= ttlMs) continue;
        if (f.isDirectory()) {
          File[] cs = f.listFiles();
          if (cs != null) for (int j = 0; j < cs.length; j++) cs[j].delete();
        }
        f.delete();
      }
    } catch (Throwable t) {}
  }

  // v15.3-safe：files 下只沉积不清的目录按 TTL 清扫（实测曾到 90MB+）；tpl / macros 不动
  private void ttlSweep() {
    try {
      File root = getFilesDir();
      sweepDir(new File(root, "fail"), 72L * 3600 * 1000);
      sweepDir(new File(root, "snap"), 24L * 3600 * 1000);
      sweepDir(new File(root, "shot"), 24L * 3600 * 1000);
      sweepDir(new File(root, "delta"), 24L * 3600 * 1000);
      sweepDir(new File(root, "trace"), 7L * 24 * 3600 * 1000);
    } catch (Throwable t) {}
  }

  private void armIdle() {
    try {
      if (main == null) return;
      if (idleTrimR == null) {
        idleTrimR = new Runnable() {
          public void run() {
            try {
              annotated = new java.util.ArrayList<AccessibilityNodeInfo>();
              annotatedAt = 0; annotatedVis = null;
              visBoxes = null;
              visAt = 0;
              idleTrimAt = System.currentTimeMillis();
              new File(getFilesDir(), "vis_tmp.jpg").delete();
              ttlSweep();
            } catch (Throwable e) {}
          }
        };
      }
      main.removeCallbacks(idleTrimR);
      main.postDelayed(idleTrimR, 300000L);
    } catch (Throwable e) {}
  }

  private static final String ENV_OPS = ",tap,tapidx,tapent,tapnode,tapfind,tapx,vistap,aim,";
  public boolean act(Bundle b, java.io.Writer w) {
    String op = b == null ? "" : b.getString("op", "");
    long t0 = System.currentTimeMillis();
    synchronized (actLock) {
      armIdle();
      boolean ok = false;
      // v15.14 (报告19-5)：首批动作 op 回执 envelope 双写——首行文本原样保留，尾行追加 {"v":1,"ok":..,"code":"OK|ERR","op":..,"ms":..,"data":{..}}
      boolean env = b != null && b.getString("rid") != null && ENV_OPS.contains("," + op + ",");
      java.io.StringWriter eb = env ? new java.io.StringWriter() : null;
      java.io.Writer ww = env ? eb : w;
      try { ok = act0(b, ww); }
      catch (Throwable t) { try { ww.write("ERR: " + t.getClass().getSimpleName()); } catch (Throwable t2) {} ok = false; }
      if (env && eb != null) {
        String o = eb.toString();
        try {
          w.write(o);
          String first = o.indexOf('\n') >= 0 ? o.substring(0, o.indexOf('\n')) : o;
          w.write("\n{\"v\":1,\"ok\":" + (ok ? 1 : 0) + ",\"code\":\"" + (ok ? "OK" : "ERR") + "\",\"op\":\"" + jesc(op) + "\",\"ms\":" + (System.currentTimeMillis() - t0) + ",\"data\":{\"first\":\"" + jesc(first.length() > 160 ? first.substring(0, 160) : first) + "\",\"bytes\":" + o.length() + "}}");
        } catch (Throwable t2) {}
      }
      stat(op, ok, System.currentTimeMillis() - t0);
      return ok;
    }
  }

  private boolean act0(Bundle b, java.io.Writer w) {
    try {
      if (Thread.currentThread().isInterrupted()) { try { w.write("ERR: interrupted"); } catch (Throwable t9) {} return false; }
      String op = b.getString("op", "");
      String text = b.getString("text");
      String desc = b.getString("desc");
      String id = b.getString("id");
      String dir = b.getString("dir");
      String name = b.getString("name");
      String value = b.getString("value");
      String mode = b.getString("mode", "replace");
      boolean regex = "1".equals(b.getString("regex")) || "true".equals(b.getString("regex"));
      int index = parseInt(b.getString("index"), 0);
      int x = parseInt(b.getString("x"), -1), y = parseInt(b.getString("y"), -1);
      int x2 = parseInt(b.getString("x2"), -1), y2 = parseInt(b.getString("y2"), -1);
      int dur = parseInt(b.getString("duration"), 0);
      int timeout = parseInt(b.getString("timeout"), 3000);
      human = !"0".equals(b.getString("human"));
      guardOn = !"0".equals(b.getString("guard"));
      settleBudget = parseInt(b.getString("settle"), 260);
      safeTap = "1".equals(b.getString("safe")) || "true".equals(b.getString("safe"));
      // v15.18-base：灰度开关仅在请求显式置 1/true 时开启，缺省/0 均关闭，不写持久文件
      shotPace = "1".equals(b.getString("shotpace")) || "true".equals(b.getString("shotpace"));
      frameCache = "1".equals(b.getString("framecache")) || "true".equals(b.getString("framecache"));
      gestRetry = "1".equals(b.getString("gestretry")) || "true".equals(b.getString("gestretry"));
      realCut = "1".equals(b.getString("realcut")) || "true".equals(b.getString("realcut"));

      // ===== v13.0-vision ops：纯视觉模板匹配（盲 App 精准定位）=====
      if ("visfind".equals(op) || "visclick".equals(op) || "tplsave".equals(op) || "pixsig".equals(op) || "pagesig".equals(op)
          || "viswait".equals(op) || "visloop".equals(op) || "visself".equals(op) || "tplbatch".equals(op) || "vismap".equals(op) || "tplcheck".equals(op) || "tplmeta".equals(op)) {
        return visionOp(op, b, w);
      }
      // ===== v10.0-omni ops =====
      if ("entities".equals(op)) {
        int max = clamp(parseInt(b.getString("max"), 60), 1, 120);
        boolean vis = "1".equals(b.getString("vis"));
        boolean withState = "1".equals(b.getString("state"));
        boolean weakTree = false;
        // v15.19-vision：框架探测 + 弱树双采样。tree=weak 强制补盲；tree=auto 探测为弱才补盲
        String treeMode = b.getString("tree");
        if (treeMode != null && !treeMode.trim().isEmpty()) {
          if ("weak".equals(treeMode)) { vis = true; weakTree = true; }
          else if ("auto".equals(treeMode)) {
            TreeProbe tp = treeProbe();
            if ("weak".equals(tp.tree)) { vis = true; weakTree = true; }
          }
        }
        w.write(entitiesJson(max, "1".equals(b.getString("all")), "1".equals(b.getString("hash")), vis, withState, weakTree));
        return true;
      }
      if ("probe".equals(op)) {
        long p0 = System.currentTimeMillis();
        AccessibilityNodeInfo root = null;
        try { root = getRootInActiveWindow(); } catch (Throwable t) {}
        int nodes = 0, clickable = 0, texts = 0, editable = 0, maxDepth = 0, emptyBounds = 0;
        String sample = "";
        if (root != null) {
          java.util.ArrayDeque<Object[]> q = new java.util.ArrayDeque<Object[]>();
          q.add(new Object[] { root, 0 });
          StringBuilder samp = new StringBuilder();
          while (!q.isEmpty() && nodes < 4000) {
            Object[] it = q.poll();
            AccessibilityNodeInfo n = (AccessibilityNodeInfo) it[0];
            int dep = (Integer) it[1];
            nodes++;
            if (dep > maxDepth) maxDepth = dep;
            Rect bb = new Rect();
            try { n.getBoundsInScreen(bb); } catch (Throwable t) {}
            if (bb.width() <= 0 || bb.height() <= 0) emptyBounds++;
            try { if (n.isClickable()) clickable++; } catch (Throwable t) {}
            try { if (n.isEditable()) editable++; } catch (Throwable t) {}
            CharSequence tx = null, ds = null;
            try { tx = n.getText(); } catch (Throwable t) {}
            try { ds = n.getContentDescription(); } catch (Throwable t) {}
            String lw = tx != null && tx.length() > 0 ? tx.toString() : (ds != null ? ds.toString() : null);
            if (lw != null) {
              texts++;
              if (samp.length() < 400) { if (samp.length() > 0) samp.append(" / "); samp.append(lw.length() > 18 ? lw.substring(0, 18) : lw); }
            }
            try {
              int cc = n.getChildCount();
              for (int i = 0; i < cc && q.size() < 6000; i++) {
                AccessibilityNodeInfo c = n.getChild(i);
                if (c != null) q.add(new Object[] { c, dep + 1 });
              }
            } catch (Throwable t) {}
          }
          sample = samp.toString();
          try { root.recycle(); } catch (Throwable t) {}
        }
        w.write("OK {\"pkg\":\"" + pkgOf() + "\",\"nodes\":" + nodes + ",\"click\":" + clickable
            + ",\"text\":" + texts + ",\"edit\":" + editable + ",\"depth\":" + maxDepth
            + ",\"zeroBounds\":" + emptyBounds
            + ",\"usable\":" + ((texts > 0 || clickable > 0) ? 1 : 0)
            + ",\"sample\":\"" + jesc(sample) + "\""
            + ",\"ms\":" + (System.currentTimeMillis() - p0) + "}");
        return true;
      }
      if ("brief".equals(op)) { w.write(brief()); return true; }
      if ("aim".equals(op)) { String ar = aimOp(b); w.write(ar); return ar.startsWith("OK"); }
      if ("delta".equals(op)) { String dr = deltaOp(b); w.write(dr); return dr.startsWith("OK"); }
      if ("collect".equals(op)) { String cr = collectOp(b); w.write(cr); return cr.startsWith("OK"); }
      if ("scan".equals(op)) {
        long scanNow = System.currentTimeMillis();
        String scanPkg = pkgOf();
        boolean scanFresh = "1".equals(b.getString("fresh")) || "true".equals(b.getString("fresh"));
        int[] vb; int scanCached = 0;
        if (!scanFresh && visBoxes != null && visBoxes.length > 0 && scanNow - visAt < 1200 && scanPkg.equals(visPkg)) {
          vb = visBoxes; scanCached = 1;
        } else {
          visAt = 0; vb = visualDetect(); visPkg = scanPkg;
        }
        StringBuilder sb = new StringBuilder("OK {\"n\":" + (vb.length / 4) + ",\"cache\":" + scanCached + ",\"boxes\":[");
        for (int k = 0; k + 3 < vb.length; k += 4) {
          if (k > 0) sb.append(',');
          sb.append('[').append(vb[k]).append(',').append(vb[k + 1]).append(',').append(vb[k + 2]).append(',').append(vb[k + 3]).append(']');
        }
        sb.append("]}");
        w.write(sb.toString()); return true;
      }
      if ("vistap".equals(op)) {
        int ix = clamp(parseInt(b.getString("index"), parseInt(b.getString("i"), 0)), 0, 199);
        int[] vb = visBoxes;
        if (vb == null || vb.length == 0) { visAt = 0; vb = visualDetect(); }
        if (vb == null || ix * 4 + 3 >= vb.length) {
          w.write("ERR: vis index " + ix + " out of " + (vb == null ? 0 : vb.length / 4));
          return false;
        }
        int cx = (vb[ix * 4] + vb[ix * 4 + 2]) / 2, cy = (vb[ix * 4 + 1] + vb[ix * 4 + 3]) / 2;
        String gw = guardAt(cx, cy);
        if (gw != null) { w.write("BLOCK guard-at " + gw); return false; }
        int sig0 = scrollSig();
        boolean ok = tapAt(cx + jit(3), cy + jit(3), dur > 0 ? dur : 60);
        if (ok) settleUi(settleBudget);
        w.write(ok ? ("OK vistap " + ix + " changed=" + (scrollSig() != sig0 ? 1 : 0)) : "ERR: vistap failed");
        return ok;
      }
      if ("visinfo".equals(op)) {
        int[] vb = visBoxes;
        if (vb == null || vb.length == 0) { visAt = 0; vb = visualDetect(); }
        Rect sb = screenBounds();
        int H = Math.max(1, sb.height());
        StringBuilder sj = new StringBuilder("OK {\"n\":" + (vb == null ? 0 : vb.length / 4) + ",\"boxes\":[");
        for (int k = 0; vb != null && k + 3 < vb.length; k += 4) {
          if (k > 0) sj.append(',');
          int vx1 = vb[k], vy1 = vb[k + 1], vx2 = vb[k + 2], vy2 = vb[k + 3];
          int wd = vx2 - vx1, ht = vy2 - vy1, cy = (vy1 + vy2) / 2;
          String zone = cy < H / 8 ? "topbar" : cy < H * 2 / 5 ? "upper" : cy < H * 7 / 10 ? "mid" : cy < H * 9 / 10 ? "lower" : "bottombar";
          long area = (long) wd * ht;
          String sz = area > (long) sb.width() * H / 6 ? "huge" : area > (long) sb.width() * H / 20 ? "large" : area > (long) sb.width() * H / 60 ? "mid" : "small";
          sj.append("{\"i\":").append(k / 4).append(",\"b\":[").append(vx1).append(',').append(vy1).append(',').append(vx2).append(',').append(vy2)
            .append("],\"w\":").append(wd).append(",\"h\":").append(ht).append(",\"zone\":\"").append(zone).append("\",\"size\":\"").append(sz).append("\"}");
        }
        sj.append("]}");
        w.write(sj.toString());
        return true;
      }
      if ("unblock".equals(op)) {
        StringBuilder su = new StringBuilder("OK unblock");
        try { String r1 = dismissPerm(); if (r1 != null && r1.length() > 0) su.append(" perm=").append(r1); } catch (Throwable e1) {}
        if ("1".equals(b.getString("ad")) || "true".equals(b.getString("ad"))) { try { String r2 = dismissAd(); if (r2 != null && r2.length() > 0) su.append(" ad=").append(r2); } catch (Throwable e2) {} }
        try { String r3 = dismissTip(); if (r3 != null && r3.length() > 0) su.append(" tip=").append(r3); } catch (Throwable e3) {}
        su.append(" pkg=").append(pkgOf());
        w.write(su.toString());
        return true;
      }
      if ("tapent".equals(op)) {
        int ix = clamp(parseInt(b.getString("index"), parseInt(b.getString("i"), 0)), 0, 199);
        if (entCache == null || entCache.isEmpty() || scrollSig() != entSig || !pkgOf().equals(entPkg)) {
          entitiesJson(80, false, false, false);
        }
        int sig0 = scrollSig();
        boolean vf0 = !"0".equals(b.getString("verify"));
        boolean deep0 = verifyParamDeep(b);
        boolean strict0 = "1".equals(b.getString("strict")) || "true".equals(b.getString("strict"));
        int vtry0 = Math.max(0, parseInt(b.getString("retry"), 0));
        if (entCache != null && ix < entCache.size()) {
          AccessibilityNodeInfo cand = entCache.get(ix);
          String gw = guardWord(cand);
          if (gw != null) { w.write("BLOCK guard " + gw); return false; }
          AccessibilityNodeInfo c = clickable(cand);
          long ev0 = eventCount;
          boolean ok = false;
          if (c != null && c.isEnabled()) ok = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
          if (!ok) ok = tapNodeAt(cand, dur > 0 ? dur : 60);
          if (ok) settleUi(settleBudget);
          int chg = scrollSig() != sig0 ? 1 : 0;
          int vs = -1; int used = 0;
          if (ok && vf0) {
            vs = verifyTapState(ev0, 0, false, cand);
            if (chg == 1) vs = 1;
            while (vs == 0 && used < vtry0) {
              used++;
              if (tapNodeAt(cand, dur > 0 ? dur : 60)) settleUi(settleBudget);
              vs = verifyTapState(ev0, 0, false, cand);
            }
          }
          boolean sf = ok && strict0 && vf0 && vs == 0;
          w.write(!ok ? "ERR: tapent failed" : (sf ? ("ERR: miss v=" + verifyLabel(vs) + " changed=" + chg)
              : ("OK tapent " + ix + " changed=" + chg + (vf0 ? " v=" + verifyLabel(vs) : "") + (used > 0 ? " retry" + used : ""))));
          return ok && !sf;
        } else {
          int vi = ix - (entCache == null ? 0 : entCache.size());
          int[] vb = visBoxes;
          if (vb == null || vb.length == 0) { visAt = 0; vb = visualDetect(); }
          if (vb == null || vi * 4 + 3 >= vb.length) { w.write("ERR: index out of range a11y=" + (entCache == null ? 0 : entCache.size()) + " vis=" + (vb == null ? 0 : vb.length / 4)); return false; }
          int cx = (vb[vi * 4] + vb[vi * 4 + 2]) / 2, cy = (vb[vi * 4 + 1] + vb[vi * 4 + 3]) / 2;
          String gw = guardAt(cx, cy);
          if (gw != null) { w.write("BLOCK guard " + gw); return false; }
          long ev0v = eventCount;
          boolean ok = tapAt(cx + jit(3), cy + jit(3), dur > 0 ? dur : 60);
          if (ok) settleUi(settleBudget);
          int chgv = scrollSig() != sig0 ? 1 : 0;
          int vsv = -1; int usedv = 0;
          if (ok && vf0) {
            vsv = verifyTapState(ev0v, 0, false, null);
            if (chgv == 1) vsv = 1;
            while (vsv == 0 && usedv < vtry0) {
              usedv++;
              if (tapAt(cx + jit(3), cy + jit(3), dur > 0 ? dur : 60)) settleUi(settleBudget);
              vsv = verifyTapState(ev0v, 0, false, null);
            }
          }
          boolean sfv = ok && strict0 && vf0 && vsv == 0;
          w.write(!ok ? "ERR: tap failed" : (sfv ? ("ERR: miss v=" + verifyLabel(vsv) + " changed=" + chgv)
              : ("OK tapent vis " + vi + " changed=" + chgv + (vf0 ? " v=" + verifyLabel(vsv) : "") + (usedv > 0 ? " retry" + usedv : ""))));
          return ok && !sfv;
        }
      }
      if ("waitfor".equals(op)) {
        String wp = b.getString("pkg");
        String wt = b.getString("text");
        String wg = b.getString("gone");
        int idle = parseInt(b.getString("idle"), 0);
        boolean wh = "1".equals(b.getString("change")) || "true".equals(b.getString("change"));
        int sig0 = scrollSig();
        long end = System.currentTimeMillis() + Math.max(300, timeout);
        long t0 = System.currentTimeMillis();
        while (System.currentTimeMillis() < end) {
          if (intr(w)) return false;
          boolean ok = true;
          if (wp != null && wp.length() > 0 && !pkgOf().contains(wp)) ok = false;
          if (wt != null && wt.length() > 0 && matches(wt, null, null, regex).isEmpty()) ok = false;
          if (wg != null && wg.length() > 0 && !matches(wg, null, null, regex).isEmpty()) ok = false;
          if (idle > 0 && System.currentTimeMillis() - lastEventAt < idle) ok = false;
          if (wh && scrollSig() == sig0) ok = false;
          if (ok) { w.write("OK waitfor " + (System.currentTimeMillis() - t0) + "ms events=" + eventCount); return true; }
          sleepQ(70 + rnd.nextInt(40));
        }
        w.write("WARN timeout waitfor " + (System.currentTimeMillis() - t0) + "ms pkg=" + pkgOf());
        return false;
      }
      if ("do".equals(op)) {
        String rr = doSteps(b);
        w.write(rr);
        return rr.startsWith("OK");
      }
      if ("waituntil".equals(op)) { String rr = waitUntil(b); w.write(rr); return rr.startsWith("OK"); }
      if ("wd".equals(op)) { String rr = wdControl(b); w.write(rr); return !rr.startsWith("ERR"); }
      if ("vg".equals(op)) { String rr = vgControl(b); w.write(rr); return !rr.startsWith("ERR"); }
      if ("trace".equals(op)) { w.write(traceReport(b.getString("mode", "stat"), parseInt(b.getString("n"), 10))); return true; }
      if ("stats".equals(op)) { w.write(statsReport()); return true; }
      if ("deeplink".equals(op)) {
        String uri = value != null && value.length() > 0 ? value : b.getString("uri");
        String dpkg = b.getString("pkg");
        if (uri == null || uri.length() == 0) { w.write("ERR: uri required"); return false; }
        try {
          android.content.Intent it = new android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(uri));
          String act = b.getString("action");
          if (act != null && act.length() > 0) it.setAction(act);
          if (dpkg != null && dpkg.length() > 0) it.setPackage(dpkg);
          String mime = b.getString("mime");
          if (mime != null && mime.length() > 0) it.setType(mime);
          it.addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK);
          startActivity(it);
          int wt = parseInt(b.getString("wait"), 1500);
          boolean fg = dpkg == null || dpkg.length() == 0 || waitForPkg(dpkg, wt);
          w.write("OK deeplink " + uri + " fg=" + pkgOf() + " hit=" + (fg ? 1 : 0));
          return true;
        } catch (Throwable e) { w.write("ERR: " + e.getClass().getSimpleName()); return false; }
      }
      if ("policy".equals(op)) {
        String m = b.getString("mode", "words");
        if ("check".equals(m)) {
          String t2 = b.getString("value", text);
          boolean hit = false; String ww = "";
          if (t2 != null) {
            for (int i = 0; i < GUARD_WORDS.length; i++) if (t2.contains(GUARD_WORDS[i])) { hit = true; ww = GUARD_WORDS[i]; break; }
            if (!hit && guardOn) for (int i = 0; i < GUARD_EXTRA.length; i++) if (t2.contains(GUARD_EXTRA[i])) { hit = true; ww = GUARD_EXTRA[i]; break; }
          }
          w.write(hit ? ("BLOCK " + ww) : "ALLOW");
          return !hit;
        }
        StringBuilder sb = new StringBuilder("OK words=");
        for (int i = 0; i < GUARD_WORDS.length; i++) { if (i > 0) sb.append(','); sb.append(GUARD_WORDS[i]); }
        for (int i = 0; i < GUARD_EXTRA.length; i++) sb.append(',').append(GUARD_EXTRA[i]);
        sb.append(" guard=").append(guardOn ? 1 : 0);
        w.write(sb.toString()); return true;
      }
      if ("snapshot".equals(op)) {
        long ts = System.currentTimeMillis();
        File sdir = new File(new File(getFilesDir(), "snap"), String.valueOf(ts)); sdir.mkdirs();
        boolean d1 = dump(new File(sdir, "page.xml"), new File(sdir, "page.tsv"), "full");
        String sh = screenshot(new File(sdir, "shot.jpg"), "jpg", 80, 720, false, false);
        String ent = entitiesJson(80, true, true, true);
        writeFile(new File(sdir, "entities.json"), ent);
        writeFile(new File(sdir, "brief.txt"), brief());
        w.write("OK snap=" + sdir.getAbsolutePath() + " dump=" + (d1 ? 1 : 0) + " shot=" + sh + " entities=" + (ent.startsWith("OK") ? 1 : 0));
        return true;
      }
      if ("shotom".equals(op)) {
        File d = new File(getFilesDir(), "shot"); d.mkdirs();
        String rn = b.getString("shot");
        if (rn == null || rn.isEmpty()) rn = b.getString("rid", "som");
        drawVis = true;
        try { visAt = 0; visualDetect(); } catch (Throwable e) {}
        String rr = screenshot(new File(d, rn + ".jpg"), "jpg", 80, parseInt(b.getString("scale"), 0), false, true, false);
        drawVis = false;
        w.write(rr + " vis=" + (visBoxes == null ? 0 : visBoxes.length / 4));
        return rr.startsWith("OK");
      }

      if ("context".equals(op)) {
        String bj = brief();
        String en = entitiesJson(parseInt(b.getString("max"), 40), false, "1".equals(b.getString("hash")), "1".equals(b.getString("vis")));
        String bb = bj.startsWith("OK ") ? bj.substring(3) : ("{\"err\":\"" + jesc(bj) + "\"}");
        String eb = en.startsWith("OK ") ? en.substring(3) : ("{\"err\":\"" + jesc(en) + "\"}");
        w.write("OK {\"brief\":" + bb + ",\"entities\":" + eb + "}");
        return true;
      }
      if ("windows".equals(op)) { w.write(windows()); return true; }
      if ("text".equals(op)) { w.write(allText()); return true; }
      if ("screenshot".equals(op)) {
        File d = new File(getFilesDir(), "shot"); d.mkdirs();
        String rn = b.getString("shot");
        if (rn == null || rn.isEmpty()) rn = b.getString("rid", "shot");
        String fmt = b.getString("fmt", "png");
        boolean jpg = "jpg".equalsIgnoreCase(fmt) || "jpeg".equalsIgnoreCase(fmt);
        int q = parseInt(b.getString("q"), 85);
        int sc = parseInt(b.getString("scale"), 0);
        boolean grid = "1".equals(b.getString("grid")) || "true".equals(b.getString("grid"));
        boolean boxes = "1".equals(b.getString("boxes")) || "true".equals(b.getString("boxes"));
        boolean mask = "1".equals(b.getString("mask")) || "true".equals(b.getString("mask"))
            || "1".equals(b.getString("redact")) || "true".equals(b.getString("redact"));
        boolean vis = "1".equals(b.getString("vis")) || "true".equals(b.getString("vis"));
        if (vis) { drawVis = true; try { visAt = 0; visualDetect(); } catch (Throwable e) {} }
        File outF = new File(d, rn + (jpg ? ".jpg" : ".png"));
        String rr = null;
        // v15.20-flow：winshot=1 先按活动窗截屏（API34），任意失败/不支持即回退全屏，主行为不变
        boolean winshot = "1".equals(b.getString("winshot")) || "1".equals(b.getString("window"));
        if (winshot && Build.VERSION.SDK_INT >= 34) {
          Integer wid = activeWindowId();
          if (wid != null) {
            String wr = shotOnce(outF, jpg ? "jpg" : "png", q, sc, grid, boxes, mask, wid);
            if (wr != null && wr.startsWith("OK")) rr = wr + " winshot=1";
          }
        }
        if (rr == null) rr = screenshot(outF, jpg ? "jpg" : "png", q, sc, grid, boxes, mask);
        if (vis) { drawVis = false; rr = rr + " vis=" + (visBoxes == null ? 0 : visBoxes.length / 4); }
        w.write(rr);
        return rr.startsWith("OK");
      }
      if ("selftest".equals(op)) { w.write(selftest()); return true; }

      if ("sig".equals(op)) {
        AccessibilityNodeInfo rs = getRootInActiveWindow();
        String pk = rs != null ? s(rs.getPackageName()) : lastPkg;
        try { if (rs != null) rs.recycle(); } catch (Throwable te) {}
        int sgv = scrollSig();
        w.write("sig=" + sgv + " ms=" + sigMs + " nodes=" + sigNodes + " events=" + eventCount + " pkg=" + pk
            + " t=" + System.currentTimeMillis() + " screen=" + screenInfo());
        return true;
      }
      if ("loopguard".equals(op)) { w.write(loopGuard(b)); return true; }
      if ("screen".equals(op)) { w.write("OK " + screenInfo()); return true; }
      if ("observe".equals(op)) { w.write(observeJson()); return true; }

      if ("back".equals(op) || "return".equals(op) || "home".equals(op)
          || "recents".equals(op) || "notifications".equals(op) || "quicksettings".equals(op)) {
        int a;
        if ("back".equals(op) || "return".equals(op)) a = GLOBAL_ACTION_BACK;
        else if ("home".equals(op)) a = GLOBAL_ACTION_HOME;
        else if ("recents".equals(op)) a = GLOBAL_ACTION_RECENTS;
        else if ("notifications".equals(op)) a = GLOBAL_ACTION_NOTIFICATIONS;
        else a = GLOBAL_ACTION_QUICK_SETTINGS;
        boolean r = performGlobalAction(a);
        if (r) settleUi(120);
        w.write(r ? "OK " + op : "ERR: global failed");
        return r;
      }

      if ("hash".equals(op)) { String h = screenHash(); w.write(h); return h.startsWith("OK"); }

      if ("waitchange".equals(op)) {
        String want = b.getString("hash", "");
        long end = System.currentTimeMillis() + Math.max(300, timeout);
        // v15.4-perf2：事件/签名快路径——有事件或有签名变化才立刻截图验 hash；安静期改为 700ms 才兜底截一次，
        // 避开 takeScreenshot 333ms 限频空转（原来 220ms 一轮截图，经常被限频打空）。
        long ev0 = eventCount;
        int sig0 = scrollSig();
        long lastHashAt = 0;
        String last = "";
        while (System.currentTimeMillis() < end) {
          if (intr(w)) return false;
          long now = System.currentTimeMillis();
          boolean evChg = (eventCount != ev0) || (scrollSig() != sig0);
          if (evChg || now - lastHashAt >= 700) {
            lastHashAt = now;
            String h = screenHash();
            if (h.startsWith("OK ")) {
              last = h.substring(3).trim();
              String hex = last.split(" ")[0];
              if (want.isEmpty() || !hex.equals(want)) { w.write("OK changed " + last); return true; }
            }
            if (evChg) { ev0 = eventCount; sig0 = scrollSig(); }
          }
          sleepQ(60);
        }
        w.write("ERR: no change " + last);
        return false;
      }

      if ("at".equals(op)) {
        if (x < 0 || y < 0) { w.write("ERR: x/y required"); return false; }
        AccessibilityNodeInfo hit = nodeAt(x, y);
        if (hit == null) { w.write("NONE at " + x + "," + y); return false; }
        w.write("OK " + nodeLine(0, hit));
        return true;
      }

      if ("tapidx".equals(op)) {
        List<AccessibilityNodeInfo> an = annotated;
        if (an == null || an.isEmpty() || System.currentTimeMillis() - annotatedAt > 180000L) { w.write("ERR: no annotation; take shot boxes=1 first"); return false; }
        int ix = index < 0 ? 0 : index;
        if (ix >= an.size()) {
          int vi = ix - an.size();
          // v15.16 (报告19 编号叠层回点)：优先用截图叠层当时的视觉框快照，与图上编号严格对齐
          int[] vb = annotatedVis;
          if (vb == null || vb.length == 0) vb = visBoxes;
          if (vb == null || vb.length == 0) { visAt = 0; vb = visualDetect(); }
          if (vb == null || vi * 4 + 3 >= vb.length) { w.write("ERR: index out of range " + an.size()); return false; }
          int cx = (vb[vi * 4] + vb[vi * 4 + 2]) / 2, cy = (vb[vi * 4 + 1] + vb[vi * 4 + 3]) / 2;
          String gwv = guardAt(cx, cy);
          if (gwv != null) { w.write("BLOCK guard-at " + gwv); return false; }
          long ev0v = eventCount;
          boolean okv = tapAt(cx + jit(3), cy + jit(3), dur > 0 ? dur : 60);
          if (okv) settleUi(settleBudget);
          int vsv = okv ? verifyTapState(ev0v, 0, false, null) : -1;
          w.write(okv ? ("OK tapidx vis " + vi + " v=" + verifyLabel(vsv)) : "ERR: gesture failed");
          return okv;
        }
        AccessibilityNodeInfo tn = an.get(ix);
        String gwix = guardWord(tn);
        if (gwix == null) { Rect gr = new Rect(); tn.getBoundsInScreen(gr); if (!gr.isEmpty()) gwix = guardAt(gr.centerX(), gr.centerY()); }
        if (gwix != null) { w.write("BLOCK guard " + gwix); return false; }
        boolean vf = !"0".equals(b.getString("verify"));
        boolean strict = "1".equals(b.getString("strict")) || "true".equals(b.getString("strict"));
        int vtry = Math.max(0, parseInt(b.getString("retry"), 0));
        long ev0 = eventCount;
        boolean ok = tapNodeAt(tn, dur > 0 ? dur : 60);
        if (ok) settleUi(settleBudget);
        int vs = -1; int used = 0;
        if (ok && vf) {
          vs = verifyTapState(ev0, 0, false, tn);
          while (vs == 0 && used < vtry) {
            used++;
            if (tapNodeAt(tn, dur > 0 ? dur : 60)) settleUi(settleBudget);
            vs = verifyTapState(ev0, 0, false, tn);
          }
        }
        boolean sf = ok && strict && vf && vs == 0;
        w.write(!ok ? "ERR: gesture failed" : (sf ? ("ERR: miss v=" + verifyLabel(vs) + (used > 0 ? " retry" + used : ""))
            : ("OK tapidx " + ix + (vf ? " v=" + verifyLabel(vs) : "") + (used > 0 ? " retry" + used : ""))));
        return ok && !sf;
      }

      if ("doctor".equals(op)) {
        StringBuilder sb = new StringBuilder();
        long now = System.currentTimeMillis();
        sb.append("ver=").append(VERSION).append(" uptime=").append(serviceStartAt > 0 ? (now - serviceStartAt) / 1000 : -1).append("s\n");
        sb.append("events=").append(eventCount).append(" lastEventAge=").append(lastEventAt > 0 ? (now - lastEventAt) : -1).append("ms pkg=").append(lastPkg).append('\n');
        sb.append("screen=").append(screenInfo()).append('\n');
        sb.append("gesture= tapTo=").append(sysTapTo()).append("ms longPress=").append(sysLongPress())
          .append("ms doubleTap=").append(sysDoubleTap()).append("ms\n");
        try {
          android.os.BatteryManager bm = (android.os.BatteryManager) getSystemService(Context.BATTERY_SERVICE);
          int cap = bm != null ? bm.getIntProperty(android.os.BatteryManager.BATTERY_PROPERTY_CAPACITY) : -1;
          android.content.Intent bt = registerReceiver(null, new android.content.IntentFilter(android.content.Intent.ACTION_BATTERY_CHANGED));
          int st = bt != null ? bt.getIntExtra(android.os.BatteryManager.EXTRA_STATUS, -1) : -1;
          boolean charging = st == android.os.BatteryManager.BATTERY_STATUS_CHARGING || st == android.os.BatteryManager.BATTERY_STATUS_FULL;
          sb.append("battery=").append(cap).append("% charging=").append(charging ? 1 : 0).append('\n');
        } catch (Throwable e) { sb.append("battery=ERR\n"); }
        try {
          File sh = new File(getFilesDir(), "shot");
          File[] fs = sh.listFiles();
          long bytes = 0; int cnt = 0;
          if (fs != null) for (File f : fs) { bytes += f.length(); cnt++; }
          sb.append("shots=").append(cnt).append(" shotBytes=").append(bytes).append('\n');
        } catch (Throwable e) {}
        // v15.7-perf3：最近失败现场 + 磁盘占用（排除 shots 重复计，按目录聚合）
        try {
          File fdir = new File(getFilesDir(), "fail");
          File[] fl = fdir.listFiles();
          java.util.List<String> fnames = new ArrayList<String>();
          if (fl != null) for (File f : fl) if (f.isDirectory()) fnames.add(f.getName());
          java.util.Collections.sort(fnames);
          StringBuilder fr = new StringBuilder();
          int lim = Math.min(5, fnames.size());
          for (int i = fnames.size() - 1; i >= fnames.size() - lim && i >= 0; i--) {
            if (fr.length() > 0) fr.append(';');
            String meta = "";
            try { meta = readFile(new File(new File(fdir, fnames.get(i)), "meta.txt")).trim().replace('\n', ' '); } catch (Throwable te) {}
            if (meta.length() > 90) meta = meta.substring(0, 90);
            fr.append(fnames.get(i)).append('{').append(meta).append('}');
          }
          sb.append("fails_recent=").append(fnames.size()).append(':').append(fr.toString()).append('\n');
        } catch (Throwable e) {}
        try {
          long db = 0;
          for (String sub : new String[]{"shot", "fail", "snap", "tpl", "delta", "trace", "act"}) db += dirBytes(new File(getFilesDir(), sub));
          sb.append("diskBytes=").append(db).append('\n');
        } catch (Throwable e) {}
        sb.append("annotated=").append(annotated != null ? annotated.size() : 0).append(" age=").append(annotatedAt > 0 ? (now - annotatedAt) : -1).append('\n');
        sb.append("windows=").append(getWindows() != null ? getWindows().size() : 0).append('\n');
        w.write(sb.toString());
        return true;
      }

      if ("macro".equals(op)) {
        String mn = b.getString("name");
        if (mn == null || mn.isEmpty()) mn = text;
        if (mn == null || mn.trim().isEmpty()) { w.write("ERR: name required"); return false; }
        if (!mn.matches("[A-Za-z0-9_-]{1,64}")) { w.write("ERR: bad name"); return false; }
        File mf = new File(new File(getFilesDir(), "macros"), mn + ".json");
        if (!mf.exists()) { w.write("ERR: macro not found " + mn); return false; }
        String raw = "";
        try { raw = readFile(mf); } catch (Throwable e) { w.write("ERR: read " + e.getClass().getSimpleName()); return false; }
        JSONArray steps;
        try { steps = new JSONObject(raw).optJSONArray("steps"); } catch (Throwable e) { w.write("ERR: json " + e.getClass().getSimpleName()); return false; }
        if (steps == null) { w.write("ERR: no steps"); return false; }
        StringBuilder log = new StringBuilder("macro=" + mn + " steps=" + steps.length() + "\n");
        boolean allOk = true;
        for (int i = 0; i < steps.length(); i++) {
          JSONObject st = steps.optJSONObject(i);
          if (st == null) continue;
          try {
            String ifText = st.optString("ifText", null);
            if (ifText != null && ifText.length() > 0 && matches(ifText, null, null, false).isEmpty()) { log.append(i + 1).append(" SKIP ifText\n"); continue; }
            String ifGone = st.optString("ifGone", null);
            if (ifGone != null && ifGone.length() > 0 && !matches(ifGone, null, null, false).isEmpty()) { log.append(i + 1).append(" SKIP ifGone\n"); continue; }
            String ifPkg = st.optString("ifPkg", null);
            if (ifPkg != null && ifPkg.length() > 0 && !ifPkg.equals(lastPkg)) { log.append(i + 1).append(" SKIP ifPkg\n"); continue; }
            String o = st.optString("op", "");
            if ("sleep".equals(o)) { Thread.sleep(Math.max(0, Math.min(8000, st.optInt("ms", 300)))); log.append(i + 1).append(" OK sleep\n"); continue; }
            Bundle nb = bundleFromJson(st);
            nb.putString("op", o);
            // v15.12 (R09-5)：回放前按 text/desc/id 重解析当前节点，命中则改用当前 bounds 中心点击（防改版/滚动后点空）
            String viaR = "";
            if (("click".equals(o) || "tapnode".equals(o) || "longpress".equals(o) || "doubleclick".equals(o))
                && st.optString("x", "").isEmpty() && (st.has("text") || st.has("desc") || st.has("id"))) {
              try {
                AccessibilityNodeInfo tn = pick(st.optString("text", null), st.optString("desc", null), st.optString("id", null), false, 0);
                if (tn != null) {
                  AccessibilityNodeInfo tc = clickable(tn);
                  Rect tr = new Rect(); (tc != null ? tc : tn).getBoundsInScreen(tr);
                  if (!tr.isEmpty()) {
                    boolean dbl = "doubleclick".equals(o), lng = "longpress".equals(o);
                    if (dbl || lng) {
                      nb.putString("op", dbl ? "doubletap" : "longpress");
                      nb.putString("x", "" + tr.centerX()); nb.putString("y", "" + tr.centerY());
                    } else {
                      nb.putString("op", "tap"); nb.remove("text"); nb.remove("desc"); nb.remove("id"); nb.remove("regex"); nb.remove("index");
                      nb.putString("x", "" + tr.centerX()); nb.putString("y", "" + tr.centerY()); nb.putString("verify", "1");
                    }
                    viaR = " via=resolve";
                  }
                } else viaR = " via=fallback";
              } catch (Throwable te) { viaR = " via=fallback"; }
            }
            int max = Math.max(1, Math.min(20, st.optInt("max", 1)));
            int gap = Math.max(0, Math.min(5000, st.optInt("gap", 350)));
            String until = st.optString("untilText", null);
            boolean optional = st.optBoolean("optional", false);
            boolean ok = false;
            for (int k = 0; k < max; k++) {
              ok = act(nb, new java.io.StringWriter());
              if (ok && (until == null || until.length() == 0)) break;
              if (until != null && until.length() > 0 && !matches(until, null, null, false).isEmpty()) break;
              if (k + 1 < max) Thread.sleep(gap);
            }
            log.append(i + 1).append(' ').append(ok ? "OK" : (optional ? "OPTIONAL_FAIL" : "ERR")).append(' ').append(o).append(viaR).append('\n');
            if (!ok && !optional) { allOk = false; if (!"0".equals(b.getString("continueOnErr"))) break; }
            if (!ok && optional) log.append(i + 1).append(" continued after optional failure\n");
          } catch (Throwable e) {
            allOk = false;
            log.append(i + 1).append(" ERR ").append(e.getClass().getSimpleName()).append('\n');
            if (!"0".equals(b.getString("continueOnErr"))) break;
          }
        }
        w.write(log.toString());
        return allOk;
      }

      if ("kbput".equals(op)) {
        // v15.13 (报告14-4)：经验记忆落盘 {pkg,goal,anchor,action,verify,path,ok,ts}；守卫词命中不入库
        try {
          String kpkg = b.getString("pkg", ""); if (kpkg == null) kpkg = "";
          if (kpkg.isEmpty()) kpkg = pkgOf();
          String kgoal = b.getString("goal", text == null ? "" : text); if (kgoal == null) kgoal = "";
          String kblob = kgoal + " " + b.getString("anchor", "") + " " + b.getString("action", "") + " " + b.getString("path", "");
          for (int i = 0; i < GUARD_WORDS.length; i++) if (kblob.contains(GUARD_WORDS[i])) { w.write("ERR: kbput blocked guard " + GUARD_WORDS[i]); return false; }
          if (kgoal.trim().isEmpty()) { w.write("ERR: goal required"); return false; }
          JSONObject o = new JSONObject();
          o.put("pkg", kpkg); o.put("goal", kgoal);
          o.put("anchor", b.getString("anchor", "")); o.put("action", b.getString("action", ""));
          o.put("verify", b.getString("verify", "")); o.put("path", b.getString("path", ""));
          o.put("ok", "0".equals(b.getString("ok")) ? 0 : 1);
          o.put("ts", System.currentTimeMillis());
          File kd = new File(getFilesDir(), "kb"); if (!kd.exists()) kd.mkdirs();
          String key = (kpkg + "_" + kgoal).replaceAll("[^A-Za-z0-9_\\-]", "_");
          if (key.length() > 80) key = key.substring(0, 80);
          atomic(new File(kd, key + ".json"), o.toString());
          w.write("OK kbput " + key);
          return true;
        } catch (Throwable e) { w.write("ERR: kbput " + e.getClass().getSimpleName()); return false; }
      }
      if ("kbget".equals(op)) {
        // v15.13 (报告14-4)：同包 + 目标词包含匹配，返回最近一条 72h 内记录（NONE 未命中）
        try {
          File kd = new File(getFilesDir(), "kb");
          String gp = b.getString("pkg", ""); if (gp == null) gp = "";
          String gq = b.getString("goal", text == null ? "" : text); if (gq == null) gq = "";
          JSONObject best = null; String bestKey = "";
          long now = System.currentTimeMillis();
          File[] fs = kd.listFiles();
          if (fs != null) for (int fi = 0; fi < fs.length; fi++) {
            File f = fs[fi];
            if (!f.getName().endsWith(".json")) continue;
            try {
              JSONObject o = new JSONObject(readFile(f));
              if (now - o.optLong("ts", 0) > 72L * 3600 * 1000) continue;
              if (gp.length() > 0 && !gp.equals(o.optString("pkg", ""))) continue;
              String og = o.optString("goal", "");
              if (gq.length() > 0 && !og.contains(gq) && !gq.contains(og)) continue;
              if (best == null || o.optLong("ts", 0) > best.optLong("ts", 0)) { best = o; bestKey = f.getName(); }
            } catch (Throwable te) {}
          }
          if (best == null) { w.write("NONE kbget"); return false; }
          w.write("OK {\"key\":\"" + jesc(bestKey) + "\",\"entry\":" + best.toString() + "}");
          return true;
        } catch (Throwable e) { w.write("ERR: kbget " + e.getClass().getSimpleName()); return false; }
      }

      if ("wake".equals(op)) {
        try {
          android.os.PowerManager pm = (android.os.PowerManager) getSystemService(Context.POWER_SERVICE);
          android.os.PowerManager.WakeLock wl = pm.newWakeLock(
              android.os.PowerManager.SCREEN_BRIGHT_WAKE_LOCK | android.os.PowerManager.ACQUIRE_CAUSES_WAKEUP, "lemon:a11y");
          wl.acquire(20000L);
          w.write("OK wake screenOn=" + (pm.isInteractive() ? 1 : 0));
          return true;
        } catch (Throwable e) { w.write("ERR: " + e.getClass().getSimpleName()); return false; }
      }

      if ("batch".equals(op)) {
        String seq = b.getString("seq", "");
        String bspec = b.getString("spec", null);
        // v15.14 (报告19-6)：batch v2——spec/seq 为 JSON 步骤数组时走结构化编排（pre.pkg/expect/retry/onFail）
        if ((bspec != null && bspec.trim().startsWith("[")) || (seq != null && seq.trim().startsWith("["))) {
          return batchV2(bspec != null && bspec.trim().startsWith("[") ? bspec : seq, b, w);
        }
        if (seq == null || seq.trim().isEmpty()) { w.write("ERR: seq required"); return false; }
        String[] steps = splitQuoted(seq, ';').toArray(new String[0]);
        boolean stopOnErr = !"0".equals(b.getString("stopOnErr", "1"));
        StringBuilder log = new StringBuilder();
        boolean allOk = true;
        int failAt = -1;
        for (int si = 0; si < steps.length; si++) {
          String st = steps[si].trim();
          if (st.isEmpty()) continue;
          String[] qs = splitQuoted(st, ':').toArray(new String[0]);
          String c0 = qs[0].toLowerCase();
          long t0 = System.currentTimeMillis();
          try {
            if ("sleep".equals(c0)) {
              int ms = clamp(parseInt(qs.length > 1 ? qs[1] : "300", 300), 0, 8000);
              Thread.sleep(ms);
              log.append(si + 1).append(" OK sleep ").append(ms).append('\n');
              continue;
            }
            Bundle nb = new Bundle();
            nb.putString("settle", b.getString("settle", "140"));
            nb.putString("human", b.getString("human", "1"));
            boolean ok = false;
            boolean known = true;
            if ("tap".equals(c0) || "long".equals(c0) || "double".equals(c0)) {
              if (qs.length < 3) known = false;
              else {
                nb.putString("op", "long".equals(c0) ? "longpress" : ("double".equals(c0) ? "doubletap" : "tap"));
                nb.putString("x", qs[1]); nb.putString("y", qs[2]);
                if (qs.length > 3) nb.putString("duration", qs[3]);
                if ("tap".equals(c0)) { nb.putString("verify", "1"); nb.putString("retry", "0"); }
                ok = act(nb, new java.io.StringWriter());
              }
            } else if ("swipe".equals(c0)) {
              if (qs.length < 5) known = false;
              else { nb.putString("op", "swipe"); nb.putString("x", qs[1]); nb.putString("y", qs[2]); nb.putString("x2", qs[3]); nb.putString("y2", qs[4]); if (qs.length > 5) nb.putString("duration", qs[5]); ok = act(nb, new java.io.StringWriter()); }
            } else if ("scroll".equals(c0)) {
              nb.putString("op", "scroll"); nb.putString("dir", qs.length > 1 ? qs[1] : "up"); ok = act(nb, new java.io.StringWriter());
            } else if ("back".equals(c0) || "home".equals(c0) || "recents".equals(c0) || "notifications".equals(c0)) {
              nb.putString("op", "global"); nb.putString("name", c0); ok = act(nb, new java.io.StringWriter());
            } else if ("wait".equals(c0)) {
              if (qs.length < 2) known = false;
              else { nb.putString("op", "wait"); nb.putString("text", qs[1]); nb.putString("timeout", qs.length > 2 ? qs[2] : "3000"); ok = act(nb, new java.io.StringWriter()); }
            } else if ("tapnode".equals(c0)) {
              if (qs.length < 2) known = false;
              else { nb.putString("op", "tapnode"); nb.putString("text", qs[1]); ok = act(nb, new java.io.StringWriter()); }
            } else if ("tapfind".equals(c0)) {
              if (qs.length < 2) known = false;
              else { nb.putString("op", "tapfind"); nb.putString("text", qs[1]); nb.putString("max", qs.length > 2 ? qs[2] : "6"); ok = act(nb, new java.io.StringWriter()); }
            } else if ("shot".equals(c0)) {
              if (qs.length < 2) known = false;
              else { nb.putString("op", "screenshot"); nb.putString("shot", qs[1]); if (qs.length > 2) nb.putString("fmt", qs[2]); if (qs.length > 3) nb.putString("scale", qs[3]); if (qs.length > 4) nb.putString("q", qs[4]); if (qs.length > 5) nb.putString("grid", qs[5]); if (qs.length > 6) nb.putString("boxes", qs[6]); ok = act(nb, new java.io.StringWriter()); }
            } else if ("type".equals(c0)) {
              if (qs.length < 2) known = false;
              else { nb.putString("op", "type"); nb.putString("value", unqStr(st.substring(st.indexOf(':') + 1))); ok = act(nb, new java.io.StringWriter()); }
            } else if ("paste".equals(c0)) {
              if (qs.length < 2) known = false;
              else { nb.putString("op", "paste"); nb.putString("value", unqStr(st.substring(st.indexOf(':') + 1))); ok = act(nb, new java.io.StringWriter()); }
            } else if ("dismiss".equals(c0)) {
              nb.putString("op", "dismiss"); ok = act(nb, new java.io.StringWriter());
            } else if ("open".equals(c0)) {
              if (qs.length < 2) known = false;
              else { nb.putString("op", "open"); nb.putString("value", qs[1]); nb.putString("wait", qs.length > 2 ? qs[2] : "3000"); ok = act(nb, new java.io.StringWriter()); }
            } else known = false;

            if (!known) { allOk = false; failAt = si + 1; log.append(si + 1).append(" ERR malformed ").append(st).append('\n'); if (stopOnErr) break; continue; }
            log.append(si + 1).append(' ').append(ok ? "OK" : "ERR").append(' ').append(c0)
               .append(" (").append(System.currentTimeMillis() - t0).append("ms)\n");
            if (!ok) { allOk = false; failAt = si + 1; if (stopOnErr) break; }
          } catch (Throwable e) {
            allOk = false; failAt = si + 1;
            log.append(si + 1).append(" ERR ").append(e.getClass().getSimpleName()).append('\n');
            if (stopOnErr) break;
          }
        }
        if (failAt > 0) log.append("FAIL at step ").append(failAt).append('\n');
        else log.append("ALL_OK steps=").append(steps.length).append('\n');
        w.write(log.toString());
        return allOk;
      }

      if ("sem".equals(op)) { w.write(semReport()); return true; }

      if ("sock".equals(op)) {
        String st = "";
        try { st = readFile(new File(getFilesDir(), "sock.status")).trim().replace('\n', ' '); } catch (Throwable t) {}
        w.write("OK sock name=" + SOCK_NAME + " alive=" + (sockThread != null && sockThread.isAlive() ? 1 : 0)
            + " req=" + sockReq + " err=" + sockErr + " status=" + st);
        return true;
      }

      if ("waitquiet".equals(op)) {
        // v15.18：事件静默窗等待（类似 networkidle）——持续无 AccessibilityEvent 达 quiet ms 即返回
        long st = System.currentTimeMillis();
        int quiet = clamp(parseInt(b.getString("quiet"), 120), 20, 2000);
        long end = st + Math.max(quiet, timeout);
        long ev0 = eventCount;
        long quietSince = st;
        int changes = 0;
        while (System.currentTimeMillis() < end) {
          if (intr(w)) return false;
          long now = System.currentTimeMillis();
          if (eventCount != ev0) { long d = eventCount - ev0; changes += (int) Math.min(9999L, d); ev0 = eventCount; quietSince = now; }
          if (now - quietSince >= quiet) { w.write("OK quiet " + (now - st) + "ms ev=" + changes + " quiet=" + quiet); return true; }
          try { Thread.sleep(20); } catch (Throwable e) { return false; }
        }
        w.write("ERR noisy changes=" + changes + " ms=" + (System.currentTimeMillis() - st));
        return false;
      }

      if ("waitstable".equals(op)) {
        long st = System.currentTimeMillis();
        long end = st + Math.max(600, timeout);
        int need = clamp(parseInt(b.getString("stable"), 260), 80, 2000);
        long ev0 = eventCount;
        int last = -1, changes = 0;
        long stableSince = 0;
        while (System.currentTimeMillis() < end) {
          if (intr(w)) return false;
          int sig = scrollSig();
          long now = System.currentTimeMillis();
          if (sig == last) {
            if (stableSince == 0) stableSince = now;
            if (now - stableSince >= need || sigMs >= need) { w.write("OK stable " + (now - st) + "ms changes=" + changes); return true; }
            // v15.4-perf2：首扫后无新无障碍事件且签名仍相等 → 判稳提前返回（保留 ≥120ms 最短观察窗）
            if (eventCount == ev0 && now - st >= 120) { w.write("OK stable " + (now - st) + "ms changes=" + changes + " ev=0"); return true; }
          } else { last = sig; stableSince = 0; changes++; }
          sleepQ(140 + rnd.nextInt(60));
        }
        w.write("ERR unstable changes=" + changes + " ms=" + (System.currentTimeMillis() - st));
        return false;
      }

      if ("dismiss".equals(op)) {
        String h = dismissTip();
        w.write(h != null ? "OK dismiss " + h : "NONE dismiss");
        return true;
      }

      if ("dismissperm".equals(op)) {
        String h = dismissPerm();
        w.write(h != null ? "OK dismissperm " + h : "NONE dismissperm");
        return true;
      }

      if ("dismissad".equals(op)) {
        String h = dismissAd();
        w.write(h != null ? "OK dismissad " + h : "NONE dismissad");
        return true;
      }

      if ("guardat".equals(op)) {
        if (x < 0 || y < 0) { w.write("ERR: x/y required"); return false; }
        String gw = guardAt(x, y);
        w.write(gw == null ? "OK clear" : "BLOCK guard-at " + gw);
        return gw == null;
      }

      if ("waitgone".equals(op)) {
        if (text == null || text.isEmpty()) { w.write("ERR: text required"); return false; }
        long ge = System.currentTimeMillis() + Math.max(300, timeout);
        while (System.currentTimeMillis() < ge) {
          if (intr(w)) return false;
          if (matches(text, null, null, regex).isEmpty()) { w.write("OK gone " + text); return true; }
          sleepQ(180 + rnd.nextInt(60));
        }
        w.write("WARN still " + text);
        return false;
      }

      if ("open".equals(op)) {
        String pkg = b.getString("pkg");
        if (pkg == null || pkg.isEmpty()) pkg = value != null && !value.isEmpty() ? value : (name != null && !name.isEmpty() ? name : text);
        if (pkg == null || pkg.isEmpty()) { w.write("ERR: pkg required"); return false; }
        try {
          android.content.Intent it = getPackageManager().getLaunchIntentForPackage(pkg);
          if (it == null) {
            android.content.Intent q = new android.content.Intent(android.content.Intent.ACTION_MAIN);
            q.addCategory(android.content.Intent.CATEGORY_LAUNCHER);
            q.setPackage(pkg);
            java.util.List<android.content.pm.ResolveInfo> ris = getPackageManager().queryIntentActivities(q, 0);
            if (ris != null && !ris.isEmpty()) {
              android.content.pm.ResolveInfo ri = ris.get(0);
              it = new android.content.Intent(android.content.Intent.ACTION_MAIN);
              it.addCategory(android.content.Intent.CATEGORY_LAUNCHER);
              it.setComponent(new android.content.ComponentName(ri.activityInfo.packageName, ri.activityInfo.name));
            }
          }
          if (it == null) { w.write("ERR: no launch intent " + pkg); return false; }
          it.addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK);
          String pk0 = pkgOf();
          boolean movedAway = false;
          long t0 = System.currentTimeMillis();
          startActivity(it);
          int wms = parseInt(b.getString("wait"), 4000);
          boolean seen = false;
          long end = t0 + Math.max(800, wms);
          while (System.currentTimeMillis() < end) {
            String cp = pkgOf();
            if (cp.equals(pkg) || cp.startsWith(pkg + ".")) { seen = true; break; }
            if (pk0.length() > 0 && cp.length() > 0 && !cp.equals(pk0)) { seen = true; movedAway = true; break; }
            try { Thread.sleep(150); } catch (Throwable e) {}
          }
          boolean chooser = false;
          if (!seen) {
            String cp3 = pkgOf();
            if (cp3.contains("multiapp") || cp3.contains("chooser")) {
              chooser = true;
              String[] cws = new String[] {"\u6253\u5f00", "\u4ec5\u6b64\u4e00\u6b21", "\u59cb\u7ec8", "\u786e\u5b9a"};
              for (int ci = 0; ci < cws.length && !seen; ci++) {
                AccessibilityNodeInfo cn = pick(cws[ci], null, null, false, 0);
                if (cn == null) continue;
                AccessibilityNodeInfo cc = clickable(cn);
                boolean cok = cc != null && cc.isEnabled() && cc.performAction(AccessibilityNodeInfo.ACTION_CLICK);
                if (!cok) { Rect cr = new Rect(); cn.getBoundsInScreen(cr); if (!cr.isEmpty()) cok = tapAt(cr.centerX(), cr.centerY(), 60); }
                if (!cok) continue;
                long e3 = System.currentTimeMillis() + 5000;
                while (System.currentTimeMillis() < e3) {
                  String cp4 = pkgOf();
                  if (cp4.equals(pkg) || cp4.startsWith(pkg + ".")) { seen = true; break; }
                  try { Thread.sleep(200); } catch (Throwable e4) {}
                }
              }
            }
          }
          String ch = chooser ? " chooser=1" : "";
          w.write((seen ? "OK open " : "WARN open ") + pkg + ch + (movedAway ? " via=" + pkgOf() : "") + " fg=" + pkgOf()
            + " ms=" + (System.currentTimeMillis() - t0) + (seen ? "" : " hint=root"));
          return seen;
        } catch (Throwable e) { w.write("ERR: " + e.getClass().getSimpleName()); return false; }
      }
      if ("current".equals(op)) {
        AccessibilityNodeInfo r0 = getRootInActiveWindow();
        String pk = r0 != null ? s(r0.getPackageName()) : "";
        java.util.List<AccessibilityWindowInfo> ws0 = getWindows();
        w.write("pkg=" + pk + " windows=" + (ws0 != null ? ws0.size() : 0) + (isSysPkg(pk) ? " sys=1" : ""));
        return true;
      }

      if ("global".equals(op)) {
        int a = -1;
        if ("back".equals(name)) a = GLOBAL_ACTION_BACK;
        else if ("home".equals(name)) a = GLOBAL_ACTION_HOME;
        else if ("recents".equals(name)) a = GLOBAL_ACTION_RECENTS;
        else if ("notifications".equals(name)) a = GLOBAL_ACTION_NOTIFICATIONS;
        else if ("quicksettings".equals(name)) a = GLOBAL_ACTION_QUICK_SETTINGS;
        else if ("lockscreen".equals(name) && Build.VERSION.SDK_INT >= 28) a = GLOBAL_ACTION_LOCK_SCREEN;
        else if ("screenshot".equals(name) && Build.VERSION.SDK_INT >= 30) a = GLOBAL_ACTION_TAKE_SCREENSHOT;
        if (a < 0) { w.write("ERR: unknown global " + name); return false; }
        boolean r = performGlobalAction(a); if (r) settleUi(120); w.write(r ? "OK" : "ERR: global failed"); return r;
      }

      if ("skipad".equals(op)) {
        String[] kws = new String[] {"\u8df3\u8fc7\u5e7f\u544a", "\u8df3\u8fc7", "\u5173\u95ed\u5e7f\u544a", "\u6211\u77e5\u9053\u4e86", "\u77e5\u9053\u4e86", "\u6682\u4e0d\u5f00\u542f", "\u6682\u4e0d\u9700\u8981", "\u4ee5\u540e\u518d\u8bf4", "\u7a0d\u540e\u518d\u8bf4", "\u4e0b\u6b21\u518d\u8bf4", "\u5173\u95ed", "Skip", "skip", "Close"};
        long end = System.currentTimeMillis() + Math.max(1000, timeout);
        String hit = "";
        AccessibilityNodeInfo ar = getRootInActiveWindow();
        String apkg = ar == null ? "" : s(ar.getPackageName());
        while (System.currentTimeMillis() < end) {
          for (int k = 0; k < kws.length; k++) {
            AccessibilityNodeInfo n = pick(kws[k], null, null, false, 0);
            if (n == null) n = pick(null, kws[k], null, false, 0);
            if (n == null) continue;
            Rect vr = new Rect(); n.getBoundsInScreen(vr);
            if (!n.isVisibleToUser() || vr.width() < 12 || vr.height() < 12) continue;
            if (apkg.length() > 0 && !apkg.equals(s(n.getPackageName()))) continue;
            String gws = guardWord(n);
            if (gws == null) gws = guardAt(vr.centerX(), vr.centerY());
            if (gws != null) continue;
            AccessibilityNodeInfo c = clickable(n);
            boolean ok = false;
            if (c != null) ok = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
            if (!ok) {
              Rect r = new Rect(); n.getBoundsInScreen(r);
              if (!r.isEmpty()) ok = tapAt(r.centerX(), r.centerY(), 60);
            }
            if (ok) { hit = kws[k]; break; }
          }
          if (hit.length() > 0) break;
          try { Thread.sleep(200); } catch (Throwable e) {}
        }
        if (hit.length() > 0) { settleUi(Math.min(settleBudget, 300)); w.write("OK skipad " + hit); return true; }
        w.write("NONE skipad"); return false;
      }
      if ("tap".equals(op) || "longpress".equals(op) || "doubletap".equals(op)) {
        if (x < 0 || y < 0) { w.write("ERR: x/y required"); return false; }
        {
          Rect sbb0 = screenBounds();
          if (x < sbb0.left || y < sbb0.top || x >= sbb0.right || y >= sbb0.bottom) {
            w.write("ERR: out-of-bounds " + x + "," + y + " screen=" + sbb0.width() + "x" + sbb0.height());
            return false;
          }
        }
        boolean verify = "1".equals(b.getString("verify")) || "true".equals(b.getString("verify"));
        int retry = parseInt(b.getString("retry"), verify ? 1 : 0);
        {
          String gwa = guardAt(x, y);
          if (gwa != null) { w.write("BLOCK guard-at " + gwa); return false; }
        }
        long ev0 = eventCount;
        boolean deepVerify = "2".equals(b.getString("verify")) || "sig".equals(b.getString("verify"))
            || "deep".equals(b.getString("verify"));
        int sg0 = verify && deepVerify ? scrollSig() : 0;
        long d = "longpress".equals(op) ? longPressMs(dur) : Math.max(40, dur);
        boolean r;
        if ("doubletap".equals(op)) {
          Path p = new Path(); p.moveTo(x, y);
          GestureDescription.Builder g = new GestureDescription.Builder();
          long strokeMs = Math.max(40, sysTapTo() / 2);
          long gapMs = Math.max(80, sysDoubleTap() / 2);
          g.addStroke(new GestureDescription.StrokeDescription(p, 0, strokeMs));
          g.addStroke(new GestureDescription.StrokeDescription(p, gapMs, strokeMs));
          r = gesture(g.build());
        } else {
          r = tapAt(x, y, d);
        }
        if (r) settleUi(settleBudget);
        if (r && verify) {
          boolean changed = eventCount != ev0 || (deepVerify && scrollSig() != sg0);
          int tries = 0;
          while (!changed && tries < retry) {
            tries++;
            tapAt(x + rnd.nextInt(9) - 4, y + rnd.nextInt(9) - 4, d);
            settleUi(settleBudget);
            changed = eventCount != ev0 || (deepVerify && scrollSig() != sg0);
          }
          boolean strictT = "1".equals(b.getString("strict")) || "true".equals(b.getString("strict"));
          w.write(changed ? ("OK tap" + (tries > 0 ? " retry" + tries : "")) : (strictT ? "ERR: miss v=MISS" : "WARN no change"));
          return changed || !strictT;
        }
        w.write(r ? "OK" : "ERR: gesture failed"); return r;
      }

      if ("swipe".equals(op)) {
        Rect sb = screenBounds(); int wd = sb.width(), ht = sb.height();
        if (x < 0 || y < 0) { x = wd / 2; y = ht * 3 / 4; }
        if (x2 < 0 || y2 < 0) {
          if ("up".equals(dir)) { x2 = x; y2 = y - ht / 2; }
          else if ("down".equals(dir)) { x2 = x; y2 = y + ht / 2; }
          else if ("left".equals(dir)) { x2 = x - wd / 2; y2 = y; }
          else { x2 = x + wd / 2; y2 = y; }
        }
        boolean minjerk = "minjerk".equals(b.getString("style"));
        boolean r = minjerk ? curvedSwipe(x, y, x2, y2, dur > 0 ? dur : 0, false)
                            : swipe(x, y, x2, y2, dur > 0 ? dur : 300);
        if (r) settleUi(settleBudget);
        w.write(r ? (minjerk ? "OK style=minjerk" : "OK") : "ERR: gesture failed"); return r;
      }

      if ("fling".equals(op)) {
        Rect sb = screenBounds(); int wd = sb.width(), ht = sb.height();
        if (x < 0 || y < 0) { x = wd / 2; y = ht * 3 / 4; }
        if (x2 < 0 || y2 < 0) {
          if ("up".equals(dir)) { x2 = x + jit(20); y2 = y - ht / 2; }
          else if ("down".equals(dir)) { x2 = x + jit(20); y2 = y + ht / 2; }
          else if ("left".equals(dir)) { x2 = x - wd / 2; y2 = y + jit(15); }
          else { x2 = x + wd / 2; y2 = y + jit(15); }
        }
        boolean phys = "phys".equals(b.getString("style")) || "1".equals(b.getString("phys"));
        boolean r = phys ? curvedSwipe(x, y, x2, y2, 100 + rnd.nextInt(50), true)
                         : swipe(x, y, x2, y2, 100 + rnd.nextInt(50));
        if (r) settleUi(Math.min(settleBudget, 250));
        w.write(r ? (phys ? "OK fling style=phys" : "OK fling") : "ERR: gesture failed");
        return r;
      }

      if ("pinch".equals(op)) {
        boolean out = !"in".equals(dir);
        boolean r = pinch(out); w.write(r ? "OK" : "ERR: gesture failed"); return r;
      }

      if ("find".equals(op)) {
        List<AccessibilityNodeInfo> all = matches(text, desc, id, regex);
        long fw = clamp(parseInt(b.getString("waitms"), 0), 0, 3000);
        if (all.isEmpty() && fw > 0) {
          long fend = System.currentTimeMillis() + fw;
          while (all.isEmpty() && System.currentTimeMillis() < fend) {
            try { Thread.sleep(50); } catch (Throwable e) { break; }
            all = matches(text, desc, id, regex);
          }
        }
        if ("1".equals(b.getString("visible"))) {
          List<AccessibilityNodeInfo> vis = new ArrayList<AccessibilityNodeInfo>();
          for (int vi = 0; vi < all.size(); vi++) {
            AccessibilityNodeInfo vn = all.get(vi);
            Rect vrr = new Rect(); vn.getBoundsInScreen(vrr);
            if (vn.isVisibleToUser() && !vrr.isEmpty()) vis.add(vn);
          }
          all = vis;
        }
        if (all.isEmpty()) { w.write("NO_MATCH"); return false; }
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < all.size(); i++) sb.append(nodeLine(i, all.get(i))).append('\n');
        w.write(sb.toString()); return true;
      }

      if ("wait".equals(op)) {
        long end = System.currentTimeMillis() + Math.max(100, timeout);
        boolean wantGone = "gone".equals(mode) || "disappear".equals(mode);
        boolean wantPkg = "pkg".equals(mode);
        while (System.currentTimeMillis() < end) {
          if (intr(w)) return false;
          if (wantPkg) {
            List<AccessibilityWindowInfo> ws = getWindows();
            if (ws != null) for (AccessibilityWindowInfo win : ws) {
              AccessibilityNodeInfo r = win.getRoot();
              if (r != null && win.isActive() && text != null && text.equals(s(r.getPackageName()))) {
                w.write("OK pkg=" + text); return true;
              }
            }
          } else {
            List<AccessibilityNodeInfo> all = matches(text, desc, id, regex);
            if (all.isEmpty() && desc == null && text != null) all = matches(null, text, id, regex);
            if (!wantGone && !all.isEmpty()) { w.write("OK " + nodeLine(0, all.get(0))); return true; }
            if (wantGone && all.isEmpty()) { w.write("OK gone"); return true; }
          }
          sleepQ(90 + rnd.nextInt(70));
        }
        w.write(wantGone ? "ERR: still present" : "ERR: timeout"); return false;
      }

      if ("tapnode".equals(op)) {
        if (text != null && text.isEmpty()) text = null;
        if (desc != null && desc.isEmpty()) desc = null;
        if (id != null && id.isEmpty()) id = null;
        int nwait = clamp(parseInt(b.getString("waitms"), 420), 0, 3000);
        AccessibilityNodeInfo n2 = pickWait(text, desc, id, regex, index, nwait);
        if (n2 == null) { w.write("ERR: node not found"); return false; }
        String gw2 = guardWord(n2);
        if (gw2 != null) { w.write("BLOCK guard " + gw2); return false; }
        boolean vf2 = !"0".equals(b.getString("verify"));
        boolean strict2 = "1".equals(b.getString("strict")) || "true".equals(b.getString("strict"));
        int vtry2 = Math.max(0, parseInt(b.getString("retry"), 0));
        long ev02 = eventCount;
        boolean ok2 = tapNodeAt(n2, dur > 0 ? dur : 60);
        if (ok2) settleUi(settleBudget);
        int vs2 = -1; int used2 = 0;
        if (ok2 && vf2) {
          vs2 = verifyTapState(ev02, 0, false, n2);
          while (vs2 == 0 && used2 < vtry2) {
            used2++;
            if (tapNodeAt(n2, dur > 0 ? dur : 60)) settleUi(settleBudget);
            vs2 = verifyTapState(ev02, 0, false, n2);
          }
        }
        boolean sf2 = ok2 && strict2 && vf2 && vs2 == 0;
        w.write(!ok2 ? "ERR: gesture failed" : (sf2 ? ("ERR: miss v=" + verifyLabel(vs2) + (used2 > 0 ? " retry" + used2 : ""))
            : ("OK" + (vf2 ? " v=" + verifyLabel(vs2) : "") + (used2 > 0 ? " retry" + used2 : ""))));
        return ok2 && !sf2;
      }

      if ("scrollfind".equals(op)) {
        int mx = parseInt(b.getString("max"), 8);
        boolean backDir = "back".equals(dir);
        for (int k = 0; k <= mx; k++) {
          List<AccessibilityNodeInfo> all = matches(text, desc, id, regex);
          if (!all.isEmpty()) { w.write("OK " + nodeLine(0, all.get(0))); return true; }
          if (k >= mx) break;
          int s0 = scrollSig();
          boolean moved = false;
          AccessibilityNodeInfo sc = findScroll();
          Rect sr = new Rect();
          if (sc != null) sc.getBoundsInScreen(sr);
          if (sc != null && human && sr.height() > 120) {
            int cx = sr.centerX();
            int cy1 = backDir ? sr.top + sr.height() / 4 : sr.top + sr.height() * 3 / 4;
            int cy2 = backDir ? sr.top + sr.height() * 3 / 4 : sr.top + sr.height() / 4;
            moved = swipe(cx, cy1, cx, cy2, 260 + rnd.nextInt(100));
          } else if (sc != null) {
            moved = sc.performAction(backDir ? AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD : AccessibilityNodeInfo.ACTION_SCROLL_FORWARD);
          }
          if (moved) { try { Thread.sleep(220); } catch (Throwable e) {} if (scrollSig() == s0) moved = false; }
          if (!moved) {
            Rect sb = screenBounds(); int wd = sb.width(), ht = sb.height();
            int cy1 = backDir ? ht / 4 : ht * 3 / 4;
            int cy2 = backDir ? ht * 3 / 4 : ht / 4;
            moved = swipe(wd / 2, cy1, wd / 2, cy2, 320);
          }
          try { Thread.sleep(450); } catch (Throwable e) {}
        }
        List<AccessibilityNodeInfo> fin = matches(text, desc, id, regex);
        if (!fin.isEmpty()) { w.write("OK " + nodeLine(0, fin.get(0))); return true; }
        w.write("ERR: timeout"); return false;
      }

      if ("ntap".equals(op)) {
        // v15.15 (报告17-5 归一化坐标契约)：x/y 为 0~1000 归一化坐标，按当前屏宽高还原像素；dry=1 只换算不点击
        String xs = b.getString("x", b.getString("nx", null));
        String ys = b.getString("y", b.getString("ny", null));
        if (xs == null || ys == null) { w.write("ERR: x/y (0-1000) required"); return false; }
        int nx, ny;
        try { nx = Math.round(Float.parseFloat(xs.trim())); ny = Math.round(Float.parseFloat(ys.trim())); } catch (Throwable t) { w.write("ERR: bad x/y"); return false; }
        if (nx < 0 || ny < 0 || nx > 1000 || ny > 1000) { w.write("ERR: x/y out of 0-1000"); return false; }
        Rect sbn = screenBounds();
        int ww = Math.max(1, sbn.width()), hh2 = Math.max(1, sbn.height());
        int px = clamp(Math.round(nx * ww / 1000f), 0, ww - 1), py = clamp(Math.round(ny * hh2 / 1000f), 0, hh2 - 1);
        int bnx = Math.round(px * 1000f / ww), bny = Math.round(py * 1000f / hh2);
        if ("1".equals(b.getString("dry")) || "true".equals(b.getString("dry"))) {
          w.write("OK ntap dry [" + px + "," + py + "] norm=[" + nx + "," + ny + "] back=[" + bnx + "," + bny + "] screen=" + ww + "x" + hh2);
          return true;
        }
        String gwn = guardAt(px, py);
        if (gwn != null) { w.write("BLOCK guard-at " + gwn); return false; }
        int sigN = scrollSig();
        boolean okN = tapAt(px, py, dur > 0 ? dur : 60);
        if (okN) settleUi(settleBudget);
        w.write(okN ? ("OK ntap [" + px + "," + py + "] norm=[" + nx + "," + ny + "] changed=" + (scrollSig() != sigN ? 1 : 0)) : "ERR: ntap failed");
        return okN;
      }

      if ("tapx".equals(op)) {
        // 双通道点击：文本/描述优先，视觉兜底
        String fq = b.getString("text");
        if (fq == null || fq.isEmpty()) fq = b.getString("find");
        String dq = b.getString("desc");
        String tq = b.getString("tpl");
        String viaText = b.getString("pick");
        boolean preferVision = "vision".equals(viaText);
        if (!preferVision && (fq != null || dq != null)) {
          AccessibilityNodeInfo nd = pick(fq, dq, b.getString("id"), false, 0);
          if (nd == null && dq == null && fq != null) nd = pick(null, fq, null, false, 0);
          if (nd != null) {
            Rect nb = new Rect(); nd.getBoundsInScreen(nb);
            int cx = nb.centerX(), cy = nb.centerY();
            String gw = guardAt(cx, cy);
            if (gw == null && cx > 0 && cy > 0) {
              int sig0 = scrollSig();
              boolean ok = tapAt(cx, cy, dur > 0 ? dur : 60);
              if (ok) settleUi(settleBudget);
              w.write(ok ? ("OK {\"via\":\"text\",\"c\":[" + cx + "," + cy + "],\"changed\":" + (scrollSig() != sig0 ? 1 : 0) + "}")
                         : "ERR: tapx tap failed");
              return ok;
            }
          }
        }
        if (tq != null && !tq.trim().isEmpty()) {
          VisR vr2 = visLocate(b, 1);
          if (vr2.err != null) { w.write(vr2.err); return false; }
          if (vr2.hits != null && !vr2.hits.isEmpty()) {
            VisionMatch.Hit h3 = vr2.hits.get(0);
            int cx3 = Math.round(h3.subX > 0 ? h3.subX : h3.x + h3.w / 2f);
            int cy3 = Math.round(h3.subY > 0 ? h3.subY : h3.y + h3.h / 2f);
            String gw3 = guardAt(cx3, cy3);
            if (gw3 != null) { w.write("BLOCK guard-at " + gw3); return false; }
            int sig3 = scrollSig();
            boolean ok3 = tapAt(cx3, cy3, dur > 0 ? dur : 60);
            if (ok3) settleUi(settleBudget);
            w.write(ok3 ? ("OK {\"via\":\"vision\",\"c\":[" + cx3 + "," + cy3 + "],\"score\":"
                            + String.format(java.util.Locale.US, "%.3f", h3.score) + ",\"changed\":" + (scrollSig() != sig3 ? 1 : 0) + "}")
                         : "ERR: tapx tap failed");
            return ok3;
          }
          w.write("ERR: tapx nothing matched (text+vision)");
          return false;
        }
        w.write("ERR: tapx nothing matched (text)");
        return false;
      }

      if ("tapfind".equals(op)) {
        int mx = parseInt(b.getString("max"), 6);
        for (int k = 0; k <= mx; k++) {
          if (text != null && text.isEmpty()) text = null;
          if (desc != null && desc.isEmpty()) desc = null;
          if (id != null && id.isEmpty()) id = null;
          long tw = k == 0 ? clamp(parseInt(b.getString("waitms"), 320), 0, 3000) : 0;
          AccessibilityNodeInfo t = pickWait(text, desc, id, regex, index, tw);
          if (t != null) {
            AccessibilityNodeInfo c = clickable(t);
            String gwt = guardWord(c != null ? c : t);
            if (gwt == null) { Rect gr = new Rect(); t.getBoundsInScreen(gr); if (!gr.isEmpty()) gwt = guardAt(gr.centerX(), gr.centerY()); }
            if (gwt != null) { w.write("BLOCK guard " + gwt); return false; }
            boolean vf = !"0".equals(b.getString("verify"));
            boolean deep = verifyParamDeep(b);
            boolean strict = "1".equals(b.getString("strict")) || "true".equals(b.getString("strict"));
            int vtry = Math.max(0, parseInt(b.getString("retry"), 0));
            long ev0 = eventCount;
            int sg0 = vf && deep ? scrollSig() : 0;
            boolean ok = c != null ? c.performAction(AccessibilityNodeInfo.ACTION_CLICK) : false;
            if (!ok) ok = tapNodeAt(t, dur > 0 ? dur : 60);
            if (ok) settleUi(settleBudget);
            int vs = -1; int used = 0;
            if (ok && vf) {
              vs = verifyTapState(ev0, sg0, deep, t);
              while (vs == 0 && used < vtry) {
                used++;
                if (tapNodeAt(t, dur > 0 ? dur : 60)) settleUi(settleBudget);
                vs = verifyTapState(ev0, sg0, deep, t);
              }
            }
            boolean sf = ok && strict && vf && vs == 0;
            w.write(!ok ? "ERR: gesture failed" : (sf ? ("ERR: miss v=" + verifyLabel(vs) + (used > 0 ? " retry" + used : ""))
                : ("OK tapfind " + k + (vf ? " v=" + verifyLabel(vs) : "") + (used > 0 ? " retry" + used : ""))));
            return ok && !sf;
          }
          if (k >= mx) break;
          int s0 = scrollSig();
          AccessibilityNodeInfo sc = findScroll();
          Rect sr = new Rect();
          if (sc != null) sc.getBoundsInScreen(sr);
          boolean moved = false;
          if (sc != null && sr.height() > 120) {
            moved = swipe(sr.centerX(), sr.top + sr.height() * 3 / 4, sr.centerX(), sr.top + sr.height() / 4, 300 + rnd.nextInt(80));
          } else if (sc != null) {
            moved = sc.performAction(AccessibilityNodeInfo.ACTION_SCROLL_FORWARD);
          }
          if (moved) { try { Thread.sleep(260); } catch (Throwable e) {} if (scrollSig() == s0) moved = false; }
          if (!moved) {
            Rect sb = screenBounds();
            moved = swipe(sb.centerX(), sb.top + sb.height() * 3 / 4, sb.centerX(), sb.top + sb.height() / 4, 320);
            try { Thread.sleep(300); } catch (Throwable e) {}
          }
        }
        w.write("ERR: not found after " + mx + " scrolls");
        return false;
      }

      if ("scroll".equals(op)) {
        AccessibilityNodeInfo n = null;
        if (text != null || desc != null || id != null) n = pick(text, desc, id, regex, index);
        if (n == null) n = findScroll();
        if (human) {
          Rect tr = new Rect();
          if (n != null) n.getBoundsInScreen(tr);
          if (tr.height() < 120) tr = screenBounds();
          int cx = tr.centerX();
          String style = b.getString("style");
          boolean flick = "flick".equals(style);
          boolean inertia = "inertia".equals(style);
          int span = flick ? tr.height() / 3 : (inertia ? tr.height() * 45 / 100 : tr.height() / 4);
          int sy1 = "back".equals(dir) ? tr.top + span : tr.top + tr.height() - span;
          int sy2 = "back".equals(dir) ? tr.top + tr.height() - span : tr.top + span;
          dismissTip();
          int s0 = scrollSig();
          long d1 = flick ? (90 + rnd.nextInt(60)) : (inertia ? (110 + rnd.nextInt(50)) : (280 + rnd.nextInt(120)));
          boolean rh = swipe(cx, sy1, cx, sy2, d1);
          if (rh && inertia) {
            try { Thread.sleep(120 + rnd.nextInt(130)); } catch (Throwable e) {}
            int tail1 = sy2;
            int tail2 = clamp(sy2 + (sy2 - sy1) * 30 / 100, tr.top + 30, tr.bottom - 30);
            if (Math.abs(tail2 - tail1) > 60) swipe(cx, tail1, cx, tail2, 170 + rnd.nextInt(90));
          }
          settleUi(settleBudget);
          int s1 = scrollSig();
          if (rh && s1 == s0) {
            Rect sb2 = screenBounds();
            int yA = "back".equals(dir) ? sb2.top + sb2.height() * 15 / 100 : sb2.top + sb2.height() * 85 / 100;
            int yB = "back".equals(dir) ? sb2.top + sb2.height() * 85 / 100 : sb2.top + sb2.height() * 15 / 100;
            swipe(sb2.centerX(), yA, sb2.centerX(), yB, 420);
            settleUi(settleBudget);
            s1 = scrollSig();
          }
          if (rh && s1 == s0) { w.write("WARN no movement"); return false; }
          w.write(rh ? "OK" : "ERR: gesture failed");
          return rh;
        }
        boolean back = "back".equals(dir);
        int s0 = scrollSig();
        boolean r = false;
        if (n != null) r = n.performAction(back ? AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD
                                                : AccessibilityNodeInfo.ACTION_SCROLL_FORWARD);
        if (r) { try { Thread.sleep(200); } catch (Throwable e) {} if (scrollSig() == s0) r = false; }
        if (!r) {
          Rect sb = screenBounds();
          int wd = sb.width();
          int ht = sb.height();
          int cy1 = back ? ht / 4 : ht * 3 / 4;
          int cy2 = back ? ht * 3 / 4 : ht / 4;
          r = swipe(wd / 2, cy1, wd / 2, cy2, 320);
          w.write(r ? "OK swipe" : "ERR: scroll failed");
        } else {
          w.write("OK");
        }
        return r;
      }

      if ("click".equals(op) || "longclick".equals(op) || "doubleclick".equals(op)) {
        java.util.List<AccessibilityNodeInfo> all = matches(text, desc, id, regex);
        if (all.isEmpty() && desc == null && text != null) all = matches(null, text, id, regex);
        if (all.isEmpty() && id == null && text != null) all = matches(null, null, text, regex);
        if (all.isEmpty()) { w.write("ERR: node not found"); return false; }
        int total = Math.min(all.size(), 40);
        AccessibilityNodeInfo[] cands = new AccessibilityNodeInfo[total];
        int[] scores = new int[total];
        Rect sb = screenBounds();
        int cx0 = sb.centerX(), cy0 = sb.centerY(), maxd = Math.max(1, Math.max(sb.width(), sb.height()));
        for (int i = 0; i < total; i++) {
          AccessibilityNodeInfo cd0 = all.get(i);
          String tx = s(cd0.getText()), de = s(cd0.getContentDescription());
          boolean exact = (text != null && (tx.equals(text) || de.equals(text)))
                       || (desc != null && (de.equals(desc) || tx.equals(desc)));
          Rect rr = new Rect(); cd0.getBoundsInScreen(rr);
          int sc0 = 0;
          if (exact) sc0 += 60;
          if (cd0.isVisibleToUser()) sc0 += 40;
          if (cd0.isEnabled()) sc0 += 30;
          int cdist = clickDist(cd0);
          if (cdist >= 0) sc0 += 24 - cdist * 4;
          if (!rr.isEmpty()) {
            int area = rr.width() * rr.height();
            if (area > 0 && area < sb.width() * sb.height() / 6) sc0 += 10;
            int dc = Math.abs(rr.centerX() - cx0) + Math.abs(rr.centerY() - cy0);
            sc0 -= dc * 12 / maxd;
          } else sc0 -= 50;
          if (index > 0 && i == index) sc0 += 1000;
          cands[i] = cd0; scores[i] = sc0;
        }
        int tries = Math.min(8, total);
        for (int k = 0; k < tries; k++) {
          int bi = k;
          for (int q = k + 1; q < total; q++) if (scores[q] > scores[bi]) bi = q;
          if (bi != k) {
            AccessibilityNodeInfo tn = cands[k]; cands[k] = cands[bi]; cands[bi] = tn;
            int ts = scores[k]; scores[k] = scores[bi]; scores[bi] = ts;
          }
          AccessibilityNodeInfo cand = cands[k];
          String gw = guardWord(cand);
          if (gw != null) { w.write("BLOCK guard " + gw); return false; }
          AccessibilityNodeInfo c = clickable(cand);
          long ev0c = eventCount;
          boolean ok = false;
          if (c != null && c.isEnabled()) {
            if ("longclick".equals(op)) ok = c.performAction(AccessibilityNodeInfo.ACTION_LONG_CLICK);
            else if ("doubleclick".equals(op)) {
              boolean a1 = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
              try { Thread.sleep(90 + rnd.nextInt(70)); } catch (Throwable e) {}
              boolean a2 = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
              ok = a1 && a2;
            } else ok = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
          }
          if (!ok) {
            try { Thread.sleep(80); } catch (Throwable e) {}
            Rect rr = new Rect(); cand.getBoundsInScreen(rr);
            if (rr.isEmpty()) continue;
            for (int t = 0; t < 2 && !ok; t++) {
              if (t > 0) { try { Thread.sleep(130); } catch (Throwable e) {} }
              if ("longclick".equals(op)) ok = tapNodeAt(cand, longPressMs(dur));
              else if ("doubleclick".equals(op)) ok = tapNodeAt(cand, 60) && tapNodeAt(cand, 60);
              else ok = tapNodeAt(cand, dur > 0 ? dur : 60);
            }
          }
          if (ok) {
            settleUi(settleBudget);
            int vc = verifyTapState(ev0c, 0, false, cand);
            w.write("OK v=" + verifyLabel(vc)); return true;
          }
        }
        w.write("ERR: action failed"); return false;
      }

      if ("clip".equals(op)) {
        // v15.13/15.14 (报告13-3)：只读剪贴板主文本（敏感：长数字/连续字母数字打码，长度保留）
        try {
          android.content.ClipboardManager cm = (android.content.ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
          android.content.ClipData cd = cm != null ? cm.getPrimaryClip() : null;
          String t = "";
          if (cd != null && cd.getItemCount() > 0) { CharSequence cs = cd.getItemAt(0).getText(); if (cs != null) t = cs.toString(); }
          String masked = t.replaceAll("[0-9]{4,}", "****").replaceAll("[A-Za-z0-9_]{16,}", "****");
          w.write("OK clip len=" + t.length() + " text=" + masked.replace("\n", "\\n"));
          return true;
        } catch (Throwable e) { w.write("ERR: clip " + e.getClass().getSimpleName()); return false; }
      }
      if ("paste".equals(op)) {
        String tv = value != null && !value.isEmpty() ? value : text;
        if (tv == null || tv.isEmpty()) { w.write("ERR: value required"); return false; }
        AccessibilityNodeInfo target = null;
        if (text != null && !text.equals(tv)) target = pick(text, desc, id, regex, index);
        if (target != null && !target.isEditable()) {
          AccessibilityNodeInfo e = findEditable(target, 0);
          if (e == null) e = findEditLike(target, 0);
          if (e != null) target = e;
        }
        if (target == null || !target.isEditable()) {
          AccessibilityNodeInfo rt = getRootInActiveWindow();
          AccessibilityNodeInfo fe = rt != null ? rt.findFocus(AccessibilityNodeInfo.FOCUS_INPUT) : null;
          if (fe == null || !fe.isEditable()) { fe = findEditable(rt, 0); if (fe == null) fe = findEditLike(rt, 0); }
          if (fe != null) target = fe;
        }
        if (target == null) { w.write("ERR: no editable"); return false; }
        try {
          android.content.ClipboardManager cm = (android.content.ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
          cm.setPrimaryClip(android.content.ClipData.newPlainText("lemon", tv));
          target.performAction(AccessibilityNodeInfo.ACTION_FOCUS);
          boolean r2 = target.performAction(AccessibilityNodeInfo.ACTION_PASTE);
          if (!r2) { try { Thread.sleep(120); } catch (Throwable e) {} r2 = target.performAction(AccessibilityNodeInfo.ACTION_PASTE); }
          w.write(r2 ? "OK paste " + tv.length() : "ERR: paste failed");
          return r2;
        } catch (Throwable e) { w.write("ERR: " + e.getClass().getSimpleName()); return false; }
      }

      if ("pasteat".equals(op)) {
        if (x < 0 || y < 0) { w.write("ERR: x/y required"); return false; }
        String tv = value != null && !value.isEmpty() ? value : text;
        if (tv == null || tv.isEmpty()) { w.write("ERR: value required"); return false; }
        try {
          android.content.ClipboardManager cm = (android.content.ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
          cm.setPrimaryClip(android.content.ClipData.newPlainText("lemon", tv));
          tapAt(x, y, 80);
          try { Thread.sleep(320); } catch (Throwable e) {}
          tapAt(x, y, 700);
          try { Thread.sleep(480); } catch (Throwable e) {}
          List<AccessibilityNodeInfo> ms = matches("\u7c98\u8d34", null, null, false);
          if (ms.isEmpty()) ms = matches("Paste", null, null, false);
          boolean ok = false;
          int tries = 0;
          for (AccessibilityNodeInfo cand : ms) {
            if (tries >= 6 || ok) break;
            tries++;
            if (guardWord(cand) != null) continue;
            AccessibilityNodeInfo c = clickable(cand);
            if (c != null && c.isEnabled()) {
              ok = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
              if (!ok) ok = tapNodeAt(c, 60);
            } else ok = tapNodeAt(cand, 60);
          }
          if (ok) { settleUi(settleBudget); w.write("OK pasteat menu"); return true; }
          AccessibilityNodeInfo hn = nodeAt(x, y);
          AccessibilityNodeInfo ed = hn;
          if (ed != null && !ed.isEditable()) ed = findEditable(ed, 0);
          if (ed == null) {
            AccessibilityNodeInfo rt = getRootInActiveWindow();
            ed = rt != null ? rt.findFocus(AccessibilityNodeInfo.FOCUS_INPUT) : null;
            if (ed == null || !ed.isEditable()) ed = findEditable(rt, 0);
            if (ed == null) ed = findEditLike(rt, 0);
          }
          if (ed != null) {
            ed.performAction(AccessibilityNodeInfo.ACTION_FOCUS);
            boolean p = ed.performAction(AccessibilityNodeInfo.ACTION_PASTE);
            if (!p) { try { Thread.sleep(150); } catch (Throwable e) {} p = ed.performAction(AccessibilityNodeInfo.ACTION_PASTE); }
            if (p) { w.write("OK pasteat action"); return true; }
          }
          w.write("ERR pasteat no target"); return false;
        } catch (Throwable e) { w.write("ERR: " + e.getClass().getSimpleName()); return false; }
      }

      if ("imeenter".equals(op)) {
        AccessibilityNodeInfo rt2 = getRootInActiveWindow();
        AccessibilityNodeInfo fe2 = rt2 != null ? rt2.findFocus(AccessibilityNodeInfo.FOCUS_INPUT) : null;
        if (fe2 == null) fe2 = findEditable(rt2, 0);
        if (fe2 == null) { w.write("ERR: no editable"); return false; }
        boolean r3 = false;
        if (Build.VERSION.SDK_INT >= 30) r3 = fe2.performAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_IME_ENTER.getId());
        w.write(r3 ? "OK imeenter" : "ERR: imeenter failed");
        return r3;
      }

      if ("type".equals(op)) {
        String tv = value != null ? value : text;
        if (tv == null || tv.isEmpty()) { w.write("ERR: value required"); return false; }
        if (text != null && text.equals(tv)) text = null;
        AccessibilityNodeInfo tt = pick(text, desc, id, regex, index);
        if (tt == null && desc == null && text != null) tt = pick(null, text, id, regex, index);
        if (tt == null && id == null && text != null) tt = pick(null, null, text, regex, index);
        if (tt != null && !tt.isEditable()) {
          AccessibilityNodeInfo te = findEditable(tt, 0);
          if (te == null) te = findEditLike(tt, 0);
          if (te != null) tt = te;
        }
        if (tt == null || !tt.isEditable()) {
          AccessibilityNodeInfo tr = getRootInActiveWindow();
          AccessibilityNodeInfo te2 = findEditable(tr, 0);
          if (te2 == null) te2 = findEditLike(tr, 0);
          if (te2 == null && tr != null) te2 = tr.findFocus(AccessibilityNodeInfo.FOCUS_INPUT);
          if (te2 != null) tt = te2;
        }
        if (tt == null) { w.write("ERR: no editable"); return false; }
        tt.performAction(AccessibilityNodeInfo.ACTION_FOCUS);
        StringBuilder cur = new StringBuilder();
        for (int ci = 0; ci < tv.length(); ) {
          int step = 1 + rnd.nextInt(2);
          int end = Math.min(tv.length(), ci + step);
          cur.append(tv.substring(ci, end));
          Bundle ta = new Bundle();
          ta.putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, cur.toString());
          tt.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, ta);
          ci = end;
          try { Thread.sleep(45 + rnd.nextInt(90)); } catch (Throwable e) {}
        }
        settleUi(120);
        w.write("OK type " + tv.length());
        return true;
      }

      if (text != null && text.isEmpty()) text = null;
      if (desc != null && desc.isEmpty()) desc = null;
      if (id != null && id.isEmpty()) id = null;
      AccessibilityNodeInfo n = pick(text, desc, id, regex, index);
      if (n == null && desc == null && text != null) n = pick(null, text, id, regex, index);
      if (n == null && id == null && text != null) n = pick(null, null, text, regex, index);
      if ("settext".equals(op) || "clear".equals(op)) {
        String v = "clear".equals(op) ? "" : value != null ? value : (text != null ? text : "");
        AccessibilityNodeInfo target = pick(text, desc, id, regex, index);
        if (target == null && desc == null && text != null) target = pick(null, text, id, regex, index);
        if (target == null && id == null && text != null) target = pick(null, null, text, regex, index);
        if (target != null && !target.isEditable()) {
          AccessibilityNodeInfo e = findEditable(target, 0);
          if (e == null) e = findEditLike(target, 0);
          if (e != null) target = e;
        }
        if (target == null || !target.isEditable()) {
          AccessibilityNodeInfo rt = getRootInActiveWindow();
          AccessibilityNodeInfo e2 = findEditable(rt, 0);
          if (e2 == null) e2 = findEditLike(rt, 0);
          if (e2 == null && rt != null) e2 = rt.findFocus(AccessibilityNodeInfo.FOCUS_INPUT);
          if (e2 != null) target = e2;
        }
        if (target == null) { w.write("ERR: no editable"); return false; }
        target.performAction(AccessibilityNodeInfo.ACTION_FOCUS);
        if ("append".equals(mode)) {
          String cur = s(target.getText());
          v = cur + v;
        }
        Bundle args = new Bundle();
        args.putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, v);
        boolean r = target.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, args);
        w.write(r ? "OK" : "ERR: settext failed"); return r;
      }

      if (n == null) {
        // v15.13 (报告19-2)：只有已知"按节点操作"的 op 才算 node not found；其余是未知 op，显式回执
        if ("focus".equals(op) || "nodeaction".equals(op) || "click".equals(op) || "longclick".equals(op) || "doubleclick".equals(op)) {
          w.write("ERR: node not found"); return false;
        }
        w.write("ERR unknown-op op=" + op); return false;
      }

      if ("focus".equals(op)) {
        boolean r = n.performAction(AccessibilityNodeInfo.ACTION_FOCUS);
        w.write(r ? "OK" : "ERR: focus failed"); return r;
      }
      if ("nodeaction".equals(op)) {
        int a = -1;
        if ("expand".equals(name)) a = AccessibilityNodeInfo.ACTION_EXPAND;
        else if ("collapse".equals(name)) a = AccessibilityNodeInfo.ACTION_COLLAPSE;
        else if ("dismiss".equals(name)) a = AccessibilityNodeInfo.ACTION_DISMISS;
        else if ("select".equals(name)) a = AccessibilityNodeInfo.ACTION_SELECT;
        else if ("clearselect".equals(name)) a = AccessibilityNodeInfo.ACTION_CLEAR_SELECTION;
        else if ("show".equals(name)) a = AccessibilityNodeInfo.AccessibilityAction.ACTION_SHOW_ON_SCREEN.getId();
        else if ("copy".equals(name)) a = AccessibilityNodeInfo.ACTION_COPY;
        else if ("cut".equals(name)) a = AccessibilityNodeInfo.ACTION_CUT;
        else if ("paste".equals(name)) a = AccessibilityNodeInfo.ACTION_PASTE;
        if (a < 0) { w.write("ERR: unknown action " + name); return false; }
        boolean r = n.performAction(a);
        w.write(r ? "OK" : "ERR: action failed"); return r;
      }

      if ("click".equals(op) || "longclick".equals(op) || "doubleclick".equals(op)) {
        List<AccessibilityNodeInfo> cands = matches(text, desc, id, regex);
        AccessibilityNodeInfo better = null, fallback = null;
        for (AccessibilityNodeInfo q : cands) {
          if (q == null || !q.isEnabled()) continue;
          if (clickable(q) != null) { better = q; break; }
          if (fallback == null) fallback = q;
        }
        if (better == null) better = fallback;
        if (better != null) n = better;
      }
      // v15.13 (报告19-2)：通用节点点击尾部仅服务 click/longclick/doubleclick；其余 op 到此=未知 op，显式回执不再 NPE/空等
      if (!("click".equals(op) || "longclick".equals(op) || "doubleclick".equals(op))) {
        w.write("ERR unknown-op op=" + op); return false;
      }
      AccessibilityNodeInfo c = clickable(n);
      if (c == null) {
        Rect rr = new Rect(); n.getBoundsInScreen(rr);
        int cx = (rr.left + rr.right) / 2, cy = (rr.top + rr.bottom) / 2;
        boolean ok2;
        if ("longclick".equals(op)) ok2 = tapAt(cx, cy, longPressMs(dur));
        else if ("doubleclick".equals(op)) ok2 = tapAt(cx, cy, 60) && tapAt(cx, cy, 60);
        else ok2 = tapAt(cx, cy, dur > 0 ? dur : 60);
        w.write(ok2 ? "OK tap" : "ERR: gesture failed"); return ok2;
      }
      boolean r;
      if ("longclick".equals(op)) r = c.performAction(AccessibilityNodeInfo.ACTION_LONG_CLICK);
      else if ("doubleclick".equals(op)) {
        boolean a1 = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
        try { Thread.sleep(90 + rnd.nextInt(70)); } catch (Throwable e) {}
        boolean a2 = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
        r = a1 && a2;
      } else r = c.performAction(AccessibilityNodeInfo.ACTION_CLICK);
      if (!r && c != null) {
        Rect rf = new Rect(); c.getBoundsInScreen(rf);
        int fx = (rf.left + rf.right) / 2, fy = (rf.top + rf.bottom) / 2;
        if ("longclick".equals(op)) r = tapAt(fx, fy, longPressMs(dur));
        else if ("doubleclick".equals(op)) r = tapAt(fx, fy, 60) && tapAt(fx, fy, 60);
        else r = tapAt(fx, fy, dur > 0 ? dur : 60);
        w.write(r ? "OK tap-fallback" : "ERR: action failed"); return r;
      }
      w.write(r ? "OK" : "ERR: action failed"); return r;
    } catch (Throwable e) {
      try { w.write("ERR: " + e.getClass().getSimpleName()); } catch (Throwable e2) {}
      return false;
    }
  }

  /** v15.14 (报告19-6)：batch v2 编排——JSON 步骤数组，支持 pre.pkg 前置(ERR_STATE)/expect/retry/backoff/onFail/when/unless/optional */
  private boolean batchV2(String json, Bundle b, java.io.Writer w) {
    long t0 = System.currentTimeMillis();
    JSONArray steps;
    try { steps = new JSONArray(json); } catch (Throwable e) { try { w.write("ERR: spec json " + e.getClass().getSimpleName()); } catch (Throwable t) {} return false; }
    boolean stopOnErr = !"0".equals(b.getString("stopOnErr", "1"));
    int vt = clamp(parseInt(b.getString("vt"), 1500), 200, 8000);
    StringBuilder log = new StringBuilder("{\"v\":2,\"steps\":[");
    boolean allOk = true; int failAt = -1;
    for (int i = 0; i < steps.length(); i++) {
      if (Thread.currentThread().isInterrupted()) { allOk = false; failAt = i; break; }
      JSONObject st = steps.optJSONObject(i);
      if (st == null) continue;
      long st0 = System.currentTimeMillis();
      String op = st.optString("op", "");
      JSONObject pre = st.optJSONObject("pre");
      JSONObject ex = st.optJSONObject("expect");
      boolean optional = st.optBoolean("optional", false);
      String onFail = st.optString("onFail", "");
      if ("continue".equalsIgnoreCase(onFail)) optional = true;
      String code = "OK", verdict = "ok";
      boolean skip = false;
      String ww = st.optString("when", null), wu = st.optString("unless", null);
      if (ww != null && ww.length() > 0 && matches(ww, null, null, false).isEmpty()) skip = true;
      if (wu != null && wu.length() > 0 && !matches(wu, null, null, false).isEmpty()) skip = true;
      if (skip) { verdict = "skip"; code = "SKIP"; }
      else if (pre != null && pre.optString("pkg", "").length() > 0 && !pkgOf().contains(pre.optString("pkg"))) {
        verdict = "err"; code = "ERR_STATE";
      } else {
        Bundle nb = new Bundle();
        nb.putString("settle", b.getString("settle", "140"));
        nb.putString("human", b.getString("human", "1"));
        JSONObject args = st.optJSONObject("args");
        if (args != null) { java.util.Iterator<String> it = args.keys(); while (it.hasNext()) { String k = it.next(); nb.putString(k, String.valueOf(args.opt(k))); } }
        java.util.Iterator<String> it2 = st.keys();
        while (it2.hasNext()) {
          String k = it2.next();
          if ("op".equals(k) || "args".equals(k) || "pre".equals(k) || "expect".equals(k) || "when".equals(k) || "unless".equals(k)
              || "optional".equals(k) || "retry".equals(k) || "backoff".equals(k) || "onFail".equals(k)) continue;
          nb.putString(k, String.valueOf(st.opt(k)));
        }
        nb.putString("op", op);
        int retry = clamp(st.optInt("retry", 0), 0, 3);
        long backoff = Math.max(0, Math.min(3000, st.optLong("backoff", 300)));
        boolean ok = false;
        int sig0 = scrollSig();
        for (int k = 0; k <= retry && !ok; k++) {
          if (Thread.currentThread().isInterrupted()) break;
          if (k > 0) { sleepQ(backoff); }
          try { ok = act(nb, new java.io.StringWriter()); } catch (Throwable e) { ok = false; }
          if (ok && ex != null) {
            String et = ex.optString("text", null), eg = ex.optString("gone", null), ep = ex.optString("pkg", null);
            boolean echg = ex.optBoolean("change", false);
            long end = System.currentTimeMillis() + Math.max(300, vt);
            while (true) {
              boolean eok = true;
              if (et != null && et.length() > 0 && matches(et, null, null, false).isEmpty()) eok = false;
              if (eg != null && eg.length() > 0 && !matches(eg, null, null, false).isEmpty()) eok = false;
              if (ep != null && ep.length() > 0 && !pkgOf().contains(ep)) eok = false;
              if (echg && scrollSig() == sig0) eok = false;
              if (eok) break;
              if (System.currentTimeMillis() >= end) { ok = false; break; }
              try { Thread.sleep(80); } catch (Throwable e) {}
            }
          }
        }
        if (!ok) { verdict = "fail"; code = "ERR_FAIL"; }
      }
      boolean hardFail = ("fail".equals(verdict) || "err".equals(verdict)) && !optional;
      if (hardFail) { allOk = false; if (failAt < 0) failAt = i; }
      if (i > 0) log.append(',');
      log.append("{\"i\":").append(i).append(",\"op\":\"").append(jesc(op)).append("\",\"verdict\":\"").append(verdict)
        .append("\",\"code\":\"").append(code).append("\",\"ms\":").append(System.currentTimeMillis() - st0).append('}');
      if (hardFail && stopOnErr) break;
    }
    log.append("],\"ok\":").append(allOk ? 1 : 0).append(",\"fail\":").append(failAt).append(",\"ms\":").append(System.currentTimeMillis() - t0).append('}');
    try { w.write((allOk ? "OK " : "ERR ") + log.toString()); } catch (Throwable t) {}
    return allOk;
  }

  private String readFile(File f) throws Exception {
    // v15.10-harden：长度先按 long 判定再开数组（防 int 溢出），流在 finally 关闭
    long fl = f.length();
    if (fl > 32L * 1024 * 1024) throw new java.io.IOException("file too large: " + fl);
    java.io.FileInputStream in = new java.io.FileInputStream(f);
    try {
      byte[] buf = new byte[(int) fl];
      int off = 0;
      while (off < buf.length) {
        int r = in.read(buf, off, buf.length - off);
        if (r < 0) break;
        off += r;
      }
      return new String(buf, 0, off, "UTF-8");
    } finally { try { in.close(); } catch (Throwable t9) {} }
  }

  private Bundle bundleFromJson(JSONObject o) {
    Bundle b = new Bundle();
    java.util.Iterator<String> it = o.keys();
    while (it.hasNext()) {
      String k = it.next();
      Object v = o.opt(k);
      if (v == null || v == JSONObject.NULL) continue;
      if (v instanceof Boolean) b.putString(k, ((Boolean) v) ? "1" : "0");
      else b.putString(k, String.valueOf(v));
    }
    return b;
  }

  /** v15.8-tap：内存帧截图（不落盘），返回软件 Bitmap（已缩放）；失败 null */
  private Bitmap grabBitmap(final int targetW) {
    if (Build.VERSION.SDK_INT < 30) return null;
    if (shotPace) shotGate.awaitGate();
    final CountDownLatch l = new CountDownLatch(1);
    final Bitmap[] res = new Bitmap[] { null };
    try {
      takeScreenshot(Display.DEFAULT_DISPLAY, getMainExecutor(), new TakeScreenshotCallback() {
        @Override public void onSuccess(ScreenshotResult r) {
          HardwareBuffer buf = null;
          Bitmap bmp = null;
          try {
            buf = r.getHardwareBuffer();
            bmp = Bitmap.wrapHardwareBuffer(buf, r.getColorSpace());
            Bitmap soft = null;
            try { soft = bmp.copy(Bitmap.Config.ARGB_8888, false); } catch (Throwable te) {}
            if (soft != null) {
              if (targetW > 0 && soft.getWidth() > targetW) {
                int th = Math.max(1, soft.getHeight() * targetW / soft.getWidth());
                try {
                  Bitmap sc = Bitmap.createScaledBitmap(soft, targetW, th, true);
                  if (sc != null && sc != soft) { soft.recycle(); soft = sc; }
                } catch (Throwable te) {}
              }
              res[0] = soft;
            }
          } catch (Throwable e) { res[0] = null; }
          finally {
            try { if (bmp != null && !bmp.isRecycled()) bmp.recycle(); } catch (Throwable te) {}
            try { if (buf != null) buf.close(); } catch (Throwable te) {}
          }
          l.countDown();
        }
        @Override public void onFailure(int code) { l.countDown(); }
      });
    } catch (Throwable e) { return null; }
    try { l.await(4, TimeUnit.SECONDS); } catch (Throwable e) {}
    return res[0];
  }

  private String screenHash() {
    Bitmap b = null;
    try {
      // v15.8-tap：takeScreenshot 有 333ms 限频，连续调用失败时退避重试（最多 3 次），与原 screenshot() 重试口径一致
      for (int att = 0; att < 3 && b == null; att++) {
        b = grabBitmap(48);
        if (b == null) { try { Thread.sleep(420); } catch (Throwable e) {} }
      }
      if (b == null) return "ERR: decode";
      MessageDigest md = MessageDigest.getInstance("MD5");
      int w = b.getWidth(), h = b.getHeight();
      int[] px = new int[w * h];
      b.getPixels(px, 0, w, 0, 0, w, h);
      byte[] bytes = new byte[px.length * 4];
      for (int i = 0; i < px.length; i++) {
        int p = px[i]; int o = i * 4;
        bytes[o] = (byte) ((p >> 16) & 0xFF);
        bytes[o + 1] = (byte) ((p >> 8) & 0xFF);
        bytes[o + 2] = (byte) (p & 0xFF);
        bytes[o + 3] = (byte) ((p >> 24) & 0xFF);
      }
      md.update(bytes);
      byte[] d = md.digest();
      StringBuilder sb = new StringBuilder();
      for (byte x : d) sb.append(String.format("%02x", x));
      return "OK " + sb.toString() + " " + w + "x" + h;
    } catch (Throwable e) { return "ERR: " + e.getClass().getSimpleName(); }
    finally { try { if (b != null && !b.isRecycled()) b.recycle(); } catch (Throwable t) {} }
  }

  private static class AtHit {
    AccessibilityNodeInfo n;
    int depth = -1;
    int area = Integer.MAX_VALUE;
  }

  private void dfsAt(AccessibilityNodeInfo n, int px, int py, int d, AtHit hit) {
    if (n == null) return;
    Rect r = new Rect(); n.getBoundsInScreen(r);
    if (!r.contains(px, py)) return;
    if (n.isVisibleToUser()) {
      int area = r.width() * r.height();
      if (d > hit.depth || (d == hit.depth && area < hit.area)) { hit.n = n; hit.depth = d; hit.area = area; }
    }
    for (int i = 0; i < n.getChildCount(); i++) dfsAt(n.getChild(i), px, py, d + 1, hit);
  }

  private String jesc(String v) {
    if (v == null) return "";
    StringBuilder b = new StringBuilder();
    for (int i = 0; i < v.length(); i++) {
      char c = v.charAt(i);
      if (c == '"') b.append("\\\"");
      else if (c == '\\') b.append("\\\\");
      else if (c == '\n') b.append("\\n");
      else if (c == '\r') b.append("\\r");
      else if (c == '\t') b.append("\\t");
      else if (c < 32) b.append(' ');
      else b.append(c);
    }
    return b.toString();
  }

  private void dfsBrief(AccessibilityNodeInfo n, int d, List<String> out, int[] cnt) {
    if (n == null || d > 40 || cnt[0] > 600) return;
    Rect r = new Rect(); n.getBoundsInScreen(r);
    if (n.isVisibleToUser() && !r.isEmpty()) {
      cnt[0]++;
      String tx = s(n.getText());
      if (tx.isEmpty()) tx = s(n.getContentDescription());
      if (tx.length() > 48) tx = tx.substring(0, 48) + "\u2026";
      if (!tx.isEmpty() && out.size() < 8) out.add(jesc(tx) + "@" + r.centerX() + "," + r.centerY());
    }
    for (int i = 0; i < n.getChildCount(); i++) dfsBrief(n.getChild(i), d + 1, out, cnt);
  }

  private String observeJson() {
    AccessibilityNodeInfo rt = getRootInActiveWindow();
    String pk = rt != null ? s(rt.getPackageName()) : lastPkg;
    String hs = screenHash();
    String hex = "";
    if (hs.startsWith("OK ")) hex = hs.substring(3).trim().split(" ")[0];
    List<String> items = new ArrayList<String>();
    int[] cnt = new int[]{0};
    if (rt != null) dfsBrief(rt, 0, items, cnt);
    StringBuilder sb = new StringBuilder("OK {");
    sb.append("\"pkg\":\"").append(jesc(pk)).append("\",");
    sb.append("\"sig\":").append(scrollSig()).append(',');
    sb.append("\"hash\":\"").append(jesc(hex)).append("\",");
    sb.append("\"screen\":\"").append(jesc(screenInfo())).append("\",");
    sb.append("\"nodes\":").append(cnt[0]).append(',');
    sb.append("\"items\":[");
    for (int i = 0; i < items.size(); i++) { if (i > 0) sb.append(','); sb.append('"').append(items.get(i)).append('"'); }
    sb.append("],\"events\":[");
    synchronized (evRingLock) {
      long now0 = System.currentTimeMillis();
      for (int i = 0; i < evRingCount; i++) {
        int idx = (evRingHead - evRingCount + i + EVRING * 2) % EVRING;
        if (i > 0) sb.append(',');
        sb.append("{\"t\":").append(evRingType[idx]).append(",\"p\":\"")
          .append(jesc(evRingPkg[idx] == null ? "" : evRingPkg[idx]))
          .append("\",\"age\":").append(now0 - evRingTs[idx]).append('}');
      }
    }
    sb.append("]}");
    return sb.toString();
  }

  private AccessibilityNodeInfo nodeAt(int px, int py) {
    List<AccessibilityWindowInfo> ws = getWindows();
    if (ws == null) return null;
    AtHit hit = new AtHit();
    for (AccessibilityWindowInfo win : ws) {
      AccessibilityNodeInfo r = win.getRoot();
      if (r != null) dfsAt(r, px, py, 0, hit);
    }
    return hit.n;
  }

  private static final String[] GUARD_WORDS = new String[] {
    "\u652f\u4ed8", "\u4ed8\u6b3e", "\u8f6c\u8d26", "\u5bc6\u7801", "\u7acb\u5373\u8d2d\u4e70",
    "\u786e\u8ba4\u652f\u4ed8", "\u5145\u503c", "\u63d0\u73b0", "\u5f00\u901a\u4f1a\u5458"
  };
  // v15.3-safe：扩展守卫词受 guard=0 影响；上面 9 个核心词不可被请求参数关闭
  private static final String[] GUARD_EXTRA = new String[] {
    "\u9a8c\u8bc1\u7801", "\u767b\u5f55\u5bc6\u7801", "\u4ea4\u6613\u5bc6\u7801", "\u652f\u4ed8\u5bc6\u7801", "\u94f6\u884c\u5361", "\u8eab\u4efd\u8bc1",
    "\u5b89\u5168\u7801", "\u5fae\u4fe1\u652f\u4ed8", "\u652f\u4ed8\u5b9d", "\u4f59\u989d", "\u7eed\u8d39", "\u8ba2\u9605", "\u514d\u5bc6\u652f\u4ed8"
  };

  private String guardWord(AccessibilityNodeInfo n) {
    if (n == null) return null;
    String tx = s(n.getText()) + " " + s(n.getContentDescription());
    for (int i = 0; i < GUARD_WORDS.length; i++) if (tx.contains(GUARD_WORDS[i])) return GUARD_WORDS[i];
    if (guardOn) for (int i = 0; i < GUARD_EXTRA.length; i++) if (tx.contains(GUARD_EXTRA[i])) return GUARD_EXTRA[i];
    return null;
  }

  private void dfsAnnotate(AccessibilityNodeInfo n, int d, List<AccessibilityNodeInfo> out, int maxArea) {
    if (n == null || out.size() >= 30 || d > 30) return;
    Rect r = new Rect(); n.getBoundsInScreen(r);
    if (n.isVisibleToUser() && !r.isEmpty() && r.width() > 10 && r.height() > 8) {
      String tx = s(n.getText()), de = s(n.getContentDescription());
      boolean useful = tx.length() > 0 || de.length() > 0 || n.isClickable() || n.isEditable();
      int area = r.width() * r.height();
      if (useful && area < maxArea) out.add(n);
    }
    for (int i = 0; i < n.getChildCount(); i++) dfsAnnotate(n.getChild(i), d + 1, out, maxArea);
  }

  private void drawOverlay(Bitmap bmp, boolean grid, boolean boxes) {
    try {
      android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
      float sc = bmp.getWidth() / (float) Math.max(1, dm.widthPixels);
      Canvas c = new Canvas(bmp);
      if (grid) {
        Paint p = new Paint(); p.setAntiAlias(true); p.setColor(Color.argb(120, 255, 235, 59)); p.setStrokeWidth(1f);
        Paint tp = new Paint(); tp.setAntiAlias(true); tp.setColor(Color.argb(220, 255, 235, 59)); tp.setTextSize(18);
        for (int x = 0; x < dm.widthPixels; x += 100) {
          c.drawLine(x * sc, 0, x * sc, bmp.getHeight(), p);
          c.drawText(String.valueOf(x), x * sc + 2, 18, tp);
        }
        for (int y = 0; y < dm.heightPixels; y += 100) {
          c.drawLine(0, y * sc, bmp.getWidth(), y * sc, p);
          c.drawText(String.valueOf(y), 3, y * sc + 16, tp);
        }
      }
      if (boxes) {
        List<AccessibilityNodeInfo> out = new ArrayList<AccessibilityNodeInfo>();
        List<AccessibilityWindowInfo> ws = getWindows();
        int maxArea = dm.widthPixels * dm.heightPixels * 7 / 10;
        if (ws != null) for (AccessibilityWindowInfo win : ws) {
          AccessibilityNodeInfo r = win.getRoot();
          if (r != null) dfsAnnotate(r, 0, out, maxArea);
        }
        annotated = out;
        annotatedAt = System.currentTimeMillis();
        Paint bp = new Paint(); bp.setAntiAlias(true); bp.setStyle(Paint.Style.STROKE); bp.setStrokeWidth(1.6f);
        bp.setColor(Color.argb(210, 0, 210, 255));
        Paint bg = new Paint(); bg.setColor(Color.argb(190, 0, 0, 0));
        Paint ip = new Paint(); ip.setAntiAlias(true); ip.setColor(Color.WHITE); ip.setTextSize(19);
        for (int i = 0; i < out.size(); i++) {
          Rect r = new Rect(); out.get(i).getBoundsInScreen(r);
          if (r.isEmpty()) continue;
          c.drawRect(r.left * sc, r.top * sc, r.right * sc, r.bottom * sc, bp);
          String lab = String.valueOf(i);
          float tw = ip.measureText(lab);
          float lx = r.left * sc, ly = r.top * sc;
          c.drawRect(lx, ly, lx + tw + 8, ly + 22, bg);
          c.drawText(lab, lx + 4, ly + 18, ip);
        }
        if (drawVis) {
          int[] vb = visBoxes;
          if (vb == null) { visAt = 0; vb = visualDetect(); }
          annotatedVis = vb != null ? vb.clone() : null;
          Paint vp = new Paint(); vp.setAntiAlias(true); vp.setStyle(Paint.Style.STROKE); vp.setStrokeWidth(1.4f);
          vp.setColor(Color.argb(200, 255, 140, 0));
          Paint vbg = new Paint(); vbg.setColor(Color.argb(180, 40, 20, 0));
          Paint vip = new Paint(); vip.setAntiAlias(true); vip.setColor(Color.WHITE); vip.setTextSize(17);
          int base = out.size();
          for (int k = 0; vb != null && k + 3 < vb.length; k += 4) {
            c.drawRect(vb[k] * sc, vb[k + 1] * sc, vb[k + 2] * sc, vb[k + 3] * sc, vp);
            String lab = String.valueOf(base + k / 4);
            float tw = vip.measureText(lab);
            float lx = vb[k] * sc, ly = vb[k + 1] * sc;
            c.drawRect(lx, ly, lx + tw + 6, ly + 20, vbg);
            c.drawText(lab, lx + 3, ly + 16, vip);
          }
        }
      }
    } catch (Throwable e) {}
  }

  private Rect screenBounds() {
    Rect u = new Rect(0, 0, 0, 0);
    List<AccessibilityWindowInfo> ws = getWindows();
    if (ws != null) for (AccessibilityWindowInfo win : ws) {
      Rect r = new Rect(); win.getBoundsInScreen(r); u.union(r);
    }
    if (u.width() <= 0 || u.height() <= 0) {
      android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
      u.set(0, 0, dm.widthPixels, dm.heightPixels);
    }
    return u;
  }

  private AccessibilityNodeInfo findEditable(AccessibilityNodeInfo n, int d) {
    if (n == null || d > 8) return null;
    if (n.isEditable()) return n;
    for (int i = 0; i < n.getChildCount(); i++) {
      AccessibilityNodeInfo r = findEditable(n.getChild(i), d + 1);
      if (r != null) return r;
    }
    return null;
  }

  private AccessibilityNodeInfo findEditLike(AccessibilityNodeInfo n, int d) {
    if (n == null || d > 10) return null;
    String c = s(n.getClassName());
    if (n.isEditable() || c.contains("EditText") || c.contains("SearchView") || c.contains("AutoCompleteTextView")) return n;
    for (int i = 0; i < n.getChildCount(); i++) {
      AccessibilityNodeInfo r = findEditLike(n.getChild(i), d + 1);
      if (r != null) return r;
    }
    return null;
  }

  private AccessibilityNodeInfo findScroll() {
    List<AccessibilityWindowInfo> ws = getWindows();
    if (ws == null) return null;
    int[] bestArea = new int[]{0};
    int[] visit = new int[]{0};
    AccessibilityNodeInfo[] best = new AccessibilityNodeInfo[]{null};
    for (AccessibilityWindowInfo win : ws) {
      AccessibilityNodeInfo r = win.getRoot();
      if (r == null) continue;
      dfsScrollPick(r, bestArea, best, visit);
    }
    return best[0];
  }
  private void dfsScrollPick(AccessibilityNodeInfo n, int[] bestArea, AccessibilityNodeInfo[] best, int[] visit) {
    if (n == null || ++visit[0] > 3000) return;
    if (n.isScrollable()) {
      Rect r = new Rect(); n.getBoundsInScreen(r);
      int a = r.width() * r.height();
      if (a > bestArea[0]) { bestArea[0] = a; best[0] = n; }
    }
    for (int i = 0; i < n.getChildCount(); i++) dfsScrollPick(n.getChild(i), bestArea, best, visit);
  }

  private int countNodes(AccessibilityNodeInfo n) {
    if (n == null) return 0;
    int c = 1;
    for (int i = 0; i < n.getChildCount(); i++) c += countNodes(n.getChild(i));
    return c;
  }
  private int scrollSig() {
    long tNow0 = System.currentTimeMillis();
    if (sigCacheAt > 0 && tNow0 - sigCacheAt < 150) return sigCacheVal;
    long t0 = tNow0;
    int[] h = new int[]{1}; int[] c = new int[]{0, 0};
    try {
      List<AccessibilityWindowInfo> ws = getWindows();
      if (ws != null) for (AccessibilityWindowInfo win : ws) {
        AccessibilityNodeInfo r = win.getRoot();
        if (r != null) { sigDfs(r, h, c); try { r.recycle(); } catch (Throwable te) {} }
      }
    } catch (Throwable e) {}
    long now = System.currentTimeMillis();
    sigNodes = c[1]; sigMs = now - t0; sigAt = now; sigLast = h[0];
    sigCacheVal = h[0]; sigCacheAt = System.currentTimeMillis();
    return h[0];
  }
  private void sigDfs(AccessibilityNodeInfo n, int[] h, int[] c) {
    if (n == null || c[0] >= 60 || c[1] >= sigCap) return;
    c[1]++;
    String t = s(n.getText());
    if (t.length() > 0) { h[0] = h[0] * 31 + t.hashCode(); c[0]++; }
    for (int i = 0; i < n.getChildCount(); i++) sigDfs(n.getChild(i), h, c);
  }
  /** v15.15 (报告16 P1-B1)：协作式中断——保持中断标志，长循环可逐点退出 */
  private static void sleepQ(long ms) {
    try { Thread.sleep(Math.max(0, ms)); } catch (InterruptedException ie) { Thread.currentThread().interrupt(); } catch (Throwable t) {}
  }
  private static boolean intr(java.io.Writer w) {
    if (Thread.currentThread().isInterrupted()) { try { w.write("ERR: interrupted"); } catch (Throwable t) {} return true; }
    return false;
  }
  private static float clamp01(float v) { return v < 0 ? 0f : (v > 1 ? 1f : v); }
  /** v15.15 (报告17-6 模板对象化)：模板元数据文件 files/tpl/<base>.json */
  private File tplMetaFile(String tpl) {
    if (tpl == null) return null;
    String s0 = tpl.split("\\|")[0].trim();
    if (s0.isEmpty() || s0.startsWith("b64:")) return null;
    String base = new File(s0).getName();
    if (base.endsWith(".png")) base = base.substring(0, base.length() - 4);
    if (base.isEmpty()) return null;
    File d = new File(getFilesDir(), "tpl"); d.mkdirs();
    return new File(d, base + ".json");
  }
  private String tplMetaRaw(String tpl) {
    try { File f = tplMetaFile(tpl); if (f != null && f.exists()) return readFile(f); } catch (Throwable t) {}
    return null;
  }
  private static float[] anchorFrac(String s) {
    if (s == null || s.isEmpty() || "c".equals(s)) return new float[] { 0.5f, 0.5f };
    if ("tl".equals(s)) return new float[] { 0.15f, 0.15f };
    if ("tr".equals(s)) return new float[] { 0.85f, 0.15f };
    if ("bl".equals(s)) return new float[] { 0.15f, 0.85f };
    if ("br".equals(s)) return new float[] { 0.85f, 0.85f };
    try { String[] p = s.split(","); return new float[] { clamp01(Float.parseFloat(p[0].trim())), clamp01(Float.parseFloat(p[1].trim())) }; }
    catch (Throwable t) { return new float[] { 0.5f, 0.5f }; }
  }
  private static long parseLongDef(String s, long def) {
    try { return s == null ? def : Long.parseLong(s.trim()); } catch (Throwable e) { return def; }
  }
  private static int parseInt(String s, int def) {
    try { return s == null ? def : Integer.parseInt(s.trim()); } catch (Throwable e) { return def; }
  }

  // ---------------- misc ----------------

  public String windows() {
    StringBuilder sb = new StringBuilder();
    List<AccessibilityWindowInfo> ws = getWindows();
    if (ws == null) return "ERR: no windows";
    int i = 0;
    for (AccessibilityWindowInfo win : ws) {
      AccessibilityNodeInfo r = win.getRoot();
      Rect b = new Rect(); win.getBoundsInScreen(b);
      String pkn = r == null ? "" : tsv(s(r.getPackageName()));
      try { if (r != null) r.recycle(); } catch (Throwable te) {}
      sb.append(i++).append('|').append(win.getId()).append('|').append(win.getType()).append('|')
        .append(win.getLayer()).append('|').append(win.isActive() ? 1 : 0).append('|')
        .append(pkn).append('|')
        .append(b.left).append(',').append(b.top).append(',').append(b.right).append(',').append(b.bottom).append('\n');
    }
    return sb.toString();
  }

  public String allText() {
    Set<String> seen = new HashSet<String>();
    StringBuilder sb = new StringBuilder();
    List<AccessibilityWindowInfo> ws = getWindows();
    if (ws != null) for (AccessibilityWindowInfo win : ws) {
      AccessibilityNodeInfo r = win.getRoot();
      if (r != null) { collectText(r, sb, seen); try { r.recycle(); } catch (Throwable te) {} }
    }
    return sb.toString();
  }
  private void collectText(AccessibilityNodeInfo n, StringBuilder sb, Set<String> seen) {
    if (n == null) return;
    String t = s(n.getText());
    if (t.length() > 0 && seen.add(t)) {
      Rect r = new Rect(); n.getBoundsInScreen(r);
      sb.append(r.left).append(',').append(r.top).append('|').append(tsv(t)).append('\n');
    }
    String d = s(n.getContentDescription());
    if (d.length() > 0 && seen.add("d:" + d)) {
      Rect r = new Rect(); n.getBoundsInScreen(r);
      sb.append(r.left).append(',').append(r.top).append("|~").append(tsv(d)).append('\n');
    }
    for (int i = 0; i < n.getChildCount(); i++) collectText(n.getChild(i), sb, seen);
  }

  public String selftest() {
    StringBuilder sb = new StringBuilder("ver=" + VERSION + "\n");
    sb.append("connected=1\npassive=").append(passive ? 1 : 0).append('\n');
    sb.append("lastEvent=").append(lastEventAt).append('\n');
    sb.append("pkg=").append(lastPkg).append('\n');
    sb.append("screenshot=").append(Build.VERSION.SDK_INT >= 30 ? 1 : 0).append('\n');
    sb.append("gesture=1\n");
    List<AccessibilityWindowInfo> ws = getWindows();
    sb.append("windows=").append(ws == null ? 0 : ws.size()).append('\n');
    int nodes = 0;
    if (ws != null) for (AccessibilityWindowInfo win : ws) {
      AccessibilityNodeInfo r = win.getRoot();
      if (r != null) nodes += count(r);
    }
    sb.append("nodes=").append(nodes).append('\n');
    sb.append("caps=").append(CAPS.split(",").length).append('\n');
    sb.append("vis=").append(visBoxes == null ? 0 : visBoxes.length / 4).append('\n');
    sb.append("idleTrim=").append(idleTrimAt).append('\n');
    try {
      java.io.File fd = new java.io.File(getFilesDir(), "fail");
      java.io.File[] fs = fd.listFiles();
      sb.append("fails=").append(fs == null ? 0 : fs.length).append('\n');
    } catch (Throwable e) {}
    return sb.toString();
  }
  private int count(AccessibilityNodeInfo n) {
    if (n == null) return 0;
    int c = 1;
    for (int i = 0; i < n.getChildCount(); i++) c += count(n.getChild(i));
    return c;
  }

  private String screenInfo() {
    try {
      android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
      android.view.WindowManager wm = (android.view.WindowManager) getSystemService(Context.WINDOW_SERVICE);
      int rot = wm != null ? wm.getDefaultDisplay().getRotation() : -1;
      return dm.widthPixels + "x" + dm.heightPixels + " dpi=" + dm.densityDpi + " rot=" + rot;
    } catch (Throwable e) { return "ERR:" + e.getClass().getSimpleName(); }
  }

  public String screenshot(File out) { return screenshot(out, "png", 100, 0, false, false); }

  public String screenshot(File out, String fmt, int quality, int targetW) {
    return screenshot(out, fmt, quality, targetW, false, false);
  }

  public String screenshot(File out, String fmt, int quality, int targetW, final boolean grid, final boolean boxes) {
    return screenshot(out, fmt, quality, targetW, grid, boxes, false);
  }

  /** v15.20-flow：取当前活动应用窗 id（按窗截屏用）；无可用窗返回 null。 */
  private Integer activeWindowId() {
    try {
      List<AccessibilityWindowInfo> ws = getWindows();
      if (ws != null) {
        for (AccessibilityWindowInfo w : ws)
          if (w.isActive() && w.getType() == AccessibilityWindowInfo.TYPE_APPLICATION) return w.getId();
        for (AccessibilityWindowInfo w : ws) if (w.isActive()) return w.getId();
      }
    } catch (Throwable t) {}
    return null;
  }

  public String screenshot(File out, String fmt, int quality, int targetW, final boolean grid, final boolean boxes, final boolean mask) {
    String last = "ERR: timeout";
    for (int att = 0; att < 3; att++) {
      String r = shotOnce(out, fmt, quality, targetW, grid, boxes, mask);
      if (r != null && r.startsWith("OK")) return r;
      last = r;
      // v15.5-perf：takeScreenshot 限频 333ms，失败后等 420ms 即可（原 820ms 让限频重试多等近 400ms）
      try { Thread.sleep(420); } catch (Throwable e) {}
    }
    return last;
  }

  private String shotOnce(File out, String fmt, int quality, int targetW, final boolean grid, final boolean boxes, final boolean mask) {
    return shotOnce(out, fmt, quality, targetW, grid, boxes, mask, null);
  }

  /**
   * v15.20-flow：windowId 非空时走 API34 takeScreenshotOfWindow（按窗截屏）；为空走全屏。
   * 保守设计：公开文档未说明按窗是否与全屏共用 333ms 限频器，这里统一经 shotGate 节流，按共用处理。
   */
  private String shotOnce(File out, String fmt, int quality, int targetW, final boolean grid,
                          final boolean boxes, final boolean mask, final Integer windowId) {
    final int[] maskedBox = new int[]{0};
    if (Build.VERSION.SDK_INT < 30) return "ERR: api<30";
    if (windowId != null && Build.VERSION.SDK_INT < 34) return "ERR: winshot api<34";
    if (shotPace) shotGate.awaitGate();
    final boolean jpg = "jpg".equalsIgnoreCase(fmt) || "jpeg".equalsIgnoreCase(fmt);
    final int q = clamp(quality, 10, 100);
    final int tw = targetW;
    final CountDownLatch l = new CountDownLatch(1);
    final String[] res = new String[] { "ERR: timeout" };
    try {
      TakeScreenshotCallback cb = new TakeScreenshotCallback() {
        @Override public void onSuccess(ScreenshotResult r) {
          HardwareBuffer buf = null;
          Bitmap bmp = null;
          Bitmap soft = null;
          try {
            buf = r.getHardwareBuffer();
            bmp = Bitmap.wrapHardwareBuffer(buf, r.getColorSpace());
            soft = bmp;
            try { Bitmap cp = bmp.copy(Bitmap.Config.ARGB_8888, false); if (cp != null) soft = cp; } catch (Throwable te) {}
            if (tw > 0 && soft.getWidth() > tw) {
              int th = Math.max(1, soft.getHeight() * tw / soft.getWidth());
              try {
                Bitmap scaled = Bitmap.createScaledBitmap(soft, tw, th, true);
                if (scaled != null && scaled != soft) { if (soft != bmp) soft.recycle(); soft = scaled; }
              } catch (Throwable te) {}
            }
            if (grid || boxes || mask) {
              try {
                Bitmap ov = soft.copy(Bitmap.Config.ARGB_8888, true);
                if (ov != null) {
                  if (mask) maskedBox[0] = drawRedaction(ov);
                  if (grid || boxes) drawOverlay(ov, grid, boxes);
                  if (soft != bmp) soft.recycle();
                  soft = ov;
                }
              } catch (Throwable te) {}
            }
            FileOutputStream fos = null;
            try {
              fos = new FileOutputStream(out);
              soft.compress(jpg ? Bitmap.CompressFormat.JPEG : Bitmap.CompressFormat.PNG, jpg ? q : 100, fos);
            } finally { if (fos != null) try { fos.close(); } catch (Throwable te) {} }
            res[0] = "OK " + soft.getWidth() + "x" + soft.getHeight() + " " + out.getAbsolutePath() + " " + out.length()
                   + (boxes ? " nodes=" + (annotated != null ? annotated.size() : 0) : "")
                   + (mask ? " masked=" + maskedBox[0] : "");
          } catch (Throwable e) { res[0] = "ERR: " + e.getClass().getSimpleName(); }
          finally {
            try { if (soft != null && soft != bmp && !soft.isRecycled()) soft.recycle(); } catch (Throwable te) {}
            try { if (bmp != null && !bmp.isRecycled()) bmp.recycle(); } catch (Throwable te) {}
            try { if (buf != null) buf.close(); } catch (Throwable te) {}
          }
          l.countDown();
        }
        @Override public void onFailure(int code) { res[0] = "ERR: " + code; l.countDown(); }
      };
      if (windowId != null) takeScreenshotOfWindow(windowId, getMainExecutor(), cb);
      else takeScreenshot(Display.DEFAULT_DISPLAY, getMainExecutor(), cb);
    } catch (Throwable e) { return "ERR: " + e.getClass().getSimpleName(); }
    try { l.await(8, TimeUnit.SECONDS); } catch (Throwable e) {}
    return res[0];
  }
  // ==================== v10.0-omni: hybrid perception / closed-loop ====================
  private volatile java.util.List<AccessibilityNodeInfo> entCache = new ArrayList<AccessibilityNodeInfo>();
  private volatile int entSig = -1;
  private volatile String entPkg = "";
  private volatile int[] visBoxes = null;
  private volatile long visAt = 0;
  private volatile boolean drawVis = false;
  private volatile int entTopCut = 0;
  private volatile int entBotCut = 0;
  private volatile int entVisit = 0;
  private volatile long entAt = 0;
  private final java.util.HashSet<Long> entSeen = new java.util.HashSet<Long>();
  private final java.util.Map<String, long[]> opStats = new java.util.HashMap<String, long[]>();
  /** v15.7-perf3：最近 20 条慢调用（ms >= SLOW_MS）环形缓冲，stats 输出 slow[] */
  private static final java.util.ArrayDeque<String> slowRing = new java.util.ArrayDeque<String>();
  private static final int SLOW_MS = 500;

  private void stat(String op, boolean ok, long ms) {
    if (op == null) op = "";
    synchronized (opStats) {
      long[] v = opStats.get(op);
      if (v == null) { v = new long[] { 0, 0, 0, 0, Long.MAX_VALUE, 0 }; opStats.put(op, v); }
      if (ok) v[0]++; else v[1]++;
      v[2] += ms;
      v[3] = ms;
      if (ms < v[4]) v[4] = ms;
      if (ms > v[5]) v[5] = ms;
    }
    if (ms >= SLOW_MS) {
      synchronized (slowRing) {
        slowRing.addLast("{\"op\":\"" + jesc(op) + "\",\"ms\":" + ms + ",\"ok\":" + (ok ? 1 : 0)
          + ",\"ts\":" + System.currentTimeMillis() + "}");
        while (slowRing.size() > 20) slowRing.pollFirst();
      }
    }
  }

  private String statsReport() {
    StringBuilder sb = new StringBuilder("OK {\"ops\":{");
    synchronized (opStats) {
      java.util.Iterator<java.util.Map.Entry<String, long[]>> it = opStats.entrySet().iterator();
      boolean first = true;
      while (it.hasNext()) {
        java.util.Map.Entry<String, long[]> e2 = it.next();
        long[] v = e2.getValue();
        if (!first) sb.append(',');
        first = false;
        sb.append('"').append(jesc(e2.getKey())).append("\":[").append(v[0]).append(',').append(v[1]).append(',')
          .append(v[2]).append(',').append(v[3]).append(']');
      }
    }
    // v15.6-do：每 op 的 avg/min/max（旧 4 元数组保持兼容，新增 ext 块）
    sb.append("},\"ext\":{");
    synchronized (opStats) {
      boolean f2 = true;
      for (java.util.Map.Entry<String, long[]> e3 : opStats.entrySet()) {
        long[] v = e3.getValue();
        long n = v[0] + v[1];
        if (n <= 0 || v.length < 6) continue;
        if (!f2) sb.append(',');
        f2 = false;
        sb.append('"').append(jesc(e3.getKey())).append("\":[").append(v[2] / n).append(',').append(v[4]).append(',').append(v[5]).append(']');
      }
    }
    sb.append("},\"sig\":{\"ms\":").append(sigMs).append(",\"nodes\":").append(sigNodes).append(",\"cap\":").append(sigCap).append('}');
    sb.append(",\"uptime\":").append(serviceStartAt > 0 ? (System.currentTimeMillis() - serviceStartAt) / 1000 : -1);
    sb.append(",\"events\":").append(eventCount);
    // v15.4-perf2：模板/特征缓存命中计数（之前只累加不暴露，没法判断缓存是否生效）
    sb.append(",\"cache\":{\"tplHit\":").append(tplCacheHit).append(",\"tplMiss\":").append(tplCacheMiss)
      .append(",\"featHit\":").append(VisionMatch.featCacheHit).append(",\"featMiss\":").append(VisionMatch.featCacheMiss)
      .append(",\"oHit\":").append(VisionMatch.oCacheHit).append(",\"oMiss\":").append(VisionMatch.oCacheMiss).append('}');
    // v15.7-perf3：最近慢调用（>=500ms，最多 20 条，按时间顺序）
    sb.append(",\"slow\":[");
    synchronized (slowRing) {
      boolean fs = true;
      for (String s9 : slowRing) { if (!fs) sb.append(','); fs = false; sb.append(s9); }
    }
    sb.append(']');
    sb.append('}');
    return sb.toString();
  }

  /** v15.9-smart：系统弹窗/选择器包表（权限、安装器、系统 UI、解析选择器） */
  private static final String[] SYS_PKGS = new String[] {
      "com.android.permissioncontroller", "com.google.android.permissioncontroller",
      "com.android.packageinstaller", "com.google.android.packageinstaller",
      "com.android.systemui", "com.android.intentresolver", "android" };
  private boolean isSysPkg(String p) {
    if (p == null || p.length() == 0) return false;
    for (int i = 0; i < SYS_PKGS.length; i++) if (p.equals(SYS_PKGS[i])) return true;
    return p.contains("multiapp") || p.contains("chooser") || p.contains("resolver");
  }
  /** v15.9-smart：active root → getWindows 非系统窗根 → 任意窗根 → lastPkg（多源回退，参照 u2 app_current 三级） */
  private String pkgOf() {
    try {
      AccessibilityNodeInfo r = getRootInActiveWindow();
      if (r != null && r.getPackageName() != null) return s(r.getPackageName());
      java.util.List<AccessibilityWindowInfo> ws = getWindows();
      if (ws != null) {
        for (AccessibilityWindowInfo w : ws) {
          AccessibilityNodeInfo wr = w.getRoot();
          if (wr != null && wr.getPackageName() != null) {
            String wp = s(wr.getPackageName());
            if (wp.length() > 0 && !isSysPkg(wp)) return wp;
          }
        }
        for (AccessibilityWindowInfo w : ws) {
          AccessibilityNodeInfo wr = w.getRoot();
          if (wr != null && wr.getPackageName() != null) {
            String wp = s(wr.getPackageName());
            if (wp.length() > 0) return wp;
          }
        }
      }
    } catch (Throwable e) {}
    return lastPkg != null ? lastPkg : "";
  }

  private String hashHex() {
    String h = screenHash();
    if (h.startsWith("OK ")) {
      String[] p = h.substring(3).trim().split(" ");
      if (p.length > 0) return p[0];
    }
    return "";
  }

  private boolean waitForPkg(String pkg, int ms) {
    long end = System.currentTimeMillis() + Math.max(300, ms);
    while (System.currentTimeMillis() < end) {
      if (pkgOf().contains(pkg)) return true;
      try { Thread.sleep(80); } catch (Throwable e) {}
    }
    return pkgOf().contains(pkg);
  }

  private boolean hasTextChild(AccessibilityNodeInfo n, int d) {
    if (n == null || d > 8) return false;
    for (int i = 0; i < n.getChildCount(); i++) {
      AccessibilityNodeInfo c = n.getChild(i);
      if (c == null) continue;
      if (s(c.getText()).length() > 0 || s(c.getContentDescription()).length() > 0) return true;
      if (hasTextChild(c, d + 1)) return true;
    }
    return false;
  }

  private boolean hasTextDesc(AccessibilityNodeInfo n, int d) {
    if (n == null || d > 8) return false;
    for (int i = 0; i < n.getChildCount(); i++) {
      AccessibilityNodeInfo c = n.getChild(i);
      if (c == null) continue;
      if (s(c.getText()).length() > 0 || s(c.getContentDescription()).length() > 0) return true;
      if (hasTextDesc(c, d + 1)) return true;
    }
    return false;
  }

  private boolean dupBounds(java.util.List<AccessibilityNodeInfo> out, Rect r) {
    for (int i = 0; i < out.size(); i++) {
      Rect o = new Rect(); out.get(i).getBoundsInScreen(o);
      if (o.equals(r)) return true;
    }
    return false;
  }

  private void dfsEnt(AccessibilityNodeInfo n, java.util.List<AccessibilityNodeInfo> out, int d, int maxArea, int max, boolean all) {
    if (n == null || out.size() >= max || d > 32) return;
    if (++entVisit > 6000) return;
    Rect r = new Rect(); n.getBoundsInScreen(r);
    if (r.bottom <= entTopCut || r.top >= entBotCut) return;
    if (!n.isVisibleToUser() || r.isEmpty() || r.width() < 6 || r.height() < 4) {
      for (int i = 0; i < n.getChildCount(); i++) dfsEnt(n.getChild(i), out, d + 1, maxArea, max, all);
      return;
    }
    if (r.width() * r.height() > maxArea) {
      for (int i = 0; i < n.getChildCount(); i++) dfsEnt(n.getChild(i), out, d + 1, maxArea, max, all);
      return;
    }
    String tx = s(n.getText()), de = s(n.getContentDescription());
    boolean texty = tx.length() > 0 || de.length() > 0;
    boolean inter = clickDist(n) >= 0 || n.isEditable() || n.isScrollable() || n.isCheckable();
    boolean keep = false;
    if (texty) keep = !hasTextChild(n, 0);
    else if (inter) keep = !hasTextDesc(n, 0);
    if ((keep || all) && (texty || inter)) {
      long bk = (((long)(r.left + 4096) * 8192 + (r.top + 4096)) * 8192 + (r.right + 4096)) * 8192 + (r.bottom + 4096);
      if (entSeen.add(bk)) out.add(n);
    }
    for (int i = 0; i < n.getChildCount(); i++) dfsEnt(n.getChild(i), out, d + 1, maxArea, max, all);
  }

  private void sortEntities(java.util.List<AccessibilityNodeInfo> out) {
    // v15.2-perf：坐标一次取完（O(n) 次 binder），排序只在 int[] 上比，原实现 O(n²) 次 getBoundsInScreen
    int n = out.size();
    if (n < 2) return;
    int[] kt = new int[n], kl = new int[n];
    AccessibilityNodeInfo[] ka = new AccessibilityNodeInfo[n];
    for (int i = 0; i < n; i++) {
      AccessibilityNodeInfo k = out.get(i);
      Rect r = new Rect(); k.getBoundsInScreen(r);
      kt[i] = r.top; kl[i] = r.left; ka[i] = k;
    }
    for (int i = 1; i < n; i++) {
      int t = kt[i], l = kl[i]; AccessibilityNodeInfo k = ka[i];
      int j = i - 1;
      while (j >= 0) {
        if (kt[j] < t - 8 || (Math.abs(kt[j] - t) <= 8 && kl[j] <= l)) break;
        kt[j + 1] = kt[j]; kl[j + 1] = kl[j]; ka[j + 1] = ka[j];
        j--;
      }
      kt[j + 1] = t; kl[j + 1] = l; ka[j + 1] = k;
    }
    for (int i = 0; i < n; i++) out.set(i, ka[i]);
  }

  private java.util.List<AccessibilityNodeInfo> collectEntities(int max, boolean all) {
    synchronized (entLock) { return collectEntitiesLocked(max, all); }
  }
  private java.util.List<AccessibilityNodeInfo> collectEntitiesLocked(int max, boolean all) {
    java.util.List<AccessibilityNodeInfo> out = new ArrayList<AccessibilityNodeInfo>();
    java.util.List<AccessibilityWindowInfo> ws = getWindows();
    if (ws == null) return out;
    Rect sb = screenBounds();
    entVisit = 0;
    entSeen.clear();
    entTopCut = sb.height() / 20;
    entBotCut = sb.height() - sb.height() / 40;
    int maxArea = Math.max(1, sb.width() * sb.height() * 7 / 10);
    for (int wi = 0; wi < ws.size(); wi++) {
      AccessibilityNodeInfo r = ws.get(wi).getRoot();
      if (r != null) dfsEnt(r, out, 0, maxArea, max, all);
      if (out.size() >= max) break;
    }
    sortEntities(out);
    return out;
  }

  private String roleOf(AccessibilityNodeInfo n) {
    String cls = s(n.getClassName()).toLowerCase();
    boolean ed = n.isEditable();
    String tx = s(n.getText());
    int cd = ed || cls.contains("button") || cls.contains("image") || cls.contains("icon") || tx.length() == 0 ? clickDist(n) : -1;
    return roleOfSnap(cls, ed, tx, cd);
  }
  private String roleOfSnap(String cls, boolean ed, String tx, int cd) {
    if (ed) return "input";
    if (cls.contains("checkbox") || cls.contains("switch") || cls.contains("compoundbutton")) return "toggle";
    if (cls.contains("button")) return "button";
    if (cls.contains("tab")) return "tab";
    if (cls.contains("recycler") || cls.contains("listview") || cls.contains("gridview") || cls.contains("viewpager")) return "list";
    if (cls.contains("scrollview")) return "scroll";
    if (cls.contains("edit") || cls.contains("search")) return "input";
    if (cls.contains("image") || cls.contains("icon")) return "icon";
    if (tx.length() > 0) return "text";
    if (cd >= 0) return "tap";
    return "node";
  }

  private String actionsJson(AccessibilityNodeInfo n) { return actionsJsonSnap(n, clickDist(n)); }
  private String actionsJsonSnap(AccessibilityNodeInfo n, int cd) {
    StringBuilder a = new StringBuilder();
    if (cd >= 0) a.append("\"tap\"");
    if (n.isLongClickable()) { if (a.length() > 0) a.append(','); a.append("\"long\""); }
    if (n.isEditable()) { if (a.length() > 0) a.append(','); a.append("\"input\""); }
    if (n.isScrollable()) { if (a.length() > 0) a.append(','); a.append("\"scroll\""); }
    if (n.isCheckable()) { if (a.length() > 0) a.append(','); a.append("\"toggle\""); }
    if (a.length() == 0) a.append("\"none\"");
    return a.toString();
  }

  private String entJson(int i, AccessibilityNodeInfo n) {
    // v15.16 (报告11-2)：节点属性一次取值（clickDist/文本/类名各查一次），消除重复 binder 查询
    Rect r = new Rect(); n.getBoundsInScreen(r);
    String txRaw = s(n.getText()), deRaw = s(n.getContentDescription()), ridRaw = s(n.getViewIdResourceName()), clsRaw = s(n.getClassName());
    String tx = tsv(txRaw), de = tsv(deRaw), rid = tsv(ridRaw), cls = tsv(clsRaw);
    boolean ed = n.isEditable(), en = n.isEnabled(), vis = n.isVisibleToUser();
    int cd = clickDist(n);
    double conf = (tx.length() > 0 || de.length() > 0) ? 0.95 : (cd >= 0 ? 0.8 : 0.6);
    StringBuilder sb = new StringBuilder();
    sb.append("{\"i\":").append(i).append(",\"t\":\"").append(jesc(tx)).append("\",\"d\":\"").append(jesc(de))
      .append("\",\"r\":\"").append(jesc(rid)).append("\",\"c\":\"").append(jesc(cls))
      .append("\",\"role\":\"").append(roleOfSnap(clsRaw.toLowerCase(), ed, txRaw, cd)).append("\",\"b\":[").append(r.left).append(',').append(r.top)
      .append(',').append(r.right).append(',').append(r.bottom).append("],\"a\":[").append(actionsJsonSnap(n, cd)).append("],")
      .append("\"ck\":").append(cd >= 0 ? 1 : 0).append(",\"ed\":").append(ed ? 1 : 0)
      .append(",\"en\":").append(en ? 1 : 0).append(",\"vis\":").append(vis ? 1 : 0)
      .append(",\"src\":\"a11y\",\"conf\":").append(conf).append('}');
    return sb.toString();
  }

  private volatile long entEvt = -1;
  private java.util.List<AccessibilityNodeInfo> cachedEntities(int max, boolean all) {
    String pk = pkgOf();
    long ev = eventCount;
    // v15.2-perf：无新无障碍事件 → 树没变，免掉一次 scrollSig（重 App 上 ~130~300ms）
    if (!all && entCache != null && !entCache.isEmpty() && ev == entEvt && pk.equals(entPkg)
        && System.currentTimeMillis() - entAt < 1200) return entCache;
    int sig = scrollSig();
    lastEntSig = sig;
    if (!all && entCache != null && !entCache.isEmpty() && sig == entSig && pk.equals(entPkg)
        && System.currentTimeMillis() - entAt < 1200) { entEvt = ev; return entCache; }
    java.util.List<AccessibilityNodeInfo> l = collectEntities(max, all);
    if (!all) { entCache = l; entSig = sig; entPkg = pk; entAt = System.currentTimeMillis(); entEvt = eventCount; }
    return l;
  }

  // ===== v15.19-vision：state 三通道（ci|nf|rx）只读变化粒度，默认不启用，不写持久文件 =====
  private static long stHash = 0, stEvents = 0, stScroll = 0;
  private static boolean stInit = false;
  private static long stAt = 0;

  /** 对字符串做确定性 64 位 FNV-1a（用于内容哈希的稳定比较，避免 String.hashCode 之外的额外依赖） */
  private static long fnv1a(String s) {
    long h = 0xcbf29ce484222325L;
    for (int i = 0; i < s.length(); i++) { h ^= s.charAt(i); h *= 0x100000001b3L; }
    return h;
  }

  /**
   * 计算并更新三通道变化：
   *   ci = 内容/信息哈希变化（hashHex），nf = 新无障碍/帧事件（eventCount），rx = 滚动签名变化（scrollSig）。
   * 首次调用只建立基线，返回全 0。
   */
  private int[] stateDelta() {
    String hh = "";
    try { hh = hashHex(); } catch (Throwable t) { hh = ""; }
    if (hh == null) hh = "";
    long ch = fnv1a(hh);
    long ev = eventCount;
    long rx = scrollSig();
    int ci = 0, nf = 0, rxv = 0;
    if (stInit) {
      if (ch != stHash) ci = 1;
      if (ev != stEvents) nf = 1;
      if (rx != stScroll) rxv = 1;
    }
    stHash = ch; stEvents = ev; stScroll = rx; stInit = true; stAt = System.currentTimeMillis();
    return new int[] { ci, nf, rxv };
  }

  // ===== v15.19-vision：框架探测（a11y 树强弱），弱树时双采样补盲 =====
  private static final class TreeProbe {
    String tree = "strong";
    int nodes;
    int clickable;
    boolean rootOk;
  }

  /** 弱树判定：root 不可用，或节点/可交互节点过少（阈值保守，fail-closed 仅用于提示与补盲） */
  private TreeProbe treeProbe() {
    TreeProbe tp = new TreeProbe();
    AccessibilityNodeInfo root = null;
    try { root = getRootInActiveWindow(); } catch (Throwable t) {}
    tp.rootOk = root != null;
    if (root != null) {
      try {
        java.util.ArrayDeque<AccessibilityNodeInfo> q = new java.util.ArrayDeque<AccessibilityNodeInfo>();
        q.add(root);
        while (!q.isEmpty() && tp.nodes < 4000) {
          AccessibilityNodeInfo n = q.poll();
          tp.nodes++;
          try { if (n.isClickable()) tp.clickable++; } catch (Throwable t) {}
          int cc = 0;
          try { cc = n.getChildCount(); } catch (Throwable t) {}
          for (int i = 0; i < cc; i++) { AccessibilityNodeInfo c = n.getChild(i); if (c != null) q.add(c); }
        }
      } catch (Throwable t) {}
    }
    if (!tp.rootOk || tp.nodes < 12 || tp.clickable < 2) tp.tree = "weak";
    return tp;
  }

  private String entitiesJson(int max, boolean all, boolean withHash, boolean withVis) {
    return entitiesJson(max, all, withHash, withVis, false, false);
  }

  private String entitiesJson(int max, boolean all, boolean withHash, boolean withVis,
                              boolean withState, boolean weakTree) {
    String pk = pkgOf();
    if (!all && !withHash && !withVis && pk.equals(zeroPkg) && entCache != null && entCache.isEmpty()
        && System.currentTimeMillis() - zeroAt < 30000) {
      int fsg = (System.currentTimeMillis() - sigAt < 1500) ? sigLast : scrollSig();
      return "OK {\"pkg\":\"" + jesc(pk) + "\",\"sig\":" + fsg + ",\"a11y\":0,\"vis\":-1,\"fast\":1,\"entities\":[]}";
    }
    java.util.List<AccessibilityNodeInfo> list = cachedEntities(max, all);
    int sig = lastEntSig;
    entCache = list; entSig = sig; entPkg = pk; entAt = System.currentTimeMillis();
    if (list.isEmpty()) { zeroPkg = pk; zeroAt = System.currentTimeMillis(); }
    int[] vb = null;
    if (withVis) { visAt = 0; vb = visualDetect(); }
    StringBuilder sb = new StringBuilder("OK {\"pkg\":\"").append(jesc(pk)).append("\",\"sig\":").append(sig);
    if (withHash) sb.append(",\"hash\":\"").append(jesc(hashHex())).append('"');
    Rect b = screenBounds();
    sb.append(",\"w\":").append(b.width()).append(",\"h\":").append(b.height());
    sb.append(",\"a11y\":").append(list.size()).append(",\"vis\":").append(vb == null ? -1 : vb.length / 4);
    sb.append(",\"entities\":[");
    int idx = 0;
    // v15.19-vision：预取节点 bounds 供 z-order 命中（vis 框中心落在已知节点内则不重复上报）
    java.util.List<Rect> nodeRects = new java.util.ArrayList<Rect>();
    for (int i = 0; i < list.size(); i++) {
      if (idx > 0) sb.append(',');
      sb.append(entJson(idx++, list.get(i)));
      Rect nr = new Rect();
      try { list.get(i).getBoundsInScreen(nr); } catch (Throwable t) {}
      nodeRects.add(nr);
    }
    for (int k = 0; vb != null && k + 3 < vb.length; k += 4) {
      int vcx = vb[k] + vb[k + 2] / 2, vcy = vb[k + 1] + vb[k + 3] / 2;
      boolean covered = false;
      for (Rect nr : nodeRects) { if (nr.contains(vcx, vcy)) { covered = true; break; } }
      if (covered) continue; // z-order：已知节点在前，vis 框不重复
      if (idx > 0) sb.append(',');
      sb.append("{\"i\":").append(idx).append(",\"t\":\"\",\"d\":\"\",\"r\":\"\",\"c\":\"\",\"role\":\"vis\",\"b\":[")
        .append(vb[k]).append(',').append(vb[k + 1]).append(',').append(vb[k + 2]).append(',').append(vb[k + 3])
        .append("],\"a\":[\"tap\"],\"ck\":1,\"ed\":0,\"en\":1,\"vis\":1,\"src\":\"vis\",\"conf\":0.55}");
      idx++;
    }
    sb.append(']');
    if (weakTree) sb.append(",\"tree\":\"weak\",\"via\":\"vision\"");
    if (withState) {
      int[] sd = stateDelta();
      sb.append(",\"state\":{\"ci\":").append(sd[0]).append(",\"nf\":").append(sd[1]).append(",\"rx\":").append(sd[2]).append('}');
    }
    sb.append('}');
    return sb.toString();
  }

  // ==================== v13.0-vision: template matching channel ====================
  /** 页面指纹：16x24 网格均值，每格量化到 4bit（16 级），共 384 字符。
   *  相比 pixsig（64 位哈希，只能二元判断），这个能算"像多少"，容忍滚动抖动/时钟跳秒。 */
  private String pageSig(Bitmap bm, int cols, int rows) {
    if (bm == null) return null;
    try {
      Bitmap sm = Bitmap.createScaledBitmap(bm, cols, rows, true);
      int[] px = new int[cols * rows];
      sm.getPixels(px, 0, cols, 0, 0, cols, rows);
      if (sm != bm) { try { sm.recycle(); } catch (Throwable t) {} }
      // z-score 归一化：亮度整体漂移（自动调光/深色待机）不该算"页面变了"
      int nn = px.length;
      double[] gs = new double[nn];
      double sum = 0;
      for (int i = 0; i < nn; i++) {
        int v = px[i];
        gs[i] = ((v >> 16 & 255) * 30 + (v >> 8 & 255) * 59 + (v & 255) * 11) / 100.0;
        sum += gs[i];
      }
      double mean = sum / Math.max(1, nn);
      double sq = 0;
      for (int i = 0; i < nn; i++) { double dv = gs[i] - mean; sq += dv * dv; }
      double sd = Math.sqrt(sq / Math.max(1, nn));
      if (sd < 0.8) sd = 0.8;
      char[] out = new char[nn];
      for (int i = 0; i < nn; i++) {
        int q = (int) Math.round((gs[i] - mean) / sd * 3.2 + 8);
        if (q < 0) q = 0; if (q > 15) q = 15;
        out[i] = "0123456789abcdef".charAt(q);
      }
      return new String(out);
    } catch (Throwable t) { return null; }
  }

  private static String lastPageSig;
  private static long lastPageDh = 0;
  private static int[] lastPageHist = null;
  private static boolean hasLastPage = false;
  /** 热区记忆：同一模板上次命中位置 {x,y,w,h,tsSec}；v15.8-tap 加 20s TTL，且仅强命中写入 */
  private static final java.util.HashMap<String, int[]> hotSpot = new java.util.HashMap<String, int[]>();
  private static final int HOTSPOT_TTL_S = 20;

  /** 两个指纹的平均差，归一化到 0~1（0=完全一样） */
  private double sigDist(String a, String b) {
    if (a == null || b == null || a.length() != b.length() || a.isEmpty()) return 1.0;
    long sum = 0;
    for (int i = 0; i < a.length(); i++) {
      sum += Math.abs("0123456789abcdef".indexOf(a.charAt(i)) - "0123456789abcdef".indexOf(b.charAt(i)));
    }
    return (double) sum / (a.length() * 15.0);
  }

  /** 变化格占比：|Δ| >= thr 的格子算"变了"，比平均差更能区分"局部变"和"整页换" */
  private double sigChange(String a, String b, int thr) {
    if (a == null || b == null || a.length() != b.length() || a.isEmpty()) return 1.0;
    int cnt = 0;
    for (int i = 0; i < a.length(); i++) {
      if (Math.abs("0123456789abcdef".indexOf(a.charAt(i)) - "0123456789abcdef".indexOf(b.charAt(i))) >= thr) cnt++;
    }
    return (double) cnt / a.length();
  }

  // v15.17 (R15-5)：梯度哈希 dHash64（9x8 灰度，相邻比较）与 16bin×RGB 颜色直方图（32x32 抽样，1024 点）
  private long dhash64(Bitmap bm) {
    if (bm == null) return 0;
    Bitmap sc = null;
    try {
      sc = Bitmap.createScaledBitmap(bm, 9, 8, true);
      int[] px = new int[72]; sc.getPixels(px, 0, 9, 0, 0, 9, 8);
      long h = 0; int bit = 0;
      for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
        int p1 = px[y * 9 + x], p2 = px[y * 9 + x + 1];
        int g1 = ((p1 >> 16 & 255) * 30 + (p1 >> 8 & 255) * 59 + (p1 & 255) * 11) / 100;
        int g2 = ((p2 >> 16 & 255) * 30 + (p2 >> 8 & 255) * 59 + (p2 & 255) * 11) / 100;
        if (g1 > g2) h |= (1L << bit);
        bit++;
      }
      return h;
    } catch (Throwable t) { return 0; }
    finally { try { if (sc != null) sc.recycle(); } catch (Throwable t) {} }
  }
  private int[] colorHist(Bitmap bm) {
    int[] h = new int[48];
    if (bm == null) return h;
    Bitmap sc = null;
    try {
      sc = Bitmap.createScaledBitmap(bm, 32, 32, true);
      int[] px = new int[1024]; sc.getPixels(px, 0, 32, 0, 0, 32, 32);
      for (int p : px) {
        h[(p >> 16 & 255) >> 4]++; h[16 + ((p >> 8 & 255) >> 4)]++; h[32 + ((p & 255) >> 4)]++;
      }
    } catch (Throwable t) {}
    finally { try { if (sc != null) sc.recycle(); } catch (Throwable t) {} }
    return h;
  }
  private double histSim(int[] h1, int[] h2) {
    if (h1 == null || h2 == null || h1.length != 48 || h2.length != 48) return -1;
    long inter = 0, sum = 0;
    for (int i = 0; i < 48; i++) { inter += Math.min(h1[i], h2[i]); sum += h1[i]; }
    return sum > 0 ? (double) inter / sum : -1;
  }
  // v15.17 (R15-4)：轻量 SSIM（32x32 灰度，4x4 块各 8x8 样本；返回 1-SSIM，0=同，1=异）
  private double frameSsim(Bitmap a, Bitmap b) {
    if (a == null || b == null) return 1.0;
    Bitmap sa = null, sb = null;
    try {
      sa = Bitmap.createScaledBitmap(a, 32, 32, true);
      sb = Bitmap.createScaledBitmap(b, 32, 32, true);
      int[] pa = new int[1024], pb = new int[1024];
      sa.getPixels(pa, 0, 32, 0, 0, 32, 32); sb.getPixels(pb, 0, 32, 0, 0, 32, 32);
      int[] ga = new int[1024], gb = new int[1024];
      for (int i = 0; i < 1024; i++) {
        int p1 = pa[i], p2 = pb[i];
        ga[i] = ((p1 >> 16 & 255) * 30 + (p1 >> 8 & 255) * 59 + (p1 & 255) * 11) / 100;
        gb[i] = ((p2 >> 16 & 255) * 30 + (p2 >> 8 & 255) * 59 + (p2 & 255) * 11) / 100;
      }
      double c1 = 6.5025, c2 = 58.5225, ssim = 0; int nb = 0;
      for (int by = 0; by < 4; by++) for (int bx = 0; bx < 4; bx++) {
        double ma = 0, mb = 0;
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
          int i = (by * 8 + y) * 32 + (bx * 8 + x); ma += ga[i]; mb += gb[i];
        }
        ma /= 64; mb /= 64;
        double va = 0, vb = 0, cov = 0;
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
          int i = (by * 8 + y) * 32 + (bx * 8 + x);
          double da = ga[i] - ma, db = gb[i] - mb;
          va += da * da; vb += db * db; cov += da * db;
        }
        va /= 63; vb /= 63; cov /= 63;
        ssim += ((2 * ma * mb + c1) * (2 * cov + c2)) / ((ma * ma + mb * mb + c1) * (va + vb + c2));
        nb++;
      }
      double avg = nb > 0 ? ssim / nb : 1.0;
      return Math.max(0, Math.min(1, 1.0 - avg));
    } catch (Throwable t) { return 1.0; }
    finally {
      try { if (sa != null) sa.recycle(); } catch (Throwable t) {}
      try { if (sb != null) sb.recycle(); } catch (Throwable t) {}
    }
  }

  /** 两帧灰度平均差（0-255），32x32 抽样，用于判断页面是否还在动 */
  private int frameDiff(Bitmap a, Bitmap b) {
    if (a == null || b == null) return 255;
    int w = Math.min(a.getWidth(), b.getWidth()), h = Math.min(a.getHeight(), b.getHeight());
    if (w < 8 || h < 8) return 255;
    int step = Math.max(8, Math.min(w, h) / 32);
    int[] pa, pb;
    try {
      pa = new int[w * h]; pb = new int[w * h];
      a.getPixels(pa, 0, w, 0, 0, w, h);
      b.getPixels(pb, 0, w, 0, 0, w, h);
    } catch (Throwable t) { return 255; }
    long sum = 0; int n = 0;
    for (int y = step / 2; y < h; y += step) {
      int row = y * w;
      for (int x = step / 2; x < w; x += step) {
        int p1 = pa[row + x], p2 = pb[row + x];
        int g1 = ((p1 >> 16 & 255) * 30 + (p1 >> 8 & 255) * 59 + (p1 & 255) * 11) / 100;
        int g2 = ((p2 >> 16 & 255) * 30 + (p2 >> 8 & 255) * 59 + (p2 & 255) * 11) / 100;
        sum += Math.abs(g1 - g2); n++;
      }
    }
    return n > 0 ? (int) (sum / n) : 255;
  }

  private int regionStd(Bitmap bm, int x, int y, int w, int h) {
    try {
      int cw = Math.min(w, bm.getWidth() - x), ch = Math.min(h, bm.getHeight() - y);
      if (cw <= 0 || ch <= 0) return 0;
      int[] px = new int[cw * ch];
      bm.getPixels(px, 0, cw, x, y, cw, ch);
      int stp = Math.max(1, Math.min(cw, ch) / 20);
      long s = 0, q = 0; int n = 0;
      for (int yy = 0; yy < ch; yy += stp) for (int xx = 0; xx < cw; xx += stp) {
        int p = px[yy * cw + xx];
        int g = ((p >> 16 & 255) * 30 + (p >> 8 & 255) * 59 + (p & 255) * 11) / 100;
        s += g; q += (long) g * g; n++;
      }
      if (n < 4) return 0;
      double m = (double) s / n;
      double v = (double) q / n - m * m;
      return v > 0 ? (int) Math.sqrt(v) : 0;
    } catch (Throwable t) { return 0; }
  }

  private Bitmap shotBitmap() {
    // v15.18-base：单帧缓存命中则直接返回副本，跳过 takeScreenshot + JPEG 落盘再解码
    if (frameCache) {
      Bitmap hit = shotGate.getFrame(ShotGate.FRAME_TTL_MS);
      if (hit != null) return hit;
    }
    // 快速路径：单次 takeScreenshot（不做 3 次重试），失败再补一次
    File f = new File(getFilesDir(), "vis_shot.jpg");
    for (int i = 0; i < 2; i++) {
      String r = null;
      try { r = shotOnce(f, "jpg", 92, 0, false, false, false); } catch (Throwable t) {}
      if (r != null && r.startsWith("OK")) {
        try { Bitmap b = android.graphics.BitmapFactory.decodeFile(f.getAbsolutePath()); if (b != null) return cacheFrame(b); } catch (Throwable t) {}
      }
      try { Thread.sleep(150); } catch (Throwable t) {}
    }
    // 兜底：走带重试的 screenshot()
    String r2 = screenshot(f, "jpg", 92, 0, false, false);
    if (r2 != null && r2.startsWith("OK")) {
      try { Bitmap b = android.graphics.BitmapFactory.decodeFile(f.getAbsolutePath()); if (b != null) return cacheFrame(b); } catch (Throwable t) {}
    }
    return null;
  }

  // 缓存主帧持有独立副本（自身负责回收），原 bitmap 仍归调用方所有，保持旧所有权契约不变
  private Bitmap cacheFrame(Bitmap b) {
    if (frameCache) {
      try { shotGate.putFrame(b.copy(Bitmap.Config.ARGB_8888, false)); } catch (Throwable t) {}
    }
    return b;
  }

  private Rect parseRegion(String s) {
    if (s == null) return null;
    try {
      String[] p = s.split(",");
      if (p.length >= 4) {
        int x = Integer.parseInt(p[0].trim()), y = Integer.parseInt(p[1].trim());
        int w = Integer.parseInt(p[2].trim()), h = Integer.parseInt(p[3].trim());
        if (w > 0 && h > 0) return new Rect(x, y, x + w, y + h);
      }
    } catch (Throwable t) {}
    return null;
  }

  private Bitmap loadTpl(Bundle b) {
    String tpl = b.getString("tpl");
    if (tpl == null || tpl.trim().isEmpty()) return null;
    tpl = tpl.trim();
    try {
      if (tpl.startsWith("b64:")) {
        byte[] raw = android.util.Base64.decode(tpl.substring(4), android.util.Base64.DEFAULT);
        return android.graphics.BitmapFactory.decodeByteArray(raw, 0, raw.length);
      }
      File f = new File(tpl);
      if (!f.isAbsolute()) f = new File(new File(getFilesDir(), "tpl"), tpl);
      if (!f.getName().contains(".")) f = new File(f.getParentFile(), f.getName() + ".png");
      if (!f.exists()) return null;
      return android.graphics.BitmapFactory.decodeFile(f.getAbsolutePath());
    } catch (Throwable t) { return null; }
  }

  private float[] parseScales(String s) {
    if (s == null || s.trim().isEmpty()) return new float[] { 1f };
    try {
      String[] p = s.split(",");
      float[] r = new float[p.length];
      int n = 0;
      for (String q : p) {
        float v = Float.parseFloat(q.trim());
        if (v > 0.15f && v < 6f) r[n++] = v;
      }
      if (n == 0) return new float[] { 1f };
      if (n == r.length) return r;
      float[] o = new float[n];
      System.arraycopy(r, 0, o, 0, n);
      return o;
    } catch (Throwable t) { return new float[] { 1f }; }
  }

  /** 像素指纹（8x8 aHash），用于判断点击/操作是否改变了画面 */
  private long pixSig() {
    File f = new File(getFilesDir(), "pix_tmp.jpg");
    String r = screenshot(f, "jpg", 70, 64, false, false);
    if (!r.startsWith("OK")) return 0L;
    try {
      Bitmap b = android.graphics.BitmapFactory.decodeFile(f.getAbsolutePath());
      if (b == null) return 0L;
      int w = b.getWidth(), h = b.getHeight();
      int[] px = new int[w * h];
      b.getPixels(px, 0, w, 0, 0, w, h);
      try { lastPixPh = phash64(b); } catch (Throwable t) {}
      long[] cell = new long[64];
      int[] cnt = new int[64];
      for (int y = 0; y < h; y++) {
        int cy = y * 8 / h;
        for (int x = 0; x < w; x++) {
          int cx = x * 8 / w;
          cell[cy * 8 + cx] += VisionMatch.lum(px[y * w + x]);
          cnt[cy * 8 + cx]++;
        }
      }
      long sum = 0;
      for (int i = 0; i < 64; i++) { if (cnt[i] > 0) cell[i] /= cnt[i]; sum += cell[i]; }
      long avg = sum / 64;
      long sig = 0L;
      for (int i = 0; i < 64; i++) if (cell[i] > avg) sig |= (1L << i);
      try { b.recycle(); } catch (Throwable t) {}
      return sig;
    } catch (Throwable t) { return 0L; }
  }

  /** v15: 64 位感知哈希 pHash（32x32 灰度 → 2D DCT 低频 8x8 → 中位数二值化） */
  private long phash64(Bitmap b) {
    try {
      if (b == null) return 0L;
      Bitmap sm = Bitmap.createScaledBitmap(b, 32, 32, true);
      int[] px = new int[1024];
      sm.getPixels(px, 0, 32, 0, 0, 32, 32);
      if (sm != b) { try { sm.recycle(); } catch (Throwable t) {} }
      double[] g = new double[1024];
      for (int i = 0; i < 1024; i++) g[i] = VisionMatch.lum(px[i]);
      double[] cos = new double[8 * 32];
      for (int u = 0; u < 8; u++) for (int x = 0; x < 32; x++) cos[u * 32 + x] = Math.cos((2 * x + 1) * u * Math.PI / 64.0);
      double[] d = new double[64];
      for (int v = 0; v < 8; v++) for (int u = 0; u < 8; u++) {
        double s = 0;
        for (int y = 0; y < 32; y++) {
          double cv = cos[v * 32 + y];
          int row = y * 32;
          for (int x = 0; x < 32; x++) s += g[row + x] * cv * cos[u * 32 + x];
        }
        d[v * 8 + u] = s;
      }
      double[] sorted = new double[63];
      System.arraycopy(d, 1, sorted, 0, 63);
      java.util.Arrays.sort(sorted);
      double med = sorted[31];
      long h = 0L;
      for (int i = 1; i < 64; i++) if (d[i] > med) h |= (1L << i);
      return h;
    } catch (Throwable t) { return 0L; }
  }

  /** v15: 真实系统栏/挖孔安全区（API30+ WindowInsets；低版本退回全屏） */
  private Rect safeBounds() {
    Rect full = screenBounds();
    try {
      if (Build.VERSION.SDK_INT >= 30) {
        android.view.WindowManager wm = (android.view.WindowManager) getSystemService(WINDOW_SERVICE);
        if (wm != null) {
          android.view.WindowMetrics wmx = wm.getCurrentWindowMetrics();
          android.view.WindowInsets wi = wmx.getWindowInsets();
          if (wi != null) {
            android.graphics.Insets in = wi.getInsets(android.view.WindowInsets.Type.systemBars() | android.view.WindowInsets.Type.displayCutout());
            if (in != null && (in.left > 0 || in.right > 0 || in.top > 0 || in.bottom > 0)) {
              Rect r = new Rect(full.left + in.left, full.top + in.top, full.right - in.right, full.bottom - in.bottom);
              if (r.width() > 100 && r.height() > 100) return r;
            }
          }
        }
      }
    } catch (Throwable t) {}
    return full;
  }

  private boolean visionOp(String op, Bundle b, java.io.Writer w) {
    long t0 = System.currentTimeMillis();
    try {
      if ("pagesig".equals(op)) {
        Bitmap sb0 = shotBitmap();
        if (sb0 == null) { w.write("ERR: screenshot failed"); return false; }
        int c0 = clamp(parseInt(b.getString("cols"), 16), 4, 64);
        int r0 = clamp(parseInt(b.getString("rows"), 24), 4, 64);
        String sg = pageSig(sb0, c0, r0);
        long ph0 = phash64(sb0);
        long dh0 = dhash64(sb0);
        int[] hist0 = colorHist(sb0);
        try { sb0.recycle(); } catch (Throwable t) {}
        if (sg == null) { w.write("ERR: pagesig failed"); return false; }
        String refIn = b.getString("ref");
        String ref = refIn;
        double dd = -1, cc = -1, hc = -1; int hd = -1;
        if ("last".equals(ref)) ref = lastPageSig;
        if ("last".equals(refIn) && hasLastPage) {
          hd = Long.bitCount(lastPageDh ^ dh0);
          hc = histSim(lastPageHist, hist0);
        }
        if (ref != null && !ref.isEmpty()) { dd = sigDist(ref, sg); cc = sigChange(ref, sg, 3); }
        lastPageSig = sg; lastPageDh = dh0; lastPageHist = hist0; hasLastPage = true;
        StringBuilder hsb = new StringBuilder("[");
        for (int hi = 0; hi < 48; hi++) { if (hi > 0) hsb.append(','); hsb.append(hist0[hi]); }
        hsb.append(']');
        w.write("OK {\"sig\":\"" + sg + "\",\"cols\":" + c0 + ",\"rows\":" + r0
                + ",\"ph\":\"" + String.format(java.util.Locale.US, "%016x", ph0) + "\""
                + ",\"dh\":\"" + String.format(java.util.Locale.US, "%016x", dh0) + "\""
                + ",\"hd\":" + hd + ",\"hc\":" + String.format(java.util.Locale.US, "%.3f", hc)
                + ",\"hist\":" + hsb
                + ",\"d\":" + String.format(java.util.Locale.US, "%.4f", dd)
                + ",\"c\":" + String.format(java.util.Locale.US, "%.3f", cc)
                + ",\"same\":" + (dd < 0 ? -1 : (cc < 0.15 ? 1 : 0))
                + ",\"ms\":" + (System.currentTimeMillis() - t0) + "}");
        return true;
      }

      if ("pixsig".equals(op)) {
        long s = pixSig();
        w.write("OK {\"sig\":\"" + Long.toHexString(s) + "\",\"ph\":\"" + String.format(java.util.Locale.US, "%016x", lastPixPh) + "\",\"ms\":" + (System.currentTimeMillis() - t0) + "}");
        return true;
      }

      // ---- visself：引擎自检。同一帧上裁一块再匹配，验证「召回 + 精修 + 点位」精度 ----
      if ("visself".equals(op)) {
        Bitmap sb = shotBitmap();
        if (sb == null) { w.write("ERR: screenshot failed"); return false; }
        int sw = sb.getWidth(), sh = sb.getHeight();
        int bw = clamp(parseInt(b.getString("w"), 160), 24, sw / 2);
        int bh = clamp(parseInt(b.getString("h"), 140), 24, sh / 2);
        boolean autoPt = b.getString("x") == null || b.getString("y") == null;
        int bx, by;
        if (autoPt) {
          // 自动选点：中部网格采样，挑纹理最丰富的一块（避免自检落在纯色/空白上导致假 FAIL）
          int bestSd = -1; bx = (sw - bw) / 2; by = (sh - bh) / 2;
          for (int gy = (int) (sh * 0.15); gy + bh < sh * 0.85; gy += 200) {
            for (int gx = 60; gx + bw < sw - 60; gx += 200) {
              int sd = regionStd(sb, gx, gy, bw, bh);
              if (sd > bestSd) { bestSd = sd; bx = gx; by = gy; }
            }
          }
        } else {
          bx = parseInt(b.getString("x"), sw / 2);
          by = parseInt(b.getString("y"), sh / 2);
        }
        bx = clamp(bx, 0, sw - bw); by = clamp(by, 0, sh - bh);
        if (!autoPt && regionStd(sb, bx, by, bw, bh) < 6) {
          try { sb.recycle(); } catch (Throwable t) {}
          w.write("ERR: visself region too flat (std<6)");
          return false;
        }
        Bitmap cut = Bitmap.createBitmap(sb, bx, by, bw, bh);
        float thresh = 0.86f;
        try { String ts = b.getString("thresh"); if (ts != null) thresh = Float.parseFloat(ts); } catch (Throwable t) {}
        long m0 = System.currentTimeMillis();
        float[] bs = new float[1]; long[] ms = new long[1];
        Rect selfRg = new Rect(Math.max(0, bx - 260), Math.max(0, by - 260), Math.min(sw, bx + bw + 260), Math.min(sh, by + bh + 260));
        java.util.List<VisionMatch.Hit> hs = VisionMatch.searchMultiScale(sb, cut, new float[] { 1f }, Math.min(thresh, 0.70f), false, 5, selfRg,
            clamp(parseInt(b.getString("workw"), sw), 200, sw), false, bs, ms);
        int nCoarse = hs.size();
        int bestX = -1, bestY = -1; float bestScore = 0f;
        VisionMatch.Hit pick = null;
        for (VisionMatch.Hit h : hs) {
          float[] rf = VisionMatch.refine(sb, cut, h.x, h.y, 1f, 8, false);
          if (rf != null && rf[2] > bestScore) { bestScore = rf[2]; bestX = Math.round(rf[0]); bestY = Math.round(rf[1]); }
          if (pick == null && rf != null) pick = h;
        }
        int dx = bestX < 0 ? 9999 : Math.abs(bestX - bx);
        int dy = bestY < 0 ? 9999 : Math.abs(bestY - by);
        boolean pass = bestX >= 0 && dx <= 2 && dy <= 2 && bestScore >= thresh;
        String js = "{\"pass\":" + (pass ? 1 : 0) + ",\"truth\":[" + bx + "," + by + "],\"found\":["
            + bestX + "," + bestY + "],\"d\":[" + (bestX < 0 ? -1 : bestX - bx) + "," + (bestY < 0 ? -1 : bestY - by)
            + "],\"score\":" + String.format(java.util.Locale.US, "%.3f", bestScore)
            + ",\"coarse\":" + nCoarse + ",\"thresh\":" + thresh
            + ",\"ms\":" + (System.currentTimeMillis() - m0) + ",\"matching\":" + ms[0] + "}";
        try { sb.recycle(); cut.recycle(); } catch (Throwable t) {}
        w.write((pass ? "OK " : "FAIL ") + js);
        return pass;
      }

      if ("tplbatch".equals(op)) {
        String spec = b.getString("spec");
        if (spec == null || spec.trim().isEmpty()) { w.write("ERR: tplbatch need spec"); return false; }
        Bitmap sbf = shotBitmap();
        if (sbf == null) { w.write("ERR: screenshot failed"); return false; }
        File td = new File(getFilesDir(), "tpl"); td.mkdirs();
        StringBuilder jb = new StringBuilder("OK {\"pkg\":\"" + pkgOf() + "\",\"screen\":\"" + sbf.getWidth() + "x" + sbf.getHeight() + "\",\"tpl\":[");
        int nn = 0;
        String[] sps = spec.split("\\|");
        for (int si = 0; si < sps.length; si++) {
          String sp = sps[si].trim();
          if (sp.isEmpty()) continue;
          int c1 = sp.indexOf(':');
          if (c1 <= 0) continue;
          String nm = sp.substring(0, c1).replaceAll("[^A-Za-z0-9_.-]", "_");
          String[] cc = sp.substring(c1 + 1).split(",");
          if (cc.length < 4) continue;
          int rx, ry, rw, rh;
          try {
            rx = Integer.parseInt(cc[0].trim()); ry = Integer.parseInt(cc[1].trim());
            rw = Integer.parseInt(cc[2].trim()); rh = Integer.parseInt(cc[3].trim());
          } catch (Throwable t) { continue; }
          int cx0 = Math.max(0, rx), cy0 = Math.max(0, ry);
          int cw0 = Math.min(sbf.getWidth() - cx0, rw), ch0 = Math.min(sbf.getHeight() - cy0, rh);
          if (cw0 <= 0 || ch0 <= 0) continue;
          try {
            Bitmap cut = Bitmap.createBitmap(sbf, cx0, cy0, cw0, ch0);
            File outf = new File(td, nm.endsWith(".png") ? nm : nm + ".png");
            FileOutputStream fos = null;
            try { fos = new FileOutputStream(outf); cut.compress(Bitmap.CompressFormat.PNG, 100, fos); }
            finally { if (fos != null) try { fos.close(); } catch (Throwable t9) {} }
            long sum = 0, sum2 = 0; int cnt = 0;
            int stp = Math.max(1, Math.min(cw0, ch0) / 40);
            for (int yy = 0; yy < ch0; yy += stp) for (int xx = 0; xx < cw0; xx += stp) {
              int px = cut.getPixel(xx, yy);
              int g = ((px >> 16 & 255) * 30 + (px >> 8 & 255) * 59 + (px & 255) * 11) / 100;
              sum += g; sum2 += (long) g * g; cnt++;
            }
            double mn = cnt > 0 ? (double) sum / cnt : 0;
            double va = cnt > 1 ? ((double) sum2 / cnt - mn * mn) : 0;
            double sd = va > 0 ? Math.sqrt(va) : 0;
            if (nn++ > 0) jb.append(',');
            jb.append("{\"n\":\"").append(nm).append("\",\"b\":[").append(cx0).append(',').append(cy0)
              .append(',').append(cx0 + cw0).append(',').append(cy0 + ch0).append("],\"mean\":")
              .append(String.format(java.util.Locale.US, "%.1f", mn))
              .append(",\"std\":").append(String.format(java.util.Locale.US, "%.1f", sd)).append('}');
            cut.recycle();
          } catch (Throwable t) { }
        }
        jb.append("]}");
        w.write(jb.toString());
        return true;
      }
      // ---- v15.15 (报告17-6)：tplmeta 模板元数据（阈值/锚点随模板落盘 files/tpl/<name>.json）----
      if ("tplmeta".equals(op)) {
        String nm = b.getString("name", b.getString("tpl", ""));
        if (nm == null || nm.trim().isEmpty()) { w.write("ERR: name required"); return false; }
        nm = nm.trim();
        File mf = tplMetaFile(nm);
        JSONObject m = null;
        try { if (mf != null && mf.exists()) m = new JSONObject(readFile(mf)); } catch (Throwable t) {}
        if (m == null) m = new JSONObject();
        String action = b.getString("action", b.getString("mode", ""));
        if ("del".equals(action) || "delete".equals(action)) { boolean d = mf != null && mf.delete(); w.write(d ? "OK tplmeta deleted" : "NONE tplmeta"); return d; }
        String ts = b.getString("thresh");
        if (ts != null && !ts.trim().isEmpty()) {
          try { float tv = Float.parseFloat(ts.trim()); if (tv <= 0f || tv > 1f) { w.write("ERR: thresh out of (0,1]"); return false; }
            m.put("thresh", Math.round(tv * 1000.0) / 1000.0); } catch (Throwable e) { w.write("ERR: bad thresh"); return false; }
        }
        String an = b.getString("anchor");
        if (an != null && !an.trim().isEmpty()) {
          String av = an.trim();
          if (!av.matches("c|tl|tr|bl|br|[0-9.]+,[0-9.]+")) { w.write("ERR: bad anchor (c|tl|tr|bl|br|x,y)"); return false; }
          m.put("anchor", av);
        }
        String note = b.getString("note"); if (note != null) m.put("note", note);
        try {
          File pf = new File(new File(getFilesDir(), "tpl"), nm.endsWith(".png") ? nm : nm + ".png");
          if (pf.exists()) { android.graphics.Bitmap bm = android.graphics.BitmapFactory.decodeFile(pf.getAbsolutePath()); if (bm != null) { m.put("w", bm.getWidth()); m.put("h", bm.getHeight()); try { bm.recycle(); } catch (Throwable te) {} } }
        } catch (Throwable t) {}
        m.put("name", nm); m.put("ts", System.currentTimeMillis());
        atomic(mf, m.toString());
        w.write("OK " + m.toString());
        return true;
      }

      if ("tplsave".equals(op)) {
        String name = b.getString("name");
        if (name == null || name.trim().isEmpty()) name = "tpl" + System.currentTimeMillis();
        name = name.replaceAll("[^A-Za-z0-9_.-]", "_");
        Rect rg = parseRegion(b.getString("region"));
        if (rg == null) {
          int x = parseInt(b.getString("x"), -1), y = parseInt(b.getString("y"), -1);
          int ww = parseInt(b.getString("w"), -1), hh = parseInt(b.getString("h"), -1);
          if (x >= 0 && y >= 0 && ww > 0 && hh > 0) rg = new Rect(x, y, x + ww, y + hh);
        }
        if (rg == null) {
          String fq = b.getString("find");
          if (fq != null && !fq.trim().isEmpty()) {
            try {
              List<AccessibilityNodeInfo> ns = matches(fq.trim(), b.getString("desc"), b.getString("id"), false);
              // 选"最小且非空"的可见节点，避开巨大的容器节点
              Rect bestR = null;
              for (AccessibilityNodeInfo nn : ns) {
                Rect nb = new Rect(); nn.getBoundsInScreen(nb);
                if (nb.isEmpty()) continue;
                if (!nn.isVisibleToUser()) continue;
                if (bestR == null || (long) nb.width() * nb.height() < (long) bestR.width() * bestR.height()) bestR = new Rect(nb);
              }
              if (bestR != null) rg = bestR;
            } catch (Throwable t) {}
          }
        }
        if (rg == null) { w.write("ERR: tplsave need region/x,y,w,h/find"); return false; }
        Bitmap sb = shotBitmap();
        if (sb == null) { w.write("ERR: screenshot failed"); return false; }
        Bitmap cut = null;
        FileOutputStream fos = null;
        try {
          int cx = Math.max(0, rg.left), cy = Math.max(0, rg.top);
          int cw = Math.min(sb.getWidth() - cx, rg.width()), ch = Math.min(sb.getHeight() - cy, rg.height());
          if (cw <= 0 || ch <= 0) { w.write("ERR: bad region"); return false; }
          cut = Bitmap.createBitmap(sb, cx, cy, cw, ch);
          if (cut == null) { w.write("ERR: cut null"); return false; }
          File d = new File(getFilesDir(), "tpl"); d.mkdirs();
          File out = new File(d, name.endsWith(".png") ? name : name + ".png");
          fos = new FileOutputStream(out);
          cut.compress(Bitmap.CompressFormat.PNG, 100, fos);
          String mts = b.getString("thresh"), man = b.getString("anchor");
          if ((mts != null && !mts.trim().isEmpty()) || (man != null && !man.trim().isEmpty())) {
            try { JSONObject mo = new JSONObject(); mo.put("name", name);
              if (mts != null && !mts.trim().isEmpty()) mo.put("thresh", Math.round(Float.parseFloat(mts.trim()) * 1000.0) / 1000.0);
              if (man != null && !man.trim().isEmpty()) mo.put("anchor", man.trim());
              mo.put("w", cw); mo.put("h", ch); mo.put("ts", System.currentTimeMillis());
              atomic(tplMetaFile(name), mo.toString()); } catch (Throwable t) {}
          }
          w.write("OK {\"tpl\":\"" + out.getAbsolutePath() + "\",\"w\":" + cw + ",\"h\":" + ch
                  + ",\"ms\":" + (System.currentTimeMillis() - t0) + "}");
          return true;
        } finally {
          if (fos != null) try { fos.close(); } catch (Throwable t9) {}
          if (cut != null && cut != sb) try { cut.recycle(); } catch (Throwable t9) {}
          try { sb.recycle(); } catch (Throwable t9) {}
        }
      }

      // ---- viswait：等待模板出现 / 消失 ----
      if ("viswait".equals(op)) {
        boolean wantGone = "1".equals(b.getString("gone")) || "true".equals(b.getString("gone"));
        int toMs = parseInt(b.getString("timeout"), 3000);
        long end = System.currentTimeMillis() + Math.max(200, toMs);
        int interval = clamp(parseInt(b.getString("interval"), 300), 80, 3000);
        int tries = 0;
        int needC = clamp(parseInt(b.getString("confirm"), 1), 1, 6);
        int streak = 0;
        String lastVia = "ssd";
        float lastScore = 0f;
        while (System.currentTimeMillis() < end) {
          if (intr(w)) return false;
          tries++;
          VisR r = visLocate(b, 1);
          lastScore = r.bestScore;
          lastVia = r.via;
          boolean found = r.hits != null && !r.hits.isEmpty();
          boolean okNow = wantGone ? !found : found;
          streak = okNow ? streak + 1 : 0;
          if (streak >= needC) {
            w.write("OK {\"found\":" + (found ? 1 : 0) + ",\"gone\":" + (wantGone ? 1 : 0)
                    + ",\"tries\":" + tries + ",\"score\":" + String.format(java.util.Locale.US, "%.3f", lastScore)
                    + ",\"confirm\":" + needC + ",\"frames\":" + streak + ",\"via\":\"" + lastVia + "\""
                    + ",\"ms\":" + (System.currentTimeMillis() - t0) + "}");
            return true;
          }
          sleepQ(interval);
        }
        w.write("ERR: viswait timeout " + toMs + "ms tries=" + tries
                + " last=" + String.format(java.util.Locale.US, "%.3f", lastScore));
        return false;
      }

      // ---- visloop：滚动中查找（盲 App 找列表里的某一行）----
      if ("visloop".equals(op)) {
        int rounds = clamp(parseInt(b.getString("max"), 5), 1, 20);
        int needC = clamp(parseInt(b.getString("confirm"), 1), 1, 5);
        int intervalC = clamp(parseInt(b.getString("interval"), 120), 40, 1000);
        String dir = b.getString("dir");
        if (dir == null) dir = "down";
        StringBuilder sb = new StringBuilder("OK {\"rounds\":[");
        for (int rd = 0; rd < rounds; rd++) {
          if (intr(w)) return false;
          VisR r = visLocate(b, 1);
          VisionMatch.Hit h = null;
          int frames = 0;
          String viaL = r.via;
          if (r.hits != null && !r.hits.isEmpty()) {
            h = r.hits.get(0); frames = 1;
            if (needC > 1) {
              while (frames < needC) {
                try { Thread.sleep(intervalC); } catch (Throwable t) {}
                VisR rc = visLocate(b, 1);
                if (rc.hits != null && !rc.hits.isEmpty() && rc.hits.get(0).score >= Math.max(0.05f, r.thresh * 0.92f)) {
                  h = rc.hits.get(0); frames++;
                } else { frames = 0; break; }
              }
            }
          }
          if (h != null && frames >= needC) {
            sb.append(rd > 0 ? "," : "").append("{\"r\":").append(rd)
              .append(",\"hit\":1,\"c\":[").append(Math.round(h.subX > 0 ? h.subX : h.x + h.w / 2))
              .append(',').append(Math.round(h.subY > 0 ? h.subY : h.y + h.h / 2)).append(']')
              .append(",\"score\":").append(String.format(java.util.Locale.US, "%.3f", h.score))
              .append(",\"frames\":").append(frames).append(",\"via\":\"").append(viaL).append('"');
            if ("1".equals(b.getString("click")) || "visclick".equals(b.getString("and"))) {
              int vcx = Math.round(h.subX > 0 ? h.subX : h.x + h.w / 2);
              int vcy = Math.round(h.subY > 0 ? h.subY : h.y + h.h / 2);
              String gwl = guardAt(vcx, vcy);
              if (gwl != null) { sb.append(",\"blocked\":\"").append(jesc(gwl)).append("\",\"clicked\":0"); }
              else { boolean ok = tapAt(vcx, vcy, 60); sb.append(",\"clicked\":").append(ok ? 1 : 0); }
            }
            sb.append('}');
            sb.append("],\"found\":1,\"ms\":").append(System.currentTimeMillis() - t0).append('}');
            w.write(sb.toString());
            return true;
          }
          sb.append(rd > 0 ? "," : "").append("{\"r\":").append(rd).append(",\"hit\":0,\"score\":")
            .append(String.format(java.util.Locale.US, "%.3f", r.bestScore)).append('}');
          // 滑一屏
          Rect sbr = screenBounds();
          int cxp = sbr.width() / 2, cyp = sbr.height() / 2;
          boolean up = "up".equals(dir);
          boolean sw = swipe(cxp, up ? sbr.height() / 3 : sbr.height() * 2 / 3,
                               cxp, up ? sbr.height() * 2 / 3 : sbr.height() / 3, 260);
          if (!sw) break;
          try { Thread.sleep(420); } catch (Throwable t) {}
        }
        sb.append("],\"found\":0,\"ms\":").append(System.currentTimeMillis() - t0).append('}');
        w.write(sb.toString());
        return false;
      }

      // ---- tplcheck：模板体检，揪出纯色/整页这类会导致误报的废模板 ----
      if ("tplcheck".equals(op)) {
        File tdir = new File(getFilesDir(), "tpl");
        File[] fl = tdir.listFiles();
        StringBuilder jb3 = new StringBuilder("OK {\"dir\":\"" + tdir.getAbsolutePath() + "\",\"items\":[");
        int tot3 = 0, bad3 = 0;
        if (fl != null) {
          java.util.Arrays.sort(fl, new java.util.Comparator<File>() {
            public int compare(File a, File b) { return a.getName().compareTo(b.getName()); }
          });
          for (File f3 : fl) {
            if (!f3.getName().toLowerCase().endsWith(".png")) continue;
            Bitmap bm3 = null;
            try { bm3 = android.graphics.BitmapFactory.decodeFile(f3.getAbsolutePath()); } catch (Throwable t) {}
            if (bm3 == null) continue;
            int w3 = bm3.getWidth(), h3 = bm3.getHeight();
            double sd3 = 0;
            double tex3 = 0;
            try {
              int[] g3 = VisionMatch.gray(bm3, w3, h3);
              long s3 = 0, q3 = 0;
              for (int v : g3) { s3 += v; q3 += (long) v * v; }
              double m3 = (double) s3 / Math.max(1, g3.length);
              sd3 = Math.sqrt(Math.max(0, (double) q3 / Math.max(1, g3.length) - m3 * m3));
              int edgeN = 0, totP = 0;
              for (int yy3 = 1; yy3 < h3 - 1; yy3++) {
                int rw3 = yy3 * w3;
                for (int xx3 = 1; xx3 < w3 - 1; xx3++) {
                  int ii3 = rw3 + xx3;
                  int gx3 = Math.abs(g3[ii3 + 1] - g3[ii3 - 1]);
                  int gy3 = Math.abs(g3[ii3 + w3] - g3[ii3 - w3]);
                  if (gx3 + gy3 > 70) edgeN++;
                  totP++;
                }
              }
              tex3 = totP > 0 ? (100.0 * edgeN / totP) : 0;
            } catch (Throwable t) {}
            String verdict = "ok";
            if (sd3 < 6.0) verdict = "flat";                 // 纯色：没有判别力，必然到处误命中
            else if (w3 * h3 > 300 * 400) verdict = "huge";   // 整页级：特征太多，容易在别处找到相似块
            else if (w3 < 24 || h3 < 24) verdict = "tiny";    // 太小：低分辨率下会被糊掉
            if (!"ok".equals(verdict)) bad3++;
            tot3++;
            if (tot3 > 1) jb3.append(',');
            jb3.append("{\"n\":\"").append(f3.getName().replace(".png", ""))
               .append("\",\"w\":").append(w3).append(",\"h\":").append(h3)
               .append(",\"std\":").append(String.format(java.util.Locale.US, "%.1f", sd3))
               .append(",\"tex\":").append(String.format(java.util.Locale.US, "%.2f", tex3))
               .append(",\"kb\":").append(f3.length() / 1024)
               .append(",\"v\":\"").append(verdict).append("\"}");
            try { bm3.recycle(); } catch (Throwable t) {}
          }
        }
        jb3.append("],\"total\":").append(tot3).append(",\"bad\":").append(bad3).append('}');
        w.write(jb3.toString());
        return true;
      }

      // ---- vismap：一帧批量匹配多个模板，回答"现在在哪个页面" ----
      if ("vismap".equals(op)) {
        String tpls2 = b.getString("tpl");
        if (tpls2 == null || tpls2.trim().isEmpty()) { w.write("ERR: vismap need tpl"); return false; }
        Bitmap sb2 = shotBitmap();
        if (sb2 == null) { w.write("ERR: screenshot failed"); return false; }
        int sw2 = sb2.getWidth(), sh2 = sb2.getHeight();
        float th2 = 0.90f;
        try { String t2 = b.getString("thresh"); if (t2 != null) th2 = Float.parseFloat(t2); } catch (Throwable t) {}
        int ww2 = parseInt(b.getString("workw"), 420);
        boolean eg2 = "1".equals(b.getString("edge"));
        int m2 = "1".equals(b.getString("orient")) ? 2 : (eg2 ? 1 : 0);
        boolean zc2 = "1".equals(b.getString("zncc"));
        Rect rg2 = parseRegion(b.getString("region"));
        int foundN = 0;
        StringBuilder jb2 = new StringBuilder("OK {\"screen\":\"" + sw2 + "x" + sh2 + "\",\"thresh\":" + th2 + ",\"items\":[");
        String[] ar2 = tpls2.split("\\|");
        if (ar2.length > 24) { try { sb2.recycle(); } catch (Throwable t) {} w.write("ERR: vismap max 24 templates"); return false; }
        int put2 = 0;
        for (int i2 = 0; i2 < ar2.length; i2++) {
          String one2 = ar2[i2].trim();
          if (one2.isEmpty()) continue;
          String nm2 = one2;
          int sl2 = one2.lastIndexOf('/');
          if (sl2 >= 0) nm2 = one2.substring(sl2 + 1);
          if (nm2.endsWith(".png")) nm2 = nm2.substring(0, nm2.length() - 4);
          Bitmap tp2 = loadTplOne(one2);
          if (put2++ > 0) jb2.append(',');
          if (tp2 == null) { jb2.append("{\"n\":\"").append(nm2).append("\",\"found\":0,\"err\":\"no tpl\"}"); continue; }
          float[] bs2 = new float[1]; long[] ms2 = new long[1];
          boolean auto2 = "1".equals(b.getString("auto")) || "true".equals(b.getString("auto"));
          String via2 = m2 == 2 ? (zc2 ? "orient+zncc" : "orient") : (m2 == 1 ? "edge" : "ssd");
          int up2 = 0;
          float bsc2 = 0f; int bcx2 = -1, bcy2 = -1; int bb0 = 0, bb1 = 0;
          boolean ok2 = false;
          int attMax = (auto2 && m2 == 0) ? 3 : 1;
          for (int att = 0; att < attMax && !ok2; att++) {
            int mUse = att == 0 ? m2 : 2;
            boolean zUse = att == 0 ? zc2 : (att == 2);
            if (att == 1) via2 = "orient";
            else if (att == 2) via2 = "orient+zncc";
            up2 = 0;
            List<VisionMatch.Hit> hs2 = VisionMatch.searchMultiScaleM(sb2, tp2, new float[] { 1f }, Math.min(th2, 0.70f), false, 5, rg2, ww2, mUse, bs2, ms2);
            if (hs2.isEmpty()) {
              int nd2 = Math.min(sw2, Math.max(ww2 * 2, tp2.getWidth() * 8));
              if (nd2 > ww2) { hs2 = VisionMatch.searchMultiScaleM(sb2, tp2, new float[] { 1f }, Math.min(th2, 0.70f), false, 5, rg2, nd2, mUse, bs2, ms2); if (!hs2.isEmpty()) up2 = 1; }
            }
            bsc2 = 0f; bcx2 = -1; bcy2 = -1; bb0 = 0; bb1 = 0;
            int lim2 = Math.min(3, hs2.size());
            for (int k2 = 0; k2 < lim2; k2++) {
              VisionMatch.Hit h2 = hs2.get(k2);
              float[] rf2 = VisionMatch.refine(sb2, tp2, h2.x, h2.y, 1f, 8, mUse == 1, zUse);
              float sc2 = rf2 != null ? rf2[2] : h2.score;
              int cx2 = Math.round(rf2 != null ? rf2[0] + h2.w / 2f : h2.x + h2.w / 2);
              int cy2 = Math.round(rf2 != null ? rf2[1] + h2.h / 2f : h2.y + h2.h / 2);
              if (sc2 > bsc2) { bsc2 = sc2; bcx2 = cx2; bcy2 = cy2; bb0 = Math.round(rf2 != null ? rf2[0] : h2.x); bb1 = Math.round(rf2 != null ? rf2[1] : h2.y); }
            }
            ok2 = bsc2 >= th2 && bcx2 >= 0;
          }
          if (ok2) foundN++;
          jb2.append("{\"n\":\"").append(nm2).append("\",\"found\":").append(ok2 ? 1 : 0)
            .append(",\"c\":[").append(bcx2).append(',').append(bcy2).append("],\"b\":[")
            .append(bb0).append(',').append(bb1).append(',').append(bb0 + tp2.getWidth()).append(',').append(bb1 + tp2.getHeight()).append(']')
            .append(",\"score\":").append(String.format(java.util.Locale.US, "%.3f", bsc2))
            .append(",\"up\":").append(up2).append(",\"via\":\"").append(via2).append("\"}");
          recycleIfNotCached(tp2);
        }
        jb2.append("],\"hit\":").append(foundN).append(",\"ms\":").append(System.currentTimeMillis() - t0).append('}');
        try { sb2.recycle(); } catch (Throwable t) {}
        w.write(jb2.toString());
        return true;
      }

      // ---- visfind / visclick ----
      VisR vr = visLocate(b, 1);
      if (vr.err != null) { w.write(vr.err); return false; }
      List<VisionMatch.Hit> hits = vr.hits;
      int sw = vr.screenW, sh = vr.screenH;
      StringBuilder sj = new StringBuilder();
      float[] ancF = new float[] { 0.5f, 0.5f };
      try { String mr0 = tplMetaRaw(b.getString("tpl")); if (mr0 != null) { JSONObject mo0 = new JSONObject(mr0); if (mo0.has("anchor")) ancF = anchorFrac(mo0.optString("anchor", "c")); } } catch (Throwable t) {}
      sj.append("OK {\"hit\":").append(hits.isEmpty() ? 0 : 1)
        .append(",\"n\":").append(hits.size())
        .append(",\"thresh\":").append(vr.thresh)
        .append(",\"scale\":").append(vr.bestScale)
        .append(",\"edge\":").append(vr.edge ? 1 : 0)
        .append(",\"orient\":").append(vr.orient ? 1 : 0)
        .append(",\"zncc\":").append(vr.zncc ? 1 : 0)
        .append(",\"via\":\"").append(vr.via).append("\",\"tries\":").append(vr.tries)
        .append(",\"screen\":\"").append(sw).append('x').append(sh).append('"')
        .append(",\"ms\":").append(System.currentTimeMillis() - t0)
        .append(",\"matching\":").append(vr.matchMs)
        .append(",\"refined\":").append(vr.refined ? 1 : 0)
        .append(",\"retry\":").append(vr.retried)
        .append(",\"jitter\":").append(vr.jitter).append(",\"ssim\":").append(String.format(java.util.Locale.US, "%.4f", vr.ssim)).append(",\"rounds\":").append(vr.rounds).append(",\"hotmiss\":").append(vr.hotMiss)
        .append(",\"amb\":").append(vr.amb)
        .append(",\"margin\":").append(String.format(java.util.Locale.US, "%.3f", vr.margin))
        .append(",\"margin2\":").append(String.format(java.util.Locale.US, "%.3f", vr.marginPost))
        .append(",\"amb2\":").append(vr.ambPost);
      if (vr.rot == 2) {
        sj.append(",\"rot\":2")
          .append(",\"angle\":").append(String.format(java.util.Locale.US, "%.1f", vr.angle))
          .append(",\"ringms\":").append(vr.ringMs);
      }
      if ("orb".equals(vr.via)) {
        sj.append(",\"orbin\":").append(vr.orbInliers).append(",\"orbm\":").append(vr.orbMatches);
      }
      sj.append(",\"boxes\":[");
      for (int i = 0; i < hits.size(); i++) {
        VisionMatch.Hit h = hits.get(i);
        if (i > 0) sj.append(',');
        int cx = h.subX > 0 ? Math.round(h.subX) : h.x + h.w / 2;
        int cy = h.subY > 0 ? Math.round(h.subY) : h.y + h.h / 2;
        sj.append("{\"i\":").append(i).append(",\"idx\":").append(i).append(",\"b\":[").append(h.x).append(',').append(h.y).append(',')
          .append(h.x + h.w).append(',').append(h.y + h.h).append(']')
          .append(",\"c\":[").append(cx).append(',').append(cy).append(']')
          .append(",\"cn\":[").append(Math.round(cx * 1000f / Math.max(1, sw))).append(',').append(Math.round(cy * 1000f / Math.max(1, sh))).append(']')
          .append(",\"anchor\":[").append(h.x + Math.round(h.w * ancF[0])).append(',').append(h.y + Math.round(h.h * ancF[1])).append(']')
          .append(",\"score\":").append(String.format(java.util.Locale.US, "%.3f", h.score));
        if (h.subX > 0) sj.append(",\"sub\":[").append(String.format(java.util.Locale.US, "%.1f", h.subX))
          .append(',').append(String.format(java.util.Locale.US, "%.1f", h.subY)).append(']');
        sj.append('}');
      }
      sj.append("]}");

      if (!"visclick".equals(op)) { w.write(sj.toString()); return true; }
      if (hits.isEmpty()) { w.write("ERR: no match (visclick)"); return false; }

      int ix = clamp(parseInt(b.getString("index"), 0), 0, hits.size() - 1);
      VisionMatch.Hit h = hits.get(ix);
      // 安全落点：默认精确取命中中心（可内缩，避开边缘），按需抖动
      int inset = clamp(parseInt(b.getString("inset"), 0), 0, 40);
      int cx = h.subX > 0 ? Math.round(h.subX) : h.x + h.w / 2;
      int cy = h.subY > 0 ? Math.round(h.subY) : h.y + h.h / 2;
      // v15.15 (报告17-6)：模板 meta 指定锚点非中心时按锚点相对位置点击
      if (!"c".equals(b.getString("anchor", ""))) { float[] af2 = anchorFrac(b.getString("anchor")); cx = h.x + Math.round(h.w * af2[0]); cy = h.y + Math.round(h.h * af2[1]); }
      else if (ancF[0] != 0.5f || ancF[1] != 0.5f) { cx = h.x + Math.round(h.w * ancF[0]); cy = h.y + Math.round(h.h * ancF[1]); }
      if (inset > 0) {
        int dx = cx - (h.x + h.w / 2), dy = cy - (h.y + h.h / 2);
        cx += dx > 0 ? -inset : (dx < 0 ? inset : 0);
        cy += dy > 0 ? -inset : (dy < 0 ? inset : 0);
      }
      int jt = clamp(parseInt(b.getString("jit"), 0), 0, 20);   // 默认 0：视觉点击要精准，不抖
      if (jt > 0) { cx += jit(jt); cy += jit(jt); }
      // 屏幕边界保护
      Rect sbr = screenBounds();
      cx = clamp(cx, 2, Math.max(3, sbr.width() - 3));
      cy = clamp(cy, 2, Math.max(3, sbr.height() - 3));
      String gw = guardAt(cx, cy);
      if (gw != null) { w.write("BLOCK guard-at " + gw); return false; }
      boolean verify = !"0".equals(b.getString("verify"));
      String sig0 = verify ? vr.sig0 : null;
      boolean ok = tapAt(cx, cy, durOf(b));
      if (ok) settleUi(settleBudget);
      int changed = -1;
      double dvis = -1;
      if (verify) {
        try { Thread.sleep(240); } catch (Throwable t) {}
        Bitmap sb9 = shotBitmap();
        if (sb9 != null) {
          String sig1 = pageSig(sb9, 16, 24);
          try { sb9.recycle(); } catch (Throwable t) {}
          if (sig0 != null && sig1 != null) {
            dvis = sigDist(sig0, sig1);
            // 阈值 0.025：时钟跳秒、电量图标这类微变化不算"页面变了"
            changed = dvis > 0.025 ? 1 : 0;
          }
        }
      }
      sj.insert(0, "{\"clicked\":[" + cx + "," + cy + "],\"changed\":" + changed + ",\"ok\":" + (ok ? 1 : 0) + ",\"body\":");
      w.write(sj.toString() + "}");
      return ok;
    } catch (Throwable t) {
      try { w.write("ERR: vision " + t.getClass().getSimpleName() + " " + t.getMessage()); } catch (Throwable t2) {}
      return false;
    }
  }

  /** 视觉定位一次（多模板 / 多尺度 / 可选精修） */
  private static final class VisR {
    List<VisionMatch.Hit> hits;
    /** v15.12 (R04)：精修后但低于阈值的低分候选，供第三级 ZNCC 复判复用（不再全图重扫） */
    List<VisionMatch.Hit> low;
    String err;
    int screenW, screenH;
    float thresh = 0.8f;
    float bestScale = 1f;
    boolean edge, refined, orient, zncc;
    long matchMs;
    float bestScore;
    int amb;
    float margin;
    int retried;
    int jitter = -1;
    double ssim = -1;
    int rounds;
    String sig0;
    int hotMiss;
    String via = "ssd";
    int tries = 1;
    float marginPost;
    int ambPost;
    // v15.19-vision：环投影粗筛（rot=2）专用，默认 rot=0 不参与，旧路径逐字段不变
    int rot;            // 0=未启用（默认），2=环投影粗筛
    float angle = -1f;  // 环移估计旋转角（度，顺时针），-1=无估计
    long ringMs;        // 环投影粗筛耗时
    // v15.20-flow：ORB 第四档（fb=orb）审计字段，默认 0，仅 via=orb 时尾部追加
    int orbInliers;
    int orbMatches;
  }

  /** v15.1: 视觉定位入口；auto=1 时未命中自动按 SSD → orient → orient+zncc 三级回退（via/tries 记录命中级别）
   *  v15.7-perf3：auto 三级共用同一帧 Bitmap（frame 持有者），回退级不再各自截图/rematch；空手路径 6 帧→≤2 帧 */
  /**
   * v15.20-flow：视觉定位外壳。先跑现有 SSD→orient→zncc（及 rot=2 环投影）核心；
   * 仅当显式 fb=orb 且核心未命中（树/模板/环投影都失败）时，才触发 ORB 第四档兜底，
   * 默认路径完全不进入 orb，零额外开销。orb 自身 fail-closed，找不到就回退原结果。
   */
  private VisR visLocate(Bundle b, int maxN) {
    // force=1 且 fb=orb：直接跑 ORB（探针/隔离验证用，显式参数，默认路径不触发）
    if ("orb".equals(b.getString("fb")) && "1".equals(b.getString("force"))) {
      VisR fo = orbLocate(b);
      if (fo != null) return fo;
    }
    VisR r = visLocateCore(b, maxN);
    if ("orb".equals(b.getString("fb")) && (r == null || r.hits == null || r.hits.isEmpty())) {
      VisR o = orbLocate(b);
      if (o != null) return o;
    }
    return r;
  }

  private VisR visLocateCore(Bundle b, int maxN) {
    boolean auto = "1".equals(b.getString("auto")) || "true".equals(b.getString("auto"));
    // v15.19-vision：rot=2 走环投影粗筛独立通道（自带截图并在 finally 回收），不进入 SSD/orient/zncc 三级回退
    if ("2".equals(b.getString("rot"))) {
      drainTplGrave();
      Bitmap rbmp = shotBitmap();
      try {
        if (rbmp == null) { VisR e = new VisR(); e.err = "ERR: screenshot failed"; return e; }
        return ringLocate(b, rbmp);
      } finally {
        if (rbmp != null) { try { rbmp.recycle(); } catch (Throwable t) {} }
      }
    }
    drainTplGrave();
    Bitmap[] frame = new Bitmap[1];
    if (auto) frame[0] = shotBitmap();
    try {
      VisR r = visLocateMode(b, maxN, -1, frame, true);
      r.via = r.orient ? (r.zncc ? "orient+zncc" : "orient") : (r.edge ? "edge" : "ssd");
      if (!auto || r.err != null || (r.hits != null && !r.hits.isEmpty())) return r;
      if (r.orient || r.edge) return r;
      if (frame[0] == null) frame[0] = shotBitmap();
      long msAcc = r.matchMs;
      // 回退级共用第 0 级已校验过的帧（第 0 级内部已做过 rematch 帧差判定），不再重复 sleep 380 + 截图
      VisR r2 = visLocateMode(b, maxN, 2, frame, false);
      r2.matchMs += msAcc; r2.tries = 2; r2.via = "orient";
      if (r2.err != null) { r.err = r2.err; r.tries = 2; return r; }
      if (r2.hits != null && !r2.hits.isEmpty()) return r2;
      long msAcc2 = r2.matchMs;
      // v15.12 (R04)：第三级改「候选 ZNCC 复判」——对第 2 级低分候选直接 ZNCC 精判，命中即回；仍未命中且 znccfull!=0 才兜底全图重扫
      VisR r3 = null;
      if (r2.low != null && !r2.low.isEmpty()) r3 = znccRejudge(b, frame, r2);
      if (r3 != null && r3.err == null && r3.hits != null && !r3.hits.isEmpty()) {
        r3.matchMs += msAcc2; r3.tries = 3; r3.via = "orient+zncc(rejudge)";
        return r3;
      }
      boolean znccFull = !"0".equals(b.getString("znccfull"));
      if (znccFull) {
        VisR rf = visLocateMode(b, maxN, 3, frame, false);
        rf.matchMs += msAcc2 + (r3 != null ? r3.matchMs : 0); rf.tries = 3; rf.via = "orient+zncc";
        if (rf.err == null && rf.hits != null && !rf.hits.isEmpty()) return rf;
        if (r3 != null && r3.err == null) { r3.matchMs = msAcc2 + rf.matchMs; r3.tries = 3; r3.via = "orient+zncc(rejudge0)"; return r3; }
        if (rf.err != null) return r2;
        return rf;
      }
      if (r3 != null) {
        if (r3.err != null) { r2.via = "orient+rejerr:" + r3.err; return r2; }
        r3.matchMs += msAcc2; r3.tries = 3;
        r3.via = r3.hits != null && !r3.hits.isEmpty() ? "orient+zncc(rejudge)" : "orient+zncc(rejudge0)";
        return r3;
      }
      r2.via = "orient+low0";
      return r2;
    } finally {
      if (frame[0] != null) { try { frame[0].recycle(); } catch (Throwable t) {} frame[0] = null; }
    }
  }

  /** v15.19-vision：环投影粗筛 → 候选映射回原分辨率 → 复用 {@link VisionMatch#refine} 精修。
   *  不枚举旋转模板：环移只产出角度估计，像素精修仍用未旋转模板；大转角下精修分偏低属预期，angle 单独给出。 */
  private VisR ringLocate(Bundle b, Bitmap sb) {
    VisR r = new VisR();
    r.rot = 2;
    String tpls = b.getString("tpl");
    if (tpls == null || tpls.trim().isEmpty()) { r.err = "ERR: tpl not found (pass tpl=<path|name|b64:...>)"; return r; }
    Bitmap tplB = loadTplOne(tpls.split("\\|")[0].trim());
    if (tplB == null) { r.err = "ERR: tpl not found/unreadable -> " + tpls; return r; }
    // fail-closed：与 SSD 路径一致，纯色/近纯色模板无判别力，环投影也必须拒绝（否则任意空白区误命中）
    try {
      int[] gf = VisionMatch.gray(tplB, tplB.getWidth(), tplB.getHeight());
      long sf = 0, qf = 0;
      for (int v : gf) { sf += v; qf += (long) v * v; }
      double mf = (double) sf / Math.max(1, gf.length);
      double sdf = Math.sqrt(Math.max(0, (double) qf / Math.max(1, gf.length) - mf * mf));
      if (sdf < 6.0) {
        r.err = "ERR: template too flat (std=" + String.format(java.util.Locale.US, "%.1f", sdf) + "), 换一块有明显纹理的区域";
        recycleIfNotCached(tplB);
        return r;
      }
    } catch (Throwable tfl) {}
    r.thresh = 0.90f;
    String tsIn = b.getString("thresh");
    try { if (tsIn != null && !tsIn.trim().isEmpty()) r.thresh = Float.parseFloat(tsIn.trim()); } catch (Throwable t) {}
    long t0 = System.currentTimeMillis();
    int SW = sb.getWidth(), SH = sb.getHeight();
    r.screenW = SW; r.screenH = SH;
    // 环投影专用低工作分辨率（粗筛），默认 210 宽，可被 ringw 覆盖
    int cw = clamp(parseInt(b.getString("ringw"), 210), 96, 320);
    int chh = Math.max(1, SH * cw / SW);
    int[] imgG = VisionMatch.gray(sb, cw, chh);
    // 模板在粗分辨率下的基准尺寸与灰度
    int tw0 = Math.max(4, Math.round(tplB.getWidth() * (float) cw / SW));
    int th0 = Math.max(4, Math.round(tplB.getHeight() * (float) chh / SH));
    int[] tplG = VisionMatch.gray(tplB, tw0, th0);
    float[] scales = RingProj.defaultScales();
    String rsIn = b.getString("rscale");
    if (rsIn != null && !rsIn.trim().isEmpty()) scales = parseScales(rsIn);
    List<RingProj.Candidate> cs = RingProj.scan(imgG, cw, chh, tplG, tw0, th0, scales, RingProj.STEP, RingProj.TOPK);
    r.ringMs = System.currentTimeMillis() - t0;
    // 映射回原分辨率并逐候选精修（scale=1，未旋转模板）
    float fmap = (float) SW / cw;
    int radius = clamp(parseInt(b.getString("maxr"), 8), 1, 24);
    boolean zncc = "1".equals(b.getString("zncc")) || "true".equals(b.getString("zncc"));
    List<VisionMatch.Hit> hits = new ArrayList<VisionMatch.Hit>();
    float bestAngle = -1f, bestScore = -1f;
    for (RingProj.Candidate c : cs) {
      int sx = Math.round(c.x * fmap), sy = Math.round(c.y * fmap);
      float[] rf = null;
      try { rf = VisionMatch.refine(sb, tplB, sx, sy, 1f, radius, false, zncc); } catch (Throwable t) {}
      VisionMatch.Hit h;
      if (rf != null) {
        h = new VisionMatch.Hit(Math.round(rf[0]), Math.round(rf[1]), tplB.getWidth(), tplB.getHeight(), rf[2]);
        h.subX = rf[0] + tplB.getWidth() / 2f; h.subY = rf[1] + tplB.getHeight() / 2f;
      } else {
        h = new VisionMatch.Hit(sx, sy, tplB.getWidth(), tplB.getHeight(), c.score);
      }
      h.scale = c.scale;
      if (h.score > bestScore) { bestScore = h.score; bestAngle = c.angle; }
      hits.add(h);
    }
    for (int i = 0; i < hits.size(); i++)
      for (int j = i + 1; j < hits.size(); j++)
        if (hits.get(j).score > hits.get(i).score) { VisionMatch.Hit tmp = hits.get(i); hits.set(i, hits.get(j)); hits.set(j, tmp); }
    r.angle = bestAngle; // 即使全部低于阈值也保留最佳候选的角度估计
    r.via = "ring";
    r.tries = 1;
    r.bestScore = hits.isEmpty() ? 0f : hits.get(0).score;
    r.bestScale = hits.isEmpty() ? 1f : hits.get(0).scale;
    r.matchMs = System.currentTimeMillis() - t0;
    List<VisionMatch.Hit> keep = new ArrayList<VisionMatch.Hit>();
    for (VisionMatch.Hit h : hits) if (h.score >= r.thresh) keep.add(h);
    List<VisionMatch.Hit> ded = new ArrayList<VisionMatch.Hit>();
    for (VisionMatch.Hit h : keep) {
      boolean dup = false;
      for (VisionMatch.Hit k : ded) if (Math.abs(h.x - k.x) < h.w / 3 && Math.abs(h.y - k.y) < h.h / 3) { dup = true; break; }
      if (!dup) ded.add(h);
    }
    r.hits = ded;
    r.refined = true;
    r.margin = hits.size() > 1 ? hits.get(0).score - hits.get(1).score : r.bestScore;
    r.amb = (hits.size() > 1 && r.margin < 0.035f) ? 1 : 0;
    recycleIfNotCached(tplB);
    return r;
  }

  /** v15.12 (R04)：第三级 ZNCC 候选复判——复用第 2 级低分候选，只做 ZNCC 精修打分，不做全图 orient 扫描 */
  private VisR znccRejudge(Bundle b, Bitmap[] frame, VisR r2) {
    VisR out = new VisR();
    out.screenW = r2.screenW; out.screenH = r2.screenH; out.thresh = r2.thresh;
    out.orient = true; out.zncc = true; out.edge = false;
    out.jitter = r2.jitter; out.ssim = r2.ssim; out.rounds = r2.rounds; out.bestScale = r2.bestScale; out.sig0 = r2.sig0;
    out.low = r2.low;
    Bitmap sb = frame != null ? frame[0] : null;
    String tpls = b.getString("tpl");
    if (sb == null || tpls == null) { out.err = "ERR: zncc-rejudge no frame"; return out; }
    Bitmap tb = loadTplOne(tpls.split("\\|")[0].trim());
    if (tb == null) { out.err = "ERR: tpl unreadable"; return out; }
    long t0 = System.currentTimeMillis();
    int radius = clamp(parseInt(b.getString("maxr"), 8), 1, 24);
    List<VisionMatch.Hit> got = new ArrayList<VisionMatch.Hit>();
    int bestLow = 0;
    try {
      int n = Math.min(r2.low.size(), 12);
      for (int i = 0; i < n; i++) {
        VisionMatch.Hit h = r2.low.get(i);
        if (h.score > bestLow) bestLow = (int) (h.score * 1000);
        float[] rf = VisionMatch.refine(sb, tb, h.x, h.y, h.scale, radius, false, true);
        if (rf == null) continue;
        VisionMatch.Hit nh = new VisionMatch.Hit(Math.round(rf[0]), Math.round(rf[1]), h.w, h.h, rf[2]);
        nh.scale = h.scale;
        nh.subX = rf[0] + h.w / 2f; nh.subY = rf[1] + h.h / 2f;
        if (nh.score >= out.thresh) got.add(nh);
      }
    } catch (Throwable t) {}
    recycleIfNotCached(tb);
    out.matchMs = System.currentTimeMillis() - t0;
    out.refined = true;
    for (int i = 0; i < got.size(); i++)
      for (int j = i + 1; j < got.size(); j++)
        if (got.get(j).score > got.get(i).score) { VisionMatch.Hit tmp = got.get(i); got.set(i, got.get(j)); got.set(j, tmp); }
    List<VisionMatch.Hit> ded = new ArrayList<VisionMatch.Hit>();
    for (VisionMatch.Hit h : got) {
      boolean dup = false;
      for (VisionMatch.Hit k : ded) if (Math.abs(h.x - k.x) < h.w / 3 && Math.abs(h.y - k.y) < h.h / 3) { dup = true; break; }
      if (!dup) ded.add(h);
    }
    out.hits = ded;
    out.bestScore = ded.isEmpty() ? (r2.low.isEmpty() ? 0f : r2.low.get(0).score) : ded.get(0).score;
    out.marginPost = ded.size() > 1 ? ded.get(0).score - ded.get(1).score : out.bestScore;
    out.ambPost = (ded.size() > 1 && out.marginPost < Math.max(0.035f, 0.04f * ded.get(0).score)) ? 1 : 0;
    out.err = null;
    return out;
  }

  private VisR visLocateMode(Bundle b, int maxN, int forceMode) { return visLocateMode(b, maxN, forceMode, null, true); }

  private VisR visLocateMode(Bundle b, int maxN, int forceMode, Bitmap[] frame, boolean allowRematch) {
    VisR r = new VisR();
    String tpls = b.getString("tpl");
    if (tpls == null || tpls.trim().isEmpty()) { r.err = "ERR: tpl not found (pass tpl=<path|name|b64:...>)"; return r; }
    Bitmap sb = frame != null ? frame[0] : null;
    r.thresh = 0.90f;
    String tsIn = b.getString("thresh");
    try { if (tsIn != null && !tsIn.trim().isEmpty()) r.thresh = Float.parseFloat(tsIn.trim()); } catch (Throwable t) {}
    // v15.15 (报告17-6)：未显式传 thresh 时按模板自带 meta 阈值判定；旧模板无 meta 走 0.90 默认
    if (tsIn == null || tsIn.trim().isEmpty()) {
      try { String mr = tplMetaRaw(tpls); if (mr != null) { JSONObject mo = new JSONObject(mr); if (mo.has("thresh")) r.thresh = (float) mo.optDouble("thresh", (double) r.thresh); } } catch (Throwable t) {}
    }
    boolean autoW = b.getString("workw") == null;
    int workW = parseInt(b.getString("workw"), 420);
    if (workW < 120) workW = 120;
    boolean multi = "1".equals(b.getString("all")) || "true".equals(b.getString("all"));
    int mx = clamp(parseInt(b.getString("max"), 5), 1, 30);
    Rect rg = parseRegion(b.getString("region"));
    float[] scales = parseScales(b.getString("scale"));
    r.edge = "1".equals(b.getString("edge")) || "true".equals(b.getString("edge"));
    r.orient = "1".equals(b.getString("orient")) || "true".equals(b.getString("orient"));
    r.zncc = "1".equals(b.getString("zncc")) || "true".equals(b.getString("zncc"));
    if (r.orient) r.edge = false;
    if (forceMode == 2) { r.orient = true; r.zncc = false; r.edge = false; }
    else if (forceMode == 3) { r.orient = true; r.zncc = true; r.edge = false; }
    // 召回优先：单目标搜索时把粗匹配阈值压低、候选数放大，最终由"原分辨率精修"筛出真命。
    // 否则中小模板在 420px 工作分辨率下会掉到阈值以下（实测 140x110 模板直接召回失败）。
    boolean recall = !multi;
    float coarseThresh = recall ? Math.min(r.thresh, 0.70f) : r.thresh;
    int coarseMax = recall ? Math.max(5, mx) : mx;

    List<VisionMatch.Hit> all = new ArrayList<VisionMatch.Hit>();
    long matchMs = 0;
    int loaded = 0;
    float bestScale = 1f;
    Bitmap firstTpl = null;
    boolean rematch = allowRematch && !"0".equals(b.getString("rematch"));
    for (int round = 0; round <= 1; round++) {
      if (round == 0) {
        if (sb == null) {
          sb = shotBitmap();
          if (sb == null) { r.err = "ERR: screenshot failed"; return r; }
          if (frame != null) frame[0] = sb;
        }
      } else {
        if (!rematch) break;
        // AccessibilityService#takeScreenshot 有 333ms 频率限制，间隔不够会直接失败
        try { Thread.sleep(380); } catch (Throwable t) {}
        Bitmap nb = shotBitmap();
        if (nb == null) break;
        int df = frameDiff(sb, nb);
        r.jitter = df;
        r.ssim = frameSsim(sb, nb);
        // 帧差够小说明页面其实静止，空手就是真的没有，不再重跑
        if (df < 3) { try { nb.recycle(); } catch (Throwable t) {} break; }
        try { sb.recycle(); } catch (Throwable t) {}
        sb = nb;
        if (frame != null) frame[0] = nb;
        r.rounds = round;
        continue_round: {
          all = new ArrayList<VisionMatch.Hit>();
          matchMs = 0; loaded = 0; bestScale = 1f;
          recycleIfNotCached(firstTpl); firstTpl = null;
        }
      }
      r.screenW = sb.getWidth(); r.screenH = sb.getHeight();
    for (String one : tpls.split("\\|")) {
      Bitmap tplB = loadTplOne(one);
      if (tplB == null) continue;
      loaded++;
      if (firstTpl == null) firstTpl = tplB;
      // 纯色/近纯色模板没有判别力，直接拒绝（否则会到处 1.000 误命中）
      try {
        int[] g0 = VisionMatch.gray(tplB, tplB.getWidth(), tplB.getHeight());
        long s0 = 0, q0 = 0;
        for (int v : g0) { s0 += v; q0 += (long) v * v; }
        double m0 = (double) s0 / Math.max(1, g0.length);
        double sd0 = Math.sqrt(Math.max(0, (double) q0 / Math.max(1, g0.length) - m0 * m0));
        if (sd0 < 6.0) { r.err = "ERR: template too flat (std=" + String.format(java.util.Locale.US, "%.1f", sd0) + "), 换一块有明显纹理的区域";
          recycleIfNotCached(tplB != firstTpl ? tplB : null); recycleIfNotCached(firstTpl); firstTpl = null;
          if (frame == null && sb != null) { try { sb.recycle(); } catch (Throwable t) {} }
          return r; }
      } catch (Throwable t) {}
      float[] bs = new float[1];
      long[] ms = new long[1];
      // 热区优先：同一模板上次命中的位置附近先找一次，省掉大半张图的扫描
      Rect rgUse = rg;
      boolean hotApplied = false;
      if (rg == null && !multi && !"0".equals(b.getString("hot")) && tpls.indexOf('|') < 0) {
        int[] hb = null;
        synchronized (hotSpot) { hb = hotSpot.get(tpls.trim()); }
        if (hb != null && hb.length >= 5 && (System.currentTimeMillis() / 1000L - hb[4]) < HOTSPOT_TTL_S && hb[2] > 0 && hb[3] > 0) {
          int pad = Math.max(180, Math.max(hb[2], hb[3]) * 2);
          rgUse = new Rect(Math.max(0, hb[0] - pad), Math.max(0, hb[1] - pad),
                           Math.min(sb.getWidth(), hb[0] + hb[2] + pad),
                           Math.min(sb.getHeight(), hb[1] + hb[3] + pad));
          hotApplied = true;
        }
      }
      int vm = r.orient ? 2 : (r.edge ? 1 : 0);
      List<VisionMatch.Hit> hs = VisionMatch.searchMultiScaleM(sb, tplB, scales, coarseThresh, multi, coarseMax, rgUse, workW, vm, bs, ms);
      if (hs.isEmpty() && hotApplied) {
        // 热区没找到（可能页面滚动过），退回全图再搜一次
        hs = VisionMatch.searchMultiScaleM(sb, tplB, scales, coarseThresh, multi, coarseMax, rg, workW, vm, bs, ms);
        r.hotMiss = 1;
      }
      // 自动升档重试：细线条小模板在低工作分辨率下会丢细节（实测 100px 图标在 420px 下全丢），
      // 先快跑一次，空手再按模板尺寸把工作宽度提到 8 倍模板宽（上限原分辨率）。
      if (hs.isEmpty() && autoW) {
        int need = Math.min(sb.getWidth(), Math.max(workW * 2, tplB.getWidth() * 8));
        if (need > workW) {
          long[] ms2 = new long[1];
          hs = VisionMatch.searchMultiScaleM(sb, tplB, scales, coarseThresh, multi, coarseMax, rg, need, vm, bs, ms2);
          ms[0] += ms2[0];
          if (!hs.isEmpty()) r.retried = 1;
        }
      }
      matchMs += ms[0];
      if (!hs.isEmpty() && (all.isEmpty() || hs.get(0).score > all.get(0).score)) bestScale = bs[0];
      if (!hs.isEmpty() && tpls.indexOf('|') < 0) {
        VisionMatch.Hit h0 = hs.get(0);
        // v15.8-tap：仅强命中（coarse score ≥ 用户阈值）才更新热区，弱命中不再污染下次搜索窗口
        if (h0.score >= r.thresh) {
          synchronized (hotSpot) { hotSpot.put(tpls.trim(), new int[] { h0.x, h0.y, h0.w, h0.h, (int) (System.currentTimeMillis() / 1000L) }); }
        }
      }
      all.addAll(hs);
      recycleIfNotCached(tplB != firstTpl ? tplB : null);
    }
      boolean anyStrong = false;
      for (VisionMatch.Hit hh : all) if (hh.score >= r.thresh) { anyStrong = true; break; }
      if (anyStrong) break;
    }
    r.matchMs = matchMs;
    r.bestScale = bestScale;
    try { if (sb != null) r.sig0 = pageSig(sb, 16, 24); } catch (Throwable t) {}
    if (loaded == 0) { r.err = "ERR: tpl not found/unreadable -> " + tpls; recycleIfNotCached(firstTpl); if (frame == null && sb != null) { try { sb.recycle(); } catch (Throwable t) {} } return r; }
    // 歧义检测：最优与次优差距过小 → 可能误报（用户可看 amb 字段决定是否放弃）
    float s1 = 0, s2 = 0;
    for (VisionMatch.Hit h : all) {
      if (h.score > s1) { s2 = s1; s1 = h.score; }
      else if (h.score > s2) s2 = h.score;
    }
    r.amb = (all.size() > 1 && (s1 - s2) < 0.035f) ? 1 : 0;
    r.margin = s1 - s2;
    // 按分数排序
    for (int i = 0; i < all.size(); i++)
      for (int j = i + 1; j < all.size(); j++)
        if (all.get(j).score > all.get(i).score) { VisionMatch.Hit tmp = all.get(i); all.set(i, all.get(j)); all.set(j, tmp); }
    if (all.size() > mx) all = new ArrayList<VisionMatch.Hit>(all.subList(0, mx));
    r.bestScore = all.isEmpty() ? 0f : all.get(0).score;

    // 精修：对候选逐个用原分辨率全点集重算，再按精修分数排序与筛选
    boolean doRefine = !"0".equals(b.getString("refine"));
    if (doRefine && !all.isEmpty()) {
      int radius = clamp(parseInt(b.getString("maxr"), 8), 1, 24);
      List<VisionMatch.Hit> refinedHits = new ArrayList<VisionMatch.Hit>();
      try {
        Bitmap tb = firstTpl;
        for (int i = 0; i < all.size() && tb != null; i++) {
          VisionMatch.Hit h = all.get(i);
          float[] rf = VisionMatch.refine(sb, tb, h.x, h.y, h.scale, radius, r.edge && !r.orient, r.zncc);
          if (rf == null) continue;
          VisionMatch.Hit nh = new VisionMatch.Hit(Math.round(rf[0]), Math.round(rf[1]), h.w, h.h, rf[2]);
          nh.scale = h.scale;
          nh.subX = rf[0] + h.w / 2f;
          nh.subY = rf[1] + h.h / 2f;
          refinedHits.add(nh);
        }
      } catch (Throwable t) {}
      if (!refinedHits.isEmpty()) { all = refinedHits; r.refined = true; }
      for (int i = 0; i < all.size(); i++)
        for (int j = i + 1; j < all.size(); j++)
          if (all.get(j).score > all.get(i).score) { VisionMatch.Hit tmp = all.get(i); all.set(i, all.get(j)); all.set(j, tmp); }
      // v15.12 (R04)：在按用户阈值过滤之前保存低分候选（供第三级 ZNCC 复判）
      r.low = new ArrayList<VisionMatch.Hit>(all);
      // 用用户阈值过滤精修结果
      List<VisionMatch.Hit> keep = new ArrayList<VisionMatch.Hit>();
      for (VisionMatch.Hit h : all) if (h.score >= r.thresh) keep.add(h);
      all = keep;
      if (!all.isEmpty()) {
        // 去重：精修后同一目标的多个候选会挤在一起
        List<VisionMatch.Hit> dedup = new ArrayList<VisionMatch.Hit>();
        for (VisionMatch.Hit h : all) {
          boolean dup = false;
          for (VisionMatch.Hit k : dedup) {
            if (Math.abs(h.x - k.x) < h.w / 3 && Math.abs(h.y - k.y) < h.h / 3) { dup = true; break; }
          }
          if (!dup) dedup.add(h);
        }
        all = dedup;
      }
    }
    if (r.low == null) r.low = new ArrayList<VisionMatch.Hit>(all);
    // 统一按用户阈值过滤（粗匹配阶段可能用了更低的召回阈值）
    List<VisionMatch.Hit> keep2 = new ArrayList<VisionMatch.Hit>();
    for (VisionMatch.Hit h : all) if (h.score >= r.thresh) keep2.add(h);
    all = keep2;
    // v15.1: 精修后重新评估次优 margin 与歧义（相对阈值随 s1 自适应）
    {
      float p1 = 0, p2 = 0;
      for (VisionMatch.Hit h : all) {
        if (h.score > p1) { p2 = p1; p1 = h.score; }
        else if (h.score > p2) p2 = h.score;
      }
      r.marginPost = p1 - p2;
      r.ambPost = (all.size() > 1 && r.marginPost < Math.max(0.035f, 0.04f * p1)) ? 1 : 0;
    }
    recycleIfNotCached(firstTpl);
    if (frame == null && sb != null) { try { sb.recycle(); } catch (Throwable t) {} }
    r.hits = all;
    return r;
  }

  /** 模板缓存：key=绝对路径@mtime@length，磁盘模板反复 decode 没必要（13 个模板合计约 200KB）
   *  v15.7-perf3：逐出的 Bitmap 先放 tplGrave，到下一个 visLocate 入口（上一个 op 已结束）再 recycle，避免 evict 正被持有的模板 */
  private static final java.util.ArrayDeque<Bitmap> tplGrave = new java.util.ArrayDeque<Bitmap>();
  private static void drainTplGrave() {
    while (true) {
      Bitmap b = null;
      synchronized (tplGrave) { b = tplGrave.poll(); }
      if (b == null) break;
      try { if (!b.isRecycled()) b.recycle(); } catch (Throwable t) {}
    }
  }
  private static final java.util.LinkedHashMap<String, Bitmap> tplCache =
      new java.util.LinkedHashMap<String, Bitmap>(16, 0.75f, true) {
        protected boolean removeEldestEntry(java.util.Map.Entry<String, Bitmap> e) {
          if (size() > 32) { synchronized (tplGrave) { if (tplGrave.size() < 64) tplGrave.add(e.getValue()); } return true; }
          return false;
        }
      };
  private static long tplCacheHit, tplCacheMiss;

  private Bitmap loadTplOne(String tpl) {
    if (tpl == null) return null;
    tpl = tpl.trim();
    if (tpl.isEmpty()) return null;
    try {
      if (tpl.startsWith("b64:")) {
        byte[] raw = android.util.Base64.decode(tpl.substring(4), android.util.Base64.DEFAULT);
        return android.graphics.BitmapFactory.decodeByteArray(raw, 0, raw.length);
      }
      File f = new File(tpl);
      if (!f.isAbsolute()) f = new File(new File(getFilesDir(), "tpl"), tpl);
      if (!f.getName().contains(".")) f = new File(f.getParentFile(), f.getName() + ".png");
      if (!f.exists()) return null;
      String key = f.getAbsolutePath() + "@" + f.lastModified() + "@" + f.length();
      synchronized (tplCache) {
        Bitmap b = tplCache.get(key);
        if (b != null && !b.isRecycled()) { tplCacheHit++; return b; }
        tplCacheMiss++;
      }
      Bitmap nb = android.graphics.BitmapFactory.decodeFile(f.getAbsolutePath());
      if (nb != null) { synchronized (tplCache) { tplCache.put(key, nb); } }
      return nb;
    } catch (Throwable t) { return null; }
  }

  /** 缓存里的 Bitmap 不能回收，否则下次匹配直接崩 */
  private void recycleIfNotCached(Bitmap b) {
    if (b == null) return;
    synchronized (tplCache) {
      for (Bitmap v : tplCache.values()) if (v == b) return;
    }
    try { b.recycle(); } catch (Throwable t) {}
  }

  private int durOf(Bundle b) {
    int d = parseInt(b.getString("duration"), 0);
    return d > 0 ? d : 60;
  }

  // OmniParser-lite: pure edge-density blob detector for controls the a11y tree cannot see
  private int[] visualDetect() {
    if (visBoxes != null && System.currentTimeMillis() - visAt < 5000) return visBoxes;
    int[] empty = new int[0];
    try {
      File f = new File(getFilesDir(), "vis_tmp.jpg");
      String r = screenshot(f, "jpg", 70, 360, false, false);
      if (!r.startsWith("OK")) { visBoxes = empty; visAt = System.currentTimeMillis(); return empty; }
      Bitmap bmp = android.graphics.BitmapFactory.decodeFile(f.getAbsolutePath());
      if (bmp == null) { visBoxes = empty; visAt = System.currentTimeMillis(); return empty; }
      int w = bmp.getWidth(), h = bmp.getHeight();
      int cw = w / 6, ch = h / 6;
      if (cw < 10 || ch < 10) { visBoxes = empty; visAt = System.currentTimeMillis(); return empty; }
      int[] px = new int[w * h];
      bmp.getPixels(px, 0, w, 0, 0, w, h);
      int[] gy = new int[w * h];
      for (int i = 0; i < px.length; i++) {
        int p = px[i];
        gy[i] = (((p >> 16) & 255) * 69 + ((p >> 8) & 255) * 116 + (p & 255) * 15) / 200;
      }
      int[] cells = new int[cw * ch];
      for (int y = 1; y < h - 1; y++) {
        int row = y * w;
        for (int x = 1; x < w - 1; x++) {
          int gx = Math.abs(gy[row + x + 1] - gy[row + x - 1]);
          int gv = Math.abs(gy[row + w + x] - gy[row - w + x]);
          if (gx + gv > 55) {
            int ci = (y / 6) * cw + (x / 6);
            if (ci >= 0 && ci < cells.length) cells[ci]++;
          }
        }
      }
      int[] lab = new int[cw * ch];
      int[] stack = new int[cw * ch];
      int nbox = 0;
      int cap = 300;
      int[] bx1 = new int[cap], by1 = new int[cap], bx2 = new int[cap], by2 = new int[cap], bcnt = new int[cap];
      for (int i = 0; i < cells.length && nbox < cap; i++) {
        if (lab[i] != 0 || cells[i] < 5) continue;
        int sp = 0; stack[sp++] = i; lab[i] = 1;
        int minx = cw, miny = ch, maxx = 0, maxy = 0, cntc = 0;
        while (sp > 0) {
          int c = stack[--sp];
          int cx = c % cw, cy = c / cw;
          cntc++;
          if (cx < minx) minx = cx;
          if (cx > maxx) maxx = cx;
          if (cy < miny) miny = cy;
          if (cy > maxy) maxy = cy;
          if (cx > 0) { int nn = c - 1; if (lab[nn] == 0 && cells[nn] >= 5) { lab[nn] = 1; stack[sp++] = nn; } }
          if (cx + 1 < cw) { int nn = c + 1; if (lab[nn] == 0 && cells[nn] >= 5) { lab[nn] = 1; stack[sp++] = nn; } }
          if (cy > 0) { int nn = c - cw; if (lab[nn] == 0 && cells[nn] >= 5) { lab[nn] = 1; stack[sp++] = nn; } }
          if (cy + 1 < ch) { int nn = c + cw; if (lab[nn] == 0 && cells[nn] >= 5) { lab[nn] = 1; stack[sp++] = nn; } }
        }
        bx1[nbox] = minx * 6; by1[nbox] = miny * 6;
        bx2[nbox] = Math.min(w, (maxx + 1) * 6); by2[nbox] = Math.min(h, (maxy + 1) * 6);
        bcnt[nbox] = cntc;
        nbox++;
      }
      java.util.List<AccessibilityNodeInfo> ents = collectEntities(90, false);
      int[] ar = new int[ents.size() * 4];
      int an = 0;
      for (int i = 0; i < ents.size(); i++) {
        AccessibilityNodeInfo n = ents.get(i);
        if (clickDist(n) < 0 && !n.isEditable()) continue;
        Rect rr = new Rect(); n.getBoundsInScreen(rr);
        if (rr.isEmpty()) continue;
        ar[an * 4] = rr.left; ar[an * 4 + 1] = rr.top; ar[an * 4 + 2] = rr.right; ar[an * 4 + 3] = rr.bottom;
        an++;
      }
      Rect sbr = screenBounds();
      int topCut, botCut;
      if (realCut) {
        // v15.18-base：用真实 WindowInsets 的安全区替换硬编码 26/28dp（topCut/botCut 均为绝对 y）
        Rect sf = safeBounds();
        topCut = sf.top;
        botCut = sf.bottom;
      } else {
        topCut = (int) (26 * getResources().getDisplayMetrics().density);
        botCut = sbr.height() - (int) (28 * getResources().getDisplayMetrics().density);
      }
      double sc = sbr.width() / (double) Math.max(1, w);
      int[] out = new int[30 * 4];
      int on = 0;
      for (int i = 0; i < nbox && on < 30; i++) {
        int bw = bx2[i] - bx1[i], bh = by2[i] - by1[i];
        if (bw < 20 || bh < 9 || bw > 320 || bh > 150) continue;
        double asp = bw / (double) bh;
        if (asp < 0.35 || asp > 14) continue;
        if ((by2[i] * sc) <= sbr.height() / 20 || (by1[i] * sc) >= sbr.height() - sbr.height() / 40) continue;
        int areaCell = Math.max(1, (bw / 6) * (bh / 6));
        if (bcnt[i] < 10 || bcnt[i] / (double) areaCell < 0.12) continue;
        double ccx = (bx1[i] + bx2[i]) / 2.0, ccy = (by1[i] + by2[i]) / 2.0;
        int sx1 = (int) (bx1[i] * sc), sy1 = (int) (by1[i] * sc), sx2 = (int) (bx2[i] * sc), sy2 = (int) (by2[i] * sc);
        if (sy2 < topCut || sy1 > botCut) continue;
        boolean dup = false;
        int cxs = (int) (ccx * sc), cys = (int) (ccy * sc);
        for (int k = 0; k < an; k++) {
          int qx1 = ar[k * 4], qy1 = ar[k * 4 + 1], qx2 = ar[k * 4 + 2], qy2 = ar[k * 4 + 3];
          if (cxs >= qx1 && cxs <= qx2 && cys >= qy1 && cys <= qy2) { dup = true; break; }
          int ix1 = Math.max(sx1, qx1), iy1 = Math.max(sy1, qy1), ix2 = Math.min(sx2, qx2), iy2 = Math.min(sy2, qy2);
          if (ix2 > ix1 && iy2 > iy1) {
            double inter = (ix2 - ix1) * (double) (iy2 - iy1);
            double uni = (sx2 - sx1) * (double) (sy2 - sy1) + (qx2 - qx1) * (double) (qy2 - qy1) - inter;
            if (uni > 0 && inter / uni > 0.35) { dup = true; break; }
          }
        }
        if (dup) continue;
        out[on * 4] = sx1; out[on * 4 + 1] = sy1; out[on * 4 + 2] = sx2; out[on * 4 + 3] = sy2;
        on++;
      }
      boolean mg = true;
      while (mg && on > 1) {
        mg = false;
        for (int mi = 0; mi < on && !mg; mi++) {
          for (int mj = mi + 1; mj < on; mj++) {
            int ax1 = out[mi * 4], ay1 = out[mi * 4 + 1], ax2 = out[mi * 4 + 2], ay2 = out[mi * 4 + 3];
            int nbx1 = out[mj * 4], nby1 = out[mj * 4 + 1], nbx2 = out[mj * 4 + 2], nby2 = out[mj * 4 + 3];
            int ovx = Math.min(ax2, nbx2) - Math.max(ax1, nbx1);
            int ovy = Math.min(ay2, nby2) - Math.max(ay1, nby1);
            boolean near = false;
            if (ovx > 0) {
              int gapY = Math.max(0, Math.max(ay1, nby1) - Math.min(ay2, nby2));
              if (gapY <= 10 && ovx >= Math.min(ax2 - ax1, nbx2 - nbx1) * 0.35) near = true;
            }
            if (ovy > 0) {
              int gapX = Math.max(0, Math.max(ax1, nbx1) - Math.min(ax2, nbx2));
              if (gapX <= 10 && ovy >= Math.min(ay2 - ay1, nby2 - nby1) * 0.35) near = true;
            }
            if (near) {
              out[mi * 4] = Math.min(ax1, nbx1); out[mi * 4 + 1] = Math.min(ay1, nby1);
              out[mi * 4 + 2] = Math.max(ax2, nbx2); out[mi * 4 + 3] = Math.max(ay2, nby2);
              out[mj * 4] = out[(on - 1) * 4]; out[mj * 4 + 1] = out[(on - 1) * 4 + 1];
              out[mj * 4 + 2] = out[(on - 1) * 4 + 2]; out[mj * 4 + 3] = out[(on - 1) * 4 + 3];
              on--;
              mg = true;
              break;
            }
          }
        }
      }
      int[] res = new int[on * 4];
      for (int i = 0; i < on * 4; i++) res[i] = out[i];
      bmp.recycle();
      visBoxes = res; visAt = System.currentTimeMillis();
      return res;
    } catch (Throwable e) {
      visBoxes = empty; visAt = System.currentTimeMillis();
      return empty;
    }
  }

  private String brief() {
    try {
      java.util.List<AccessibilityNodeInfo> ents = cachedEntities(50, false);
      String pk = pkgOf();
      Rect sb = screenBounds();
      java.util.List<String> acts = new ArrayList<String>(), inputs = new ArrayList<String>();
      String title = "", guard = "none";
      boolean loading = false;
      int scrollables = 0, dialogs = 0, toggles = 0;
      java.util.List<AccessibilityWindowInfo> ws = getWindows();
      if (ws != null) for (int i = 0; i < ws.size(); i++) {
        try {
          if (ws.get(i).getType() == AccessibilityWindowInfo.TYPE_SYSTEM) {
            AccessibilityNodeInfo wr = ws.get(i).getRoot();
            String wpk = wr != null ? s(wr.getPackageName()) : "";
            if (!wpk.contains("systemui")) dialogs++;
          }
        } catch (Throwable e) {}
      }
      for (int i = 0; i < ents.size(); i++) {
        AccessibilityNodeInfo n = ents.get(i);
        Rect r = new Rect(); n.getBoundsInScreen(r);
        String t = s(n.getText()), de = s(n.getContentDescription());
        String lab = t.length() > 0 ? t : de;
        if (lab.length() > 1 && lab.length() <= 30 && r.top < sb.height() * 3 / 10
            && pk.equals(s(n.getPackageName())) && !navWord(lab) && lab.length() > title.length()) title = tsv(lab);
        if (title.length() == 0 && lab.length() > 1 && lab.length() <= 20
            && pk.equals(s(n.getPackageName())) && !navWord(lab)) title = tsv(lab);
        if (n.isEditable()) {
          if (inputs.size() < 6) inputs.add(tsv(lab.length() > 0 ? lab : s(n.getViewIdResourceName())));
        } else if (clickDist(n) >= 0 && lab.length() > 0 && acts.size() < 8) {
          acts.add(tsv(lab));
        }
        if (s(n.getClassName()).contains("ProgressBar") && n.isVisibleToUser()) loading = true;
        if (n.isScrollable()) scrollables++;
        if (n.isCheckable()) toggles++;
        String gw = guardWord(n);
        if (gw != null && "none".equals(guard)) guard = gw;
      }
      int visN = -1;
      if (ents.isEmpty()) { try { int[] vb0 = visualDetect(); visN = vb0.length / 4; } catch (Throwable e0) {} }
      String app = pk;
      try {
        android.content.pm.ApplicationInfo ai = getPackageManager().getApplicationInfo(pk, 0);
        CharSequence lb = getPackageManager().getApplicationLabel(ai);
        if (lb != null) app = lb.toString();
      } catch (Throwable e) {}
      StringBuilder sb2 = new StringBuilder("OK {\"app\":\"").append(jesc(tsv(app)))
        .append("\",\"pkg\":\"").append(jesc(pk)).append("\",\"title\":\"").append(jesc(title))
        .append("\",\"sig\":").append(lastEntSig).append(",\"acts\":[");
      for (int i = 0; i < acts.size(); i++) { if (i > 0) sb2.append(','); sb2.append('"').append(jesc(acts.get(i))).append('"'); }
      sb2.append("],\"inputs\":[");
      for (int i = 0; i < inputs.size(); i++) { if (i > 0) sb2.append(','); sb2.append('"').append(jesc(inputs.get(i))).append('"'); }
      sb2.append("],\"loading\":").append(loading ? 1 : 0).append(",\"scroll\":").append(scrollables)
        .append(",\"toggles\":").append(toggles).append(",\"dialogs\":").append(dialogs)
        .append(",\"guard\":\"").append(jesc(guard)).append("\",\"vis\":").append(visN).append("}");
      return sb2.toString();
    } catch (Throwable e) { return "ERR: " + e.getClass().getSimpleName(); }
  }

  private void traceLine(String op, boolean ok, long ms, String tag) {
    try {
      File d = new File(getFilesDir(), "trace"); d.mkdirs();
      String day = new java.text.SimpleDateFormat("yyyyMMdd", java.util.Locale.US).format(new java.util.Date());
      File f = new File(d, day + ".jsonl");
      if (f.length() > 512 * 1024) {
        File old = new File(d, day + ".1.jsonl");
        if (old.exists()) old.delete();
        f.renameTo(old);
      }
      FileWriter fw = null;
      try {
        fw = new FileWriter(f, true);
        // v15.10-harden：op/tag/pkg 统一走 jesc()（此前原样拼接，含引号/反斜杠会写出非法 JSON）
        fw.write("{\"ts\":" + System.currentTimeMillis() + ",\"op\":\"" + jesc(op) + "\",\"ok\":" + (ok ? 1 : 0)
          + ",\"ms\":" + ms + ",\"tag\":\"" + jesc(tag) + "\",\"pkg\":\"" + jesc(lastPkg) + "\",\"sig\":" + sigLast + "}\n");
      } finally { if (fw != null) try { fw.close(); } catch (Throwable t9) {} }
    } catch (Throwable e) {}
  }

  private String traceReport(String mode, int n) {
    try {
      File d = new File(getFilesDir(), "trace");
      if ("clear".equals(mode)) {
        File[] fs = d.listFiles();
        int c = 0;
        if (fs != null) for (int i = 0; i < fs.length; i++) if (fs[i].getName().endsWith(".jsonl") && fs[i].delete()) c++;
        return "OK cleared=" + c;
      }
      if ("list".equals(mode)) {
        String day = new java.text.SimpleDateFormat("yyyyMMdd", java.util.Locale.US).format(new java.util.Date());
        File f = new File(d, day + ".jsonl");
        if (!f.exists()) return "OK empty";
        String all = readFile(f);
        String[] lines = all.split("\n");
        int start = Math.max(0, lines.length - Math.max(1, Math.min(200, n)));
        StringBuilder sb = new StringBuilder("OK lines=" + lines.length + "\n");
        for (int i = start; i < lines.length; i++) sb.append(lines[i]).append('\n');
        return sb.toString();
      }
      StringBuilder sb = new StringBuilder("OK ");
      String day = new java.text.SimpleDateFormat("yyyyMMdd", java.util.Locale.US).format(new java.util.Date());
      File f = new File(d, day + ".jsonl");
      int total = 0, okn = 0, err = 0;
      java.util.Map<String, int[]> m = new java.util.HashMap<String, int[]>();
      if (f.exists()) {
        String[] lines = readFile(f).split("\n");
        for (int i = 0; i < lines.length; i++) {
          String ln = lines[i];
          if (ln.length() < 5) continue;
          total++;
          try {
            JSONObject o = new JSONObject(ln);
            String op = o.optString("op", "?");
            boolean okl = o.optInt("ok", 0) == 1;
            if (okl) okn++; else err++;
            int[] v = m.get(op);
            if (v == null) { v = new int[] { 0, 0 }; m.put(op, v); }
            if (okl) v[0]++; else v[1]++;
          } catch (Throwable e) {}
        }
      }
      sb.append("today=").append(total).append(" ok=").append(okn).append(" err=").append(err).append(" ops=");
      java.util.Iterator<java.util.Map.Entry<String, int[]>> it = m.entrySet().iterator();
      boolean first = true;
      while (it.hasNext()) {
        java.util.Map.Entry<String, int[]> e2 = it.next();
        if (!first) sb.append(',');
        first = false;
        sb.append(e2.getKey()).append(':').append(e2.getValue()[0]).append('/').append(e2.getValue()[1]);
      }
      File fd = new File(getFilesDir(), "fail");
      File[] fails = fd.listFiles();
      sb.append(" fails=").append(fails == null ? 0 : fails.length);
      return sb.toString();
    } catch (Throwable e) { return "ERR: " + e.getClass().getSimpleName(); }
  }

  private static long dirBytes(File d) {
    if (d == null || !d.exists()) return 0;
    if (d.isFile()) return d.length();
    long sum = 0;
    File[] fs = d.listFiles();
    if (fs != null) for (File f : fs) sum += dirBytes(f);
    return sum;
  }

  /** v15.14 (报告14-6)：失败归因指纹落盘 files/kb/fail.json（pkg/target/op/ts，上限 120 条，守卫词目标不记） */
  private void failCapture(int step, String op, long ms, JSONObject st) {
    failCapture(step, op, ms);
    try {
      String tg = st != null ? st.optString("text", st.optString("desc", st.optString("id", st.optString("goal", "")))) : "";
      for (int i = 0; i < GUARD_WORDS.length; i++) if (tg.contains(GUARD_WORDS[i])) return;
      File kd = new File(getFilesDir(), "kb"); if (!kd.exists()) kd.mkdirs();
      File ff = new File(kd, "fail.json");
      JSONArray a = new JSONArray();
      try { if (ff.exists()) a = new JSONArray(readFile(ff)); } catch (Throwable t) {}
      JSONObject f = new JSONObject();
      f.put("pkg", pkgOf()); f.put("op", op); f.put("target", tg);
      Rect sr = screenBounds();
      f.put("cx", sr.centerX()); f.put("cy", sr.centerY());
      f.put("ts", System.currentTimeMillis());
      JSONArray b2 = new JSONArray();
      int start = Math.max(0, a.length() - 119);
      for (int i = start; i < a.length(); i++) b2.put(a.opt(i));
      b2.put(f);
      atomic(ff, b2.toString());
    } catch (Throwable t) {}
  }

  /** v15.14 (报告14-6)：同包 24h 内失败指纹（target 小写 + 屏中心坐标） */
  private java.util.List<String[]> failMemList(String pk) {
    java.util.List<String[]> out = new java.util.ArrayList<String[]>();
    try {
      File f = new File(new File(getFilesDir(), "kb"), "fail.json");
      if (!f.exists() || pk == null || pk.isEmpty()) return out;
      JSONArray a = new JSONArray(readFile(f));
      long now = System.currentTimeMillis();
      for (int i = 0; i < a.length(); i++) {
        JSONObject o = a.optJSONObject(i);
        if (o == null || !pk.equals(o.optString("pkg", ""))) continue;
        if (now - o.optLong("ts", 0) > 24L * 3600 * 1000) continue;
        out.add(new String[] { o.optString("target", "").toLowerCase(java.util.Locale.ROOT), o.optString("cx", ""), o.optString("cy", "") });
      }
    } catch (Throwable t) {}
    return out;
  }

  private void failCapture(int step, String op, long ms) {
    try {
      String ts = new java.text.SimpleDateFormat("yyyyMMdd-HHmmss", java.util.Locale.US).format(new java.util.Date());
      File dir = new File(new File(getFilesDir(), "fail"), ts + "-s" + step);
      dir.mkdirs();
      dump(new File(dir, "page.xml"), new File(dir, "page.tsv"), "full");
      screenshot(new File(dir, "shot.jpg"), "jpg", 80, 720, false, false);
      writeFile(new File(dir, "meta.txt"), "op=" + op + " step=" + step + " ms=" + ms + " pkg=" + pkgOf()
        + " sig=" + scrollSig() + " ver=" + VERSION + "\n");
      traceLine(op, false, ms, "fail");
    } catch (Throwable e) {}
  }

  private boolean checkExpect(JSONObject st, int sig0, int vt) {
    String et = st.optString("expectText", null);
    String eg = st.optString("expectGone", null);
    String ep = st.optString("expectPkg", null);
    boolean eh = st.optBoolean("expectChange", false);
    if ((et == null || et.length() == 0) && (eg == null || eg.length() == 0)
        && (ep == null || ep.length() == 0) && !eh) return true;
    long end = System.currentTimeMillis() + Math.max(300, vt);
    while (true) {
      if (Thread.currentThread().isInterrupted()) return false;
      boolean ok = true;
      if (et != null && et.length() > 0 && matches(et, null, null, false).isEmpty()) ok = false;
      if (eg != null && eg.length() > 0 && !matches(eg, null, null, false).isEmpty()) ok = false;
      if (ep != null && ep.length() > 0 && !pkgOf().contains(ep)) ok = false;
      if (eh && scrollSig() == sig0) ok = false;
      if (ok) return true;
      if (System.currentTimeMillis() >= end) return false;
      sleepQ(80);
    }
  }

  private void lgRecord(String sig, String pkg) {
    try {
      synchronized (lgLock) {
        // v15.6-do：跨前台包切换自动清空环形缓冲（旧 App 指纹不再污染 stuck/osc 判定）
        if (lgCount > 0 && pkg != null && pkg.length() > 0) {
          String lp = lgPkgs[(lgHead - 1 + lgSigs.length) % lgSigs.length];
          if (lp != null && lp.length() > 0 && !lp.equals(pkg)) { lgHead = 0; lgCount = 0; }
        }
        lgSigs[lgHead] = sig;
        lgPkgs[lgHead] = pkg == null ? "" : pkg;
        lgTs[lgHead] = System.currentTimeMillis();
        lgHead = (lgHead + 1) % lgSigs.length;
        if (lgCount < lgSigs.length) lgCount++;
      }
    } catch (Throwable e) {}
  }

  /** 当前页面像素指纹（16x24 z-score），失败返回 null 不误记 */
  private String lgNowSig() {
    try {
      Bitmap b = shotBitmap();
      if (b != null) {
        String ps = pageSig(b, 16, 24);
        try { b.recycle(); } catch (Throwable t) {}
        if (ps != null) return ps;
      }
    } catch (Throwable e) {}
    return null;
  }

  private boolean lgSame(String a, String b) {
    if (a == null || b == null) return false;
    if (a.equals(b)) return true;
    if (a.length() != b.length() || a.isEmpty()) return false;
    return sigDist(a, b) < lgThr;
  }
  private double lgThr = 0.025;

  private String loopGuard(Bundle b) {
    long t0 = System.currentTimeMillis();
    String mode = b.getString("mode", "");
    lgThr = 0.025;
    try { String ts = b.getString("thresh"); if (ts != null && !ts.isEmpty()) lgThr = Double.parseDouble(ts); } catch (Throwable e) {}
    boolean peek = "peek".equals(mode) || "1".equals(b.getString("peek"));
    boolean reset = "reset".equals(mode) || "1".equals(b.getString("reset"));
    if (reset) {
      synchronized (lgLock) { lgHead = 0; lgCount = 0; }
    }
    String curPkg = pkgOf();
    String curSig = peek ? null : lgNowSig();
    if (!peek && !reset && curSig != null) lgRecord(curSig, curPkg);
    int n;
    String[] sigs;
    synchronized (lgLock) {
      n = lgCount;
      sigs = new String[n];
      for (int i = 0; i < n; i++) {
        int idx = (lgHead - n + i + lgSigs.length * 4) % lgSigs.length;
        sigs[i] = lgSigs[idx];
      }
    }
    if (curSig == null || curSig.isEmpty()) curSig = n > 0 ? sigs[n - 1] : "";
    int trail = 0;
    for (int i = n - 1; i >= 0; i--) {
      if (!lgSame(sigs[i], curSig)) break;
      trail++;
    }
    int alt = 0;
    if (n >= 2 && !lgSame(sigs[n - 1], sigs[n - 2])) {
      alt = 2;
      for (int i = n - 3; i >= 0; i--) {
        if (lgSame(sigs[i], sigs[i + 2])) alt++; else break;
      }
    }
    int uniq = 0;
    for (int i = 0; i < n; i++) {
      boolean seen = false;
      for (int j = 0; j < i; j++) if (lgSame(sigs[j], sigs[i])) { seen = true; break; }
      if (!seen) uniq++;
    }
    double dprev = (n >= 2) ? sigDist(sigs[n - 1], sigs[n - 2]) : -1;
    String verdict = trail >= 3 ? "stuck" : (alt >= 4 ? "osc" : "ok");
    StringBuilder sb = new StringBuilder("OK {\"verdict\":\"" + verdict + "\",\"trail\":" + trail
        + ",\"alt\":" + alt + ",\"uniq\":" + uniq + ",\"n\":" + n + ",\"pkg\":\"" + jesc(curPkg)
        + "\",\"dprev\":" + String.format(java.util.Locale.US, "%.4f", dprev)
        + ",\"thr\":" + String.format(java.util.Locale.US, "%.4f", lgThr) + ",\"tail\":[");
    int from = Math.max(0, n - 6);
    for (int i = from; i < n; i++) {
      if (i > from) sb.append(',');
      sb.append('"').append(sigs[i] == null ? "" : sigs[i].substring(0, Math.min(8, sigs[i].length()))).append('"');
    }
    sb.append("],\"ms\":").append(System.currentTimeMillis() - t0).append('}');
    return sb.toString();
  }

  private boolean hasExpect(JSONObject st) {
    String et = st.optString("expectText", null);
    String eg = st.optString("expectGone", null);
    String ep = st.optString("expectPkg", null);
    boolean eh = st.optBoolean("expectChange", false);
    return (et != null && et.length() > 0) || (eg != null && eg.length() > 0) || (ep != null && ep.length() > 0) || eh;
  }

  private String doSteps(Bundle b) {
    String raw = b.getString("steps");
    JSONArray arr = null;
    try { arr = new JSONArray(raw); } catch (Throwable e) { return "ERR: steps json"; }
    if (arr == null) return "ERR: steps required";
    try { deltaCapture("_auto", false); } catch (Throwable e) {}
    // v15.6-do：do 入口清空 loopguard 环（上一任务的旧指纹不再污染本次链路判定）
    try { synchronized (lgLock) { lgHead = 0; lgCount = 0; } } catch (Throwable e) {}
    int retry = clamp(parseInt(b.getString("retry"), 1), 0, 3);
    int vt = clamp(parseInt(b.getString("vt"), 1500), 200, 8000);
    int repeat = clamp(parseInt(b.getString("repeat"), 1), 1, 10);
    String until = b.getString("until");
    if (until == null) until = "";
    boolean untilHit = false;
    // v15.6-do：guard=1/abort/on → stuck/osc 中止链路；默认只把 verdict 写进 trace 的 lg 字段（不阻）
    String gmode = b.getString("guard", "");
    boolean gAbort = "1".equals(gmode) || "abort".equalsIgnoreCase(gmode) || "on".equalsIgnoreCase(gmode);
    StringBuilder tr = new StringBuilder();
    boolean allOk = true;
    int failAt = -1;
    long t0 = System.currentTimeMillis();
    // v15.14 (报告13-7)：任务级墙钟预算 + 步数上限；报告14-5：子目标计数
    long budgetMs = Math.max(1000L, Math.min(1800000L, (long) parseLongDef(b.getString("budgetMs"), 120000L)));
    long deadline = t0 + budgetMs;
    int maxSteps = clamp(parseInt(b.getString("maxSteps"), 200), 1, 1000);
    int stepCount = 0, doneSub = 0;
    String curSub = "";
    boolean budgetHit = false, maxHit = false, interrupted = false;
    int rounds = 0;
    // v15.13 (报告14-3)：连续坏步升级（out∈{B,C} 或失败）与同动作重复熔断；escalate=0 退回旧语义
    boolean escOn = !"0".equals(b.getString("escalate", "1"));
    int badThresh = clamp(parseInt(b.getString("badThresh"), 2), 1, 9);
    int sameThresh = clamp(parseInt(b.getString("sameThresh"), 3), 2, 9);
    int badRun = 0, repeatSame = 0, escalated = 0;
    String lastActKey = "";
    for (int rd = 0; rd < repeat; rd++) {
      if (Thread.currentThread().isInterrupted()) { interrupted = true; allOk = false; break; }
      if (rd > 0) { sleepQ(200 + rnd.nextInt(80)); }
      rounds = rd + 1;
      for (int i = 0; i < arr.length(); i++) {
        if (Thread.currentThread().isInterrupted()) { interrupted = true; allOk = false; failAt = i; break; }
        if (System.currentTimeMillis() > deadline) { budgetHit = true; allOk = false; failAt = i; break; }
        if (stepCount >= maxSteps) { maxHit = true; allOk = false; failAt = i; break; }
        JSONObject st = arr.optJSONObject(i);
        if (st == null) continue;
        stepCount++;
        String opI = st.optString("op", "");
        boolean optional = st.optBoolean("optional", false);
        int tries = clamp(st.optInt("retry", retry), 0, 3);
        // v14.9: 条件步骤 when/unless（按当前页文本存在性决定是否执行）
        String wWhen = st.optString("when", null);
        String wUnl = st.optString("unless", null);
        boolean condSkip = false, condBad = false;
        try {
          if (wWhen != null && wWhen.length() > 0 && matches(wWhen, null, null, false).isEmpty()) { condSkip = true; condBad = true; }
          if (wUnl != null && wUnl.length() > 0 && !matches(wUnl, null, null, false).isEmpty()) { condSkip = true; condBad = true; }
        } catch (Throwable e) {}
        if (condSkip) {
          if (tr.length() > 0) tr.append(',');
          tr.append("{\"i\":").append(i).append(",\"op\":\"").append(jesc(opI)).append("\",\"ok\":1,\"skip\":1")
            .append(",\"cond\":\"").append(condBad ? (wWhen != null && wWhen.length() > 0 ? "when" : "unless") : "").append("\",\"ms\":0}");
          continue;
        }
        int sig0 = scrollSig();
        long st0 = System.currentTimeMillis();
        boolean ok = false, opOk = false;
        boolean reflect = !"0".equals(st.optString("reflect", "1")) && !"0".equals(b.getString("reflect", "1"));
        String[] prePk = new String[]{""};
        java.util.LinkedHashSet<String> preT = reflect ? curTextSet(prePk) : null;
        boolean rchk = !"0".equals(st.optString("recheck", b.getString("recheck", "1")));
        boolean rchkOk = false;
        for (int k = 0; k <= tries; k++) {
          if (Thread.currentThread().isInterrupted()) { interrupted = true; ok = false; break; }
          Bundle nb = bundleFromJson(st);
          nb.putString("op", opI);
          boolean ph = human, pg = guardOn;
          int ps = settleBudget;
          try {
            opOk = act(nb, new java.io.StringWriter());
          } catch (Throwable e) { opOk = false; }
          ok = opOk;
          human = ph; guardOn = pg; settleBudget = ps;
          if (ok) ok = checkExpect(st, sig0, vt);
          if (ok) break;
          if (k < tries) {
            // v15.6-do：重放前先复查「上一次是否其实已生效」（expect 短等 400ms 或 reflect 差量已变）→ 不再盲触二次点击/重复输入
            boolean already = false;
            if (rchk) {
              try {
                if (hasExpect(st)) already = checkExpect(st, sig0, Math.min(vt, 400));
                if (!already && reflect) {
                  String[] pk2 = new String[]{""};
                  java.util.LinkedHashSet<String> nowT = curTextSet(pk2);
                  int[] d2 = dlDeltaCounts(preT, nowT);
                  boolean pkg2 = pk2[0].length() > 0 && !prePk[0].equals(pk2[0]);
                  if (d2[0] + d2[1] > 0 || pkg2 || scrollSig() != sig0) already = true;
                }
              } catch (Throwable e) {}
            }
            if (already) { ok = true; rchkOk = true; break; }
            try { dismissTip(); } catch (Throwable e) {}
            try { dismissAd(); } catch (Throwable e) {}
            sleepQ(240 + rnd.nextInt(120));
          }
        }
        // v15.14 (报告14-5)：子目标校验——subgoal 文本未出现在当前页视为未达成（不走下一步，按失败处理）
        String subg = st.optString("subgoal", "");
        boolean subFail = false;
        if (ok && subg.length() > 0) {
          if (matches(subg, null, null, false).isEmpty()) { ok = false; subFail = true; }
          else { doneSub++; curSub = subg; }
        }
        long ms = System.currentTimeMillis() - st0;
        int dAdd = 0, dRem = 0, dPkg = 0, dChg = 0;
        String outC = "";
        if (reflect) {
          try {
            String[] postPk = new String[]{""};
            java.util.LinkedHashSet<String> postT = curTextSet(postPk);
            int[] dd = dlDeltaCounts(preT, postT);
            dAdd = dd[0]; dRem = dd[1];
            dPkg = prePk[0].equals(postPk[0]) ? 0 : 1;
            dChg = (dAdd + dRem > 0 || dPkg == 1 || scrollSig() != sig0) ? 1 : 0;
            // v15.9-smart：动作结果三分类 A=有变化/成功、B=跳错页(包切换)、C=无变化
            outC = dPkg == 1 ? "B" : (dChg == 1 ? "A" : "C");
          } catch (Throwable e) {}
        }
        try { String lsg = lgNowSig(); if (lsg != null) lgRecord(lsg, pkgOf()); } catch (Throwable e) {}
        // v15.6-do：每步读 loopguard verdict（peek，不重复记录）→ trace.lg；guard=1 时 stuck/osc 中止并留证
        String lgv = "";
        try {
          Bundle gb = new Bundle();
          gb.putString("mode", "peek");
          String lgr = loopGuard(gb);
          if (lgr != null) lgv = lgr.contains("\"verdict\":\"stuck\"") ? "stuck" : (lgr.contains("\"verdict\":\"osc\"") ? "osc" : "ok");
        } catch (Throwable e) {}
        traceLine(opI, ok, ms, "do");
        if (tr.length() > 0) tr.append(',');
        tr.append("{\"i\":").append(i).append(",\"op\":\"").append(jesc(opI)).append("\",\"ok\":").append(ok ? 1 : 0)
          .append(",\"ms\":").append(ms);
        if (reflect) tr.append(",\"add\":").append(dAdd).append(",\"rem\":").append(dRem).append(",\"pkgChg\":").append(dPkg).append(",\"chg\":").append(dChg);
        if (reflect && outC.length() > 0) tr.append(",\"out\":\"").append(outC).append('"');
        if (lgv.length() > 0) tr.append(",\"lg\":\"").append(lgv).append('"');
        if (rchkOk) tr.append(",\"recheck\":1");
        if (!ok) tr.append(",\"why\":\"").append(subFail ? "subgoal_fail" : (opOk ? "expect_fail" : "op_fail")).append('"');
        // v15.13 (报告14-3)：坏步连击 + 同动作（op+text/desc/id/x,y）重复计数；连续 2 坏步或同动作 3 次无变化即熔断升级
        boolean badStep = !ok || "B".equals(outC) || "C".equals(outC);
        if (badStep) badRun++; else badRun = 0;
        String akey = opI + "|" + st.optString("text", st.optString("desc", st.optString("id", st.optString("x", "") + "," + st.optString("y", ""))));
        if (akey.equals(lastActKey)) repeatSame++; else { lastActKey = akey; repeatSame = 1; }
        boolean esc = escOn && (badRun >= badThresh || (repeatSame >= sameThresh && badStep));
        if (esc) {
          escalated = 1;
          tr.append(",\"escalate\":1,\"badRun\":").append(badRun).append(",\"same\":").append(repeatSame);
        }
        tr.append('}');
        if (esc && badStep) { allOk = false; failAt = i; failCapture(i, opI, ms, st); break; }
        if (!ok && !optional) { allOk = false; failAt = i; failCapture(i, opI, ms, st); break; }
        if (gAbort && ("stuck".equals(lgv) || "osc".equals(lgv))) { allOk = false; failAt = i; failCapture(i, opI, ms); break; }
      }
      if (!allOk) break;
      if (until.length() > 0) {
        try { if (!matches(until, null, null, false).isEmpty()) { untilHit = true; break; } } catch (Throwable e) {}
      }
    }
    StringBuilder out = new StringBuilder();
    out.append("{\"ok\":").append(allOk ? 1 : 0).append(",\"steps\":").append(arr.length())
      .append(",\"rounds\":").append(rounds);
    if (until.length() > 0) out.append(",\"done\":").append(untilHit ? 1 : 0);
    if (escalated == 1) out.append(",\"escalated\":1");
    if (budgetHit) out.append(",\"budget\":1");
    if (maxHit) out.append(",\"maxSteps\":1");
    if (interrupted) out.append(",\"interrupted\":1");
    out.append(",\"stepsRun\":").append(stepCount).append(",\"doneSub\":").append(doneSub);
    if (curSub.length() > 0) out.append(",\"curSub\":\"").append(jesc(curSub)).append('"');
    out.append(",\"fail\":").append(failAt).append(",\"ms\":").append(System.currentTimeMillis() - t0)
      .append(",\"ver\":\"").append(VERSION).append("\",\"trace\":[").append(tr).append("]}");
    return (allOk ? "OK " : "ERR ") + out.toString();
  }

  // ==================== v14.7-aim: 目标聚焦剪枝 + 页面差量反思 ====================
  private volatile boolean dlValid = false;
  private volatile String dlName = "";
  private volatile String dlPkg = "";
  private volatile int dlSig = 0;
  private volatile String dlHash = "";
  private volatile java.util.LinkedHashSet<String> dlTexts = new java.util.LinkedHashSet<String>();
  private volatile java.util.LinkedHashSet<String> dlEdits = new java.util.LinkedHashSet<String>();

  private static boolean aimSubseq(String hay, String needle) {
    int i = 0;
    for (int j = 0; j < hay.length() && i < needle.length(); j++) if (hay.charAt(j) == needle.charAt(i)) i++;
    return i == needle.length();
  }

  /** 目标聚焦剪枝：按目标词给当前页元素打分排序，输出 Set-of-Mark 候选（<=max），tap=1 直接点第 1 名。
   *  scroll=N：0 候选时自动向下翻页再找（最多 N 屏）；index=i：tap 第 i 个候选。 */
  private String aimOp(Bundle b) {
    long t0 = System.currentTimeMillis();
    String q = b.getString("q", b.getString("goal", b.getString("text", "")));
    if (q == null) q = "";
    q = q.trim().toLowerCase(java.util.Locale.ROOT);
    int max = clamp(parseInt(b.getString("max"), 10), 1, 25);
    boolean rx = "1".equals(b.getString("regex")) || "true".equals(b.getString("regex"));
    boolean doTap = "1".equals(b.getString("tap")) || "true".equals(b.getString("tap"));
    int dur = parseInt(b.getString("duration"), 60);
    int idx = clamp(parseInt(b.getString("index"), 0), 0, 24);
    int maxScroll = clamp(parseInt(b.getString("scroll"), 0), 0, 12);
    String pk = pkgOf();
    boolean disambig = !"0".equals(b.getString("disambig", "1"));
    boolean qSearch = q.contains("搜索") || q.contains("查找") || q.contains("search") || q.contains("输入") || q.contains("框");
    boolean qAction = q.contains("确认") || q.contains("提交") || q.contains("发送") || q.contains("关注") || q.contains("收藏")
        || q.contains("进入") || q.contains("打开") || q.contains("登录") || q.contains("下一步") || q.contains("完成");
    android.util.DisplayMetrics dm0 = getResources().getDisplayMetrics();
    int dw = Math.max(1, dm0.widthPixels), dh = Math.max(1, dm0.heightPixels);
    String[] terms = q.length() == 0 ? new String[0] : q.split("[\\s,，;；|]+");
    java.util.List<AccessibilityNodeInfo> list = null;
    java.util.List<double[]> pick = null;
    java.util.List<String[]> fms = failMemList(pk);
    int matched = 0, scrolled = 0;
    boolean scrollEnd = false;
    while (true) {
      list = collectEntities(120, false);
      if (list.isEmpty()) break;
      java.util.List<double[]> sc = new ArrayList<double[]>();
      for (int i = 0; i < list.size(); i++) {
        AccessibilityNodeInfo n = list.get(i);
        String tx = s(n.getText()), de = s(n.getContentDescription()), rid = s(n.getViewIdResourceName());
        String lab = (tx.length() > 0 ? tx : de).trim();
        String low = lab.toLowerCase(java.util.Locale.ROOT);
        String lowid = rid.toLowerCase(java.util.Locale.ROOT);
        double v = 0; int hits = 0;
        if (terms.length == 0) {
          if (clickDist(n) >= 0 || n.isEditable()) v = 0.5;
        } else {
          for (int k = 0; k < terms.length; k++) {
            String tm = terms[k];
            if (tm.length() == 0) continue;
            double ts = 0;
            if (rx) {
              try { if (Pattern.compile(tm, Pattern.CASE_INSENSITIVE).matcher(low).find()) ts = 0.90; } catch (Throwable e) {}
            } else if (low.length() > 0 && low.equals(tm)) ts = 1.0;
            else if (low.length() > 0 && low.contains(tm)) ts = 0.78;
            else if (lowid.length() > 0 && lowid.contains(tm)) ts = 0.70;
            else if (tm.length() >= 2 && low.length() >= tm.length() && low.length() <= 30 && aimSubseq(low, tm)) ts = 0.42;
            if (ts > v) v = ts;
            if (ts > 0) hits++;
          }
          if (hits > 0 && terms.length > 1) {
            if (hits == terms.length) v += 0.12;
            else v = v * (0.60 + 0.40 * hits / (double) terms.length);
          }
        }
        if (v <= 0) continue;
        if (clickDist(n) >= 0) v += 0.12;
        if (n.isEditable()) v += 0.10;
        if (n.isEnabled()) v += 0.04;
        if (n.isVisibleToUser()) v += 0.04;
        if (lab.length() > 0 && navWord(lab)) v -= 0.30;
        Rect r = new Rect(); n.getBoundsInScreen(r);
        if (r.width() <= 0 || r.height() <= 0) continue;
        // v15.14 (报告14-6)：同包同目标上次失败坐标指纹 → 降权 0.20（避免二踩；24h 过期）
        if (!fms.isEmpty() && lab.length() > 0 && r.width() > 0) {
          String lowf = lab.toLowerCase(java.util.Locale.ROOT);
          for (int fi = 0; fi < fms.size(); fi++) {
            String[] fm = fms.get(fi);
            if (fm[0].length() == 0) continue;
            if (lowf.contains(fm[0]) || fm[0].contains(lowf)) {
              int fx = parseInt(fm[1], -99999), fy = parseInt(fm[2], -99999);
              if (fx == -99999 || (Math.abs(r.centerX() - fx) <= 80 && Math.abs(r.centerY() - fy) <= 80)) { v -= 0.20; break; }
            }
          }
        }
        // v15.9-smart：消歧重排——词族（搜索/动作）× 角色（可编辑/可点）× 位置先验，独立成 bo 分项，disambig=0 可关
        double bo = 0;
        if (disambig) {
          if (qSearch) bo += n.isEditable() ? 0.08 : -0.04;
          if (qAction && clickDist(n) >= 0) bo += 0.06;
          if (qSearch && r.centerY() < dh * 0.20) bo += 0.05;
          if (qAction && r.centerY() > dh * 0.72) bo += 0.04;
        }
        v += bo;
        if (v <= 0) continue;
        sc.add(new double[] {(double) i, v, (double) r.width(), (double) r.height(), (double) r.centerX(), (double) r.centerY(), r.left, r.top, r.right, r.bottom, bo});
      }
      matched = sc.size();
      for (int i = 1; i < sc.size(); i++) {
        double[] k = sc.get(i);
        int j = i - 1;
        while (j >= 0 && (sc.get(j)[1] < k[1] || (sc.get(j)[1] == k[1] && sc.get(j)[2] * sc.get(j)[3] > k[2] * k[3]))) {
          sc.set(j + 1, sc.get(j)); j--;
        }
        sc.set(j + 1, k);
      }
      pick = new ArrayList<double[]>();
      for (int i = 0; i < sc.size() && pick.size() < max; i++) {
        double[] c = sc.get(i);
        Rect rc = new Rect((int) c[6], (int) c[7], (int) c[8], (int) c[9]);
        long ac = (long) rc.width() * rc.height();
        boolean skip = false;
        for (int j = 0; j < pick.size(); j++) {
          double[] p = pick.get(j);
          Rect rp = new Rect((int) p[6], (int) p[7], (int) p[8], (int) p[9]);
          if (rp.equals(rc)) { skip = true; break; }
          Rect inter = new Rect(rp);
          if (inter.intersect(rc)) {
            long ia = (long) inter.width() * inter.height();
            long amin = Math.min(ac, (long) rp.width() * rp.height());
            if (ia * 10 >= amin * 7) { skip = true; break; }
          }
        }
        if (!skip) pick.add(c);
      }
      if (pick.size() > 0 || terms.length == 0 || scrolled >= maxScroll) break;
      if (!aimScrollOnce()) { scrollEnd = true; break; }
      scrolled++;
      try { Thread.sleep(320); } catch (Throwable e) {}
    }
    if (list == null || list.isEmpty()) {
      int[] vb = null;
      try { visAt = 0; vb = visualDetect(); } catch (Throwable e) {}
      return "OK {\"pkg\":\"" + jesc(pk) + "\",\"q\":\"" + jesc(q) + "\",\"a11y\":0,\"n\":0,\"cand\":0,\"vis\":"
          + (vb == null ? 0 : vb.length / 4) + ",\"hint\":\"a11y empty: use scan/vistap/visfind\",\"items\":[],\"ms\":"
          + (System.currentTimeMillis() - t0) + "}";
    }
    if (pick == null) pick = new ArrayList<double[]>();
    boolean tapped = false; String tmsg = ""; int tappedIdx = -1;
    if (doTap && pick.size() > 0) {
      int ti = Math.min(idx, pick.size() - 1);
      double[] c0 = pick.get(ti);
      int cx = (int) c0[4], cy = (int) c0[5];
      String gw = guardAt(cx, cy);
      if (gw != null) tmsg = "BLOCK guard-at " + gw;
      else {
        boolean ok = tapAt(cx + jit(2), cy + jit(2), dur > 0 ? dur : 60);
        if (ok) { settleUi(settleBudget); tapped = true; tappedIdx = ti; }
        else tmsg = "tap failed";
      }
    }
    StringBuilder sb = new StringBuilder("OK {\"pkg\":\"").append(jesc(pk)).append("\",\"q\":\"").append(jesc(q))
      .append("\",\"a11y\":").append(list.size()).append(",\"cand\":").append(matched).append(",\"n\":").append(pick.size())
      .append(",\"pruned\":").append(matched - pick.size());
    if (maxScroll > 0) sb.append(",\"scrolled\":").append(scrolled).append(",\"end\":").append(scrollEnd ? 1 : 0);
    if (doTap) sb.append(",\"tapped\":").append(tapped ? 1 : 0).append(",\"ti\":").append(tappedIdx).append(",\"tmsg\":\"").append(jesc(tmsg)).append('"');
    sb.append(",\"ms\":").append(System.currentTimeMillis() - t0).append(",\"items\":[");
    for (int i = 0; i < pick.size(); i++) {
      double[] c = pick.get(i);
      AccessibilityNodeInfo n = list.get((int) c[0]);
      String tx = tsv(s(n.getText())), de = tsv(s(n.getContentDescription())), rid = tsv(s(n.getViewIdResourceName()));
      if (i > 0) sb.append(',');
      sb.append("{\"i\":").append(i).append(",\"s\":").append(Math.round(c[1] * 100) / 100.0)
        .append(",\"cx\":").append((int) c[4]).append(",\"cy\":").append((int) c[5])
        .append(",\"t\":\"").append(jesc(tx)).append("\",\"d\":\"").append(jesc(de))
        .append("\",\"r\":\"").append(jesc(rid)).append("\",\"role\":\"").append(roleOf(n))
        .append("\",\"a\":[").append(actionsJson(n)).append("],\"b\":[").append((int) c[6]).append(',').append((int) c[7])
        .append(',').append((int) c[8]).append(',').append((int) c[9]).append("]")
        .append(",\"bo\":").append(Math.round((c.length > 10 ? c[10] : 0) * 100) / 100.0).append('}');
    }
    sb.append("]}");
    return sb.toString();
  }

  /** aim 专用单次翻页：找可滚动容器，向上滑一屏（内容前进），无变化返回 false（到底）。 */
  private boolean aimScrollOnce() {
    try {
      int s0 = scrollSig();
      AccessibilityNodeInfo sc = findScroll();
      Rect sr = new Rect();
      if (sc != null) sc.getBoundsInScreen(sr);
      boolean moved = false;
      if (sc != null && sr.height() > 120) {
        moved = swipe(sr.centerX(), sr.top + sr.height() * 3 / 4, sr.centerX(), sr.top + sr.height() / 4, 300 + rnd.nextInt(80));
      } else if (sc != null) {
        moved = sc.performAction(AccessibilityNodeInfo.ACTION_SCROLL_FORWARD);
      }
      if (moved) { try { Thread.sleep(260); } catch (Throwable e) {} if (scrollSig() == s0) moved = false; }
      return moved;
    } catch (Throwable e) { return false; }
  }

  /** 当前活跃窗口的可见文本集合（含 contentDescription），供 do 每步反思用。 */
  private java.util.LinkedHashSet<String> curTextSet(String[] pkgOut) {
    AccessibilityNodeInfo rt = null;
    try { rt = getRootInActiveWindow(); } catch (Throwable e) {}
    if (pkgOut != null && pkgOut.length > 0) pkgOut[0] = rt != null ? s(rt.getPackageName()) : pkgOf();
    java.util.LinkedHashSet<String> texts = new java.util.LinkedHashSet<String>();
    if (rt != null) deltaCollect(rt, texts, new java.util.LinkedHashSet<String>(), new int[]{0}, 0);
    return texts;
  }

  /** v15.12 (R09-3)：delta 文本归一化——折叠空白/全角转半角/时间与纯数字串占位化，用于噪声阈值判定 */
  private static String dlNorm(String t) {
    if (t == null) return "";
    StringBuilder b = new StringBuilder();
    for (int i = 0; i < t.length(); i++) {
      char c = t.charAt(i);
      if (c == 0x3000) c = ' ';
      else if (c >= 0xFF01 && c <= 0xFF5E) c = (char) (c - 0xFEE0);
      b.append(c);
    }
    String x = b.toString().trim().replaceAll("\\s+", " ");
    x = x.replaceAll("\\d{1,2}:\\d{2}(:\\d{2})?", "#:#");
    if (x.matches("^[0-9#:./%+-]+$")) x = x.replaceAll("\\d+", "#");
    return x;
  }

  /** v15.12 (R09-4)：引号感知切分——双引号内的分隔符不切分，引号本身剥除 */
  private static java.util.List<String> splitQuoted(String s, char sep) {
    java.util.List<String> out = new java.util.ArrayList<String>();
    if (s == null) return out;
    StringBuilder cur = new StringBuilder();
    boolean q = false;
    for (int i = 0; i < s.length(); i++) {
      char c = s.charAt(i);
      if (c == '"') { q = !q; continue; }
      if (c == sep && !q) { out.add(cur.toString()); cur.setLength(0); continue; }
      cur.append(c);
    }
    out.add(cur.toString());
    return out;
  }

  private static String unqStr(String v) {
    if (v == null) return v;
    v = v.trim();
    if (v.length() >= 2 && v.startsWith("\"") && v.endsWith("\"")) return v.substring(1, v.length() - 1);
    return v;
  }

  private static int[] dlDeltaCounts(java.util.LinkedHashSet<String> pre, java.util.LinkedHashSet<String> cur) {
    int add = 0, rem = 0;
    if (pre != null && cur != null) {
      for (String t : cur) if (!pre.contains(t)) add++;
      for (String t : pre) if (!cur.contains(t)) rem++;
    }
    return new int[] {add, rem};
  }

  private void deltaCollect(AccessibilityNodeInfo n, java.util.LinkedHashSet<String> texts,
      java.util.LinkedHashSet<String> edits, int[] cnt, int d) {
    if (n == null || d > 32 || cnt[0] > 600) return;
    cnt[0]++;
    try {
      String t = tsv(s(n.getText())).trim();
      if (t.length() > 0 && t.length() <= 80) texts.add(t);
      String de = tsv(s(n.getContentDescription())).trim();
      if (de.length() > 0 && de.length() <= 80) texts.add(de);
      if (n.isEditable()) edits.add(tsv(s(n.getText())).trim());
    } catch (Throwable e) {}
    try { for (int i = 0; i < n.getChildCount(); i++) deltaCollect(n.getChild(i), texts, edits, cnt, d + 1); } catch (Throwable e) {}
  }

  /** 抓一份页面语义快照到内存（可选落盘），供 delta 做动作前/后对比（Reflector）。 */
  private String deltaCapture(String name, boolean save) {
    AccessibilityNodeInfo rt = null;
    try { rt = getRootInActiveWindow(); } catch (Throwable e) {}
    String pk = rt != null ? s(rt.getPackageName()) : pkgOf();
    java.util.LinkedHashSet<String> texts = new java.util.LinkedHashSet<String>();
    java.util.LinkedHashSet<String> edits = new java.util.LinkedHashSet<String>();
    if (rt != null) deltaCollect(rt, texts, edits, new int[]{0}, 0);
    String hs = screenHash();
    String hex = hs.startsWith("OK ") ? hs.substring(3).trim().split("\\s+")[0] : "";
    int sgv = scrollSig();
    String nm = name == null ? "" : name;
    dlName = nm; dlPkg = pk; dlSig = sgv; dlHash = hex; dlTexts = texts; dlEdits = edits; dlValid = true;
    if (save) {
      try {
        File dir = new File(getFilesDir(), "delta");
        if (!dir.exists()) dir.mkdirs();
        JSONObject o = new JSONObject();
        o.put("name", nm); o.put("pkg", pk); o.put("sig", sgv); o.put("hash", hex); o.put("t", System.currentTimeMillis());
        JSONArray ta = new JSONArray(); for (String t : texts) ta.put(t); o.put("texts", ta);
        JSONArray ea = new JSONArray(); for (String t : edits) ea.put(t); o.put("edits", ea);
        writeFile(new File(dir, (nm.length() == 0 ? "m0" : nm) + ".json"), o.toString());
      } catch (Throwable e) {}
    }
    return "OK delta mark=" + nm + " pkg=" + pk + " texts=" + texts.size() + " edits=" + edits.size() + " sig=" + sgv;
  }

  /** 页面差量：与基线快照比，给 verdict(changed/same/pkg) + added/removed/edits。 */
  private String deltaOp(Bundle b) {
    long t0 = System.currentTimeMillis();
    String mark = b.getString("mark", "");
    if (mark == null) mark = "";
    boolean reset = "1".equals(b.getString("reset")) || "true".equals(b.getString("reset"));
    if (reset) return deltaCapture(mark, true);
    String pk = ""; int psig = 0; String phash = "";
    java.util.LinkedHashSet<String> ptexts = new java.util.LinkedHashSet<String>();
    java.util.LinkedHashSet<String> pedits = new java.util.LinkedHashSet<String>();
    boolean have = false;
    if (mark.length() > 0) {
      if (dlValid && mark.equals(dlName)) {
        pk = dlPkg; psig = dlSig; phash = dlHash;
        ptexts = new java.util.LinkedHashSet<String>(dlTexts); pedits = new java.util.LinkedHashSet<String>(dlEdits); have = true;
      }
      if (!have) {
        try {
          File f = new File(new File(getFilesDir(), "delta"), mark + ".json");
          if (f.exists()) {
            JSONObject o = new JSONObject(readFile(f));
            pk = o.optString("pkg", ""); psig = o.optInt("sig", 0); phash = o.optString("hash", "");
            JSONArray ta = o.optJSONArray("texts");
            if (ta != null) for (int i = 0; i < ta.length(); i++) ptexts.add(ta.optString(i, ""));
            JSONArray ea = o.optJSONArray("edits");
            if (ea != null) for (int i = 0; i < ea.length(); i++) pedits.add(ea.optString(i, ""));
            have = true;
          }
        } catch (Throwable e) {}
      }
      if (!have) return "ERR: mark not found " + mark;
    } else {
      if (!dlValid) return "ERR: no baseline; delta reset=1 or do first";
      pk = dlPkg; psig = dlSig; phash = dlHash;
      ptexts = new java.util.LinkedHashSet<String>(dlTexts); pedits = new java.util.LinkedHashSet<String>(dlEdits);
    }
    AccessibilityNodeInfo rt = null;
    try { rt = getRootInActiveWindow(); } catch (Throwable e) {}
    String ck = rt != null ? s(rt.getPackageName()) : pkgOf();
    java.util.LinkedHashSet<String> ctexts = new java.util.LinkedHashSet<String>();
    java.util.LinkedHashSet<String> cedits = new java.util.LinkedHashSet<String>();
    if (rt != null) deltaCollect(rt, ctexts, cedits, new int[]{0}, 0);
    java.util.List<String> added = new ArrayList<String>();
    java.util.List<String> removed = new ArrayList<String>();
    for (String t : ctexts) if (!ptexts.contains(t)) added.add(t);
    for (String t : ptexts) if (!ctexts.contains(t)) removed.add(t);
    String hs = screenHash();
    String chash = hs.startsWith("OK ") ? hs.substring(3).trim().split("\\s+")[0] : "";
    int csig = scrollSig();
    boolean pkgChanged = !ck.equals(pk);
    boolean hashChanged = phash.length() > 0 && !phash.equals(chash);
    // v15.12 (R09-3)：小差量噪声阈值——归一化后仅时间/数字占位变化且差量 ≤ noise(默认2) → 不判 changed
    int noiseTh = clamp(parseInt(b.getString("noise"), 2), 0, 20);
    int addNorm = 0, remNorm = 0;
    if (noiseTh > 0 && (added.size() > 0 || removed.size() > 0)) {
      java.util.HashSet<String> pN = new java.util.HashSet<String>(), cN = new java.util.HashSet<String>();
      for (String t : ptexts) pN.add(dlNorm(t));
      for (String t : ctexts) cN.add(dlNorm(t));
      for (String t : cN) if (!pN.contains(t)) addNorm++;
      for (String t : pN) if (!cN.contains(t)) remNorm++;
    }
    boolean smallNoise = noiseTh > 0 && !pkgChanged && (added.size() > 0 || removed.size() > 0)
        && added.size() <= noiseTh && removed.size() <= noiseTh
        && ((addNorm == 0 && remNorm == 0) || !hashChanged);
    String verdict = pkgChanged ? "pkg" : (((!added.isEmpty() || !removed.isEmpty() || hashChanged) && !smallNoise) ? "changed" : (smallNoise ? "same" : ((!added.isEmpty() || !removed.isEmpty() || hashChanged) ? "changed" : "same")));
    StringBuilder sb = new StringBuilder("OK {\"verdict\":\"").append(verdict).append("\",\"mark\":\"").append(jesc(mark))
      .append("\",\"pkg\":\"").append(jesc(ck)).append("\",\"pkgChanged\":").append(pkgChanged ? 1 : 0)
      .append(",\"hashChanged\":").append(hashChanged ? 1 : 0)
      .append(",\"noise\":").append(smallNoise ? 1 : 0).append(",\"normDiff\":").append(addNorm + remNorm)
      .append(",\"sigChanged\":").append(csig != psig ? 1 : 0)
      .append(",\"nText\":").append(ctexts.size()).append(",\"nPrev\":").append(ptexts.size())
      .append(",\"addedN\":").append(added.size()).append(",\"removedN\":").append(removed.size())
      .append(",\"added\":[");
    int lim = 14;
    for (int i = 0; i < added.size() && i < lim; i++) { if (i > 0) sb.append(','); sb.append('"').append(jesc(added.get(i))).append('"'); }
    sb.append("],\"removed\":[");
    for (int i = 0; i < removed.size() && i < lim; i++) { if (i > 0) sb.append(','); sb.append('"').append(jesc(removed.get(i))).append('"'); }
    sb.append("],\"edits\":[");
    int en = 0;
    for (String e : cedits) {
      if (e.length() == 0) continue;
      if (en > 0) sb.append(',');
      sb.append('"').append(jesc(e)).append('"');
      if (++en >= 6) break;
    }
    sb.append("],\"ms\":").append(System.currentTimeMillis() - t0).append('}');
    return sb.toString();
  }

  // ==================== v14.9-flow: 列表滚动采集 + do 流控 ====================
  /** 列表滚动采集：逐屏聚合实体文本，跨屏去重计数；滚动到底或达上限自动停。
   *  scroll=N 最多滚几屏(默认3最大15) | max=M 最多收 M 条(默认60最大200) | q=关键词(空格/逗号分隔任一词命中)
   *  minlen=最短文本长度(默认2) | 无参 collect 即采当前屏。 */
  private String collectOp(Bundle b) {
    long t0 = System.currentTimeMillis();
    int maxScroll = clamp(parseInt(b.getString("scroll"), 3), 0, 15);
    int max = clamp(parseInt(b.getString("max"), 60), 1, 200);
    int minlen = clamp(parseInt(b.getString("minlen"), 2), 1, 12);
    String q = b.getString("q", b.getString("text", ""));
    if (q == null) q = "";
    q = q.trim().toLowerCase(java.util.Locale.ROOT);
    String[] terms = q.length() == 0 ? new String[0] : q.split("[\\s,，;；|]+");
    String pk = pkgOf();
    java.util.LinkedHashMap<String, Object[]> map = new java.util.LinkedHashMap<String, Object[]>();
    int scrolled = 0, a11yLast = 0, hitsTotal = 0;
    boolean endFlag = false;
    while (true) {
      java.util.List<AccessibilityNodeInfo> list = collectEntities(150, false);
      a11yLast = list.size();
      if (list.isEmpty()) break;
      for (int i = 0; i < list.size() && map.size() < max; i++) {
        AccessibilityNodeInfo n = list.get(i);
        String tx = tsv(s(n.getText())).trim();
        String de = tsv(s(n.getContentDescription())).trim();
        String lab = tx.length() > 0 ? tx : de;
        if (lab.length() < minlen || lab.length() > 120) continue;
        if (terms.length > 0) {
          String low = lab.toLowerCase(java.util.Locale.ROOT);
          boolean hit = false;
          for (int k = 0; k < terms.length; k++) if (terms[k].length() > 0 && low.contains(terms[k])) { hit = true; break; }
          if (!hit) continue;
        }
        hitsTotal++;
        Object[] it = map.get(lab);
        if (it == null) {
          Rect r = new Rect(); n.getBoundsInScreen(r);
          map.put(lab, new Object[] {tx, de, tsv(s(n.getViewIdResourceName())), roleOf(n),
              Integer.valueOf(r.centerX()), Integer.valueOf(r.centerY()), Integer.valueOf(1)});
        } else {
          it[6] = Integer.valueOf(((Integer) it[6]).intValue() + 1);
        }
      }
      if (map.size() >= max || scrolled >= maxScroll) break;
      if (!aimScrollOnce()) { endFlag = true; break; }
      scrolled++;
      try { Thread.sleep(300 + rnd.nextInt(80)); } catch (Throwable e) {}
    }
    if (a11yLast == 0 && map.isEmpty()) {
      int[] vb = null;
      try { visAt = 0; vb = visualDetect(); } catch (Throwable e) {}
      return "OK {\"pkg\":\"" + jesc(pk) + "\",\"n\":0,\"hits\":0,\"a11y\":0,\"scrolled\":0,\"end\":0,\"vis\":"
          + (vb == null ? 0 : vb.length / 4) + ",\"hint\":\"a11y empty: use scan/vistap/visfind\",\"items\":[],\"ms\":"
          + (System.currentTimeMillis() - t0) + "}";
    }
    StringBuilder sb = new StringBuilder("OK {\"pkg\":\"").append(jesc(pk)).append("\",\"n\":").append(map.size())
      .append(",\"hits\":").append(hitsTotal).append(",\"a11y\":").append(a11yLast).append(",\"scrolled\":").append(scrolled)
      .append(",\"end\":").append(endFlag ? 1 : 0).append(",\"ms\":").append(System.currentTimeMillis() - t0).append(",\"items\":[");
    int i = 0;
    for (java.util.Map.Entry<String, Object[]> e : map.entrySet()) {
      Object[] v = e.getValue();
      if (i > 0) sb.append(',');
      sb.append("{\"t\":\"").append(jesc((String) v[0])).append("\",\"d\":\"").append(jesc((String) v[1]))
        .append("\",\"r\":\"").append(jesc((String) v[2])).append("\",\"role\":\"").append(v[3])
        .append("\",\"cx\":").append(v[4]).append(",\"cy\":").append(v[5]).append(",\"n\":").append(v[6]).append('}');
      i++;
    }
    sb.append("]}");
    return sb.toString();
  }

  private boolean navWord(String v) {
    if (v == null) return true;
    String[] w = new String[] {"\u8fd4\u56de", "\u66f4\u591a", "\u5173\u95ed", "\u53d6\u6d88", "\u83dc\u5355",
      "\u641c\u7d22", "\u5206\u4eab", "\u8bbe\u7f6e", "\u9009\u9879", "\u4e0b\u4e00\u6b65", "\u4e0a\u4e00\u6b65"};
    for (int i = 0; i < w.length; i++) if (v.trim().equals(w[i])) return true;
    return false;
  }

  // ==================== v15.20-flow 批次C 实现 ====================

  /** waituntil：事件驱动等待。事件门由 onAccessibilityEvent 即时唤醒；事件未覆盖的变化靠 250ms 保守回退复核。 */
  private String waitUntil(Bundle b) {
    long timeout = Math.max(50L, parseLongDef(b.getString("timeout"), 5000L));
    String mode = b.getString("mode", "appear");
    boolean wantGone = "gone".equals(mode) || "disappear".equals(mode);
    boolean wantIdle = "idle".equals(mode) || "settle".equals(mode);
    int quietMs = clamp(parseInt(b.getString("quiet"), 300), 80, 2000);
    String wText = b.getString("text");
    String wDesc = b.getString("desc");
    String wId = b.getString("id");
    boolean wRegex = "1".equals(b.getString("regex")) || "true".equals(b.getString("regex"));
    long end = System.currentTimeMillis() + timeout;
    while (System.currentTimeMillis() < end) {
      if (Thread.currentThread().isInterrupted()) return "ERR: interrupted";
      if (wantIdle) {
        long age = System.currentTimeMillis() - lastEventAt;
        if (age >= quietMs) return "OK idle quiet=" + age + "ms events=" + eventCount;
      } else {
        List<AccessibilityNodeInfo> all = matches(wText, wDesc, wId, wRegex);
        if (wText != null && all.isEmpty()) all = matches(null, wText, wId, wRegex);
        boolean empty = all.isEmpty();
        if (!empty) {
          String line = "OK " + nodeLine(0, all.get(0));
          for (AccessibilityNodeInfo n : all) { try { n.recycle(); } catch (Throwable t) {} }
          if (wantGone) {} else return line;
        }
        if (wantGone && empty) return "OK gone";
      }
      synchronized (evGate) {
        long remain = end - System.currentTimeMillis();
        if (remain <= 0) break;
        try { evGate.wait(Math.min(remain, 250L)); } catch (InterruptedException ie) { return "ERR: interrupted"; }
      }
    }
    // 终态复核
    if (wantIdle) {
      long age = System.currentTimeMillis() - lastEventAt;
      if (age >= quietMs) return "OK idle quiet=" + age + "ms";
    } else if (!wantGone) {
      List<AccessibilityNodeInfo> all = matches(wText, wDesc, wId, wRegex);
      if (wText != null && all.isEmpty()) all = matches(null, wText, wId, wRegex);
      if (!all.isEmpty()) {
        String line = "OK " + nodeLine(0, all.get(0));
        for (AccessibilityNodeInfo n : all) { try { n.recycle(); } catch (Throwable t) {} }
        return line;
      }
    } else {
      List<AccessibilityNodeInfo> all = matches(wText, wDesc, wId, wRegex);
      if (wText != null && all.isEmpty()) all = matches(null, wText, wId, wRegex);
      if (all.isEmpty()) return "OK gone";
    }
    return "ERR: timeout";
  }

  /** wd：看门狗开关/状态（持久化，默认关闭）。 */
  private String wdControl(Bundle b) {
    String m = b.getString("mode", b.getString("value", "status"));
    if ("1".equals(m) || "on".equals(m) || "start".equals(m)) {
      wdOn = true;
      writeFile(new File(getFilesDir(), "wd.state"), "on");
      startWatchdog();
      return "OK wd=on " + (watchdog != null ? watchdog.status() : "");
    }
    if ("0".equals(m) || "off".equals(m) || "stop".equals(m)) {
      stopWatchdog();
      wdOn = false;
      writeFile(new File(getFilesDir(), "wd.state"), "off");
      return "OK wd=off";
    }
    return "OK " + (watchdog != null ? watchdog.status() : "{\"on\":0}");
  }

  private synchronized void startWatchdog() {
    if (watchdog != null) return;
    Watchdog wd = new Watchdog(new Watchdog.Host() {
      public boolean interactive() {
        try {
          android.os.PowerManager pm = (android.os.PowerManager) getSystemService(Context.POWER_SERVICE);
          return pm == null || pm.isInteractive();
        } catch (Throwable t) { return true; }
      }
      public void postMain(Runnable r) { try { main.post(r); } catch (Throwable t) {} }
      public boolean eventHealthy() {
        try {
          AccessibilityNodeInfo rt = getRootInActiveWindow();
          if (rt != null) { try { rt.recycle(); } catch (Throwable t) {} return true; }
        } catch (Throwable t) {}
        return (System.currentTimeMillis() - lastEventAt) < 60000L;
      }
      public void softRecover() { softReset(); }
      public void hardRecover() {
        try { android.os.Process.killProcess(android.os.Process.myPid()); } catch (Throwable t) {}
        System.exit(0);
      }
    }, 30000L, 60000L, 3, 3);
    watchdog = wd;
    wd.start();
  }

  private synchronized void stopWatchdog() {
    if (watchdog != null) { try { watchdog.stop(); } catch (Throwable t) {} watchdog = null; }
  }

  /** 软恢复：清掉可能被污染的缓存/热区，主线程仍存活时重建干净状态（不杀进程）。 */
  private void softReset() {
    try {
      entCache = new ArrayList<AccessibilityNodeInfo>();
      entSig = -1; entPkg = ""; entEvt = -1;
      visBoxes = null; visAt = 0; sigCacheAt = 0;
      synchronized (hotSpot) { hotSpot.clear(); }
    } catch (Throwable t) {}
  }

  /** vg：配置侧车地址（持久化）或发起一次 grounding 查询；任何不可用都静默回退，绝不影响主链路。 */
  private String vgControl(Bundle b) {
    String url = b.getString("url");
    if (url != null) {
      vgUrl = ("off".equals(url) || "0".equals(url)) ? "" : url.trim();
      writeFile(new File(getFilesDir(), "vg.url"), vgUrl);
      return "OK vg url=" + (vgUrl.isEmpty() ? "(off)" : vgUrl);
    }
    if (vgUrl.isEmpty()) return "OK {\"boxes\":[],\"via\":\"none\",\"reason\":\"no_url\"}";
    String target = b.getString("target", b.getString("text", ""));
    Bitmap bmp = shotBitmap();
    if (bmp == null) return "OK {\"boxes\":[],\"via\":\"none\",\"reason\":\"screenshot_failed\"}";
    try {
      int w = bmp.getWidth(), h = bmp.getHeight();
      int nw = clamp(parseInt(b.getString("width"), 480), 120, 720);
      int nh = Math.max(1, h * nw / w);
      Bitmap scaled = nw < w ? Bitmap.createScaledBitmap(bmp, nw, nh, true) : bmp;
      java.io.ByteArrayOutputStream bos = new java.io.ByteArrayOutputStream();
      scaled.compress(Bitmap.CompressFormat.JPEG, 82, bos);
      if (scaled != bmp) scaled.recycle();
      int[] boxes = GroundSide.ask(vgUrl, bos.toByteArray(), target);
      if (boxes == null) return "OK {\"boxes\":[],\"via\":\"none\",\"reason\":\"sidecar_unavailable\"}";
      StringBuilder sb = new StringBuilder("OK {\"via\":\"vg\",\"boxes\":[");
      for (int i = 0; i < boxes.length; i += 4) {
        if (i > 0) sb.append(',');
        sb.append('[').append(boxes[i]).append(',').append(boxes[i + 1]).append(',')
          .append(boxes[i + 2]).append(',').append(boxes[i + 3]).append(']');
      }
      return sb.append("]}").toString();
    } catch (Throwable t) {
      return "OK {\"boxes\":[],\"via\":\"none\",\"reason\":\"error\"}";
    } finally {
      try { bmp.recycle(); } catch (Throwable t) {}
    }
  }

  /** orbLocate：第四档兜底。原生分辨率灰度（不做独立缩放）→ OrbFeat 端到端 → 直接输出；fail-closed，找不到返回 null。 */
  private VisR orbLocate(Bundle b) {
    String tpls = b.getString("tpl");
    if (tpls == null || tpls.trim().isEmpty()) return null;
    Bitmap tplB = loadTplOne(tpls.split("\\|")[0].trim());
    if (tplB == null) return null;
    Bitmap sb = shotBitmap();
    if (sb == null) { recycleIfNotCached(tplB); return null; }
    // 模板必须能放进屏幕，否则无意义
    if (tplB.getWidth() > sb.getWidth() || tplB.getHeight() > sb.getHeight()) {
      recycleIfNotCached(tplB);
      try { sb.recycle(); } catch (Throwable e) {}
      return null;
    }
    try {
      // 同一物理尺度（原生）灰度，不各自缩放——独立重采样会引入结构性差异使描述子失效。
      int[] sg = VisionMatch.gray(sb, sb.getWidth(), sb.getHeight());
      int[] tg = VisionMatch.gray(tplB, tplB.getWidth(), tplB.getHeight());
      int fastT = clamp(parseInt(b.getString("orbt"), 18), 5, 60);
      int step = clamp(parseInt(b.getString("orbstep"), 1), 1, 4);
      OrbFeat.Result or = OrbFeat.locate(sg, sb.getWidth(), sb.getHeight(),
          tg, tplB.getWidth(), tplB.getHeight(), fastT, step, 250, 0.75, 80, 6, 6);
      if (or == null) { recycleIfNotCached(tplB); return null; }
      // 坐标已是原生分辨率，直接使用，无需缩放映射
      int cx = or.cx, cy = or.cy;
      int wpx = tplB.getWidth(), hpx = tplB.getHeight();
      VisionMatch.Hit hit = new VisionMatch.Hit(cx - wpx / 2, cy - hpx / 2, wpx, hpx, 1.0f);
      hit.subX = cx; hit.subY = cy;
      VisR r = new VisR();
      r.hits = new ArrayList<VisionMatch.Hit>(); r.hits.add(hit);
      r.via = "orb"; r.tries = 4; r.bestScore = 1.0f; r.thresh = 0.9f;
      r.screenW = sb.getWidth(); r.screenH = sb.getHeight();
      r.refined = true; r.orbInliers = or.inliers; r.orbMatches = or.matches;
      recycleIfNotCached(tplB);
      return r;
    } catch (Throwable t) {
      recycleIfNotCached(tplB);
      return null;
    } finally {
      try { sb.recycle(); } catch (Throwable e) {}
    }
  }
}



