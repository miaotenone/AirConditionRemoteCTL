#include "portal_page.h"

namespace {
const char kPortalPage[] = R"portal(<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="color-scheme" content="light">
<meta name="referrer" content="no-referrer">
<title>空调网关 · 网络设置</title>
<link rel="icon" href="data:,">
<style>
:root{--ice:#edf5f8;--paper:#fff;--ink:#213e48;--muted:#526c77;--line:#cbdde4;--teal:#086c70;--wash:#e9f6f4;--error:#a1372c;--error-wash:#fff2ed;--focus:#145ca8}
*{box-sizing:border-box}
body{margin:0;background:var(--ice);color:var(--ink);font:15px/1.6 -apple-system,BlinkMacSystemFont,"PingFang SC","Hiragino Sans GB","Microsoft YaHei","Noto Sans CJK SC",sans-serif}
button,input,select,summary{font:inherit}
button,a,input,summary{-webkit-tap-highlight-color:transparent}
button,a,summary{touch-action:manipulation}
button{cursor:pointer}
button:disabled{cursor:default;opacity:.6}
button:focus-visible,input:focus-visible,select:focus-visible,summary:focus-visible,a:focus-visible{outline:3px solid var(--focus);outline-offset:3px}
[hidden]{display:none!important}
.shell{max-width:700px;margin:30px auto;padding:0 20px}
.masthead{display:flex;align-items:center;gap:12px;margin:0 0 20px}
.mark{width:42px;height:42px;border:1px solid #b4d2db;border-radius:9px;display:grid;place-items:center;background:#f8fcfd;color:var(--teal);flex-shrink:0}
.mark svg{width:25px;height:25px}
.product{font-size:18px;font-weight:700;letter-spacing:.06em}
.local{margin-left:auto;font-size:12px;color:var(--muted);border-left:1px solid #b4cdd6;padding-left:13px}
.console{background:var(--paper);border:1px solid #bfd3dc;border-radius:12px;overflow:hidden}
.status-rail{padding:12px 24px;background:#e2f0f3;border-bottom:1px solid #bfd3dc;font-size:12px;display:flex;align-items:center;gap:9px}
.led{height:7px;width:7px;border-radius:50%;background:var(--teal);flex-shrink:0}
.intro{padding:24px 26px 18px}
h1{font-size:27px;line-height:1.35;letter-spacing:.015em;margin:0 0 9px;font-weight:700}
p{margin:0}
.intro p{color:var(--muted);font-size:14px}
#connection-state,#mqtt-state{color:var(--teal);font-size:13px;overflow-wrap:anywhere}
#connection-state{margin-top:12px}
#mqtt-state{color:var(--muted)}
.section{padding:0 26px 22px}
.section-title{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:9px}
h2,legend{font-size:16px;font-weight:700;margin:0;padding:0}
.quiet-button{min-height:42px;border:1px solid var(--line);border-radius:6px;padding:7px 12px;background:#f8fbfc;color:var(--teal);font-size:13px;white-space:nowrap}
.quiet-button:hover:not(:disabled){background:var(--wash);border-color:var(--teal)}
.hint{font-size:12px;color:var(--muted);overflow-wrap:anywhere}
#saved-network{margin-bottom:8px}
#scan-message{margin:8px 0 9px;min-height:20px}
fieldset{margin:0;padding:0;border:0;min-width:0}
.sr-only{position:absolute;width:1px;height:1px;padding:0;overflow:hidden;clip:rect(0,0,0,0);white-space:nowrap;border:0}
.network-list{border:1px solid var(--line);border-radius:7px;overflow:hidden}
.network-row{min-height:57px;padding:9px 12px;display:flex;gap:11px;align-items:center;cursor:pointer;background:var(--paper)}
.network-row+.network-row{border-top:1px solid #dde8ec}
.network-row:has(input:checked){background:var(--wash);box-shadow:inset 3px 0 var(--teal)}
.network-row:hover{background:#f0f7f9}
input[type=radio],input[type=checkbox]{accent-color:var(--teal);height:18px;width:18px;flex-shrink:0;margin:0}
.network-copy{min-width:0;flex:1}
.ssid{display:block;font-size:14px;font-weight:600;overflow-wrap:anywhere;unicode-bidi:plaintext}
.network-meta{display:block;font-size:11px;color:var(--muted);margin-top:1px}
.signal{display:flex;gap:2px;align-items:flex-end;height:18px;flex-shrink:0;color:var(--teal);margin-left:3px}
.signal i{display:block;width:3px;background:currentColor;border-radius:1px}
.signal i:nth-child(1){height:4px}.signal i:nth-child(2){height:8px}.signal i:nth-child(3){height:12px}.signal i:nth-child(4){height:16px}
.signal i.off{background:#c9d9de}
.manual-choice{margin-top:8px;border:1px dashed #bfd1d9;border-radius:6px;min-height:45px}
.manual-choice .ssid{font-size:13px;font-weight:400}
.field{margin-top:17px;min-width:0}
.field>label{display:block;font-size:13px;font-weight:600;margin-bottom:6px}
input:not([type=radio]):not([type=checkbox]):not([type=hidden]),select{width:100%;min-width:0;min-height:45px;border:1px solid #a8c1cc;border-radius:6px;background:#fff;color:var(--ink);padding:9px 11px;font-size:16px;line-height:1.4}
input::placeholder{color:#687e88;font-size:13px;opacity:1}
input:disabled{background:#eef3f5!important;color:var(--muted)}
.password-field{position:relative}
.password-field input{padding-right:68px!important}
.password-toggle{position:absolute;right:4px;top:4px;min-height:37px;min-width:54px;padding:4px 8px;border:0;background:#edf5f7;border-radius:4px;color:var(--teal);font-size:12px}
.checkbox-label{display:flex;align-items:center;gap:9px;min-height:44px;font-size:12px;margin-top:5px;cursor:pointer}
#wifi-security-hint{min-height:20px}
details{border-top:1px solid var(--line);border-bottom:1px solid var(--line);background:#f7fafb}
summary{padding:17px 26px;cursor:pointer;font-size:14px;font-weight:600;color:var(--ink)}
.summary-note{font-size:12px;color:var(--muted);font-weight:400;margin-left:8px}
.advanced{padding:0 26px 22px}
.advanced>p{margin-top:2px}
.field-grid{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1fr);gap:0 18px}
.wide{grid-column:1/-1}
.backup-row{display:flex;gap:8px}
.backup-row input{flex:1}
#mqtt-add{margin:12px 0 6px}
.actions{padding:20px 26px 23px}
#save-message{font-size:13px;overflow-wrap:anywhere;min-height:43px;border-left:3px solid #a8c6d0;padding:1px 0 1px 11px;margin-bottom:15px}
#save-message[data-tone=error]{border-color:var(--error);color:var(--error)}
#save-message[data-tone=success]{border-color:var(--teal);color:var(--teal)}
#save-message[data-tone=working]{border-color:var(--teal)}
#save-progress{display:block;width:100%;height:5px;margin:-2px 0 14px;accent-color:var(--teal)}
.primary{width:100%;min-height:47px;padding:10px 16px;border:1px solid #075b60;border-radius:6px;background:var(--teal);color:white;font-size:15px;font-weight:600;letter-spacing:.04em}
.primary:hover:not(:disabled){background:#07595d}
.save-note{font-size:11px;text-align:center;margin-top:9px;color:var(--muted)}
footer{display:flex;align-items:center;justify-content:space-between;gap:14px;padding:16px 2px 12px;font-size:12px;color:var(--muted)}
footer a{color:var(--muted);text-underline-offset:4px;min-height:44px;display:inline-flex;align-items:center;white-space:nowrap}
noscript{display:block;padding:20px;color:var(--error);background:var(--error-wash)}
@media(max-width:480px){.shell{margin:18px auto;padding:0 13px}.masthead{margin-bottom:15px}.product{font-size:16px}.local{font-size:11px;padding-left:10px}.status-rail{padding:11px 18px}.intro{padding:21px 18px 17px}h1{font-size:25px}.section{padding:0 18px 20px}.advanced{padding:0 18px 20px}summary{padding:16px 18px}.actions{padding:19px 18px 21px}.summary-note{margin-left:4px}.network-row{padding-left:10px;padding-right:10px}.field-grid{gap:0 12px}footer{align-items:flex-start}footer p{padding-top:10px;max-width:190px}}
@media(prefers-reduced-motion:reduce){*,*::before,*::after{animation:none!important;transition:none!important;scroll-behavior:auto!important}}
</style>
</head>
<body>
<main class="shell">
  <header class="masthead">
    <div class="mark" aria-hidden="true"><svg viewBox="0 0 32 32" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"><path d="M16 3v26M5 9.5l22 13M5 22.5l22-13M11.5 5.5L16 10l4.5-4.5M11.5 26.5L16 22l4.5 4.5M5 14.5l6-1.5-1.5-6M22.5 25l-1.5-6 6-1.5M5 17.5l6 1.5-1.5 6M22.5 7L21 13l6 1.5"/></svg></div>
    <span class="product">空调网关</span><span class="local">设备本地设置<br>无需互联网</span>
  </header>
  <div class="console">
    <div class="status-rail"><span class="led" aria-hidden="true"></span><span id="portal-state">正在读取设置热点状态…</span></div>
    <div class="intro">
      <h1>连接家庭 Wi-Fi</h1>
      <p>选择家庭网络，建议使用 2.4 GHz Wi-Fi。</p>
      <p id="connection-state" role="status">正在读取设备连接状态…</p>
      <p id="mqtt-state" role="status"></p>
    </div>
    <noscript>请在浏览器中开启 JavaScript，再重新打开本页。所有设置均在设备本地处理。</noscript>
    <form id="setup-form" method="post" action="/save">
      <section class="section" aria-labelledby="wifi-heading">
        <div class="section-title"><h2 id="wifi-heading">附近的网络</h2><button class="quiet-button" id="refresh" type="button">刷新网络</button></div>
        <p id="saved-network" class="hint">正在读取已保存的网络…</p>
        <fieldset aria-describedby="scan-message">
          <legend class="sr-only">选择 Wi-Fi 网络</legend>
          <div id="networks" class="network-list" hidden></div>
          <label class="network-row manual-choice"><input type="radio" name="network-choice" id="manual-choice" value="manual"><span class="ssid">手动输入 / 隐藏网络</span></label>
        </fieldset>
        <p id="scan-message" class="hint" role="status">正在查找附近的 Wi-Fi…</p>
        <input type="hidden" id="wifi-ssid" name="wifi_ssid" value="">
        <div id="manual-field" class="field" hidden><label for="manual-ssid">网络名称 (SSID)</label><input id="manual-ssid" type="text" autocomplete="off" autocapitalize="none" spellcheck="false" maxlength="32" aria-describedby="manual-hint" disabled><p id="manual-hint" class="hint">请完整输入名称，区分大小写；最多 32 字节。</p></div>
        <div class="field"><label for="wifi-pass">Wi-Fi 密码</label><div class="password-field"><input id="wifi-pass" name="wifi_pass" type="password" autocomplete="new-password" autocapitalize="none" spellcheck="false" maxlength="64" placeholder="留空保留已保存密码" aria-describedby="wifi-security-hint"><button type="button" id="wifi-toggle" class="password-toggle" aria-label="显示 Wi-Fi 密码" aria-controls="wifi-pass" aria-pressed="false">显示</button></div></div>
        <label class="checkbox-label"><input id="wifi-open" type="checkbox" name="wifi_open" value="1">无密码网络（清除已保存密码）</label>
        <p id="wifi-security-hint" class="hint">密码留空不会删除原有密码。</p>
      </section>
      <details>
        <summary>高级设置<span class="summary-note">空调品牌 / MQTT / 设备信息</span></summary>
        <div class="advanced">
          <p class="hint">只改 MQTT 时，无需重选 Wi-Fi 或重填密码。</p>
          <div class="field-grid">
            <div class="field wide"><label for="brand-picker">空调品牌与码组</label><select id="brand-picker" disabled></select></div>
            <div class="field wide" id="manual-brand-field" hidden><label for="brand">空调品牌代码</label><input id="brand" name="brand" type="text" pattern="[0-9a-fA-F]{2}" maxlength="2" autocomplete="off" autocapitalize="characters" spellcheck="false" aria-describedby="brand-hint" disabled><p class="hint" id="brand-hint">输入两位十六进制数，00–FF。</p></div>
            <div class="field wide">
              <label for="mqtt-host">MQTT 服务器</label>
              <input id="mqtt-host" name="mqtt_host" type="text" autocomplete="off" autocapitalize="none" spellcheck="false" placeholder="主地址，如 192.168.1.27" aria-describedby="mqtt-host-hint" disabled>
              <div id="mqtt-backups"></div>
              <template id="mqtt-backup">
                <div class="field">
                  <label></label>
                  <div class="backup-row">
                    <input type="text" autocomplete="off" autocapitalize="none" spellcheck="false" placeholder="主机名或 IPv4，可带端口" aria-describedby="mqtt-host-hint">
                    <button type="button" class="quiet-button">移除</button>
                  </div>
                </div>
              </template>
              <button type="button" id="mqtt-add" class="quiet-button" disabled>添加备用地址</button>
              <p class="hint" id="mqtt-host-hint">最多 3 个备用地址。连续两次连接失败后按顺序切换。每行填一个地址，端口可单独指定，如 broker.lan:1884。</p>
            </div>
            <div class="field"><label for="mqtt-port">MQTT 端口</label><input id="mqtt-port" name="mqtt_port" type="number" inputmode="numeric" min="1" max="65535" placeholder="1883"></div>
            <div class="field"><label for="mqtt-user">MQTT 用户名</label><input id="mqtt-user" name="mqtt_user" type="text" autocomplete="off" autocapitalize="none" spellcheck="false"></div>
            <div class="field wide"><label for="mqtt-pass">MQTT 密码</label><div class="password-field"><input id="mqtt-pass" name="mqtt_pass" type="password" autocomplete="new-password" spellcheck="false" placeholder="留空保留已保存密码" aria-describedby="mqtt-password-hint"><button type="button" id="mqtt-toggle" class="password-toggle" aria-label="显示 MQTT 密码" aria-controls="mqtt-pass" aria-pressed="false">显示</button></div><p id="mqtt-password-hint" class="hint">设备不会返回已保存的密码。</p></div>
            <div class="field"><label for="topic-prefix">主题前缀</label><input id="topic-prefix" name="topic_prefix" type="text" autocomplete="off" autocapitalize="none" spellcheck="false"></div>
            <div class="field"><label for="device-name">设备名称</label><input id="device-name" name="device_name" type="text" autocomplete="off" autocapitalize="none" spellcheck="false"></div>
          </div>
        </div>
      </details>
      <div class="actions">
        <p id="save-message" role="status" aria-live="polite" aria-atomic="true">新网络先测试，连接成功后才保存；失败保留原有 Wi-Fi。</p>
        <progress id="save-progress" aria-label="Wi-Fi 连接进度" hidden></progress>
        <button class="primary" id="save-button" type="submit" disabled>保存设置</button>
        <p class="save-note">保存期间，请保持手机连接设备的设置热点。</p>
      </div>
    </form>
  </div>
  <footer><p>此页只在设备本地运行。关闭热点后，本地控制仍可使用。</p><a href="/exit">关闭设置热点</a></footer>
</main>
<script>
(() => {
  'use strict';
  const $ = id => document.getElementById(id);
  const form = $('setup-form');
  const dirty = new Map();
  let revision = 0;
  const state = {config: null, networks: [], selection: null,
    scanBusy: false, scanTimer: null, statusBusy: false, statusTimer: null,
    saving: false, accepted: false, uncertain: false, requestId: null,
    epoch: 0, localError: false, submitted: null};
  const messages = {
    'Setup AP open': '设置热点已开启。',
    'Setup AP closed; local ready': '设置热点已关闭，本地控制仍可使用。',
    'Setup AP failed to start': '设置热点启动失败，请在设备上重新开启。',
    'Portal allocation failed': '设备暂时无法启动设置页，请稍后重试。',
    'Testing WiFi; old config kept': '正在测试 Wi-Fi（最多约 20 秒），原有 Wi-Fi 设置暂不更改。',
    'WiFi failed; old config kept': 'Wi-Fi 连接失败，原有 Wi-Fi 设置已保留。请检查密码与信号后重试。',
    'WiFi authentication timed out; old config kept': 'Wi-Fi 认证超时，原有 Wi-Fi 设置已保留。请检查信号后重试。',
    'WiFi handshake timed out; old config kept': 'Wi-Fi 安全握手超时，原有 Wi-Fi 设置已保留。请检查信号和路由器的加密设置后重试。',
    'WiFi authentication failed; old config kept': 'Wi-Fi 认证失败，原有 Wi-Fi 设置已保留。请核对密码和路由器的加密设置后重试。',
    'WiFi not found; old config kept': '未找到所选 Wi-Fi，原有 Wi-Fi 设置已保留。请检查网络名称、2.4 GHz 设置与信号。',
    'WiFi tested and saved': 'Wi-Fi 连接成功，新网络已保存。',
    'Settings saved': '设置已保存。',
    'Settings saved. Blank values preserved.': '设置已保存，空白项保留原有值。',
    'Configuration write failed': '设置写入失败，原有 Wi-Fi 设置已保留。请重试。',
    'Configuration worker not ready': '设备尚未准备好，请稍后重试。',
    'Configuration contains NUL bytes': '设置包含无效字符，请检查输入内容。',
    'SSID must be 1..32 printable bytes': '网络名称须为 1–32 字节，且不能包含控制字符。',
    'WiFi password too long or invalid': 'Wi-Fi 密码过长或含有无效字符。',
    'WiFi password: 8..63 bytes or 64 hex': 'Wi-Fi 密码须为 8–63 字节，或 64 位十六进制密钥。',
    '64-byte WiFi password must be hex': '64 位 Wi-Fi 密钥只能使用十六进制字符。',
    'MQTT host too long or invalid': '请检查 MQTT 地址，每个主机名最多 63 个字符。',
    'MQTT host: use hostname or IPv4, not URL': 'MQTT 服务器请填写主机名或 IPv4 地址，不要包含协议或路径。',
    'MQTT host: at most 4 addresses': 'MQTT 服务器最多填写 1 个主地址和 3 个备用地址。',
    'MQTT user too long or invalid': 'MQTT 用户名过长或无效。',
    'MQTT password too long or invalid': 'MQTT 密码过长或无效。',
    'MQTT port must be 1..65535': 'MQTT 端口须为 1–65535。',
    'Topic prefix too long or invalid': '主题前缀过长或无效。',
    'Topic prefix required': '请填写主题前缀。',
    'Topic prefix cannot contain spaces or +/#': '主题前缀不能包含空格或 + / #。',
    'Device name too long or invalid': '设备名称过长或无效。',
    'Device name required': '请填写设备名称。',
    'Device name: use letters, digits, hyphen': '设备名称只能使用英文字母、数字和短横线。',
    'Brand must be hex 00..FF': '空调品牌代码须为两位十六进制数（00–FF）。',
    'Scan failed': '扫描失败，可刷新重试或手动输入网络名称。',
    'WiFi scan failed': '扫描失败，可刷新重试或手动输入网络名称。',
    'WiFi scan failed; refresh to retry': '扫描失败，可刷新重试或手动输入网络名称。',
    'Scanning WiFi': '正在查找附近的 Wi-Fi…',
    'WiFi test in progress': '设备正在测试连接，稍后自动继续查找网络…'
  };
  function translated(value, fallback) {
    if (typeof value !== 'string' || !value.trim()) return fallback;
    return Object.prototype.hasOwnProperty.call(messages, value) ? messages[value] : value;
  }
  function notify(text, tone = '') {
    $('save-message').textContent = text;
    $('save-message').dataset.tone = tone;
  }
  function buttons() {
    $('save-button').disabled = !state.config || state.saving;
    $('save-progress').hidden = !state.saving;
  }
  async function request(url, options = {}) {
    const controller = new AbortController();
    // The ESP32 also handles MQTT in this task: DNS alone can take 15 seconds.
    const timer = setTimeout(() => controller.abort(), 22000);
    try {
      const response = await fetch(url, {...options, cache: 'no-store', signal: controller.signal});
      const text = await response.text();
      if (!response.ok) {
        const error = new Error(text);
        error.http = response.status;
        throw error;
      }
      return text;
    } finally { clearTimeout(timer); }
  }
  async function json(url) { return JSON.parse(await request(url)); }
  function edited(name) { dirty.set(name, ++revision); }
  form.addEventListener('input', event => {
    if (event.target.name && event.target.name !== 'network-choice') edited(event.target.name);
  });
  const backups = $('mqtt-backups');
  function numberBackups() {
    Array.from(backups.children).forEach((row, index) => {
      const id = 'mqtt-backup-' + (index + 1);
      const label = '备用地址 ' + (index + 1);
      row.querySelector('input').id = id;
      row.querySelector('label').htmlFor = id;
      row.querySelector('label').textContent = label;
      row.querySelector('button').setAttribute('aria-label', '移除' + label);
    });
    $('mqtt-add').disabled = backups.childElementCount >= 3;
  }
  function addBackup(value) {
    const row = $('mqtt-backup').content.firstElementChild.cloneNode(true);
    const input = row.querySelector('input');
    input.value = value;
    input.addEventListener('input', () => edited('mqtt_host'));
    row.querySelector('button').addEventListener('click', () => {
      row.remove(); numberBackups(); edited('mqtt_host');
      $('mqtt-add').focus();
    });
    backups.append(row);
    numberBackups();
    return input;
  }
  $('mqtt-add').addEventListener('click', () => {
    edited('mqtt_host');
    addBackup('').focus();
  });
  function brokerList(text) {
    return text.split(/[,;\s]+/).filter(Boolean);
  }
  function showBrokers(text) {
    const [primary, ...others] = brokerList(text);
    $('mqtt-host').value = primary || '';
    $('mqtt-host').disabled = false;
    backups.replaceChildren();
    $('mqtt-add').disabled = false;
    others.forEach(addBackup);
  }
  function showBrandCode() {
    const manual = $('brand-picker').value === 'custom';
    $('manual-brand-field').hidden = !manual;
    $('brand').disabled = !manual;
  }
  function loadBrands(config) {
    const picker = $('brand-picker');
    for (const group of config.brand_groups || []) {
      for (let n = group.first; n <= group.last; ++n) {
        const code = n.toString(16).toUpperCase().padStart(2, '0');
        picker.add(new Option(group.name + ' · ' + code, code));
      }
    }
    picker.add(new Option('自定义 / 手动输入', 'custom'));
    picker.value = config.brand.toUpperCase();
    if (picker.selectedIndex < 0) {
      picker.value = 'custom';
      $('brand').value = config.brand.toUpperCase();
    }
    picker.disabled = false;
    showBrandCode();
  }
  $('brand-picker').addEventListener('change', () => { showBrandCode(); edited('brand'); });
  function securityHint() {
    const open = $('wifi-open').checked;
    $('wifi-pass').disabled = open;
    $('wifi-toggle').disabled = open;
    $('wifi-security-hint').textContent = open
      ? '这是无密码网络，保存时将清除已保存的 Wi-Fi 密码。'
      : (state.config && state.config.wifi_password_saved
        ? '已保存密码；留空继续使用。更换网络时请确认密码是否相同。'
        : '未保存 Wi-Fi 密码。加密网络请填写密码。');
  }
  function chooseNetwork(network) {
    edited('wifi_ssid'); edited('wifi_open');
    state.selection = network;
    $('wifi-ssid').value = network.ssid;
    $('manual-field').hidden = true;
    $('manual-ssid').required = false;
    $('manual-ssid').disabled = true;
    $('wifi-open').checked = !network.secure;
    securityHint();
  }
  function networkRow(network, index) {
    const label = document.createElement('label');
    label.className = 'network-row';
    const radio = document.createElement('input');
    radio.type = 'radio'; radio.name = 'network-choice'; radio.value = String(index);
    radio.checked = !$('manual-choice').checked && (state.selection
      ? state.selection.ssid === network.ssid
      : !!state.config && state.config.wifi_ssid === network.ssid);
    radio.addEventListener('change', () => chooseNetwork(network));
    const copy = document.createElement('span'); copy.className = 'network-copy';
    const name = document.createElement('span'); name.className = 'ssid';
    name.textContent = network.ssid;
    const meta = document.createElement('span'); meta.className = 'network-meta';
    const signal = Number.isFinite(network.rssi) ? network.rssi + ' dBm' : '本次未扫描到';
    const saved = state.config && state.config.wifi_ssid === network.ssid ? ' / 已保存' : '';
    meta.textContent = (network.secure ? '加密' : '开放') + ' / ' + signal + saved;
    copy.append(name, meta); label.append(radio, copy);
    if (Number.isFinite(network.rssi)) {
      const bars = document.createElement('span'); bars.className = 'signal';
      bars.setAttribute('aria-hidden', 'true');
      const strength = network.rssi >= -55 ? 4 : network.rssi >= -67 ? 3 : network.rssi >= -75 ? 2 : 1;
      for (let n = 0; n < 4; ++n) {
        const bar = document.createElement('i');
        if (n >= strength) bar.className = 'off';
        bars.append(bar);
      }
      label.append(bars);
    }
    return label;
  }
  function renderNetworks() {
    const nodes = state.networks.map(networkRow);
    if (state.selection && !state.networks.some(n => n.ssid === state.selection.ssid)) {
      nodes.push(networkRow({...state.selection, rssi: null}, nodes.length));
    }
    $('networks').replaceChildren(...nodes);
    $('networks').hidden = nodes.length === 0;
  }
  $('manual-choice').addEventListener('change', () => {
    edited('wifi_ssid'); edited('wifi_open'); state.selection = null;
    $('manual-field').hidden = false;
    $('manual-ssid').disabled = false;
    $('manual-ssid').required = true;
    $('wifi-ssid').value = $('manual-ssid').value;
    $('wifi-open').checked = false;
    securityHint();
    $('manual-ssid').focus();
  });
  $('manual-ssid').addEventListener('input', () => {
    edited('wifi_ssid');
    $('wifi-ssid').value = $('manual-ssid').value;
    const length = new TextEncoder().encode($('manual-ssid').value).length;
    $('manual-ssid').setCustomValidity(length > 32 ? '网络名称最多为 32 字节，请缩短名称。' : '');
  });
  $('wifi-open').addEventListener('change', securityHint);
  function passwordToggle(buttonId, inputId, name) {
    $(buttonId).addEventListener('click', () => {
      const show = $(inputId).type === 'password';
      $(inputId).type = show ? 'text' : 'password';
      $(buttonId).textContent = show ? '隐藏' : '显示';
      $(buttonId).setAttribute('aria-label', (show ? '隐藏 ' : '显示 ') + name + ' 密码');
      $(buttonId).setAttribute('aria-pressed', String(show));
    });
  }
  passwordToggle('wifi-toggle', 'wifi-pass', 'Wi-Fi');
  passwordToggle('mqtt-toggle', 'mqtt-pass', 'MQTT');
  function savedHints() {
    const config = state.config;
    $('saved-network').textContent = config.wifi_ssid
      ? '已保存网络：' + config.wifi_ssid + '。不更改 Wi-Fi 时，无需重新选择。'
      : '尚未保存网络。请选择一个网络，或手动输入名称。';
    $('wifi-pass').placeholder = config.wifi_password_saved ? '已保存密码，留空继续使用' : '输入所选网络的密码';
    $('mqtt-password-hint').textContent = config.mqtt_password_saved
      ? '已保存 MQTT 密码；留空继续使用。设备不会返回密码。'
      : '尚未保存 MQTT 密码；无需认证时可留空。';
  }
  async function loadConfig() {
    try {
      const config = await json('/api/config');
      if (!config || typeof config.wifi_ssid !== 'string' || typeof config.brand !== 'string') {
        throw new Error('Invalid config');
      }
      state.config = config;
      loadBrands(config);
      showBrokers(config.mqtt_host || '');
      for (const name of ['mqtt_port', 'mqtt_user', 'topic_prefix', 'device_name']) {
        if (!dirty.has(name)) form.elements.namedItem(name).value = config[name] == null ? '' : config[name];
      }
      savedHints();
      renderNetworks(); securityHint(); buttons();
    } catch (_) {
      state.localError = true;
      notify('读取已保存设置失败。请确认手机仍连接设置热点，然后重新打开本页。', 'error');
    }
  }
  async function scan(refresh = false) {
    if (state.scanBusy) return;
    clearTimeout(state.scanTimer); state.scanBusy = true;
    $('refresh').disabled = true;
    $('networks').setAttribute('aria-busy', 'true');
    $('scan-message').textContent = '正在查找附近的 Wi-Fi…';
    let repeat = false;
    try {
      const data = await json('/api/scan' + (refresh ? '?refresh=1' : ''));
      if (data.state === 'ready' && Array.isArray(data.networks)) {
        state.networks = data.networks.filter(n => n && typeof n.ssid === 'string' && n.ssid.length).slice(0, 20);
        renderNetworks();
        $('scan-message').textContent = state.networks.length
          ? '找到 ' + state.networks.length + ' 个网络。信号越强，连接越稳定。'
          : '未找到网络。可刷新重试，或手动输入 / 连接隐藏网络。';
      } else if (data.state === 'scanning' || data.state === 'busy') {
        repeat = true;
        $('scan-message').textContent = data.state === 'busy'
          ? '设备正在测试连接，稍后自动继续查找网络…' : '正在查找附近的 Wi-Fi…';
      } else {
        $('scan-message').textContent = translated(data.message, '扫描失败，可刷新重试或手动输入网络名称。');
      }
    } catch (_) {
      $('scan-message').textContent = '扫描请求失败。请检查设置热点连接，可刷新重试或手动输入。';
    } finally {
      state.scanBusy = false;
      $('networks').setAttribute('aria-busy', String(repeat));
      $('refresh').disabled = repeat;
      if (repeat) state.scanTimer = setTimeout(() => scan(), 800);
    }
  }
  $('refresh').addEventListener('click', () => scan(true));
  function acknowledgeEdits(wifiSaved) {
    const saved = state.submitted;
    if (!saved) return;
    if (saved.brand) state.config.brand = saved.brand;
    if (saved.brokers) state.config.mqtt_host = saved.brokers;
    if (dirty.has('mqtt_host') && dirty.get('mqtt_host') <= saved.revision)
      showBrokers(state.config.mqtt_host || '');
    // Keep edits made while this request was in flight. Wi-Fi commits after its probe.
    for (const [name, version] of dirty) {
      if (version <= saved.revision && (wifiSaved || !name.startsWith('wifi_'))) dirty.delete(name);
    }
  }
  function renderStatus(data, canComplete) {
    $('portal-state').textContent = data.portal_persistent
      ? '设置热点手动开启，关闭前保持可用'
      : '设置热点自动开启，剩余 ' + Math.max(0, Number(data.seconds) || 0) + ' 秒';
    $('connection-state').textContent = data.wifi_pending || data.result === 'testing'
      ? '正在测试 Wi-Fi 连接…'
      : (data.wifi_connected ? 'Wi-Fi 已连接' + (data.ip ? '，IP ' + data.ip : '') : 'Wi-Fi 未连接，本地控制可用');
    $('mqtt-state').textContent = data.mqtt_endpoint
      ? (data.mqtt_connected ? 'MQTT 已连接：' : 'MQTT 未连接，当前地址：') + data.mqtt_endpoint + ':' + data.mqtt_port
      : 'MQTT 暂无连接地址';
    if (state.localError || !canComplete) return;
    // A transport error says nothing about delivery. Only this request's
    // status can resolve it; a previous saved result is not evidence.
    if (state.requestId && data.request_id !== state.requestId) return;
    state.uncertain = false;
    if (['testing', 'failed', 'saved'].includes(data.result)) acknowledgeEdits(data.result === 'saved');
    if (data.result === 'testing' || data.wifi_pending) {
      state.saving = true; state.accepted = true;
      notify(translated(data.message, '正在测试 Wi-Fi（最多约 20 秒），请保持连接设置热点。'), 'working');
    } else if (['saved', 'failed', 'error'].includes(data.result)) {
      // Update saved hints from the accepted request, never from a still-editable field.
      if (data.result === 'saved' && state.submitted && state.config) {
        const saved = state.submitted;
        if (saved.ssid) state.config.wifi_ssid = saved.ssid;
        if (saved.open) state.config.wifi_password_saved = false;
        else if (saved.wifiPassword) state.config.wifi_password_saved = true;
        if (saved.mqttPassword) state.config.mqtt_password_saved = true;
        savedHints(); securityHint();
      }
      state.submitted = null;
      state.requestId = null;
      state.saving = false;
      const fallback = data.result === 'saved' ? '设置已保存。'
        : data.result === 'failed' ? 'Wi-Fi 连接失败，原有 Wi-Fi 设置已保留。请检查密码与信号。' : '设备处理失败，请检查设置后重试。';
      notify(translated(data.message, fallback), data.result === 'saved' ? 'success' : 'error');
    }
    buttons();
  }
  async function pollStatus() {
    if (state.statusBusy) return;
    clearTimeout(state.statusTimer); state.statusBusy = true;
    const epoch = state.epoch;
    const canComplete = !state.saving || state.accepted || state.uncertain;
    try {
      const data = await json('/api/status');
      if (!data || !['idle', 'testing', 'saved', 'failed', 'error'].includes(data.result)) throw new Error('Invalid status');
      if (epoch === state.epoch) renderStatus(data, canComplete);
    } catch (_) {
      $('connection-state').textContent = '暂时无法读取设备状态，正在重试…';
      $('mqtt-state').textContent = '';
      if (state.saving && !state.localError) {
        notify('暂时无法确认连接或保存结果。请保持连接设置热点，页面会继续确认。', 'error');
      }
    } finally {
      state.statusBusy = false;
      state.statusTimer = setTimeout(pollStatus, state.saving ? 900 : 1800);
    }
  }
  form.addEventListener('submit', async event => {
    event.preventDefault();
    if (!state.config || state.saving || !form.reportValidity()) return;
    const body = new URLSearchParams();
    for (const name of ['wifi_ssid', 'wifi_pass', 'mqtt_host', 'mqtt_port', 'mqtt_user', 'mqtt_pass', 'topic_prefix', 'device_name', 'brand']) {
      if (!dirty.has(name) || (name === 'wifi_pass' && $('wifi-open').checked)) continue;
      let value = form.elements.namedItem(name).value;
      if (name === 'mqtt_host') {
        const primary = brokerList(value);
        const extra = Array.from(backups.querySelectorAll('input'), input => input.value);
        const addresses = primary.concat(brokerList(extra.join(',')));
        if (!primary.length && addresses.length) {
          state.localError = true;
          notify('请先填写 MQTT 主地址，再添加备用地址。', 'error');
          return;
        }
        value = addresses.join(',');
        if (value === brokerList(state.config.mqtt_host || '').join(',')) continue;
      }
      if (name === 'brand') {
        const choice = $('brand-picker').value;
        value = choice === 'custom' ? value.toUpperCase() : choice;
        if (value === state.config.brand.toUpperCase()) continue;
      }
      if (value) body.set(name, value);
    }
    // Only an explicit network/open-checkbox action may clear a saved Wi-Fi password.
    if (dirty.has('wifi_open') && $('wifi-open').checked) body.set('wifi_open', '1');
    state.submitted = {revision, brand: body.get('brand'), brokers: body.get('mqtt_host'),
      ssid: body.get('wifi_ssid'), open: body.has('wifi_open'),
      wifiPassword: !!body.get('wifi_pass'), mqttPassword: !!body.get('mqtt_pass')};
    state.requestId = Date.now().toString(36) + '-' + Math.random().toString(36).slice(2, 14);
    body.set('request_id', state.requestId);
    state.saving = true; state.accepted = false; state.uncertain = false;
    state.localError = false; ++state.epoch;
    buttons(); notify('正在发送设置，请保持连接设置热点…', 'working');
    try {
      await request('/save', {method: 'POST', headers: {'Content-Type': 'application/x-www-form-urlencoded;charset=UTF-8'}, body: body.toString()});
      state.accepted = true;
      acknowledgeEdits(false);
      notify('请求已接收，正在确认连接与保存结果…', 'working');
      pollStatus();
    } catch (error) {
      state.uncertain = !error.http;
      state.saving = state.uncertain; state.localError = !state.uncertain;
      notify(error.http ? translated(error.message, '保存请求失败，请检查输入后重试。')
        : '发送中断，正在继续确认本次请求。请保持连接热点；若一直未确认，可重新打开本页查看设备状态后再重试。', 'error');
      buttons();
      if (state.uncertain) pollStatus();
    }
  });
  loadConfig(); scan(); pollStatus();
})();
</script>
</body>
</html>)portal";
} // namespace

const char* portal_page_html() {
    return kPortalPage;
}
