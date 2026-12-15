import {readFileSync,writeFileSync,readdirSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
process.chdir(fileURLToPath(new URL('../',import.meta.url)));
const read=f=>readFileSync(f,'utf8');
const data=name=>JSON.parse(read('data/'+name+'.json'));
const pt=data('pt-BR'),en=data('en-US'),menu=data('menu'),ami=data('amiibo');
const images={};
for(const filename of readdirSync('assets').filter(f=>f.endsWith('.png'))){
   images[filename.slice(0,-4)]='data:image/png;base64,'+readFileSync('assets/'+filename).toString('base64');
}
const template=read('src/base.html').replace('@@Settings@@',images.Settings).replace('@@figures@@',images.figures);
delete images.figures;
const dict=Object.fromEntries(Object.keys(pt).map(k=>[k,[pt[k],en[k]||pt[k]]]));
const config={dict,fields:menu.fields,allTabs:menu.tabs,series:ami.series,figures:ami.figures,images};
const declarations=Object.entries(config).map(([k,v])=>'const '+k+'='+JSON.stringify(v).replaceAll('<','\\u003c')+';').join('\n');
const app=declarations+'\n'+read('src/preview.js');
assert(!template.includes('@@'));
new Function(app);
writeFileSync('Previa-Menu-PS5-04.html',template+'<script>\n'+app+'\n</script></html>\n');
console.log(menu.fields.length,'fields;',Object.keys(dict).length,'strings;',ami.figures.length,'figures');
