const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const html=fs.readFileSync(path.join(__dirname,'..','Previa-Builder-PS5.html'),'utf8');
assert(!html.includes('@@'));
const script=html.split('<script>')[1].split('</script>')[0];
const ui={},listeners={};
const document={querySelector(id){return ui[id]??={hidden:false,innerHTML:'',src:'demo',scrollIntoView(){},showModal(){},close(){},addEventListener(){}}},addEventListener(n,f){listeners[n]=f}};
const timers={};const time=fn=>{timers.timeout=fn;return 1},interval=fn=>{timers.interval=fn;return 2};
const cases=`
const click=id=>listeners.click({target:{closest:()=>({dataset:{id}})}});
const loadScenario=name=>{loading(name);A.equal(mode,'load');timers.timeout();A.equal(mode,'check');timers.timeout();A.equal(mode,'edit')};
const advance=()=>{for(let i=0;i<200&&mode==='run';++i)timers.interval()};
loadScenario('empty');A.equal(blocked().key,'game');simulate();A.equal(mode,'edit');
loadScenario('missing');A(blocked().msg.includes('3.0.3'));click('game');click('pick2');A(!blocked());timers.timeout();
click('removeGame');A.equal(blocked().key,'game');timers.timeout();
loadScenario('ready');A(!blocked());A(!extraGood());A.equal(s.mods.join(','),'true,true,false,false,false');
for(const key of ['keys','firm','out']){let before=s[key];s[key]='';A.equal(blocked().key,key);s[key]=before}
for(const out of ['low','deny']){s.out=out;A.equal(blocked().key,'out')}
s.out='exists';A(!blocked());s.game='compressed';A.equal(blocked().key,'game');
s.game='unknown';A(!blocked());select('extraFile','3ds');A.equal(blocked().key,'extra');timers.timeout();
select('extraFile','wux');A.equal(blocked().key,'extra');A(!extraGood());timers.timeout();select('wk','yes');timers.timeout();A(extraGood());A(!blocked());
s.mods[2]=true;click('clearExtra');timers.timeout();A(!s.mods[2]&&!s.wk&&!s.extra);
click('tab1');A(form().includes('disabled'));click('tab2');A(form().includes('Pasta prevista'));
loadScenario('wii');A(extraGood());click('run');A.equal(mode,'run');click('cancel');A(pause);click('pick0');A.equal(mode,'cancel');A(s.wk);
click('retry');advance();A.equal(mode,'done');A($('main').innerHTML.includes('Nenhum pacote foi gerado'));
loadScenario('error');click('run');advance();A.equal(mode,'fail');click('retry');advance();A.equal(mode,'done');
loadScenario('ready');click('run');while(idx<4)timers.interval();A.equal(idx,4);advance();A.equal(mode,'done');
console.log('OK · 5 cenários, entradas obrigatórias, avisos, dependências, cancelamento, erro e repetição.');
`;
new Function('document','listeners','timers','A','setTimeout','setInterval','clearTimeout','clearInterval',script+cases)(document,listeners,timers,assert,time,interval,()=>{},()=>{});
