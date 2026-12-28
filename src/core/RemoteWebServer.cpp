#include "pa_analyzer/core/RemoteWebServer.hpp"
#include "pa_analyzer/core/Version.hpp"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QTcpSocket>

namespace pa::core {

RemoteWebServer::RemoteWebServer(QObject* parent)
    : QObject(parent) {
    connect(&server_, &QTcpServer::newConnection, this, &RemoteWebServer::onNewConnection);
}

RemoteWebServer::~RemoteWebServer() {
    stopServer();
}

bool RemoteWebServer::startServer(std::uint16_t port) {
    stopServer();
    port_ = port;
    if (!server_.listen(QHostAddress::AnyIPv4, port_)) {
        emit serverStateChanged(false);
        return false;
    }
    emit serverStateChanged(true);
    return true;
}

void RemoteWebServer::stopServer() {
    if (server_.isListening()) {
        server_.close();
        emit serverStateChanged(false);
    }
}

QStringList RemoteWebServer::localUrls() const {
    QStringList urls;
    const auto ifaces = QNetworkInterface::allAddresses();
    for (const auto& addr : ifaces) {
        if (addr.protocol() == QAbstractSocket::IPv4Protocol && !addr.isLoopback()) {
            urls << QStringLiteral("http://%1:%2").arg(addr.toString()).arg(port_);
        }
    }
    if (urls.isEmpty()) {
        urls << QStringLiteral("http://127.0.0.1:%1").arg(port_);
    }
    return urls;
}

void RemoteWebServer::updateTelemetry(const RemoteTelemetrySnapshot& snap) {
    latest_ = snap;
}

void RemoteWebServer::onNewConnection() {
    while (server_.hasPendingConnections()) {
        QTcpSocket* sock = server_.nextPendingConnection();
        connect(sock, &QTcpSocket::readyRead, this, &RemoteWebServer::onSocketReadyRead);
        connect(sock, &QTcpSocket::disconnected, sock, &QTcpSocket::deleteLater);
    }
}

void RemoteWebServer::onSocketReadyRead() {
    auto* sock = qobject_cast<QTcpSocket*>(sender());
    if (!sock) return;

    const QByteArray req = sock->readAll();
    const int lineEnd = req.indexOf("\r\n");
    const QByteArray reqLine = (lineEnd > 0) ? req.left(lineEnd) : req;
    const QList<QByteArray> parts = reqLine.split(' ');
    if (parts.size() < 2) {
        sock->disconnectFromHost();
        return;
    }
    const QByteArray method = parts[0];
    const QByteArray path = parts[1];
    ++servedRequests_;

    if (path == "/" || path.startsWith("/index")) {
        sendHttpResponse(sock, "200 OK", "text/html; charset=utf-8", buildDashboardHtml());
    } else if (path.startsWith("/api/state")) {
        sendHttpResponse(sock, "200 OK", "application/json; charset=utf-8", buildStateJson());
    } else if (method == "POST" && path == "/api/action/reset_peak") {
        emit remoteResetPeakHoldRequested();
        sendHttpResponse(sock, "200 OK", "application/json", R"({"ok":true,"action":"reset_peak"})");
    } else if (method == "POST" && path == "/api/action/reset_leq") {
        emit remoteResetLeqRequested();
        sendHttpResponse(sock, "200 OK", "application/json", R"({"ok":true,"action":"reset_leq"})");
    } else if (method == "POST" && path == "/api/action/capture_trace") {
        emit remoteCaptureTraceRequested();
        sendHttpResponse(sock, "200 OK", "application/json", R"({"ok":true,"action":"capture_trace"})");
    } else {
        sendHttpResponse(sock, "404 Not Found", "text/plain; charset=utf-8", "Not Found");
    }
}

void RemoteWebServer::sendHttpResponse(QTcpSocket* sock,
                                       const QByteArray& statusLine,
                                       const QByteArray& contentType,
                                       const QByteArray& body) {
    QByteArray header;
    header += "HTTP/1.1 " + statusLine + "\r\n";
    header += "Content-Type: " + contentType + "\r\n";
    header += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    header += "Access-Control-Allow-Origin: *\r\n";
    header += "Cache-Control: no-store\r\n";
    header += "Connection: close\r\n\r\n";
    sock->write(header);
    sock->write(body);
    sock->flush();
    sock->disconnectFromHost();
}

QByteArray RemoteWebServer::buildStateJson() const {
    QJsonObject obj;
    obj["app"] = QString::fromUtf8(kAppName);
    obj["version"] = QString::fromUtf8(kAppVersion);
    obj["capturing"] = latest_.capturing;
    obj["splCalibrated"] = latest_.splCalibrated;
    obj["unit"] = latest_.splCalibrated ? "dB SPL" : "dBFS";
    obj["alarmActive"] = latest_.alarmActive;
    obj["alarmLimitDb"] = static_cast<double>(latest_.alarmLimitDb);
    obj["primaryDb"] = static_cast<double>(latest_.primaryDb);
    obj["leqA"] = static_cast<double>(latest_.leqADb);
    obj["fastA"] = static_cast<double>(latest_.fastADb);
    obj["slowA"] = static_cast<double>(latest_.slowADb);
    obj["fastC"] = static_cast<double>(latest_.fastCDb);
    obj["peakC"] = static_cast<double>(latest_.peakCDb);
    obj["dominantFreqHz"] = static_cast<double>(latest_.dominantFreqHz);
    obj["dominantLevelDb"] = static_cast<double>(latest_.dominantLevelDb);
    obj["exceedanceCount"] = static_cast<int>(latest_.exceedanceCount);
    obj["sampleRate"] = static_cast<int>(latest_.sampleRate);

    QJsonArray freqs;
    QJsonArray dbs;
    const std::size_t n = std::min(latest_.spectrumPointsFreqHz.size(), latest_.spectrumPointsDb.size());
    for (std::size_t i = 0; i < n; ++i) {
        freqs.append(static_cast<double>(latest_.spectrumPointsFreqHz[i]));
        dbs.append(static_cast<double>(latest_.spectrumPointsDb[i]));
    }
    obj["freqs"] = freqs;
    obj["dbs"] = dbs;
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QByteArray RemoteWebServer::buildDashboardHtml() const {
    return R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>PA Analyzer Pro — Wi-Fi Remote Monitor</title>
<style>
  body { margin:0; font-family: system-ui,-apple-system,Segoe UI,Roboto,sans-serif; background:#090d14; color:#e6edf7; }
  header { padding:12px 16px; background:#0f1623; border-bottom:1px solid #1f2e44; display:flex; justify-content:space-between; align-items:center; gap:8px; flex-wrap:wrap; }
  .pill { font-size:12px; font-weight:700; padding:4px 10px; border-radius:999px; background:#1c2a3f; color:#81d4fa; }
  .pill.live { background:#0e2e1f; color:#00e676; border:1px solid #00e67655; }
  .pill.alarm { background:#4b0f1e; color:#ff8a80; border:1px solid #ff1744; animation:pulse .6s infinite alternate; }
  @keyframes pulse { from { opacity:1; } to { opacity:.45; } }
  .grid { display:grid; grid-template-columns: repeat(auto-fit,minmax(160px,1fr)); gap:10px; padding:12px 16px; }
  .card { background:#0f1623; border:1px solid #1f2e44; border-radius:10px; padding:12px; }
  .big { font-size:44px; font-weight:800; line-height:1.05; color:#69f0ae; }
  .big.alarm { color:#ff5252; }
  .lbl { font-size:11px; color:#8fa4c2; text-transform:uppercase; font-weight:700; }
  .val { font-size:20px; font-weight:700; margin-top:4px; }
  canvas { width:100%; height:240px; background:#070a0f; border:1px solid #1f2e44; border-radius:10px; display:block; }
  .wrap { padding:0 16px 12px; }
  .btns { display:flex; flex-wrap:wrap; gap:8px; padding:0 16px 16px; }
  button { background:#18324a; color:#c8ecff; border:1px solid #29b6f6; border-radius:8px; padding:10px 14px; font-weight:700; cursor:pointer; }
  button.lang { padding:4px 8px; font-size:11px; }
  button:active { transform:scale(.97); }
</style>
</head>
<body>
<header>
  <div><strong>PA Analyzer Pro</strong> <span id="ver" style="color:#7890ad;font-size:12px;"></span></div>
  <div style="display:flex;align-items:center;gap:6px;">
    <button class="lang" onclick="setLang('en')">EN</button>
    <button class="lang" onclick="setLang('es')">ES</button>
    <button class="lang" onclick="setLang('pt')">PT</button>
    <div id="status" class="pill">...</div>
  </div>
</header>
<div class="grid">
  <div class="card"><div class="lbl"><span id="t_main">Primary Level</span> (<span id="unit">dBFS</span>)</div><div id="mainDb" class="big">—</div><div id="limTxt" style="font-size:12px;color:#9fb2cc;margin-top:4px;"></div></div>
  <div class="card"><div class="lbl">LAeq / dBC Slow</div><div id="leq" class="val">—</div><div id="fastC" style="font-size:12px;color:#80cbc4;margin-top:4px;"></div></div>
  <div class="card"><div class="lbl" id="t_dom">Dominant Frequency</div><div id="dom" class="val">—</div><div id="exc" style="font-size:12px;color:#ffab91;margin-top:4px;"></div></div>
</div>
<div class="wrap"><canvas id="rta" width="900" height="240"></canvas></div>
<div class="btns">
  <button id="b_trace" onclick="act('capture_trace')">Capture Trace</button>
  <button id="b_peak" onclick="act('reset_peak')">Clear Peak Hold</button>
  <button id="b_leq" onclick="act('reset_leq')">Reset Leq / Alarm</button>
</div>
<script>
const I18N = {
  en: { main:'Primary Level', dom:'Dominant Frequency', trace:'Capture Trace', peak:'Clear Peak Hold', leq:'Reset Leq / Alarm', lim:'Limit: ', exc:'Over Limit: ', live:'LIVE ', stop:'STOPPED', alarm:'ALARM LIMIT!', off:'Offline' },
  es: { main:'Nivel Principal', dom:'Frecuencia Dominante', trace:'Capturar Trazo', peak:'Limpiar Peak Hold', leq:'Reiniciar Leq / Alarma', lim:'Límite: ', exc:'Superaciones: ', live:'EN VIVO ', stop:'DETENIDO', alarm:'¡LÍMITE ALARMA!', off:'Sin conexión' },
  pt: { main:'Nível Principal', dom:'Frequência Dominante', trace:'Capturar Trace', peak:'Zerar Peak Hold', leq:'Zerar Leq / Alarme', lim:'Limite: ', exc:'Ultrapassagens: ', live:'AO VIVO ', stop:'PARADO', alarm:'ALARME LIMITE!', off:'Sem conexão' }
};
function detectLang(){
  const n = (navigator.language || 'en').toLowerCase();
  if(n.startsWith('pt')) return 'pt';
  if(n.startsWith('es')) return 'es';
  return 'en';
}
let curLang = detectLang();
function setLang(l){ curLang = l; applyStatic(); }
function applyStatic(){
  const d = I18N[curLang];
  document.getElementById('t_main').textContent = d.main;
  document.getElementById('t_dom').textContent = d.dom;
  document.getElementById('b_trace').textContent = d.trace;
  document.getElementById('b_peak').textContent = d.peak;
  document.getElementById('b_leq').textContent = d.leq;
}
applyStatic();
function fmt(v){ return (v <= -130) ? "—" : v.toFixed(1); }
async function act(name){ await fetch('/api/action/' + name, {method:'POST'}); }
function draw(freqs, dbs){
  const c = document.getElementById('rta'), ctx = c.getContext('2d');
  ctx.clearRect(0,0,c.width,c.height);
  if(!freqs || freqs.length < 2) return;
  const minF = Math.log10(20), maxF = Math.log10(20000);
  ctx.strokeStyle = '#142030'; ctx.lineWidth = 1;
  [31.5,63,125,250,500,1000,2000,4000,8000,16000].forEach(f=>{
    const x = ((Math.log10(f)-minF)/(maxF-minF))*c.width;
    ctx.beginPath(); ctx.moveTo(x,0); ctx.lineTo(x,c.height); ctx.stroke();
  });
  ctx.beginPath(); ctx.strokeStyle = '#29b6f6'; ctx.lineWidth = 2.4;
  for(let i=0;i<freqs.length;i++){
    const x = Math.max(0,Math.min(1,(Math.log10(Math.max(20,freqs[i]))-minF)/(maxF-minF)))*c.width;
    const y = Math.max(0,Math.min(1,(-dbs[i])/100.0))*c.height;
    if(i===0) ctx.moveTo(x,y); else ctx.lineTo(x,y);
  }
  ctx.stroke();
}
async function poll(){
  const d = I18N[curLang];
  try {
    const r = await fetch('/api/state', {cache:'no-store'});
    const s = await r.json();
    document.getElementById('ver').textContent = 'v' + s.version;
    document.getElementById('unit').textContent = s.unit;
    const m = document.getElementById('mainDb');
    m.textContent = fmt(s.primaryDb);
    m.className = s.alarmActive ? 'big alarm' : 'big';
    const st = document.getElementById('status');
    st.textContent = s.alarmActive ? d.alarm : (s.capturing ? (d.live + (s.sampleRate/1000) + ' kHz') : d.stop);
    st.className = s.alarmActive ? 'pill alarm' : (s.capturing ? 'pill live' : 'pill');
    document.getElementById('limTxt').textContent = d.lim + s.alarmLimitDb.toFixed(1) + ' ' + s.unit;
    document.getElementById('leq').textContent = fmt(s.leqA) + ' ' + s.unit;
    document.getElementById('fastC').textContent = 'dBC: ' + fmt(s.fastC) + ' | Peak C: ' + fmt(s.peakC);
    document.getElementById('dom').textContent = s.dominantFreqHz > 1 ? (s.dominantFreqHz.toFixed(0) + ' Hz') : '—';
    document.getElementById('exc').textContent = d.exc + s.exceedanceCount + '×';
    draw(s.freqs, s.dbs);
  } catch(e) {
    document.getElementById('status').textContent = d.off;
  }
}
setInterval(poll, 220);
poll();
</script>
</body>
</html>)HTML";
}

} // namespace pa::core
