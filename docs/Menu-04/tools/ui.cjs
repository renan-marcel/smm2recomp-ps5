const A=require('assert/strict'),fs=require('fs');
const source=fs.readFileSync(require('node:path').resolve(__dirname,'../Previa-Menu-PS5-04.html'),'utf8').split('<script>')[1].split('</script>')[0].replace('init();','');
let dom={},items=[];
function create(tag){
let b={tagName:tag.toUpperCase(),children:[],_html:'',disabled:false,offsetHeight:100,offsetWidth:200,scrollTop:0,offsetLeft:0,offsetTop:0,dataset:{},style:{setProperty(){}},setAttribute(k,v){this[k]=v},focus(){document.activeElement=this;this.onfocus?.()},click(){this.onclick?.()},replaceChildren(){for(let o of this.children){if(o.id)delete dom['#'+o.id]}this.children=[]},append(o){if(o.id)dom['#'+o.id]=o;o.parent=this;o.offsetTop=this.children.length*110;this.children.push(o)},getBoundingClientRect(){let top=this.offsetTop-(this.parent?.scrollTop||0);return {top,height:this.offsetHeight,bottom:top+this.offsetHeight}},get innerHTML(){return this._html},set innerHTML(html){this._html=html;for(let [_,id] of html.matchAll(/id="([a-zA-Z]+)"/g))dom['#'+id]=create('button')},className:''};
b.classList={add(c){b.className+=' '+c},remove(c){b.className=b.className.replace(c,'')},contains(c){return b.className.split(' ').includes(c)},toggle(c,val){if(val)this.add(c);else this.remove(c)}};return b
}
const document={createElement:create,documentElement:create('html'),querySelector(s){return dom[s]??=create('div')},querySelectorAll(s){
if(s==='.tab')return Array.from({length:7},()=>create('button'));
if(s==='.choice')return dom['#choices']?.children||[];
if(s==='.pick')return dom['#grid']?.children.filter(b=>b.classList.contains('pick'))||[];
if(s==='.item:not(:disabled)')return dom['#grid'].children.filter(o=>!o.disabled);
return [];
}};
const t=`
const key=code=>keys({code,preventDefault(){}});
draw();A.equal(active(),'output');
A(el('#hud').hidden);
for(const graph of ['off','on'])for(const fps of ['off','on']){
 v.graph=graph;v.fpsCounter=fps;draw();
 A(el('#hud').hidden&&el('#graph').hidden&&el('#fpsBlock').hidden);
 key('Space');
 A.equal(el('#hud').hidden,graph==='off'&&fps==='off');
 A.equal(el('#graph').hidden,graph==='off');A.equal(el('#fpsBlock').hidden,fps==='off');
 if(graph==='on'){A(el('#memoryLine').d.startsWith('M0 '));A(el('#memoryValue').textContent.endsWith(' GiB'))}
 key('Space');A(el('#hud').hidden&&el('#graph').hidden);A.equal(v.graph,graph);A.equal(v.fpsCounter,fps)
}
v.graph='off';v.fpsCounter='off';draw();console.log('HUD visibility OK');
for(let i=0;i<7;i++){changeTab(i);for(let f of fields.filter(visible)){
 if(locked(f)||f.type==='action')continue;
 const val=v[f.id];
 mark(f.id); activate(f);
 if(modal){
  key('ArrowDown');key('KeyQ');A.equal(tab,i);key('Escape');A.equal(val,v[f.id]);A.equal(active(),f.id);
  activate(f);key('ArrowDown');key('Enter');A(!modal);
 }else if(f.type==='toggle')A.notEqual(v[f.id],val)
}}
changeTab(0);mark('internal');activate(byId.internal);for(let i=0;i<8;i++)key('ArrowUp');A.equal(modal.cursor,0);for(let i=0;i<8;i++)key('ArrowDown');A.equal(modal.cursor,7);A(el('#choices').scrollTop>0);key('Escape');
changeTab(1);activate(byId.micGain);for(let i=0;i<100;i++)adjust(-1);A.equal(modal.cursor,0);key('Enter');A.equal(v.micGain,0);
activate(byId.micGain);for(let i=0;i<101;i++)adjust(1);key('Enter');A.equal(v.micGain,100);changeTab(0);
activate(byId.generation);adjust(3);finish(true);A.equal(v.generation,'fixed');A(el('#i-multiple').id==='i-multiple');
activate(byId.multiple);adjust(3);key('Space');A(!open&&!modal);A.equal(v.multiple,'2x');key('Space');A(open);
for(let i=0;i<7;i++)changeTab(i);console.log('interactions ok');
`;
new Function('document','location','A',source+t)(document,{hash:''},A);
