#include "web_server.h"
#include "mongoose.h"
#include "logger.h"
#include "mqtt_client.h"
#include "ai_predictor.h"
#include "fusion_engine.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *s_html_page =
"<!doctype html><html lang='zh-CN'><head>"
"<meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>RV1126B 环境监测与边缘 AI 网关</title>"
"<style>"
":root{"
"--bg:#0b1020;--panel:#111a2e;--panel2:#162238;--line:#26344f;"
"--text:#e5edf8;--muted:#8fa2bf;--temp:#fb7185;--humi:#38bdf8;"
"--lux:#fbbf24;--green:#22c55e;--amber:#f59e0b;--red:#ef4444;--violet:#a78bfa;"
"}"
"*{box-sizing:border-box}"
"body{margin:0;background:radial-gradient(circle at top left,#16213a 0,#0b1020 38%,#080c18 100%);color:var(--text);font-family:Arial,'Microsoft YaHei',sans-serif}"
".page{max-width:1480px;margin:0 auto;padding:22px}"
".top{display:flex;align-items:flex-start;justify-content:space-between;gap:16px;margin-bottom:18px}"
".brand h1{margin:0;font-size:26px;letter-spacing:.2px}"
".brand p{margin:8px 0 0;color:var(--muted);font-size:14px}"
".chips{display:flex;gap:8px;flex-wrap:wrap;justify-content:flex-end}"
".chip{border:1px solid var(--line);background:rgba(17,26,46,.78);border-radius:999px;padding:7px 11px;color:var(--muted);font-size:12px}"
".chip strong{color:var(--text);font-weight:700}"
".grid{display:grid;grid-template-columns:repeat(6,minmax(0,1fr));gap:12px}"
".card{background:linear-gradient(180deg,rgba(22,34,56,.96),rgba(15,23,42,.96));border:1px solid rgba(70,91,130,.35);border-radius:12px;padding:16px;box-shadow:0 12px 30px rgba(0,0,0,.18)}"
".metric{min-height:118px;position:relative;overflow:hidden}"
".metric:after{content:'';position:absolute;right:-42px;top:-42px;width:110px;height:110px;border-radius:50%;background:rgba(56,189,248,.08)}"
".label{font-size:13px;color:var(--muted);margin-bottom:10px}"
".value{font-size:34px;line-height:1;font-weight:800;letter-spacing:.2px}"
".unit{font-size:15px;color:var(--muted);margin-left:4px;font-weight:700}"
".hint{margin-top:10px;color:var(--muted);font-size:12px}"
".temp{color:var(--temp)}.humi{color:var(--humi)}.lux{color:var(--lux)}.green{color:var(--green)}.amber{color:var(--amber)}.red{color:var(--red)}.violet{color:var(--violet)}"
".section{margin-top:16px;display:grid;grid-template-columns:2fr 1fr;gap:12px}"
".section-title{display:flex;align-items:center;justify-content:space-between;margin-bottom:12px}"
".section-title h2{margin:0;font-size:17px}"
".section-title span{font-size:12px;color:var(--muted)}"
"canvas{display:block;width:100%;height:260px;background:#0c1426;border:1px solid rgba(70,91,130,.25);border-radius:10px}"
".decision{display:grid;gap:12px}"
".status-box{border-radius:12px;padding:18px;background:#0c1426;border:1px solid rgba(70,91,130,.28)}"
".status-row{display:flex;align-items:center;justify-content:space-between;gap:12px}"
".status-name{color:var(--muted);font-size:13px}"
".status-value{font-size:26px;font-weight:800}"
".bar{height:10px;background:#23304a;border-radius:999px;overflow:hidden;margin-top:9px}"
".bar i{display:block;height:100%;width:0%;border-radius:999px;background:var(--humi);transition:width .35s ease}"
".bar.rule i{background:var(--red)}.bar.zscore i{background:var(--humi)}.bar.ai i{background:var(--lux)}.bar.fused i{background:var(--violet)}"
".split{margin-top:16px;display:grid;grid-template-columns:1.3fr .7fr;gap:12px}"
".events{max-height:260px;overflow:auto;padding-right:4px}"
".event{display:grid;grid-template-columns:112px 1fr auto;gap:10px;align-items:center;padding:10px 0;border-bottom:1px solid rgba(70,91,130,.28);font-size:13px}"
".event time{color:var(--muted)}"
".event b{font-weight:700;color:var(--text)}"
".tag{border-radius:999px;padding:4px 8px;background:rgba(245,158,11,.12);color:var(--amber);font-size:12px;font-weight:700}"
".sys{display:grid;grid-template-columns:1fr 1fr;gap:10px}"
".sys .box{background:#0c1426;border:1px solid rgba(70,91,130,.28);border-radius:10px;padding:12px}"
".sys .box p{margin:0 0 8px;color:var(--muted);font-size:12px}"
".sys .box strong{font-size:18px}"
".empty{color:var(--muted);font-size:13px;padding:18px 0}"
"@media(max-width:1100px){.grid{grid-template-columns:repeat(3,1fr)}.section,.split{grid-template-columns:1fr}}"
"@media(max-width:640px){.page{padding:14px}.top{display:block}.chips{justify-content:flex-start;margin-top:12px}.grid{grid-template-columns:1fr 1fr}.value{font-size:28px}.metric{min-height:104px}canvas{height:220px}.event{grid-template-columns:1fr}.brand h1{font-size:22px}}"
"</style></head><body>"
"<main class='page'>"
"<header class='top'>"
"<div class='brand'>"
"<h1>基于 RV1126B 的智能环境监测与边缘 AI 网关</h1>"
"<p>多传感器采集 · 84 维时序特征 · 边缘 AI 推理 · MQTT 通信 · 本地 Web 仪表盘</p>"
"</div>"
"<div class='chips'>"
"<div class='chip'>平台 <strong>RV1126B</strong></div>"
"<div class='chip'>推理 <strong id='mode'>NPU/CPU Auto</strong></div>"
"<div class='chip'>Web <strong>本地运行</strong></div>"
"<div class='chip'>刷新 <strong>2s</strong></div>"
"</div>"
"</header>"

"<section class='grid'>"
"<article class='card metric'><div class='label'>温度</div><div><span class='value temp' id='temp'>--</span><span class='unit'>°C</span></div><div class='hint' id='tempHint'>等待采样</div></article>"
"<article class='card metric'><div class='label'>湿度</div><div><span class='value humi' id='humi'>--</span><span class='unit'>%</span></div><div class='hint' id='humiHint'>等待采样</div></article>"
"<article class='card metric'><div class='label'>光照</div><div><span class='value lux' id='lux'>--</span><span class='unit'>lx</span></div><div class='hint' id='luxHint'>等待采样</div></article>"
"<article class='card metric'><div class='label'>AI 趋势预测</div><div><span class='value lux' id='aiRisk'>--</span><span class='unit'>%</span></div><div class='hint' id='aiHint'>模型输出</div></article>"
"<article class='card metric'><div class='label'>融合风险评分</div><div><span class='value violet' id='fused'>--</span><span class='unit'>%</span></div><div class='hint'>规则 + Z-Score + AI</div></article>"
"<article class='card metric'><div class='label'>综合状态</div><div class='value green' id='state'>正常</div><div class='hint' id='stateHint'>系统运行中</div></article>"
"</section>"

"<section class='section'>"
"<article class='card'>"
"<div class='section-title'><h2>环境趋势</h2><span>温度 / 湿度 / 光照归一化显示</span></div>"
"<canvas id='trend'></canvas>"
"</article>"
"<aside class='card decision'>"
"<div class='section-title'><h2>融合决策</h2><span id='method'>方法 --</span></div>"
"<div class='status-box'>"
"<div class='status-row'><span class='status-name'>规则告警</span><strong id='ruleText'>0%</strong></div>"
"<div class='bar rule'><i id='ruleBar'></i></div>"
"</div>"
"<div class='status-box'>"
"<div class='status-row'><span class='status-name'>Z-Score 统计</span><strong id='zscoreText'>0%</strong></div>"
"<div class='bar zscore'><i id='zscoreBar'></i></div>"
"</div>"
"<div class='status-box'>"
"<div class='status-row'><span class='status-name'>AI 趋势预测</span><strong id='aiText'>0%</strong></div>"
"<div class='bar ai'><i id='aiBar'></i></div>"
"</div>"
"<div class='status-box'>"
"<div class='status-row'><span class='status-name'>最终融合</span><strong id='fusedText'>0%</strong></div>"
"<div class='bar fused'><i id='fusedBar'></i></div>"
"</div>"
"</aside>"
"</section>"

"<section class='split'>"
"<article class='card'>"
"<div class='section-title'><h2>异常事件时间线</h2><span>最近事件</span></div>"
"<div class='events' id='events'><div class='empty'>暂无异常事件</div></div>"
"</article>"
"<article class='card'>"
"<div class='section-title'><h2>系统状态</h2><span>板端运行摘要</span></div>"
"<div class='sys'>"
"<div class='box'><p>AI 可用</p><strong id='aiAvailable'>--</strong></div>"
"<div class='box'><p>推理次数</p><strong id='inferCount'>--</strong></div>"
"<div class='box'><p>Z-Score 窗口</p><strong id='zWin'>--</strong></div>"
"<div class='box'><p>事件数量</p><strong id='eventCount'>--</strong></div>"
"</div>"
"</article>"
"</section>"
"</main>"

"<script>"
"const trend={labels:[],temp:[],humi:[],lux:[]};"
"const maxPoints=60;"
"function $(id){return document.getElementById(id)}"
"function pct(v){v=Number(v)||0;return Math.max(0,Math.min(100,v*100))}"
"function pctText(v){return pct(v).toFixed(1)+'%'}"
"function setBar(id,v){$(id).style.width=pct(v)+'%'}"
"function classify(v){v=Number(v)||0;if(v>=0.75)return ['高风险','red'];if(v>=0.5)return ['观察','amber'];return ['正常','green']}"
"function setClass(el,color){el.className='value '+color}"
"function pushTrend(d){"
"  const ts=d.timestamp?new Date(d.timestamp*1000).toLocaleTimeString():'--';"
"  trend.labels.push(ts);trend.temp.push(Number(d.temperature)||0);trend.humi.push(Number(d.humidity)||0);trend.lux.push(Number(d.lux)||0);"
"  while(trend.labels.length>maxPoints){trend.labels.shift();trend.temp.shift();trend.humi.shift();trend.lux.shift()}"
"}"
"function setupCanvas(canvas){"
"  const r=window.devicePixelRatio||1;const w=canvas.clientWidth;const h=canvas.clientHeight;"
"  if(canvas.width!==Math.floor(w*r)||canvas.height!==Math.floor(h*r)){canvas.width=Math.floor(w*r);canvas.height=Math.floor(h*r)}"
"  const ctx=canvas.getContext('2d');ctx.setTransform(r,0,0,r,0,0);return [ctx,w,h]"
"}"
"function drawLine(ctx,data,min,max,w,h,color){"
"  if(data.length<2)return;const left=38,right=14,top=20,bottom=28;"
"  const denom=Math.max(1,data.length-1);"
"  ctx.beginPath();ctx.strokeStyle=color;ctx.lineWidth=2.8;ctx.lineJoin='round';ctx.lineCap='round';"
"  for(let i=0;i<data.length;i++){"
"    const x=left+(w-left-right)*(i/denom);"
"    let n=(data[i]-min)/(max-min);n=Math.max(0,Math.min(1,n));"
"    const y=top+(h-top-bottom)*(1-n);"
"    if(i===0)ctx.moveTo(x,y);else ctx.lineTo(x,y)"
"  }ctx.stroke()"
"}"
"function drawTrend(){"
"  const canvas=$('trend');const pack=setupCanvas(canvas);const ctx=pack[0],w=pack[1],h=pack[2];"
"  ctx.clearRect(0,0,w,h);"
"  ctx.fillStyle='#0c1426';ctx.fillRect(0,0,w,h);"
"  ctx.strokeStyle='rgba(143,162,191,.18)';ctx.lineWidth=1;"
"  for(let i=1;i<=4;i++){const y=20+(h-48)*(i/5);ctx.beginPath();ctx.moveTo(38,y);ctx.lineTo(w-14,y);ctx.stroke()}"
"  ctx.fillStyle='#8fa2bf';ctx.font='12px Arial';"
"  ctx.fillText('温度',42,20);ctx.fillText('湿度',98,20);ctx.fillText('光照',154,20);"
"  ctx.fillStyle='#fb7185';ctx.fillRect(78,12,12,3);"
"  ctx.fillStyle='#38bdf8';ctx.fillRect(134,12,12,3);"
"  ctx.fillStyle='#fbbf24';ctx.fillRect(190,12,12,3);"
"  drawLine(ctx,trend.temp,0,50,w,h,'#fb7185');"
"  drawLine(ctx,trend.humi,0,100,w,h,'#38bdf8');"
"  const luxMax=Math.max(1000,...trend.lux,1);drawLine(ctx,trend.lux,0,luxMax,w,h,'#fbbf24');"
"}"
"function updateCurrent(d){"
"  if(!d||!d.timestamp)return;"
"  $('temp').innerText=(Number(d.temperature)||0).toFixed(1);"
"  $('humi').innerText=(Number(d.humidity)||0).toFixed(1);"
"  $('lux').innerText=(Number(d.lux)||0).toFixed(0);"
"  $('aiRisk').innerText=(pct(Number(d.risk)||0)).toFixed(1);"
"  if(d.mode&&d.mode.length>0){$('mode').innerText=d.mode}"
"  $('tempHint').innerText='最近采样 '+new Date(d.timestamp*1000).toLocaleTimeString();"
"  $('humiHint').innerText='阈值监测中';$('luxHint').innerText='实时光照输入';"
"  const c=classify(Number(d.risk)||0);$('aiHint').innerText=c[0];"
"  pushTrend(d);drawTrend();"
"}"
"function updateFusion(f){"
"  if(!f)return;"
"  $('fused').innerText=pct(f.fused_score).toFixed(1);"
"  const methodName=Number(f.fused_score)<=0.001?'NORMAL':(f.method||'--');"
"  $('method').innerText='方法 '+methodName+' / 置信度 '+pct(f.confidence).toFixed(0)+'%';"
"  $('ruleText').innerText=pctText(f.rule_score);$('zscoreText').innerText=pctText(f.zscore_score);$('aiText').innerText=pctText(f.ai_score);$('fusedText').innerText=pctText(f.fused_score);"
"  setBar('ruleBar',f.rule_score);setBar('zscoreBar',f.zscore_score);setBar('aiBar',f.ai_score);setBar('fusedBar',f.fused_score);"
"  const s=f.final_alarm?['预警','red']:classify(f.fused_score);"
"  $('state').innerText=s[0];setClass($('state'),s[1]);"
"  $('stateHint').innerText=f.final_alarm?'已触发本地告警':'融合阈值监测中';"
"  $('aiAvailable').innerText=f.ai_available?'是':'否';"
"  $('inferCount').innerText=f.total_infer||0;"
"  $('zWin').innerText=(f.zscore_window_count||0)+' / 20';"
"  $('eventCount').innerText=f.event_history_count||0;"
"  $('aiHint').innerText=f.ai_available?'模型已就绪 / 推理 '+(f.total_infer||0)+' 次':'模型未就绪';"
"}"
"function updateEvents(list){"
"  const box=$('events');if(!Array.isArray(list)||list.length===0){box.innerHTML='<div class=\"empty\">暂无异常事件</div>';return}"
"  let html='';"
"  for(let i=list.length-1;i>=0&&i>=list.length-12;i--){"
"    const ev=list[i];const dt=new Date(ev.timestamp*1000);const score=pct(ev.fused_score);"
"    html+='<div class=\"event\"><time>'+dt.toLocaleTimeString()+'</time><b>T '+Number(ev.temp).toFixed(1)+' / H '+Number(ev.humi).toFixed(1)+' / L '+Number(ev.lux).toFixed(0)+'</b><span class=\"tag\">'+(ev.method||'FUSED')+' '+score.toFixed(0)+'%</span></div>';"
"  }box.innerHTML=html;"
"}"
"async function poll(){"
"  try{const r=await fetch('/api/current');updateCurrent(await r.json())}catch(e){}"
"  try{const r=await fetch('/api/fusion');updateFusion(await r.json())}catch(e){}"
"  try{const r=await fetch('/api/history');updateEvents(await r.json())}catch(e){}"
"}"
"window.addEventListener('resize',drawTrend);"
"setInterval(poll,2000);poll();"
"</script>"
"</body></html>";

static void handle_api_current(struct mg_connection *c) {
    mqtt_latest_data_t data;
    ai_result_t ai_res;
    char json[320] = "{}";

    memset(&ai_res, 0, sizeof(ai_res));

    if (mqtt_data_get(&data) == 0 && data.timestamp > 0) {
        ai_predictor_get_result(&ai_res);
        snprintf(json, sizeof(json),
                 "{\"timestamp\":%ld,\"temperature\":%.1f,\"humidity\":%.1f,"
                 "\"lux\":%.0f,\"alarm\":%d,\"risk\":%.3f,\"mode\":\"%s\"}",
                 (long)data.timestamp, data.temperature, data.humidity,
                 data.lux, data.alarm_level, ai_res.risk_probability,
                 ai_res.mode_str[0] ? ai_res.mode_str : "NPU/CPU Auto");
    }

    mg_http_reply(c, 200, "Content-Type: application/json\r\n", "%s", json);
}

static void handle_api_fusion(struct mg_connection *c) {
    char json[1024] = "{}";
    fusion_engine_get_status(json, sizeof(json));
    mg_http_reply(c, 200, "Content-Type: application/json\r\n", "%s", json);
}

static void handle_api_stats(struct mg_connection *c) {
    char json[1024] = "{}";
    fusion_engine_get_stats(json, sizeof(json));
    mg_http_reply(c, 200, "Content-Type: application/json\r\n", "%s", json);
}

static void handle_api_history(struct mg_connection *c) {
    char json[4096] = "[]";
    fusion_engine_get_history(json, sizeof(json));
    mg_http_reply(c, 200, "Content-Type: application/json\r\n", "%s", json);
}

static void handle_api_config(struct mg_connection *c, struct mg_http_message *hm) {
    int body_len = hm->body.len;

    if (body_len <= 0 || body_len > 1024) {
        mg_http_reply(c, 400, "Content-Type: application/json\r\n", "{\"result\":\"error\"}");
        return;
    }

    char body[1025];
    memcpy(body, hm->body.buf, body_len);
    body[body_len] = '\0';

    if (fusion_engine_update_config(body) == 0) {
        mg_http_reply(c, 200, "Content-Type: application/json\r\n", "{\"result\":\"ok\"}");
        logger_write(LOG_INFO, "Config updated via Web API: %s", body);
    } else {
        mg_http_reply(c, 500, "Content-Type: application/json\r\n", "{\"result\":\"error\"}");
    }
}

static void ev_handler(struct mg_connection *c, int ev, void *ev_data) {
    if (ev == MG_EV_HTTP_MSG) {
        struct mg_http_message *hm = (struct mg_http_message *)ev_data;

        if (mg_match(hm->uri, mg_str("/api/fusion"), NULL)) {
            handle_api_fusion(c);
        } else if (mg_match(hm->uri, mg_str("/api/stats"), NULL)) {
            handle_api_stats(c);
        } else if (mg_match(hm->uri, mg_str("/api/history"), NULL)) {
            handle_api_history(c);
        } else if (mg_match(hm->uri, mg_str("/api/config"), NULL) &&
                   mg_match(hm->method, mg_str("POST"), NULL)) {
            handle_api_config(c, hm);
        } else if (mg_match(hm->uri, mg_str("/api/current"), NULL)) {
            handle_api_current(c);
        } else if (mg_match(hm->uri, mg_str("/"), NULL) ||
                   mg_match(hm->uri, mg_str("/index.html"), NULL)) {
            mg_http_reply(c, 200, "Content-Type: text/html; charset=utf-8\r\n",
                          "%s", s_html_page);
        } else {
            mg_http_reply(c, 404, "", "Not Found");
        }
    }
}

void *web_server_thread(void *arg) {
    (void)arg;

    struct mg_mgr mgr;
    mg_mgr_init(&mgr);
    mg_http_listen(&mgr, "http://0.0.0.0:8080", ev_handler, NULL);
    logger_write(LOG_INFO, "Web server started on http://0.0.0.0:8080");

    extern volatile int g_running;
    while (g_running) {
        mg_mgr_poll(&mgr, 500);
    }

    mg_mgr_free(&mgr);
    logger_write(LOG_INFO, "Web server stopped");
    return NULL;
}