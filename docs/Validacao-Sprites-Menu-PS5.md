# Como validar os sprites do menu PS5 com ou sem ImageMagick

O script original `tools/verify.mjs` dos pacotes [`Menu-PS5`](Menu-PS5/README.md) e [`Popup-PS5`](Popup-PS5/Atlas.md) usa o programa externo `convert` para ler os PNGs. A falha aparece de duas formas:

- `spawnSync convert ENOENT`: o Node.js não encontrou nenhum executável `convert`.
- No Windows sem o ImageMagick, `convert` resolve para `C:\Windows\System32\convert.exe`, o conversor de sistemas de arquivos do Windows. O Node.js mostra um erro de `execFileSync` com `Parâmetro Inválido - /menu.png` no stderr. É o caso desta máquina de desenvolvimento.

Escolha apenas uma das opções abaixo.

| Opção | Quando usar |
| --- | --- |
| 1. Instalar o ImageMagick | Você já usa o ImageMagick em outras ferramentas ou quer manter o verificador original. |
| 2. Usar somente o Node.js **(recomendada)** | Você quer validar os 36 sprites do pacote sem instalar executáveis nem dependências npm adicionais. |

Abra o terminal na raiz de `Menu-PS5` ou `Popup-PS5`, onde ficam `atlas/`, `sprites/` e `tools/`. Use Node.js 18 ou superior. Confira a versão com `node --version`.

## Opção 1 — Instalar o ImageMagick

Escolha o ambiente em que você executa o Node.js. No ImageMagick 7, o comando principal é `magick`. O verificador original foi escrito para `convert`.

### Windows com PowerShell

1. Instale o ImageMagick pelo WinGet.

   ```powershell
   winget install --id ImageMagick.ImageMagick -e
   ```

2. Feche e reabra o PowerShell. Verifique a instalação.

   ```powershell
   magick -version
   ```

3. Em `tools/verify.mjs`, localize a linha que começa com `const decode=` e troque apenas o nome do executável de `'convert'` para `'magick'`. A linha ficará assim.

   ```js
   const decode=file=>execFileSync('magick',[file,'-depth','8','rgba:-'],{maxBuffer:16*1024*1024});
   ```

4. Execute a validação.

   ```powershell
   node .\tools\verify.mjs
   ```

### WSL2 com Debian ou Ubuntu

1. No terminal da distribuição Linux, instale o pacote.

   ```bash
   sudo apt update
   sudo apt install -y imagemagick
   ```

2. Identifique o comando disponível.

   ```bash
   if command -v magick >/dev/null 2>&1; then
       magick -version
   else
       convert -version
   fi
   ```

3. Se o comando disponível for `magick`, faça a mesma alteração indicada no passo 3 do Windows. Se `convert -version` identificar o ImageMagick, pode manter o script original.

4. Execute a validação.

   ```bash
   node tools/verify.mjs
   ```

Se você alterna entre Windows e WSL e cada ambiente usa um nome diferente para o executável, a opção 2 permite usar o mesmo arquivo nos dois.

## Opção 2 — Usar somente o Node.js

O verificador corrigido usa o módulo nativo `node:zlib`. Ele lê os PNGs RGBA de 8 bits sem entrelaçamento fornecidos nos pacotes do menu.

1. Copie o código completo no fim deste guia.
2. Substitua o conteúdo de `tools/verify.mjs` pelo código corrigido. Se for usar os dois pacotes, faça a substituição em cada um. O pacote lista `tools/verify.mjs` em `SHA256SUMS`, então depois da troca `sha256sum -c SHA256SUMS` acusa esse arquivo como alterado. Os demais arquivos continuam conferíveis.
3. Execute o comando abaixo no PowerShell ou no WSL.

   ```bash
   node tools/verify.mjs
   ```

Não é necessário executar `npm install`. Em 2026-12-14, a correção passou com os 36 sprites de cada pacote, sem o ImageMagick, no Node.js 24.22.2 desta máquina. Também falhou como esperado ao receber um `menu.rgba8` com um byte alterado.

## Como conferir o resultado

A validação bem-sucedida exibe a mensagem abaixo.

```text
OK: 36 sprites; RGBA8 = PNG = KTX2 L0; UV, 9-slice, bounds and padding checked.
```

Ela compara os pixels do atlas nos três formatos e verifica as coordenadas UV, as margens e os recortes dos sprites. A renderização no PS5 requer um teste separado.

### Quando executar o build

Para validar o pacote original, basta executar o verificador. Se você alterou `atlas/menu.rgba8` ou `atlas/menu.json` e quer regenerar `atlas/menu.ktx2` e `include/MenuAtlas.hpp`, execute os dois comandos nesta ordem.

```bash
node tools/build.mjs
node tools/verify.mjs
```

O build não recompõe o atlas a partir dos PNGs individuais.

## Código completo da opção 2

<details>
<summary>Expandir o conteúdo de tools/verify.mjs</summary>

```js
import {readFileSync as read} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {inflateSync} from 'node:zlib';
import assert from 'node:assert/strict';
process.chdir(fileURLToPath(new URL('../',import.meta.url)));
const raw=read('atlas/menu.rgba8'), ktx=read('atlas/menu.ktx2'), meta=JSON.parse(read('atlas/menu.json'));
const {width:w,height:h,sprites}=meta;
// Decoder for the non-interlaced RGBA8 PNG files shipped with this atlas.
// No external executable or npm dependency is needed.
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
function decode(file,width,height) {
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
```

</details>

## Referências

- [ImageMagick — mudança de convert para magick na versão 7](https://imagemagick.org/porting/)
- [Microsoft — pacote ImageMagick.ImageMagick no WinGet](https://github.com/microsoft/winget-pkgs/tree/master/manifests/i/ImageMagick/ImageMagick)
