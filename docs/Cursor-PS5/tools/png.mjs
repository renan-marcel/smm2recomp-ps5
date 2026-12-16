import {readFileSync as read} from 'node:fs';
import {inflateSync,deflateSync} from 'node:zlib';
import assert from 'node:assert/strict';
function paeth(a,b,c) {
  const pa=Math.abs(b-c), pb=Math.abs(a-c), pc=Math.abs(a+b-2*c);
  return pa<=pb && pa<=pc ? a : pb<=pc ? b : c;
}
function crc32(bytes) {
  let crc=0xffffffff;
  for(const b of bytes) {
    crc^=b;
    for(let i=0;i<8;i++) crc=(crc>>>1)^((crc&1)?0xedb88320:0);
  }
  return (~crc)>>>0;
}
export function decode(file,width,height) {
  const buf=read(file);
  assert.equal(buf.subarray(0,8).toString('hex'),'89504e470d0a1a0a',file);
  const parts=[];
  let end=false;
  for(let off=8;off+12<=buf.length;){
    const len=buf.readUInt32BE(off), next=off+12+len;
    assert(next<=buf.length,file+' truncated');
    const type=buf.toString('ascii',off+4,off+8), part=buf.subarray(off+8,next-4);
    assert.equal(crc32(buf.subarray(off+4,next-4)),buf.readUInt32BE(next-4),file+' CRC '+type);
    if(off===8) assert.equal(type,'IHDR',file);
    if(type==='IHDR'){
      assert.equal(off,8);assert.equal(len,13);
      assert.equal(part.readUInt32BE(0),width,file);assert.equal(part.readUInt32BE(4),height,file);
      assert.equal(part.subarray(8).toString('hex'),'0806000000',file+' requer PNG RGBA 8 bits sem entrelaçamento');
    } else if(type==='IDAT') parts.push(part);
    else if(type==='IEND'){assert.equal(len,0);end=true;break}
    off=next;
  }
  assert(end && parts.length>0,file);
  const stride=width*4, size=(stride+1)*height;
  assert(size>0 && size<=16*1024*1024,file+' size');
  const bytes=inflateSync(Buffer.concat(parts),{maxOutputLength:size});
  assert.equal(bytes.length,size,file);
  const out=Buffer.alloc(stride*height);
  let k=0,j=0;
  for(let y=0;y<height;y++){
    const filter=bytes[k++];
    assert(filter<=4,file+' filter');
    for(let x=0;x<stride;x++,j++){
      const left=x>=4?out[j-4]:0, above=y?out[j-stride]:0;
      const corner=x>=4&&y?out[j-stride-4]:0;
      const prediction=filter===0?0:filter===1?left:filter===2?above:
        filter===3?(left+above)>>>1:paeth(left,above,corner);
      out[j]=(bytes[k++]+prediction)&255;
    }
  }
  return out;
}
const be=n=>{const b=Buffer.alloc(4);b.writeUInt32BE(n);return b};
function chunk(name,payload){
 const body=Buffer.concat([Buffer.from(name),payload]);
 return Buffer.concat([be(payload.length),body,be(crc32(body))]);
}
export function encode(bytes,w,h) {
 const head=Buffer.concat([be(w),be(h),Buffer.from([8,6,0,0,0])]);
 const scan=Buffer.alloc((w*4+1)*h);
 for(let j=0;j<h;j++) bytes.copy(scan,j*(w*4+1)+1,j*w*4,(j+1)*w*4);
 return Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),chunk('IHDR',head),chunk('IDAT',deflateSync(scan,{level:9})),chunk('IEND',Buffer.alloc(0))]);
}
