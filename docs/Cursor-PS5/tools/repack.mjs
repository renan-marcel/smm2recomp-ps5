// From 42 RGBA8 PNGs + menu.json. No npm dependencies.
import {decode,encode} from './png.mjs';
import {readFileSync as read,writeFileSync as write} from 'node:fs';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
process.chdir(fileURLToPath(new URL('../',import.meta.url)));
const info=JSON.parse(read('atlas/menu.json'));
const {width:w,height:h,sprites}=info;
const raw=Buffer.alloc(w*h*4),mask=new Uint8Array(w*h);
for(const [id,r] of Object.entries(sprites)){
 const img=decode('sprites/'+id+'.png',r.w,r.h);
 assert.deepEqual(r.uv0,[r.x/w,r.y/h]);assert.deepEqual(r.uv1,[(r.x+r.w)/w,(r.y+r.h)/h]);
 for(let v=-4;v<r.h+4;v++)for(let u=-4;u<r.w+4;u++){
  const x=r.x+u,y=r.y+v,k=x+w*y;
  assert(x>=0&&x<w&&y>=0&&y<h&&!mask[k],id);mask[k]=1;
  const p=Math.min(r.h-1,Math.max(0,v))*r.w+Math.min(r.w-1,Math.max(0,u));
  raw.writeUInt32LE(img.readUInt32LE(p*4),4*k);
 }
}
write('atlas/menu.rgba8',raw);
write('atlas/menu.png',encode(raw,w,h));
await import('./build.mjs');
