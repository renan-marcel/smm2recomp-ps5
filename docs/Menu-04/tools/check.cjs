const A=require('assert/strict'),fs=require('fs');
const html=fs.readFileSync(require('node:path').resolve(__dirname,'../Previa-Menu-PS5-04.html'),'utf8');
const script=html.split('<script>')[1].split('</script>')[0].replace('init();','');
const test=`
tab=0;
A.equal(fields.length,new Set(fields.map(f=>f.id)).size);
for(const pair of Object.values(dict))A(pair[0]&&pair[1]);
for(const f of fields){
 A(dict[f.label]&&images[f.icon],f.id);
 if(f.options.length){A(f.options.some(opt=>opt.id===f.initial),f.id);for(const o of f.options)A(dict[o.key],o.key)}
}
A.equal(opts(byId.internal).length,8);A.equal(v.sharpness,35);A.equal(v.micGain,45);
A.equal((value(byId.level).match(/<b>/g)||[]).length,12);
for(const [id,expected] of [['off',[]],['to60',['fgMethod','limit']],['to120',['fgMethod','limit']],['fixed',['fgMethod','multiple','limit']]]){
 commit(byId.generation,id);A.deepEqual(fields.filter(f=>visible(f)&&f.when).map(f=>f.id),expected);
}
A.equal(opts(byId.fgMethod).length,5);A.equal(opts(byId.multiple).length,7);A.equal(opts(byId.limit).length,8);
for(tab=0;tab<7;tab++)for(const lang of ['pt-BR','en-US']){
 v.locale=lang;A(tr(page()));
 for(const f of fields.filter(visible))A(!value(f).includes('undefined'),f.id);
}
tab=4;
if(!catalog.length){
 A.equal(v.figure,null);A(locked(byId.figure));A(locked(byId.surprise_me));A(locked(byId.touch_remove));A(locked(byId.simulate));
}else{
 v.series='polar';v.figure=figures[0].id;restoreFigure();A.equal(v.series,'all');
 v.figure='missing';restoreFigure();A.equal(v.figure,null);
 commit(byId.series,'orbit');A.equal(v.figure,figures[0].id);action(byId.surprise_me);A.equal(v.figure,figures[1].id);A.equal(figure(v.figure).art,null);
 action(byId.simulate);A.equal(state,'seeking');action(byId.touch_remove);A.equal(state,'mounted');const old=mounted;
 commit(byId.series,'polar');A.equal(v.figure,figures[2].id);A.equal(mounted,old);
 action(byId.surprise_me);A.equal(v.figure,figures[2].id);action(byId.simulate);A.equal(state,'read');action(byId.touch_remove);A.equal(state,'removed');
 action(byId.simulate);closeSimulation();A.equal(mounted,v.figure);closeSimulation();A.equal(state,'mounted');
 commit(byId.amiibo_emulation,'off');A.equal(state,'inactive');A.equal(mounted,null);A(locked(byId.touch_remove));
 commit(byId.amiibo_emulation,'on');commit(byId.touch_when_the_game_asks,'off');action(byId.simulate);closeSimulation();A.equal(state,'seeking');A.equal(mounted,null);
}
console.log('Model OK',location.hash);
`;
for(const hash of ['','#empty'])new Function('location','A',script+test)({hash},A);
