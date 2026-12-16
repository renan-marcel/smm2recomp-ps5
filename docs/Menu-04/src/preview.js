const el=s=>document.querySelector(s), els=s=>Array.from(document.querySelectorAll(s));
const byId=Object.fromEntries(fields.map(f=>[f.id,f])),v=Object.fromEntries(fields.map(f=>[f.id,f.initial]));
const tr=k=>dict[k]?.[v.locale==='en-US'?1:0]??k;
const catalog=location.hash==='#empty'?[]:figures;
const visibleFigures=()=>catalog.filter(f=>v.series==='all'||f.series===v.series);
const figure=id=>catalog.find(f=>f.id===id);
function restoreFigure(){
 const item=figure(v.figure);
 if(!item){v.figure=null;return}
 if(v.series!=='all'&&v.series!==item.series)v.series='all';
}
restoreFigure();
let state='ready',mounted=null,tab=location.hash==='#amiibo'||!catalog.length?4:0,open=true,modal=null;
const position={},focus={};
const page=()=>allTabs[tab],active=()=>focus[page()];
const on=id=>v[id]==='on';
function visible(f){return f.page===page()&&(!f.when||(f.when==='enabled'?v.generation!=='off':v.generation===f.when))}
function locked(f){return ['future','read','meter'].includes(f.type)||
 (f.id==='touch_remove'&&(!on('amiibo_emulation')||(!mounted&&!(state==='seeking'&&figure(v.figure)))))||
 (f.id==='simulate'&&(!on('amiibo_emulation')||!catalog.length||state==='read'))||
 (['figure','surprise_me'].includes(f.id)&&!visibleFigures().length)}
function opts(f){return f.id==='figure'?visibleFigures().map(a=>({id:a.id,key:a.name})):f.options}
function option(f){return opts(f).find(a=>a.id===v[f.id])}
function commit(f,value){
 v[f.id]=value;
 if(f.id==='series')v.figure=visibleFigures()[0]?.id??null;
 if(f.id==='amiibo_emulation'){mounted=null;state=on(f.id)?'ready':'inactive'}
}
function touch(){if(state==='seeking'&&on('amiibo_emulation')&&figure(v.figure)){mounted=v.figure;state='mounted'}}
function action(f){
 if(locked(f))return;
 if(f.id==='surprise_me'){
  const choices=visibleFigures().filter(a=>a.id!==v.figure);
  if(choices.length)v.figure=choices[Math.floor(Math.random()*choices.length)].id
 }
 if(f.id==='simulate'){
  if(state==='mounted')state='read';
  else state=state==='seeking'?'ready':'seeking'
 }
 if(f.id==='touch_remove'){
  if(mounted){mounted=null;state='removed'}else touch()
 }
}
function closeSimulation(){
 if(state==='seeking'&&on('touch_when_the_game_asks'))touch()
}
function actText(id){return tr(id==='surprise_me'?'random':id==='simulate'?(state==='mounted'?'finish':state==='seeking'?'stop':'scan'):(mounted?'remove':'touch'))}
function icon(id){return '<img alt="" src="'+images[id]+'">'}
const stamp=text=>'<span class="stamp">'+text+'</span>';
const percent=n=>n?n+'%':tr('volZero');
function value(f){
 let id=f.id,x=v[id],o=option(f);
 if(f.type==='action')return actText(id);
 if(f.type==='future')return '100% '+stamp(tr('future'));
 if(f.type==='slider')return '<span class="track"><b style="width:'+x+'%"></b></span><span>'+percent(x)+'</span>';
 if(f.type==='meter')return '<span class="meter">'+('<b></b>'.repeat(12))+'</span>'+stamp(tr('sim'));
 if(f.type==='read')return tr(x);
 if(!o)return tr('none');
 let text=tr(o.key);
 if(id==='fgMethod'&&text.startsWith('FSR'))text='FSR 3.1 Frame Generation';
 return '<span>'+text+'</span>'+(o.badge?stamp(o.badge):'')+(f.type==='toggle'?'<span class="switch '+(x===f.options[1].id?'on':'')+'"></span>':'')
}
function mark(id,scroll=true){
 const item=el('#i-'+id);if(!item||item.disabled)return;
 focus[page()]=id;
 els('.pick').forEach(b=>b.classList.remove('pick'));item.classList.add('pick');
 if(scroll)reveal(item,el('#scroll'));
 if(tab===4)help()
}
function reveal(b,box){
 const r=b.getBoundingClientRect(),p=box.getBoundingClientRect(),s=p.height/box.offsetHeight||1;
 if(r.top<p.top+6*s)box.scrollTop+=(r.top-p.top)/s-12;
 else if(r.bottom>p.bottom-6*s)box.scrollTop+=(r.bottom-p.bottom)/s+12
}
function help(){
 const f=byId[active()];if(!f)return;
 const text=f.id==='touch_remove'?(mounted?'removeHelp':!on('amiibo_emulation')?'tagOff':state==='seeking'?'manualHelp':'tapHelp'):f.help;
 el('#help').innerHTML='<strong>'+tr(f.label)+'</strong>'+tr(text)
}
function preview(){
 const item=figure(v.figure),className=mounted?'attached':'',status=tr(state)+(mounted?' · '+figure(mounted).name:'');
 const art=item?.art,ghost=art==null;
 const name=item?item.name:tr('none'),seriesLabel=item?tr(series.find(a=>a.id===item.series).key):tr('empty');
 el('#previewCard').innerHTML='<div class="poster '+className+'"><div class="art"><div class="'+(ghost?'ghost':'')+'" style="background-image:var(--figures);background-position:'+(art===1?'100%':'0%')+' 0"></div><b>'+tr(ghost?'noImage':'reader')+'</b></div><h3>'+name+'</h3><p>'+seriesLabel+'</p><p class="id">'+(item?'ID '+item.id:'—')+'</p><span class="status">'+status+'</span></div><div id="help"></div>';help()
}
// Demo values only. No memory or timing measurements from the user's device.
function updateHudGraph(){
 if(open||!on('graph'))return;
 const t=Math.floor(Date.now()/500);
 const values=Array.from({length:53},(_,i)=>{
  const n=t+i;
  return 4.5+0.31*Math.sin(n*.27)+0.15*Math.cos(n*.83)+0.05*Math.sin(n*2.3);
 });
 const path=values.map((value,i)=>(i?'L':'M')+(i*6)+' '+(33-49*(value-4.5)).toFixed(1)).join(' ');
 el('#memoryLine').setAttribute('d',path);
 el('#memoryArea').setAttribute('d',path+' L312 66 L0 66 Z');
 el('#memoryValue').textContent=values[52].toLocaleString(v.locale,{minimumFractionDigits:2,maximumFractionDigits:2})+' GiB'
}
function syncHud(){
 const memory=!open&&on('graph'),fps=!open&&on('fpsCounter');
 el('#hud').hidden=!(memory||fps);
 el('#graph').hidden=!memory;
 el('#fpsBlock').hidden=!fps;
 if(!memory&&!fps)return;
 el('#memoryTitle').textContent=tr('hudMemory');
 el('#graph small').textContent=tr('simNote');
 el('#fpsBlock small').textContent=tr('simNote');
 updateHudGraph()
}
function draw(){
 const pg=page(),ami=tab===4;
 document.documentElement.lang=v.locale;
 el('h1').textContent=tr('title');el('.demo').textContent=tr('preview');
 el('.count').innerHTML=allTabs.map((_,n)=>'<i class="'+(n===tab?'on':'')+'"></i>').join('')+'<span>0'+(tab+1)+' / 07</span>';
 syncHud();
 el('nav').setAttribute('aria-label',tr('tabs'));
 el('nav').innerHTML='<button class="key" id="prev" title="Q">L1</button>'+allTabs.map((n,i)=>'<button class="tab" aria-current="'+(i===tab)+'">'+tr(n)+'</button>').join('')+'<button class="key" id="next" title="E">R1</button>';
 el('#prev').onclick=()=>changeTab(tab-1);el('#next').onclick=()=>changeTab(tab+1);
 els('.tab').forEach((b,i)=>b.onclick=()=>changeTab(i));
 el('#body').classList.toggle('ami',ami);el('#previewCard').hidden=!ami;
 const grid=el('#grid');grid.replaceChildren();
 const shown=fields.filter(visible);
 if(!shown.some(f=>f.id===active()&&!locked(f)))focus[pg]=shown.find(f=>!locked(f))?.id;
 for(const f of shown){
  if(f.group){let h=document.createElement('h3');h.textContent=tr(f.group);grid.append(h)}
  const b=document.createElement('button');b.className='item';b.id='i-'+f.id;b.dataset.id=f.id;
  b.disabled=locked(f);if(b.disabled&&f.type!=='meter'&&f.type!=='read')b.classList.add('muted');
  const long=(tr(option(f)?.key)||'').length>21;
  const part='<span class="value '+(long?'long ':'')+(['choice','dynamic'].includes(f.type)?'dropdown':f.type)+'">'+value(f)+'</span>';
  b.innerHTML='<div class="label">'+tr(f.label)+'</div>'+(ami?part:'<div class="card"><div class="slab">'+icon(f.icon)+'</div>'+part+'</div>');
  if(f.id==='size')b.title=tr('scaleNote');
  b.onfocus=()=>mark(f.id);b.onpointermove=e=>{if(!modal&&(e.movementX||e.movementY))mark(f.id,false)};
  b.onclick=()=>{if(modal||!open||locked(f))return;mark(f.id,false);activate(f)};
  grid.append(b)
 }
 if(ami)preview();
 el('#scroll').scrollTop=position[pg]||0;mark(active(),false);
 el('#foot').innerHTML='<span class="hint"><span class="keys"><span class="key">L1</span><span class="key">R1</span></span>'+tr('tabs')+'</span><span class="actionHint"><i class="roundKey cross"></i>'+tr('choose')+'</span><span class="note">'+tr('simNote')+'</span><button class="hint" id="close"><i class="pad"></i> + <span class="opt">OPTIONS</span>'+tr('close')+'</button>';
 el('#close').onclick=toggle;el('#open').textContent=tr('open')+' · Space';
 updateMeter()
}
function updateMeter(){
 if(!open||tab!==1)return;
 const gain=on('mic')?v.micGain/100:0;
 const lit=Math.round(12*gain*(.64+.35*Math.sin(Date.now()/200)));
 els('.meter b').forEach((b,i)=>b.classList.toggle('lit',i<lit))
}
function changeTab(i){
 if(modal||!open)return;
 position[page()]=el('#scroll').scrollTop;tab=(i+7)%7;draw()
}
function refresh(){
 position[page()]=el('#scroll').scrollTop;draw();
 const item=el('#i-'+active());if(item)item.focus({preventScroll:true});
}
function activate(f){
 if(!f||locked(f))return;
 if(f.type==='action'){action(f);return refresh()}
 if(f.type==='toggle'){commit(f,f.options.find(a=>a.id!==v[f.id]).id);return refresh()}
 const slider=f.type==='slider',items=opts(f);
 modal={f,items,slider,cursor:slider?v[f.id]:Math.max(0,items.findIndex(a=>a.id===v[f.id]))};
 el('#overlay').hidden=false;el('main').inert=true;
 el('#title').innerHTML='<span class="icon">'+icon(f.icon)+'</span>'+tr(f.label);
 el('#yes').innerHTML='<i class="roundKey cross"></i>'+tr('ok');
 el('#no').innerHTML='<i class="roundKey circle"></i>'+tr('cancel');
 el('#choices').hidden=slider;el('#adjust').hidden=!slider;el('#jumps').hidden=slider||items.length<=4;
 if(slider){
  el('#range').setAttribute('aria-label',tr(f.label));el('#range').focus({preventScroll:true});
 }else{
  const box=el('#choices');box.replaceChildren();
  items.forEach((o,i)=>{
   const b=document.createElement('button'),name=tr(o.key);b.className='choice'+(name.length>25?' long':'');b.id='opt'+i;b.tabIndex=-1;
   b.setAttribute('role','option');b.setAttribute('aria-selected',String(o.id===v[f.id]));
   b.innerHTML='<span>'+name+'</span>'+(v[f.id]===o.id?'<span class="now">'+tr('current')+'</span>':'')+(o.badge?stamp(o.badge):'');
   b.onclick=()=>{modal.cursor=i;showFocus();box.focus({preventScroll:true})};
   box.append(b)
  });
  box.scrollTop=0;box.focus({preventScroll:true})
 }
 showFocus()
}
function showFocus(){
 if(!modal)return;
 const {items,slider,cursor}=modal;
 if(slider){el('#range').value=cursor;el('output').textContent=percent(cursor);return}
 els('.choice').forEach((b,i)=>b.classList.toggle('focused',i===cursor));
 const list=el('#choices');list.setAttribute('aria-activedescendant','opt'+cursor);
 reveal(el('#opt'+cursor),list);el('#index').textContent=(cursor+1)+' / '+items.length;
 el('#up').setAttribute('aria-label',tr('prevRow'));el('#down').setAttribute('aria-label',tr('nextRow'))
}
function adjust(delta){
 if(!modal)return;
 modal.cursor=Math.max(0,Math.min(modal.slider?100:modal.items.length-1,modal.cursor+delta));showFocus()
}
function finish(ok){
 if(!modal)return;
 const {f,items,cursor,slider}=modal;
 if(ok)commit(f,slider?cursor:items[cursor].id);
 modal=null;el('#overlay').hidden=true;el('main').inert=false;refresh()
}
function toggle(){
 if(modal)finish(false);
 if(open){position[page()]=el('#scroll').scrollTop;closeSimulation()}
 open=!open;el('main').hidden=el('.veil').hidden=!open;el('#open').hidden=open;
 if(open)draw();else {syncHud();el('#open').focus({preventScroll:true})}
}
function move(k){
 const f=byId[active()],sign=['ArrowUp','ArrowLeft'].includes(k)?-1:1;
 const h=['ArrowLeft','ArrowRight'].includes(k);
 if(tab===4&&h){
  if(['dynamic','choice','toggle'].includes(f.type)){
   const list=opts(f),idx=list.findIndex(o=>o.id===v[f.id]);if(!list.length)return;
   commit(f,list[(idx+list.length+sign)%list.length].id);refresh()
  }
  return
 }
 const b=el('#i-'+active()),cx=b.offsetLeft+b.offsetWidth/2,cy=b.offsetTop+b.offsetHeight/2;
 const near=els('.item:not(:disabled)').map(o=>{
  let dx=o.offsetLeft+o.offsetWidth/2-cx,dy=o.offsetTop+o.offsetHeight/2-cy;
  return {o,d:h?dx:dy,side:Math.abs(h?dy:dx)}
 }).filter(a=>a.d*sign>3&&(!h||a.side<50)).sort((a,b)=>(Math.abs(a.d)+a.side*.18)-(Math.abs(b.d)+b.side*.18))[0];
 if(near){mark(near.o.dataset.id);near.o.focus({preventScroll:true})}
}
function keys(e){
 if(e.ctrlKey||e.altKey||e.metaKey)return;
 const k=e.code==='NumpadEnter'?'Enter':e.code;
 if(k==='Tab'&&modal){
  e.preventDefault();const buttons=[el(modal.slider?'#range':'#choices'),el('#yes'),el('#no')];
  buttons[(buttons.indexOf(document.activeElement)+(e.shiftKey?2:1))%3].focus({preventScroll:true});return
 }
 if(!['KeyQ','KeyE','Space','ArrowUp','ArrowLeft','ArrowDown','ArrowRight','Enter','Escape'].includes(k))return;
 e.preventDefault();if(e.repeat&&!k.startsWith('Arrow'))return;
 if(k==='Space')return toggle();
 if(!open){if(k==='Enter')toggle();return}
 if(modal){
  if(k==='Escape')return finish(false);
  if(k==='Enter')return finish(document.activeElement!==el('#no'));
  if(k.startsWith('Arrow')){
   if(modal.slider||['ArrowDown','ArrowUp'].includes(k)){
    adjust((k==='ArrowUp'||k==='ArrowLeft'?-1:1)*(e.shiftKey&&modal.slider?5:1));
    el(modal.slider?'#range':'#choices').focus({preventScroll:true})
   }
  }
  return
 }
 if(k==='KeyQ'||k==='KeyE')return changeTab(tab+(k==='KeyQ'?-1:1));
 if(k==='Enter'){
  const a=document.activeElement;
  if(a?.tagName==='BUTTON'&&!a.classList.contains('item'))return a.click();
  return activate(byId[active()])
 }
 if(k.startsWith('Arrow'))move(k);
}
function resize(){
 const thin=matchMedia('(max-aspect-ratio:5/4)').matches;
 document.documentElement.style.setProperty('--s',Math.min(innerWidth/(thin?1040:1920),innerHeight/(thin?1350:1080)));
}
function init(){
 el('#open').onclick=toggle;
 el('#yes').onclick=()=>finish(true);el('#no').onclick=()=>finish(false);
 el('#up').onclick=el('#minus').onclick=()=>adjust(-1);el('#down').onclick=el('#plus').onclick=()=>adjust(1);
 el('#range').oninput=e=>{modal.cursor=Number(e.target.value);showFocus()};
 window.addEventListener('keydown',keys);window.addEventListener('resize',resize);resize();draw();
 browserCursors();setInterval(updateMeter,140);setInterval(updateHudGraph,500)
}
init();
function browserCursors(){
 for(const [id,name,x,y] of [['CursorArrow','ptr',8,3],['CursorHover','link',16,3],['CursorPressed','down',16,3]]){
  const img=new Image();
  img.onload=()=>{
   const cv=document.createElement('canvas');cv.width=cv.height=40;
   const ctx=cv.getContext('2d');if(!ctx)return;
   ctx.drawImage(img,0,0,40,40);
   document.documentElement.style.setProperty('--'+name,'url("'+cv.toDataURL()+'") '+x+' '+y+', '+(name==='ptr'?'auto':'pointer'))
  };
  img.src=images[id]
 }
}
