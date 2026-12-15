import {readFileSync as read} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {decode} from "./png.mjs";
import assert from 'node:assert/strict';
process.chdir(fileURLToPath(new URL('../',import.meta.url)));
const raw=read('atlas/menu.rgba8'), ktx=read('atlas/menu.ktx2'), meta=JSON.parse(read('atlas/menu.json'));
const {width:w,height:h,sprites}=meta;
assert.equal(raw.length,w*h*4);
assert.ok(decode('atlas/menu.png',w,h).equals(raw));
assert.equal(ktx.subarray(0,12).toString('hex'),'ab4b5458203230bb0d0a1a0a');
const u=i=>ktx.readUInt32LE(i),q=i=>Number(ktx.readBigUInt64LE(i));
assert.deepEqual(Array.from({length:11},(_,i)=>u(12+4*i)),[37,1,w,h,0,0,1,1,0,104,92]);
assert.equal(u(104),92);assert.equal(u(112),88*65536+2);assert.equal(u(116),0x10101);
assert.equal(u(124),4);assert.equal(q(80),u(56)+u(60));assert.equal(q(80)%4,0);
assert.equal(q(88),raw.length);assert.equal(q(96),raw.length);
assert.ok(ktx.subarray(q(80)).equals(raw));
const mask=new Uint8Array(w*h);
for (const [id,r] of Object.entries(sprites)){
 const pix=decode('sprites/'+id+'.png',r.w,r.h);assert.equal(pix.length,r.w*r.h*4);
 assert.deepEqual(r.uv0,[r.x/w,r.y/h]);assert.deepEqual(r.uv1,[(r.x+r.w)/w,(r.y+r.h)/h]);
 if(r.slice){const [a,b,c,d]=r.slice;assert(a+c<r.w&&b+d<r.h)}
 let count=0;
 for(let v=-4;v<r.h+4;v++)for(let t=-4;t<r.w+4;t++){
   const x=r.x+t,y=r.y+v,i=y*w+x;assert(x>=0&&y>=0&&x<w&&y<h&&!mask[i]);mask[i]=1;
   const p=4*(Math.min(r.h-1,Math.max(0,v))*r.w+Math.min(r.w-1,Math.max(0,t)));
   assert.equal(raw.readUInt32LE(4*i),pix.readUInt32LE(p));
   if(pix[p+3]>(id==='Shadow'?0:90)){
      count++;
      if(r.w===160&&r.h===160)assert(t>0&&v>0&&t<159&&v<159,id);
   }
 }
 assert(count>0,id)
}
console.log('OK:',Object.keys(sprites).length,'sprites; RGBA8 = PNG = KTX2 L0; UV, 9-slice, bounds and padding checked.');
assert.equal(Object.keys(sprites).length,42);
for(const id of ['CursorArrow','CursorHover','CursorPressed','CursorBlocked']){
 const r=sprites[id],[x,y]=r.hotspot;
 assert(x>=0&&y>=0&&x<r.w&&y<r.h&&raw[((r.y+y)*w+r.x+x)*4+3]>128,id);
}
assert.deepEqual(sprites.CursorHover.hotspot,sprites.CursorPressed.hotspot);
console.log('OK: 4 hotspots.');
