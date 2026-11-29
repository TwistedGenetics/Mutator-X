/* MUTATOR SD card layer v0.4: DOM-free, mirrors what the firmware does with libDaisy's FatFS.
 *  - parseWav(): WAV -> wavetable frames of 2048 samples (Serum 'clm ' chunk, 2048-frame files, or single cycles)
 *  - VirtualSD: a folder tree of wavetables + presets (in the browser: loaded from a folder you pick,
 *    or a built-in factory card; on the Daisy: the real microSD card)
 * Card layout (convention, any folder can be pointed to from the SD screens):
 *    /MUTATOR/WAVETABLES/<pack>/*.wav
 *    /MUTATOR/PRESETS/<bank>/*.json
 */
const WT_SIZE=2048,WT_MAXF=256;

function parseWav(buf){
  const v=new DataView(buf);if(v.byteLength<44||v.getUint32(0,false)!==0x52494646||v.getUint32(8,false)!==0x57415645)throw new Error('Not a WAV file');
  let p=12,fmt=null,data=null,clm=0;
  while(p+8<=v.byteLength){const id=String.fromCharCode(v.getUint8(p),v.getUint8(p+1),v.getUint8(p+2),v.getUint8(p+3)),sz=v.getUint32(p+4,true),b=p+8;
    if(id==='fmt ')fmt={tag:v.getUint16(b,true),ch:v.getUint16(b+2,true),bits:v.getUint16(b+14,true)};
    else if(id==='data')data={off:b,len:Math.min(sz,v.byteLength-b)};
    else if(id==='clm '){const t=String.fromCharCode(...new Uint8Array(buf,b,Math.min(sz,16))),m=t.match(/<!>(\d+)/);if(m)clm=+m[1]}
    p=b+sz+(sz&1);}
  if(!fmt||!data)throw new Error('WAV has no audio data');
  const bps=fmt.bits/8,fr=Math.floor(data.len/(bps*fmt.ch)),x=new Float32Array(fr),tag=fmt.tag===65534?(fmt.bits===32?3:1):fmt.tag;
  for(let i=0;i<fr;i++){const o=data.off+i*bps*fmt.ch;
    x[i]=tag===3&&fmt.bits===32?v.getFloat32(o,true):fmt.bits===16?v.getInt16(o,true)/32768:fmt.bits===24?((v.getUint8(o)|v.getUint8(o+1)<<8|v.getInt8(o+2)<<16)/8388608):fmt.bits===32?v.getInt32(o,true)/2147483648:(v.getUint8(o)-128)/128;}
  /* frame size: clm chunk, else 2048 multiples, else a single cycle */
  let fs=clm||(fr>=WT_SIZE&&fr%WT_SIZE===0?WT_SIZE:fr<=4096?fr:WT_SIZE);
  const nf=Math.max(1,Math.min(WT_MAXF,Math.floor(fr/fs))),out=new Float32Array(nf*WT_SIZE);
  for(let f=0;f<nf;f++)for(let i=0;i<WT_SIZE;i++){const s=i*fs/WT_SIZE,i0=Math.floor(s),t=s-i0,a=x[f*fs+i0]||0,b=x[f*fs+((i0+1)%fs)]||0;out[f*WT_SIZE+i]=a+(b-a)*t}
  normalise(out,nf);return{data:out,nf};}

function normalise(d,nf){for(let f=0;f<nf;f++){let m=0,dc=0;for(let i=0;i<WT_SIZE;i++)dc+=d[f*WT_SIZE+i];dc/=WT_SIZE;for(let i=0;i<WT_SIZE;i++){d[f*WT_SIZE+i]-=dc;m=Math.max(m,Math.abs(d[f*WT_SIZE+i]))}if(m>0)for(let i=0;i<WT_SIZE;i++)d[f*WT_SIZE+i]/=m}}

/* ===== factory ROM wavetables =====
   Built into the module (no SD card needed). Each table is 32 frames, generated from a formula, so on the
   Daisy they are computed at power-up (or on first use) into SDRAM and cost almost nothing in flash.
   A recipe is either additive (amps(t) -> harmonic amplitudes, frame position t = 0..1)
   or direct (wave(p,t) -> sample, p = 0..1 through the cycle). */
const TAU=6.283185307,NH=96;
const SIN=new Float32Array(WT_SIZE);for(let i=0;i<WT_SIZE;i++)SIN[i]=Math.sin(TAU*i/WT_SIZE);
const gauss=(x,c,w)=>Math.exp(-(((x-c)/w)**2));
const sawA=(h,H)=>h<=H?1/h:0;
function vowelAmps(F1,F2,F3,f0,bw){const a=new Float32Array(NH+1);for(let h=1;h<=NH;h++){const fq=h*f0;a[h]=gauss(fq,F1,bw)+.7*gauss(fq,F2,bw*1.4)+.35*gauss(fq,F3,bw*1.8)+.12/h}return a}
const VOW={a:[800,1150,2900],e:[400,1600,2700],i:[300,2300,3000],o:[450,800,2830],u:[325,700,2530],ah:[700,1220,2600],oh:[500,900,2400]};
function vmix(seq,t){const x=t*(seq.length-1),i=Math.min(seq.length-2,Math.floor(x)),f=x-i,A=VOW[seq[i]],B=VOW[seq[i+1]];return A.map((v,k)=>v+(B[k]-v)*f)}
const ROM_WT={
 Reese:{
  'Reese Saw Stack':{amps:t=>{const a=new Float32Array(NH+1),H=6+Math.round(t*80);for(let h=1;h<=NH;h++)a[h]=sawA(h,H)*(.55+.45*Math.abs(Math.cos(Math.PI*h*(.004+t*.03))));return a}},
  'Reese PWM':{amps:t=>{const a=new Float32Array(NH+1),w=.5-t*.45;for(let h=1;h<=NH;h++)a[h]=Math.sin(Math.PI*h*w)/h;return a}},
  'Reese Hollow':{amps:t=>{const a=new Float32Array(NH+1);for(let h=1;h<=NH;h++)a[h]=(h%2?1:t)/h*(h>40+t*50?0:1);return a}},
  'Reese Phase Comb':{wave:(p,t)=>{const s=x=>2*(x-Math.floor(x))-1;return .5*(s(p)+s(p+.02+t*.48))}},
  'Reese Saws':{amps:t=>{const a=new Float32Array(NH+1),H=2+Math.round(t*46);for(let h=1;h<=H;h++)a[h]=(h%2?1:.6+.4*t)/h;return a}}},
 Hoover:{
  'Mentasm PWM':{wave:(p,t)=>{const s=x=>2*(x-Math.floor(x))-1,w=.08+t*.4;return .55*(s(p)-s(p+w))+.35*s(2*p+t*.3)}},
  'Hoover Sync':{wave:(p,t)=>{const r=1+t*7,q=(p*r)%1;return Math.sin(TAU*q)*(1-p)**.6}},
  'Hoover Formant':{amps:t=>{const a=new Float32Array(NH+1),c=3+t*28;for(let h=1;h<=NH;h++)a[h]=(1/h)*(1+3*gauss(h,c,2.5+t*3));return a}},
  'Alpha Juno':{wave:(p,t)=>{const s=x=>2*(x-Math.floor(x))-1,sq=x=>(x-Math.floor(x))<.5?1:-1;return .6*s(p)+.4*t*sq(p+.25*t)+.25*(1-t)*s(2*p)}}},
 Vocal:{
  'Vowel Morph':{amps:t=>vowelAmps(...vmix(['a','e','i','o','u'],t),110,120)},
  'Ragga Vox':{amps:t=>vowelAmps(...vmix(['ah','oh','u','oh','ah'],t),140,140)},
  'Choir Ooh':{amps:t=>{const a=vowelAmps(...vmix(['u','o','oh'],t),220,160);for(let h=1;h<=NH;h++)a[h]*=Math.exp(-h/(10+t*14));return a}},
  'Talk Box':{amps:t=>vowelAmps(...vmix(['i','a','u','e','o'],t),95,90)}},
 Pad:{
  'Warm Strings':{amps:t=>{const a=new Float32Array(NH+1);for(let h=1;h<=NH;h++)a[h]=1/Math.pow(h,1.6-t*.7)*(1+.3*Math.sin(h*1.3+t*4));return a}},
  'Glass Pad':{amps:t=>{const a=new Float32Array(NH+1);[[1,1],[2,.5],[3,.25],[5,.4*t+.1],[8,.35*t],[13,.25*t],[21,.15*t*t]].forEach(([h,v])=>a[h]=v);a[4]=.15*(1-t);return a}},
  'Air Organ':{amps:t=>{const a=new Float32Array(NH+1),d=[1,.8,.6,.5,0,.4,0,.35,0,0,0,.2,0,0,0,.15];for(let h=1;h<=16;h++)a[h]=d[h-1]*(h<=2?1:t*.9+.1);return a}},
  'Dream Saw':{amps:t=>{const a=new Float32Array(NH+1);for(let h=1;h<=NH;h++)a[h]=(1/h)*Math.exp(-h/(4+t*40));return a}}},
 Stab:{
  'Rave Organ':{amps:t=>{const a=new Float32Array(NH+1);for(let h=1;h<=NH;h++)a[h]=(h%2?1/h:0)+(h===2?.6:0)+(h===4?.35*t:0)+(h%2===0?.25*t/h:0);return a}},
  'Juno Stab':{wave:(p,t)=>{const s=x=>2*(x-Math.floor(x))-1,sq=x=>(x-Math.floor(x))<.5-.4*t?1:-1;return .55*s(p)+.45*sq(p)}},
  'Brass Stab':{amps:t=>{const a=new Float32Array(NH+1),c=4+t*12;for(let h=1;h<=NH;h++)a[h]=(1/h)*(.4+2.2*gauss(h,c,3))*Math.exp(-h/(12+t*30));return a}},
  'Piano Hit':{amps:t=>{const a=new Float32Array(NH+1);for(let h=1;h<=NH;h++)a[h]=Math.exp(-h*(.9-t*.75))*(1+.4*Math.sin(h*2.1));return a}}},
 Bass:{
  'Sub Drive':{wave:(p,t)=>Math.tanh(Math.sin(TAU*p)*(1+t*9))},
  'Donk FM':{wave:(p,t)=>Math.sin(TAU*p+t*5*Math.sin(TAU*3*p))},
  'Wobble Square':{amps:t=>{const a=new Float32Array(NH+1),c=1+t*45;for(let h=1;h<=NH;h+=2)a[h]=(1/h)/(1+((h/c)**4))*(1+1.5*gauss(h,c,2));return a}},
  '808 Body':{wave:(p,t)=>{const y=Math.sin(TAU*p)+.3*t*Math.sin(TAU*2*p);return Math.sin(y*(1+t*1.5)*1.3)}},
  'Growl Formant':{wave:(p,t)=>{const k=1+t*6,q=Math.pow(p,k);return Math.sin(TAU*q*(1+t*3))*(1-.4*t)+.4*t*Math.sin(TAU*7*p)*Math.sin(TAU*p)}}},
 Digital:{
  'Digital Grit':{wave:(p,t)=>{const n=Math.max(2,Math.round(64*Math.pow(1-t,2))+2);return Math.round(Math.sin(TAU*p)*n)/n+(t>.5?.3*Math.sign(Math.sin(TAU*3*p))*(t-.5):0)}},
  'Fold Sweep':{wave:(p,t)=>Math.sin(Math.sin(TAU*p)*(1+t*9)*1.5708)},
  'Spectral Teeth':{amps:t=>{const a=new Float32Array(NH+1);for(let h=1;h<=NH;h++)a[h]=(h%Math.max(2,Math.round(2+t*9))===1?1:.08)/Math.sqrt(h);return a}},
  'Amen Noise':{amps:t=>{const a=new Float32Array(NH+1);for(let h=1;h<=NH;h++){const r=Math.sin(h*12.9898)*43758.5453;a[h]=(r-Math.floor(r))*Math.pow(h,-1+t*.9)}return a},phase:h=>{const r=Math.sin(h*78.233)*12345.678;return r-Math.floor(r)}}}
};
const ROM_FRAMES=32;
function genRom(bank,name){const R=ROM_WT[bank]&&ROM_WT[bank][name];if(!R)return null;const nf=ROM_FRAMES,d=new Float32Array(nf*WT_SIZE);
  for(let f=0;f<nf;f++){const t=f/(nf-1),o=f*WT_SIZE;
    if(R.amps){const a=R.amps(t);for(let h=1;h<a.length;h++){const v=a[h];if(!v)continue;const ph=R.phase?Math.round(R.phase(h)*WT_SIZE):0;for(let i=0;i<WT_SIZE;i++)d[o+i]+=v*SIN[(h*i+ph)&(WT_SIZE-1)]}}
    else for(let i=0;i<WT_SIZE;i++)d[o+i]=R.wave(i/WT_SIZE,t)}
  normalise(d,nf);return{data:d,nf}}
/* old preset paths (v0.4 "TG Factory" card) now point at the ROM copies */
const ROM_ALIAS={'Reese Saws':'Reese','Vowel Morph':'Vocal','Digital Grit':'Digital','Growl Formant':'Bass'};
class VirtualSD{
  constructor(){this.files=new Map();this.label='Factory card'}
  /* each entry: {kind:'wt'|'preset', gen?, buf?, table?, text?} */
  add(path,e){this.files.set(path.replace(/\\/g,'/').replace(/\/+/g,'/'),e)}
  clear(){for(const[p,e]of[...this.files])if(!e.rom)this.files.delete(p)}
  resolve(p){if(!p)return p;if(this.files.has(p))return p;const m=/^\/MUTATOR\/WAVETABLES\/TG Factory\/(.+?)(\.wav)?$/.exec(p);if(m&&ROM_ALIAS[m[1]])return`/ROM/WAVETABLES/${ROM_ALIAS[m[1]]}/${m[1]}`;return p}
  has(p){return this.files.has(this.resolve(p))}
  folders(kind){const s=new Set();for(const[p,e]of this.files)if(e.kind===kind)s.add(p.slice(0,p.lastIndexOf('/'))||'/');const r=f=>f.startsWith('/ROM/')?0:1;return[...s].sort((a,b)=>r(a)-r(b)||(a<b?-1:a>b?1:0))}
  list(folder,kind){return[...this.files].filter(([p,e])=>e.kind===kind&&p.slice(0,p.lastIndexOf('/'))===folder).map(([p])=>p).sort()}
  table(path){const e=this.files.get(this.resolve(path));if(!e)return null;if(!e.table)e.table=e.rom?genRom(e.bank,e.name):parseWav(e.buf);return e.table}
  text(path){const e=this.files.get(this.resolve(path));return e?e.text:null}
  count(kind){let n=0;for(const e of this.files.values())if(e.kind===kind)n++;return n}
  /* factory ROM: always present, survives card swaps */
  loadRom(presets){for(const[p,e]of[...this.files])if(e.rom&&!e.extra)this.files.delete(p);
    for(const bank in ROM_WT)for(const name in ROM_WT[bank])this.add(`/ROM/WAVETABLES/${bank}/${name}`,{kind:'wt',rom:true,bank,name});
    const cnt={};presets.forEach(p=>{const b=p.cat||'Misc';cnt[b]=(cnt[b]||0)+1;this.add(`/ROM/PRESETS/${b}/${String(cnt[b]).padStart(2,'0')} ${p.name}.json`,{kind:'preset',rom:true,text:JSON.stringify(p)})})}
}
const baseName=p=>p.slice(p.lastIndexOf('/')+1).replace(/\.(wav|json)$/i,'');
const folderName=f=>f?(f.startsWith('/ROM/')?'ROM '+f.split('/').pop():f.split('/').pop()):'';
