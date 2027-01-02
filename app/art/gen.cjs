// SPDX-License-Identifier: MPL-2.0
// data.h: the drums, the grain, the clouds and the aeroplane, worked out as the browser sketch (art/sketch.html) does
const fs=require('fs'),path=require('path');const s=fs.readFileSync(path.join(__dirname,'sketch.html'),'utf8');
const cut=(a,b)=>{const i=s.indexOf(a),j=s.indexOf(b,i);if(i<0||j<0)throw Error(a);return s.slice(i,j)};
let seed=5;const R=()=>{seed=Math.imul(seed^seed>>>15,1|seed)+0x6D2B79F5|0;let t=Math.imul(seed^seed>>>7,61|seed)^seed;return((t^t>>>14)>>>0)/4294967296};
const M=Object.create(Math);for(const k of Object.getOwnPropertyNames(Math))M[k]=Math[k];M.random=R;
const pic=cut('const cl=(x,a,b)','// inks:')+cut('const CP=','const CY=')+cut('const V3=[]','const PV=')+';return{GR,CP,V3,FC}';
const P=new Function(pic)();
const kcode=cut('const kit=()=>','const dr=').replace(/;\s*$/,'');
const mk=rate=>{const K={};const ac={sampleRate:rate,createBuffer:(c,n)=>{const d=new Float32Array(n);return{d,getChannelData:()=>d}}};new Function('Math','ac','KIT',kcode+';kit()')(M,ac,K);return K};
const lo=mk(22050),hi=mk(44100);
const SH=[['k',lo,22050,.42],['s',hi,44100,.34],['h',hi,44100,.09],['o',hi,44100,.5],['c',hi,44100,1.5],['t',lo,22050,.6],['T',lo,22050,.6],['u',lo,22050,.6]];
let off=0,all=[],tab=[];for(const[n,k,r,d]of SH){const x=k[n].d,N=Math.min(x.length,Math.floor(r*d));tab.push([off,N,(r/44100).toFixed(2)]);for(let i=0;i<N;i++){const f=Math.min(1,(N-i)/600);all.push(Math.round(Math.max(-1,Math.min(1,x[i]*f))*32000))}off+=N}
const org=[0,1,.75,.5,.55,.08,.22,.05,.3],tb=[];let pk=0;for(let i=0;i<512;i++){let v=0;for(let h=1;h<9;h++)v+=org[h]*Math.sin(h*i/512*2*Math.PI);tb.push(v);pk=Math.max(pk,Math.abs(v))}
const L=(a,w=40)=>{let o='';for(let i=0;i<a.length;i+=w)o+=a.slice(i,i+w).join(',')+',\n';return o};
let h='/* made by art/gen.cjs */\n#pragma once\n#include <stdint.h>\n';
h+=`enum { K_KICK, K_SNARE, K_HAT, K_OPEN, K_CRASH, K_LOW, K_MID, K_HIGH, NKIT };\nstatic const struct { uint32_t off, n; float inc; } KIT[NKIT] = {${tab.map(t=>`{${t[0]}, ${t[1]}, ${t[2]}f}`).join(', ')}};\nstatic const int16_t KITD[] = {\n${L(all)}};\n`;
h+=`static const float ORGT[513] = {\n${L([...tb,tb[0]].map(v=>(v/pk).toFixed(5)+'f'),12)}};\n`;
fs.writeFileSync(path.join(__dirname,'..','kit.h'),h);
let g='/* made by art/gen.cjs */\n#pragma once\n#include <stdint.h>\n';
// (the sketch's grain is 256 x 256: here 256 x 128, to live in RAM)
const GR2=(()=>{const X=256,Y=128,n=X*Y,W=Float32Array.from({length:n},R),bl=r=>{const k=[];let z=0;for(let i=-4;i<=4;i++){k.push(Math.exp(-i*i/(2*r*r)));z+=k[i+4]}const b=new Float32Array(n),c=new Float32Array(n);for(let y=0;y<Y;y++)for(let x=0;x<X;x++){let v=0;for(let i=-4;i<=4;i++)v+=k[i+4]*W[y*X+((x+i)&255)];b[y*X+x]=v/z}for(let y=0;y<Y;y++)for(let x=0;x<X;x++){let v=0;for(let i=-4;i<=4;i++)v+=k[i+4]*b[((y+i)&127)*X+x];c[y*X+x]=v/z}return c};const a=bl(.85),b=bl(2.1),d=a.map((v,i)=>v-b[i]),o=Array.from(d.keys()).sort((p,q)=>d[p]-d[q]),g=new Float32Array(n);o.forEach((k,r)=>g[k]=(r+.5)/n);return g})();
g+=`static const uint8_t GRAINF[32768] = {\n${L(Array.from(GR2,v=>Math.min(255,Math.floor(v*256))))}};\n`;
g+=`static const uint8_t CLOUD[3][1024] = {${P.CP.map(p=>'{'+Array.from(p,v=>Math.round(v)).join(',')+'}').join(',\n')}};\n`;
const key=new Map(),V=[],rem=P.V3.map(v=>{const k=v.map(x=>x.toFixed(4)).join();if(!key.has(k)){key.set(k,V.length);V.push(v)}return key.get(k)});
g+=`#define NVX ${V.length}u\n#define NFC ${P.FC.length}u\nstatic const float VX[NVX][3] = {${V.map(v=>'{'+v.map(x=>x.toFixed(4)+'f').join(',')+'}').join(',')}};\n`;
g+=`static const struct { uint16_t a, b, c; uint8_t g; } FC[NFC] = {${P.FC.map(f=>`{${rem[f[0]]},${rem[f[1]]},${rem[f[2]]},${f[3]}}`).join(',')}};\n`;
fs.writeFileSync(path.join(__dirname,'..','scene.h'),g);console.log('kit',all.length*2,'vertices',V.length,'faces',P.FC.length);
