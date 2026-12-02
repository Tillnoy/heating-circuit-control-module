#pragma once
// Веб-страница (одна страница, без внешних зависимостей)
static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Отопление</title>
<style>
:root{--bg:#f4f6fa;--card:#fff;--tx:#18202e;--mut:#6b778c;--ac:#1f6feb;--ok:#18a058;--bad:#d03b3b;--bd:#dde3ee}
@media(prefers-color-scheme:dark){:root{--bg:#0d1320;--card:#151d2e;--tx:#e6ebf5;--mut:#8b97ad;--ac:#4d8dff;--ok:#2fbf71;--bad:#f0605a;--bd:#26324a}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--tx);font:15px/1.4 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;padding-bottom:80px}
header{display:flex;justify-content:space-between;align-items:center;padding:12px 16px;position:sticky;top:0;background:var(--bg);z-index:5;border-bottom:1px solid var(--bd)}
header h1{font-size:18px;margin:0}
#clock{color:var(--mut);font-size:13px}
.dot{display:inline-block;width:9px;height:9px;border-radius:50%;background:var(--mut);margin-right:6px}
.dot.ok{background:var(--ok)}.dot.bad{background:var(--bad)}
nav{display:flex;gap:6px;overflow-x:auto;padding:10px 16px}
nav button{white-space:nowrap}
main{padding:0 16px;max-width:980px;margin:0 auto}
button,.btn{font:inherit;border:1px solid var(--bd);background:var(--card);color:var(--tx);border-radius:8px;padding:7px 12px;cursor:pointer;text-decoration:none;display:inline-block}
button.act,.btn.act{background:var(--ac);border-color:var(--ac);color:#fff}
.btn.danger,button.danger{color:var(--bad)}
.btn.sm{padding:3px 9px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:14px;margin:12px 0}
.card h3{margin:0}
.row{display:flex;align-items:center;flex-wrap:wrap}.between{justify-content:space-between}.gap{gap:10px}
.big{font-size:34px;font-weight:600;margin:6px 0 2px}.big small{font-size:14px;color:var(--mut);font-weight:400}
.muted{color:var(--mut);font-size:13px;margin-bottom:8px}
.pill{border-radius:99px;padding:3px 11px;font-size:13px;font-weight:600}
.pill.on{background:var(--ok);color:#fff}.pill.off{background:var(--bd);color:var(--mut)}
.seg{display:inline-flex}.seg button{border-radius:0;margin-left:-1px}.seg button:first-child{border-radius:8px 0 0 8px;margin:0}.seg button:last-child{border-radius:0 8px 8px 0}
.step button{width:40px;font-size:18px;padding:4px}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(210px,1fr));gap:10px;margin-top:10px}
.fld{display:flex;flex-direction:column;gap:3px;font-size:13px;color:var(--mut)}
input[type=text],input[type=number],input[type=password],input[type=time],input[type=date],select{font:inherit;color:var(--tx);background:var(--bg);border:1px solid var(--bd);border-radius:8px;padding:7px 9px;width:100%}
input[type=checkbox]{width:20px;height:20px}
input.title{font-size:17px;font-weight:600;width:auto;min-width:160px}
.sub{margin-top:12px;padding-top:10px;border-top:1px dashed var(--bd)}
.iv{display:flex;flex-wrap:wrap;align-items:center;gap:8px;margin:8px 0}
.iv input[type=time]{width:110px}
.days{display:flex;gap:3px}.days button{padding:4px 6px;font-size:12px}
table{width:100%;border-collapse:collapse}td,th{padding:6px 8px;border-bottom:1px solid var(--bd);text-align:left;font-size:14px}
table.log td:first-child{white-space:nowrap;color:var(--mut)}
#bar{position:fixed;left:0;right:0;bottom:0;background:var(--card);border-top:1px solid var(--bd);padding:10px 16px;display:flex;gap:10px;align-items:center;justify-content:center;z-index:9}
#bar[hidden]{display:none}
#toast{position:fixed;left:50%;bottom:76px;transform:translateX(-50%);background:var(--ok);color:#fff;padding:9px 16px;border-radius:10px;opacity:0;pointer-events:none;transition:opacity .2s;z-index:20;max-width:90vw}
#toast.show{opacity:1}#toast.err{background:var(--bad)}
.note{font-size:13px;color:var(--mut);margin:6px 0}
</style></head><body>
<header><h1><span id="dot" class="dot"></span>Отопление</h1><span id="clock"></span></header>
<nav id="tabs"></nav>
<main id="view"></main>
<div id="bar" hidden><span>Есть несохранённые изменения</span><button class="act" id="save">Сохранить</button><button id="revert">Отменить</button></div>
<div id="toast"></div>
<script>
'use strict';
const $=s=>document.querySelector(s);
const PINS=[4,13,19,21,22,26,27];
const DAYS=['Пн','Вт','Ср','Чт','Пт','Сб','Вс'];
const MODES=[[0,'Авто'],[1,'Всегда вкл'],[2,'Всегда выкл']];
const PULLS=[[0,'без подтяжки'],[1,'pull-up'],[2,'pull-down']];
const TABS=[['status','Статус'],['circuits','Контуры'],['hw','Оборудование'],['log','Журнал'],['system','Система']];
const CFGTABS=['circuits','hw','system'];
let tab='status',cfg=null,st=null,dirty=false,lastSig='',scanRes=null;
const view=$('#view');
const pad=n=>String(n).padStart(2,'0');
const m2t=m=>pad(Math.floor(m/60))+':'+pad(m%60);
const t2m=s=>{const p=(s||'0:0').split(':');return (+p[0])*60+(+p[1]||0)};
const md2d=v=>'2000-'+pad(Math.floor(v/100))+'-'+pad(v%100);
const d2md=s=>s?(+s.slice(5,7))*100+(+s.slice(8,10)):0;

function h(tag,a,...kids){
  const e=document.createElement(tag);let val;
  for(const k in (a||{})){
    const v=a[k];if(v===false||v==null)continue;
    if(k==='class')e.className=v;
    else if(k==='value')val=v;
    else if(k==='checked')e.checked=!!v;
    else if(k.startsWith('on'))e[k]=v;
    else e.setAttribute(k,v===true?'':v);
  }
  for(const c of kids.flat(Infinity)){if(c==null||c===false)continue;e.append(c.nodeType?c:document.createTextNode(c));}
  if(val!==undefined)e.value=val;
  return e;
}
let tt;
function toast(m,err){const t=$('#toast');t.textContent=m;t.className='show'+(err?' err':'');clearTimeout(tt);tt=setTimeout(()=>t.className='',3500);}
async function api(p,o){const r=await fetch(p,o);const t=await r.text();let j;try{j=JSON.parse(t)}catch(e){throw new Error('HTTP '+r.status)}return j;}
const post=(p,b)=>api(p,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b||{})});
const mark=()=>{dirty=true;updateBar();};
function updateBar(){$('#bar').hidden=!(dirty&&CFGTABS.includes(tab));}

// ---- поля ----
const grid=(...c)=>h('div',{class:'grid'},c);
const field=(l,el)=>h('label',{class:'fld'},h('span',{},l),el);
const txt=(o,k,max)=>h('input',{type:'text',maxlength:max,value:o[k],oninput:e=>{o[k]=e.target.value;mark();}});
const pw=(o,k)=>h('input',{type:'password',autocomplete:'new-password',value:'',oninput:e=>{o[k]=e.target.value;mark();}});
const num=(o,k,step,min,max)=>h('input',{type:'number',step,min,max,value:o[k],oninput:e=>{const v=parseFloat(e.target.value);if(!isNaN(v)){o[k]=v;mark();}}});
const chk=(o,k)=>h('input',{type:'checkbox',checked:o[k],onchange:e=>{o[k]=e.target.checked;mark();}});
const sel=(o,k,opts,conv)=>h('select',{value:String(o[k]),onchange:e=>{o[k]=conv?conv(e.target.value):e.target.value;mark();}},opts.map(([v,l])=>h('option',{value:String(v)},l)));
const btn=(t,fn,cls)=>h('button',{class:cls||'',onclick:fn},t);

// ---- вкладки ----
function renderTabs(){$('#tabs').replaceChildren(...TABS.map(([k,l])=>h('button',{class:tab===k?'act':'',onclick:()=>setTab(k)},l)));}
async function setTab(t){
  if(dirty&&CFGTABS.includes(tab)&&!CFGTABS.includes(t)&&!confirm('Несохранённые изменения будут потеряны. Продолжить?'))return;
  if(!CFGTABS.includes(t)&&dirty){dirty=false;cfg=null;}
  tab=t;lastSig='';renderTabs();
  if(CFGTABS.includes(t)&&!cfg){try{await loadCfg();}catch(e){toast('Не удалось загрузить настройки',1);return;}}
  render();
}
function render(){
  updateBar();
  if(tab==='status')renderStatus();
  else if(tab==='circuits')renderCircuits();
  else if(tab==='hw')renderHw();
  else if(tab==='log')renderLog();
  else renderSystem();
}
async function loadCfg(){cfg=await api('/api/config');dirty=false;updateBar();}

// ---- статус ----
async function poll(){
  try{
    st=await api('/api/state');
    $('#clock').textContent=st.time||'';$('#dot').className='dot ok';
    const s=JSON.stringify([st.circuits,st.sensors,st.relays,st.wifi,st.tv]);
    if(tab==='status'&&s!==lastSig){lastSig=s;renderStatus();}
  }catch(e){$('#dot').className='dot bad';}
}
async function quick(b){try{const r=await post('/api/quick',b);if(!r.ok)toast(r.error,1);}catch(e){toast('Нет связи',1);}await poll();}
const pill=(on,t)=>h('span',{class:'pill '+(on?'on':'off')},t);
function renderStatus(){
  if(!st){view.replaceChildren(h('p',{},'Загрузка…'));return;}
  const cards=st.circuits.map((c,i)=>h('section',{class:'card'},
    h('div',{class:'row between'},h('h3',{},c.name),pill(c.on,c.on?'насос ВКЛ':'насос ВЫКЛ')),
    h('div',{class:'big'},c.temp==null?'—':c.temp.toFixed(1)+'°',h('small',{},'  цель '+c.target.toFixed(1)+'°')),
    h('div',{class:'muted'},c.en?c.reason:'контур отключён'),
    h('div',{class:'row gap'},
      h('div',{class:'seg'},MODES.map(([v,l])=>h('button',{class:c.mode===v?'act':'',onclick:()=>quick({c:i,mode:v})},l))),
      h('div',{class:'step'},btn('−',()=>quick({c:i,target:Math.round((c.target-0.5)*2)/2})),btn('+',()=>quick({c:i,target:Math.round((c.target+0.5)*2)/2}))))));
  const hw=h('section',{class:'card'},h('h3',{},'Датчики и реле'),
    h('table',{},
      st.sensors.map(s=>h('tr',{},h('td',{},'🌡 '+s.name),h('td',{},'GPIO'+s.pin),h('td',{},s.ok?s.temp.toFixed(1)+' °C':'нет связи'))),
      st.relays.map(r=>h('tr',{},h('td',{},'⚡ '+r.name),h('td',{},'GPIO'+r.pin),h('td',{},r.on?'включено':'выключено')))),
    h('div',{class:'note'},st.wifi.sta?('Wi-Fi: '+st.wifi.ssid+', '+st.wifi.ip+' ('+st.wifi.rssi+' дБм)'):('Режим точки доступа: '+st.wifi.apip)+
      (!st.tv?' · время не задано, расписание не действует':(st.approx?' · время приблизительное (из прошивки), уточнится по NTP':''))));
  view.replaceChildren(...cards,hw);
}

// ---- контуры ----
function circuitCard(k,i){
  const sOpts=[[-1,'— нет (только расписание) —'],...cfg.sensors.map((s,j)=>[j,s.name+' (GPIO'+s.pin+')'])];
  const rOpts=[[-1,'— не выбрано —'],...cfg.relays.map((r,j)=>[j,r.name+' (GPIO'+r.pin+')'])];
  return h('section',{class:'card'},
    h('div',{class:'row between'},
      h('input',{class:'title',type:'text',maxlength:20,value:k.name,oninput:e=>{k.name=e.target.value;mark();}}),
      btn('Удалить',()=>{if(confirm('Удалить контур «'+k.name+'»?')){cfg.circuits.splice(i,1);mark();render();}},'btn danger sm')),
    grid(
      field('Контур включён',chk(k,'en')),
      field('Режим',sel(k,'mode',MODES,Number)),
      field('Датчик',sel(k,'sensor',sOpts,Number)),
      field('Реле / насос',sel(k,'relay',rOpts,Number)),
      field('Целевая температура, °C',num(k,'target',0.5,5,85)),
      field('Гистерезис, °C (насос вкл при t ≤ цель − гист/2)',num(k,'hyst',0.1,0.2,10)),
      field('Защита от заморозки, °C (0 — выкл)',num(k,'frost',0.5,0,15)),
      field('При отказе датчика',sel(k,'failsafe',[[1,'насос включён'],[0,'насос выключен']],Number))),
    h('div',{class:'sub'},
      h('label',{class:'row gap'},chk(k.season,'en'),'Работать только в сезон (по дате, год не важен)'),
      grid(
        field('С даты',h('input',{type:'date',value:md2d(k.season.from),onchange:e=>{const v=d2md(e.target.value);if(v){k.season.from=v;mark();}}})),
        field('По дату',h('input',{type:'date',value:md2d(k.season.to),onchange:e=>{const v=d2md(e.target.value);if(v){k.season.to=v;mark();}}})))),
    h('div',{class:'sub'},
      h('strong',{},'Расписание (интервалы работы)'),
      h('div',{class:'note'},'Если интервалов нет — контур работает круглосуточно. Если выключение раньше включения — интервал идёт через полночь.'),
      k.iv.map((v,j)=>h('div',{class:'iv'},
        chk(v,'en'),
        h('input',{type:'time',value:m2t(v.on),onchange:e=>{v.on=t2m(e.target.value);mark();}}),'—',
        h('input',{type:'time',value:m2t(v.off),onchange:e=>{v.off=t2m(e.target.value);mark();}}),
        h('div',{class:'days'},DAYS.map((d,b)=>h('button',{class:(v.days>>b)&1?'act':'',onclick:e=>{v.days^=1<<b;e.target.classList.toggle('act');mark();}},d))),
        btn('×',()=>{k.iv.splice(j,1);mark();render();},'btn danger sm'))),
      btn('+ Добавить интервал',()=>{k.iv.push({en:true,on:360,off:1320,days:127});mark();render();},k.iv.length>=4?'btn':'btn')));
}
function renderCircuits(){
  view.replaceChildren(...cfg.circuits.map(circuitCard),
    cfg.circuits.length<8?btn('+ Добавить контур',()=>{
      cfg.circuits.push({name:'Контур '+(cfg.circuits.length+1),en:true,mode:0,sensor:-1,relay:-1,target:22,hyst:1,frost:5,failsafe:1,season:{en:false,from:1001,to:430},iv:[]});
      mark();render();}):null);
}

// ---- оборудование ----
function removeSensor(i){cfg.sensors.splice(i,1);cfg.circuits.forEach(c=>{if(c.sensor===i)c.sensor=-1;else if(c.sensor>i)c.sensor--;});mark();render();}
function removeRelay(i){cfg.relays.splice(i,1);cfg.circuits.forEach(c=>{if(c.relay===i)c.relay=-1;else if(c.relay>i)c.relay--;});mark();render();}
function freePin(){return PINS.find(p=>!cfg.sensors.some(s=>s.pin===p)&&!cfg.relays.some(r=>r.pin===p)&&cfg.blPin!==p);}
async function scan(){
  try{const r=await api('/api/scan');scanRes=r.found||[];render();if(!scanRes.length)toast('Датчики не найдены. Проверьте подключение и сохранённые пины.',1);}
  catch(e){toast('Ошибка поиска',1);}
}
function renderHw(){
  const pinOpts=PINS.map(p=>[p,'GPIO'+p]);
  const sens=cfg.sensors.map((s,i)=>h('section',{class:'card'},
    h('div',{class:'row between'},h('strong',{},'Датчик '+(i+1)),btn('Удалить',()=>removeSensor(i),'btn danger sm')),
    grid(field('Название',txt(s,'name',20)),
      field('GPIO (линия 1-Wire)',sel(s,'pin',pinOpts,Number)),
      field('Подтяжка пина',sel(s,'pull',PULLS,Number)),
      field('Адрес ROM (пусто = по номеру)',txt(s,'addr',16)),
      field('Номер на линии (если адрес пуст)',num(s,'idx',1,0,15)))));
  const rels=cfg.relays.map((r,i)=>h('section',{class:'card'},
    h('div',{class:'row between'},h('strong',{},'Реле '+(i+1)),btn('Удалить',()=>removeRelay(i),'btn danger sm')),
    grid(field('Название',txt(r,'name',20)),
      field('GPIO',sel(r,'pin',pinOpts,Number)),
      field('Подтяжка пина',sel(r,'pull',PULLS,Number)),
      field('Включается низким уровнем (active LOW)',chk(r,'activeLow')),
      field('Open-drain: «выкл» = пин отпущен (Hi-Z)',chk(r,'od')))));
  const scanBox=h('section',{class:'card'},h('strong',{},'Найденные датчики'),
    h('div',{class:'note'},'Поиск идёт по линиям, сохранённым в настройках. Назначьте найденный адрес нужному датчику, чтобы они не путались при добавлении новых.'),
    scanRes?(scanRes.length?scanRes.map(f=>h('div',{class:'iv'},
      h('code',{},'GPIO'+f.pin+' · '+f.addr+' · '+(f.temp==null?'—':f.temp.toFixed(1)+'°C')),
      cfg.sensors.map((s,j)=>btn('→ '+s.name,()=>{s.pin=f.pin;s.addr=f.addr;mark();render();},'btn sm')))):h('div',{class:'note'},'Ничего не найдено')):null);
  view.replaceChildren(
    h('h3',{},'Датчики температуры (DS18B20)'),...sens,
    h('div',{class:'row gap'},
      cfg.sensors.length<8?btn('+ Добавить датчик',()=>{const p=freePin();if(p==null){toast('Нет свободных пинов',1);return;}cfg.sensors.push({name:'Датчик '+(cfg.sensors.length+1),pin:p,addr:'',idx:0,pull:0});mark();render();}):null,
      btn('🔍 Найти датчики',scan)),
    scanBox,
    h('h3',{},'Реле (насосы)'),...rels,
    cfg.relays.length<8?btn('+ Добавить реле',()=>{const p=freePin();if(p==null){toast('Нет свободных пинов',1);return;}cfg.relays.push({name:'Насос '+(cfg.relays.length+1),pin:p,activeLow:true,od:true,pull:0});mark();render();}):null,
    h('div',{class:'note'},'Пины экрана (5, 16, 17, 18, 23) и энкодера (25, 32, 33) заняты и в списке не показываются. После смены пинов все реле на миг выключаются. На линии DS18B20 нужен внешний резистор 4.7 кОм к 3.3 В; внутренняя подтяжка — только помощь на коротких проводах.'));
}

// ---- журнал ----
async function renderLog(){
  view.replaceChildren(h('p',{},'Загрузка…'));
  try{
    const r=await api('/api/log');
    view.replaceChildren(
      h('div',{class:'row gap',style:'margin:10px 0'},btn('Обновить',renderLog),
        h('a',{class:'btn',href:'/log.txt',download:'heating-log.txt'},'Скачать .txt'),
        btn('Очистить',async()=>{if(confirm('Очистить журнал?')){await post('/api/log/clear');renderLog();}},'btn danger')),
      h('section',{class:'card'},h('table',{class:'log'},
        h('thead',{},h('tr',{},h('th',{},'Дата, время'),h('th',{},'Событие'))),
        h('tbody',{},r.items.length?r.items.map(e=>h('tr',{},h('td',{},e.t),h('td',{},e.e))):h('tr',{},h('td',{colspan:2},'Событий пока нет'))))),
      h('div',{class:'note'},'Хранятся последние 200 событий (обычно несколько дней), журнал сохраняется при перезагрузке.'),
      await sdCard());
  }catch(e){view.replaceChildren(h('p',{},'Ошибка загрузки журнала'));}
}

async function sdCard(){
  try{
    const s=await api('/api/sd');
    if(!s.ok)return h('section',{class:'card'},h('h3',{},'SD-карта'),h('div',{class:'note'},'Карта не найдена. Журнал пишется только во внутреннюю память. Вставьте карту (FAT32) — подключится сама в течение 10 секунд.'));
    return h('section',{class:'card'},h('h3',{},'SD-карта: '+s.used+' из '+s.total+' МБ'),
      h('div',{class:'note'},'Архив журнала — по файлу на день. Очистка журнала на экране или в вебе SD-файлы не удаляет.'),
      ...(s.files.length?s.files.map(f=>h('div',{class:'row gap',style:'margin:4px 0'},
        h('a',{class:'btn',href:'/sd/get?f='+encodeURIComponent(f.n),download:f.n},f.n),h('span',{},Math.ceil(f.s/1024)+' КБ'))):[h('div',{},'Файлов пока нет')]));
  }catch(e){return h('div',{});}
}

// ---- система ----
function renderSystem(){
  view.replaceChildren(
    h('section',{class:'card'},h('h3',{},'Wi-Fi'),
      grid(field('Сеть (SSID)',txt(cfg.wifi,'ssid',32)),
        field('Пароль'+(cfg.wifi.passSet?' (задан — пусто, чтобы не менять)':''),pw(cfg.wifi,'pass'))),
      h('div',{class:'note'},'Если подключиться не удалось за 30 с, контроллер поднимает точку доступа «Heating-Setup» (пароль heating123), адрес 192.168.4.1. Изменения Wi-Fi и имени применяются после перезагрузки.')),
    h('section',{class:'card'},h('h3',{},'Общие'),
      grid(field('Имя в сети (http://имя.local)',txt(cfg,'host',24)),
        field('Часовой пояс (POSIX, Минск: <+03>-3)',txt(cfg,'tz',40)),
        field('NTP-сервер',txt(cfg,'ntp',40)),
        field('Мин. пауза между переключениями насоса, с',num(cfg,'minSwitch',10,0,3600)))),
    h('section',{class:'card'},h('h3',{},'Экран'),
      grid(field('Сон экрана через, с (0 — не отключать)',num(cfg,'sleep',5,0,3600)),
        field('Пин подсветки экрана (вывод LED)',sel(cfg,'blPin',[[-1,'нет — экран просто чернеет'],...PINS.concat([12]).map(p=>[p,'GPIO'+p+(p===12?' (рекомендуется для подсветки)':'')])],Number))),
      h('div',{class:'note'},'Любое действие энкодером будит экран (первое нажатие только будит и ничего не меняет). Чтобы подсветка реально гасла, подключите вывод LED экрана к выбранному GPIO (через транзистор, если на модуле нет своего).')),
    h('section',{class:'card'},h('h3',{},'Доступ к веб-интерфейсу'),
      grid(field('Пароль (логин admin)'+(cfg.webPassSet?' — задан, пусто = не менять':' — не задан'),pw(cfg,'webPass'))),
      cfg.webPassSet?h('div',{class:'row',style:'margin-top:10px'},btn('Убрать пароль',()=>{cfg.webPass='-';mark();toast('Нажмите «Сохранить»');},'btn danger')):null),
    h('section',{class:'card'},h('h3',{},'Управление'),
      btn('Синхронизировать время с этим устройством',async()=>{try{const r=await post('/api/time',{t:Math.floor(Date.now()/1000)});toast(r.ok?'Время установлено':(r.error||'Ошибка'),!r.ok);poll();}catch(e){toast('Нет связи',1);}},'btn'),' ',
      btn('Перезагрузить контроллер',async()=>{if(confirm('Перезагрузить? Насосы на несколько секунд выключатся.')){try{await post('/api/reboot');}catch(e){}toast('Перезагрузка… страница обновится через 10 с');setTimeout(()=>location.reload(),10000);}},'btn danger')));
}

// ---- сохранение ----
$('#save').onclick=async()=>{
  try{
    const r=await post('/api/config',cfg);
    if(!r.ok){toast(r.error||'Ошибка сохранения',1);return;}
    await loadCfg();render();toast('Сохранено');
  }catch(e){toast('Нет связи с контроллером',1);}
};
$('#revert').onclick=async()=>{await loadCfg();render();};

renderTabs();poll();setInterval(poll,2000);
</script></body></html>)rawliteral";
