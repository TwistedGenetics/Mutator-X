/* MUTATOR DSP engine v0.4 (browser proof of concept)
 * Written as plain C-style maths so it ports line for line to a DaisySP Process() loop:
 *  - no allocation inside process(), fixed-size state only (comb buffers allocated once)
 *  - only Math.* calls; on the Daisy the sin/tanh/pow calls become tables or polynomial approximations
 *  - parameters arrive at control rate via set(); continuous ones are smoothed per sample
 * Signal path (one voice, stereo):
 *   OSC 1  wave-mutation oscillator: 3 voices (root + 2 spread: detune, or chord shapes past half)
 *          phase -> WARP (7 modes) -> wave bank (6 shapes) -> MUTATE (harmonics) -> FOLD; sine FM with ratio
 *   OSC 2  bank oscillator with its own tuning, cross-modulated with OSC 1:
 *          FM 1->2, FM 2->1, FM both, Ring, Sync 2->1, AM
 *   OSC 3  dual-wave oscillator after the CRAFTsynth design (Wave A carrier, Wave B modulator at a ratio),
 *          8 modifiers: Phase mod, Ring mod, Hard sync, Window sync, Min mod, Tri fold, Phaseshaper, Vocal sync
 *   USER WAVETABLE (from the SD card): up to 256 frames x 2048 samples, can replace the factory bank on OSC 1, 2 and/or 3
 *   SUB    sine -1 / sine -2 / square -1 / tri -1, routed Pre-filter, Post-filter or DIRECT (clean, past filter + FX)
 *   -> MIXER (OSC 1/2/3 levels) -> FILTER (LP12, LP24, BP, HP, COMB, VOWEL) with bipolar envelope amount
 *   -> INSERT FX: DRIVE (tube, clip, fold, asym) -> CRUSH -> VCA (ADSR or DRONE) -> DC blocker -> out
 */
/* ===== MutFilter: one stereo filter, 15 types (HELIX + Mega Synth models, rewritten as plain maths) =====
   0 LP12  1 LP24  2 Band  3 High  4 Notch  5 Ladder  6 MS-20  7 TB-303  8 Polivoks  9 SEM  10 Steiner
   11 Comb +  12 Comb -  13 Vowel  14 Phaser.  setup() once per 8 samples, run() per sample per channel. */
const MF_VOW=[[800,1150,2900],[400,1600,2700],[250,1750,2600],[400,750,2400],[350,600,2400]],MF_VA=[[1,.5,.025],[1,.063,.032],[1,.032,.16],[1,.28,.089],[1,.1,.025]];
const ftanh=x=>x>4.97?1:x<-4.97?-1:(x2=>x*(135135+x2*(17325+x2*(378+x2)))/(135135+x2*(62370+x2*(3150+28*x2))))(x*x);
class MutFilter{
  constructor(){this.s=new Float32Array(48);this.cb=[new Float32Array(4096),new Float32Array(4096)];this.ci=0;this.type=0;
    this.g=.1;this.k=1;this.k2=1.4;this.G=.1;this.lk=0;this.D=100;this.fb=0;this.ap=0;this.pk=0;this.fg=new Float32Array(3);this.fgain=new Float32Array(3);this.fk=.2}
  reset(){this.s.fill(0);this.cb[0].fill(0);this.cb[1].fill(0)}
  setup(type,fc,res,sr){this.type=type;const g=Math.tan(3.141592654*Math.min(fc,sr*.45)/sr);this.g=g;this.G=g/(1+g);
    switch(type){
      case 5:this.lk=4.1*res;break;
      case 7:this.lk=3.7*res;break;
      case 6:this.k=Math.max(.02,2-2.06*res);break;
      case 8:this.k=Math.max(.03,2-1.99*res);break;
      case 9:this.k=Math.max(.1,2-1.7*res);break;
      case 10:this.k=Math.max(.03,2-2*res);break;
      case 11:case 12:this.D=Math.max(2,Math.min(4090,sr/fc));this.fb=.97*res;break;
      case 13:{const pos=Math.max(0,Math.min(1,Math.log(fc/20)/Math.log(1000)))*4,v=Math.min(3,Math.floor(pos)),t=pos-v;
        for(let i=0;i<3;i++){const f=MF_VOW[v][i]+(MF_VOW[v+1][i]-MF_VOW[v][i])*t;this.fg[i]=Math.tan(3.141592654*Math.min(f,sr*.45)/sr);this.fgain[i]=MF_VA[v][i]+(MF_VA[v+1][i]-MF_VA[v][i])*t}
        this.fk=.25-.2*res;break}
      case 14:this.ap=(g-1)/(g+1);this.pk=.9*res;break;
      default:this.k=Math.max(.06,2-1.94*res)}}
  /* zero-delay SVF on state s[o],s[o+1]; leaves lp/bp/hp on this */
  sv(o,x,g,k){const s=this.s,h=1/(1+g*(g+k)),hp=(x-(k+g)*s[o]-s[o+1])*h,bp=g*hp+s[o];s[o]=g*hp+bp;const lp=g*bp+s[o+1];s[o+1]=g*bp+lp;this.lp=lp;this.bp=bp;this.hp=hp}
  run(x,ch){const s=this.s,o=ch*24,g=this.g;
    switch(this.type){
      case 0:this.sv(o,x,g,this.k);return this.lp;
      case 1:this.sv(o,x,g,this.k);this.sv(o+2,this.lp,g,1.4);return this.lp;
      case 2:this.sv(o,x,g,this.k);return this.bp;
      case 3:this.sv(o,x,g,this.k);return this.hp;
      case 4:this.sv(o,x,g,this.k);return this.lp+this.hp;
      case 5:case 7:{/* ladder: 4 TPT one-poles, tanh on the input sum (TB-303: 3 poles, softer) */
        const n=this.type===7?3:4,G=this.G;let y=ftanh(x-this.lk*s[o+8]);
        for(let i=0;i<n;i++){const v=(y-s[o+4+i])*G,q=v+s[o+4+i];s[o+4+i]=q+v;y=q}s[o+8]=y;return y*(1+this.lk*.25)}
      case 6:{/* MS-20: SVF with a saturating resonance path */this.sv(o,x*1.2,g,this.k);s[o]=ftanh(s[o]);return this.lp}
      case 8:{/* Polivoks: aggressive, post-shaped */this.sv(o,x,g,this.k);return ftanh(this.lp*2.2)*.7}
      case 9:{/* SEM: soft 12 dB with a touch of band */this.sv(o,x,g,this.k);return this.lp+.25*this.bp}
      case 10:{/* Steiner-Parker: driven input, low+band */this.sv(o,ftanh(x*1.6),g,this.k);return (this.lp+.6*this.bp)*.8}
      case 11:case 12:{const cb=this.cb[ch],D=this.D,rp=this.ci-D+4096,i0=Math.floor(rp),fr=rp-i0,a=cb[i0&4095],b=cb[(i0+1)&4095],dl=a+(b-a)*fr;
        s[o+9]+=(dl-s[o+9])*.97;const y=x+(this.type===11?1:-1)*this.fb*s[o+9];cb[this.ci]=8*ftanh(y*.125);if(ch===1)this.ci=(this.ci+1)&4095;return y*.5}
      case 13:{let y=0;for(let i=0;i<3;i++){this.sv(o+10+2*i,x,this.fg[i],this.fk);y+=this.bp*this.fgain[i]}return y*1.4}
      default:{/* phaser: 6 first-order allpasses with feedback */let y=x+this.pk*s[o+22];
        for(let i=0;i<6;i++){const q=this.ap*y+s[o+16+i];s[o+16+i]=y-this.ap*q;y=q}s[o+22]=y;return (x+y)*.5}}}
}
/* pre-filter drive: 0 Off 1 Tube 2 Overdrive 3 Hard clip 4 Fold 5 Rectify 6 Asym 7 Fuzz */
function cleanKnee(x){const a=Math.abs(x);return a<3?x:Math.sign(x)*(3+.5*Math.tanh((a-3)/.5))}
function preDrive(x,t,a){if(!t||a<.001)return x;const gd=1+a*20;let y;
  switch(t){case 1:y=ftanh(x*gd);break;case 2:{const v=x*gd+.15*a;y=(v/(1+Math.abs(v)))*1.4-.15*a*.6;break}
    case 3:y=Math.max(-1,Math.min(1,x*gd))*.85;break;case 4:y=Math.sin(x*gd*1.3);break;
    case 5:{const v=ftanh(x*gd);y=v*(1-a)+(Math.abs(v)*2-.6)*a;break}case 6:{const b=.4*a;y=ftanh(x*gd+b)-ftanh(b);break}
    default:{const v=x*gd*2;y=Math.sign(v)*(1-Math.exp(-Math.abs(v)))}}
  return x+(y-x)*Math.min(1,a*3)}
/* genetic OSC 1: which band-limited level (128, 64 ... 1 harmonics) keeps the top harmonic under ~0.45 x sample rate */
function genLevelE(f0,rmax,sr){const maxH=.45*sr/Math.max(1,f0*rmax),C=[128,64,32,16,8,4,2,1];for(let L=0;L<8;L++)if(C[L]<=maxH)return L;return 7}
class MutEngine{
  constructor(sr){
    this.sr=sr;this.G={gen:true,cur:null,prev:null,xf:1,lvl:0};this.SP={cur:null,n:8,prev:null,pn:8,xf:1};
    /* MITOSIS: up to 8 cells (copies of the target oscillator), each with its own detune (semitones), pan and level,
       gliding to their targets; and their own phases per oscillator */
    const F8=()=>new Float32Array(8);this.MC={det:F8(),pan:F8(),lvl:F8(),tdet:F8(),tpan:F8(),tlvl:F8(),p1:F8(),p2:F8(),pa:F8(),pb:F8()};this.MC.lvl[0]=this.MC.tlvl[0]=1;for(let k=0;k<8;k++){this.MC.p1[k]=this.MC.p2[k]=this.MC.pa[k]=k*.137%1}this.ph=[0,0,0,0];this.cr=new Float32Array(4);this.vg=new Float32Array(4).fill(1);this.sc=new Float32Array(4);this.pm=0;this.ps=0;this.p2=0;this.y2=0;this.p3a=0;this.p3b=0;
    this.F1=new MutFilter();this.F2=new MutFilter();this.fcnt=0;
    this.fx1=typeof MutMotion!=='undefined'?new MutMotion(sr):null;this.fx2=typeof MutSpace!=='undefined'?new MutSpace(sr):null;
    this.hl=0;this.hr=0;this.hc=0;this.dcx=[0,0];this.dcy=[0,0];
    this.env=0;this.stage=0;this.g=0;this.gate=0;this.o=[0,0,0];
    this.t={freq:110,wave:.4,morph:.2,mutate:.15,fm:.08,fold:.1,cutoff:.4,res:.35,envFilt:.3,spread:.32,sub:.5,drive:.35,crush:0,level:.7,
      o1lvl:.8,o2lvl:0,o3lvl:0,o2wave:.4,o2tune:0,xamt:.3,o3a:.2,o3b:.6,o3amt:.4,o3tune:0,cutoff2:.6,res2:.2,env2:0,fmorph:0,pdrive:0,
      fx1mix:0,fx1time:.4,fx1fb:.4,fx1tone:.3,fx1mod:.3,fx1width:.5,fx2mix:0,fx2time:.5,fx2fb:.6,fx2warp:.6,fx2dens:.7,fx2mod:.3,fx2tone:0};
    this.d={warp:1,fmRatio:1,ftype:1,dtype:0,subType:0,subRoute:1,vca:0,atk:.005,dec:.25,sus:.7,rel:.3,xmode:0,o3mod:0,o3ratio:1,utMask:0,ftype2:0,froute:0,pdtype:1,fx1type:0,fx1sync:0,fx2mode:0,fx2sync:0,fx2freeze:0,bpm:170,gon:0,
      /* chords (worked out at control rate): cn voices, cs0-3 semitones from the root, bass note, Osc 2/3 offset, strum */
      cn:0,cs0:0,cs1:0,cs2:0,cs3:0,bon:0,bsemi:0,boct:1,o23s:0,strum:0,sdir:0,
      /* SPLICE mutator: on, wet mix, edge smoothing (the slice pattern itself arrives as spat) */
      son:0,smix:1,ssm:.3,
      /* genetic: how long each new generation takes to fade in (s) */
      gxt:.04,
      /* which oscillator each mutator works on: 0 Osc 1, 1 Osc 2, 2 Osc 3 (Wave A) */
      gtgt:0,stgt:0,
      /* mitosis: on, target oscillator, glide time (s) */
      mon:0,mtgt:0,mgl:.15};this.Ts=[null,null,null,null];
    this.c=Object.assign({},this.t);this.keys=Object.keys(this.t).filter(k=>!k.startsWith('fx'));this.fxk=Object.keys(this.t).filter(k=>k.startsWith('fx'));this.ka=0;this.kd=0;this.kr=0;this.coefs();}
  set(o){if(o.mcell){const M=this.MC,a=o.mcell;for(let k=0;k<8;k++){M.tdet[k]=a[k];M.tpan[k]=a[8+k];M.tlvl[k]=a[16+k]}return}if(o.spat){const P=this.SP;P.prev=P.cur||o.spat;P.pn=P.cur?P.n:(o.sn|0);P.cur=o.spat;P.n=Math.max(1,o.sn|0);P.xf=P.prev===P.cur?1:0;return}if(o.gtab){const G=this.G;
    /* a new generation while the last one is still fading in: start from what is actually sounding (a mix), so long
       Smooth times glide on without jumping. Two preallocated buffers, used in turn (no allocation in the audio loop) */
    if(G.cur&&G.prev&&G.xf<1&&G.cur!==o.gtab){if(!G.mb)G.mb=[new Float32Array(G.cur.length),new Float32Array(G.cur.length)];G.mi=(G.mi|0)^1;const m=G.mb[G.mi],a=G.prev,b=G.cur,x=G.xf;
      if(m.length===b.length&&a.length===b.length){for(let i=0;i<m.length;i++)m[i]=a[i]+(b[i]-a[i])*x;G.prev=m}else G.prev=G.cur}
    else G.prev=G.cur||o.gtab;
    G.cur=o.gtab;G.xf=G.cur===G.prev?1:0;return}if(o.table){this.Ts[o.slot|0]={data:o.table,nf:o.frames};return}for(const k in o){const v=o[k];if(typeof v!=='number'||!isFinite(v))continue;/* never let a bad value in */if(k==='gate')this.gate=v;else if(k in this.d)this.d[k]=v;else if(k in this.t)this.t[k]=v}this.coefs()}
  coefs(){const sr=this.sr,d=this.d;this.ka=1-Math.exp(-1.47/(Math.max(d.atk,.001)*sr));this.kd=1-Math.exp(-4.6/(Math.max(d.dec,.005)*sr));this.kr=1-Math.exp(-4.6/(Math.max(d.rel,.005)*sr))}
  static base(p,k){switch(k){
    case 0:return Math.sin(6.283185307*p);
    case 1:return p<.5?4*p-1:3-4*p;
    case 2:return 2*p-1;
    case 3:return Math.tanh(6*Math.sin(6.283185307*p));
    case 4:return Math.tanh(7*(Math.sin(6.283185307*p)-.62))*.9+.1;
    default:return .45*Math.sin(6.283185307*p)+.85*Math.sin(31.41592654*p)*(1-p)*(1-p);}}
  static shape(p,w){const x=Math.max(0,Math.min(.9999,w))*5,i=Math.floor(x),f=x-i;return MutEngine.base(p,i)*(1-f)+MutEngine.base(p,i+1)*f}
  /* factory bank, or a user wavetable T={data,nf}: frames of 2048, morphed by w, read with linear interpolation */
  static shapeX(p,w,T){if(!T)return MutEngine.shape(p,w);if(T.gen)return MutEngine.genRead(p,T);const D=T.data,ip=p*2048,fl=Math.floor(ip),i0=fl&2047,i1=(i0+1)&2047,fp=ip-fl;
    if(T.nf<2)return D[i0]+(D[i1]-D[i0])*fp;
    const x=Math.max(0,Math.min(.9999,w))*(T.nf-1),f=Math.floor(x),ff=x-f,a=f*2048,b=a+2048,s0=D[a+i0]+(D[a+i1]-D[a+i0])*fp,s1=D[b+i0]+(D[b+i1]-D[b+i0])*fp;return s0+(s1-s0)*ff}
  /* OSC 1 WARP modes: 0 BEND, 1 PD, 2 MIRROR, 3 SYNC, 4 FORMANT, 5 DE-REZ, 6 SCRUNCH. Returns -1 for silence (formant gap). */
  static warp(p,m,a){switch(m){
    case 0:{const k=1+a*5;return p<.5?.5*Math.pow(2*p,k):1-.5*Math.pow(2*(1-p),k)}
    case 1:{const d=.5-a*.45;return p<d?.5*p/d:.5+.5*(p-d)/(1-d)}
    case 2:{const t=p<.5?p:1-p;return p+a*(t-p)}
    case 3:{const q=p*(1+a*7);return q-Math.floor(q)}
    case 4:{const q=p*(1+a*5);return q>=1?-1:q}
    case 5:{const n=Math.max(2,Math.round(96-a*90));return Math.floor(p*n)/n}
    default:{const q=p+a*.22*Math.sin(18.84955592*p);return q-Math.floor(q)}}}
  /* GENETIC OSC 1: plays the organism's current generation, crossfading from the previous one (no clicks),
     at the band-limited level that suits the pitch (T.lvl, set once per block) */
  static genRead(p,T){const o=T.lvl*2048,ip=p*2048,fl=Math.floor(ip),i0=(fl&2047)+o,i1=((fl+1)&2047)+o,f=ip-fl,C=T.cur,P=T.prev;
    const a=C[i0]+(C[i1]-C[i0])*f;if(!(a===a))return 0;if(T.xf>=1||!P)return a;const b=P[i0]+(P[i1]-P[i0])*f;return b+(a-b)*T.xf}
  /* SPLICE: the cycle is cut into n slices; slice k plays source slice pat[4k] with op pat[4k+1]
     (0 normal, 1 reverse, 2 drop, 3 invert, 4 half speed, 5 double speed) and fades in/out (pat[4k+2], pat[4k+3])
     only where it doesn't join its neighbour smoothly. Pure phase maths: cheap on the Daisy. */
  static spliceRead(p,c,d,T,pat,n,sm){const x=p*n,k=Math.min(n-1,Math.floor(x)),t=x-k,b=4*k,src=pat[b],op=pat[b+1];
    if(op===2)return 0;let u=op===1?1-t:op===4?t*.5:op===5?(2*t)%1:t;let y=MutEngine.voice((src+u)/n,c,d,T);if(op===3)y=-y;
    if(sm>0){const w=sm*.5;let g=1;if(pat[b+2]&&t<w)g=t/w;if(pat[b+3]&&1-t<w)g=Math.min(g,(1-t)/w);if(g<1)y*=g*g*(3-2*g)}return y}
  /* the same slicing for any oscillator: fn(phase) -> sample */
  static spliceFn(p,pat,n,sm,fn){const x=p*n,k=Math.min(n-1,Math.floor(x)),t=x-k,b=4*k,src=pat[b],op=pat[b+1];
    if(op===2)return 0;let u=op===1?1-t:op===4?t*.5:op===5?(2*t)%1:t;let y=fn((src+u)/n);if(op===3)y=-y;
    if(sm>0){const w=sm*.5;let g=1;if(pat[b+2]&&t<w)g=t/w;if(pat[b+3]&&1-t<w)g=Math.min(g,(1-t)/w);if(g<1)y*=g*g*(3-2*g)}return y}
  spl(p,fn,tgt){const P=this.SP,d=this.d;if(!(d.son>.5)||!P.cur||(d.stgt|0)!==tgt)return fn(p);const sm=d.ssm,m=d.smix;
    let y=MutEngine.spliceFn(p,P.cur,P.n,sm,fn);if(P.xf<1&&P.prev){const z=MutEngine.spliceFn(p,P.prev,P.pn,sm,fn);y=z+(y-z)*P.xf}
    return m>=.999?y:fn(p)*(1-m)+y*m}
  v1(p,c,d,T){return this.spl(p,q=>MutEngine.voice(q,c,d,T),0)}
  /* MITOSIS: glide every cell towards its target (once per sample) */
  mcGlide(k){const M=this.MC;for(let i=0;i<8;i++){M.det[i]+=(M.tdet[i]-M.det[i])*k;M.pan[i]+=(M.tpan[i]-M.pan[i])*k;M.lvl[i]+=(M.tlvl[i]-M.lvl[i])*k}}
  /* sum the live cells of one oscillator: P = that oscillator's cell phases, inc = phase step at ratio 1, fn(phase,k) = sample.
     Equal-power pan; the sum is normalised so 1 cell or 8 cells sound about as loud. Leaves the stereo pair in this.mL/this.mR
     and returns the first live cell's sample (for cross-mod). */
  mcSum(P,inc,fn){const M=this.MC;let L=0,Rr=0,n=0,first=null;
    for(let k=0;k<8;k++){const lv=M.lvl[k];if(lv<.0005)continue;P[k]+=inc*Math.pow(2,M.det[k]/12);P[k]-=Math.floor(P[k]);
      const v=fn(P[k],k);if(first===null)first=v;const a=(M.pan[k]+1)*.7853981634;L+=v*lv*Math.cos(a)*1.414;Rr+=v*lv*Math.sin(a)*1.414;n+=lv*lv}
    const g=1/Math.sqrt(Math.max(n,.25));this.mL=L*g;this.mR=Rr*g;return first===null?0:first}
  static voice(p,c,d,T){
    const q=MutEngine.warp(p,d.warp,c.morph);if(q<0)return 0;
    const a=MutEngine.shapeX(q,c.wave,T),th=6.283185307*q,m=c.mutate;
    let b=a*(1-m*.66)+m*(.55*Math.sin(3*th)+.35*Math.sin(7*th)+.2*Math.sin(11*th));
    if(c.fold>.001)b=Math.sin(b*(1+c.fold*5)*1.570796327);
    if(d.warp===3)b*=1-c.morph+c.morph*Math.sin(3.141592654*p);
    return b;}
  /* OSC 3: one sample of the dual-wave oscillator. pa = carrier/slave phase, pb = modulator/master phase. */
  static osc3(pa,pb,c,m,T,TB){
    if(TB===undefined)TB=T;const amt=c.o3amt,B=MutEngine.shapeX(pb,c.o3b,TB);
    switch(m){
      case 0:{let q=pa+amt*.9*B;q-=Math.floor(q);return MutEngine.shapeX(q,c.o3a,T)}
      case 1:{const a=MutEngine.shapeX(pa,c.o3a,T);return a*(1-amt)+a*B*amt}
      case 2:return MutEngine.shapeX(pa,c.o3a,T);
      case 3:return MutEngine.shapeX(pa,c.o3a,T)*Math.sin(3.141592654*pb);
      case 4:{const a=MutEngine.shapeX(pa,c.o3a,T);return a+amt*(Math.min(a,B)-a)}
      case 5:{const a=MutEngine.shapeX(pa,c.o3a,T),x=a*(1+amt*5*(.6+.4*B))*.25+.25;return 4*Math.abs(x-Math.floor(x)-.5)-1}
      case 6:{const k=.5-amt*.45*(.5+.5*B),q=pa<k?.5*pa/k:.5+.5*(pa-k)/(1-k);return MutEngine.shapeX(q,c.o3a,T)}
      default:{const w=1-pb;return MutEngine.shapeX(pa,c.o3a,T)*w*w}}}
  static get PL(){return[1,.55,.85,.7]}static get PR(){return[.55,1,.7,.85]}
  static spreadRatios(sp,out){
    if(!(sp>=0))sp=0;if(sp>1)sp=1;
    if(sp<.5){const det=Math.pow(2,sp*2*.4/12);out[0]=det;out[1]=1/det;return 0}
    const C=[[7,12],[3,7],[4,7],[5,7],[4,9],[12,24]],ch=C[Math.min(5,Math.floor((sp-.5)*12))];
    out[0]=Math.pow(2,ch[0]/12);out[1]=Math.pow(2,ch[1]/12);return 1}
  process(L,R,n){
    const c=this.c,t=this.t,d=this.d,sr=this.sr,ks=this.keys,o=this.o;
    const RAT=[.5,1,1.5,2,3,4,7],fr=RAT[d.fmRatio|0]||1,r3b=RAT[d.o3ratio|0]||1;
    const chord=MutEngine.spreadRatios(c.spread,o),r2=o[0],r3=o[1],w2=chord?.62:.8;
    /* CHORD mode: up to 4 voices on OSC 1, each a semitone offset from the root, with Spread as per-voice detune */
    const cn=d.cn|0,cr=this.cr,CS=[d.cs0,d.cs1,d.cs2,d.cs3],dsp=c.spread*.3;
    for(let k=0;k<cn;k++)cr[k]=Math.pow(2,(CS[k]+(k%2?dsp:-dsp)*(k?1:.5))/12);
    const cg=cn===4?.6:.77,o23r=Math.pow(2,(d.o23s||0)/12),PL=MutEngine.PL,PR=MutEngine.PR;
    const t2=Math.pow(2,c.o2tune/12)*o23r,t3=Math.pow(2,c.o3tune/12)*o23r,xm=d.xmode|0,m3=d.o3mod|0,sync3=m3===2||m3===3||m3===7;
    const route=d.subRoute|0,F1=this.F1,F2=this.F2,ft1=d.ftype|0,ft2=d.ftype2|0,fser=(d.froute|0)===0,pdt=d.pdtype|0,um=d.utMask|0,gt=d.gon>.5&&this.G.cur?d.gtgt|0:-1,T1=gt===0?this.G:(um&1?this.Ts[0]:null),T2=gt===1?this.G:(um&2?this.Ts[1]:null),T3=gt===2?this.G:(um&4?this.Ts[2]:null),T3b=um&8?this.Ts[3]:null;
    const G=this.G;if(gt>=0){/* band-limit the genetic table for the pitch its oscillator plays at */
      const rm=gt===0?(cn?Math.max(...cr.slice(0,cn)):Math.max(1,chord?r3:r2))*(1+c.fm*2):gt===1?Math.pow(2,c.o2tune/12)*o23r*((d.xmode|0)===4?1+c.xamt*6:1)*(1+c.xamt*1.2):Math.pow(2,c.o3tune/12)*o23r*((d.o3mod|0)===2||(d.o3mod|0)===3||(d.o3mod|0)===7?1+c.o3amt*7:1+c.o3amt);
      G.lvl=Math.max(0,Math.min(7,genLevelE(c.freq,rm,sr)|0))}const gxs=1/(Math.max(.04,d.gxt||.04)*sr);const mon=d.mon>.5,mtg=d.mtgt|0,mgk=1-Math.exp(-1/(Math.max(.005,d.mgl||.15)*sr*.33));
    for(let i=0;i<n;i++){
      if(G.xf<1)G.xf=Math.min(1,G.xf+gxs);if(mon)this.mcGlide(mgk);if(this.SP.xf<1)this.SP.xf=Math.min(1,this.SP.xf+gxs);
      for(let j=0;j<ks.length;j++){const k=ks[j];c[k]+=(t[k]-c[k])*.0015}
      /* ADSR */
      const gt=this.gate>.5?1:0;if(gt&&!this.g){this.stage=1;
        /* STRUM: on each new gate, voices come in one after another (Up = low to high, Down, Random) */
        if(cn&&d.strum>.0005){const stp=d.strum*sr,sd=d.sdir|0;let ord=[0,1,2,3].slice(0,cn);if(sd===1)ord.reverse();else if(sd===2)ord.sort(()=>Math.random()-.5);
          for(let k=0;k<cn;k++)this.sc[ord[k]]=k*stp}}if(!gt&&this.g)this.stage=3;this.g=gt;
      if(this.stage===1){this.env+=(1.3-this.env)*this.ka;if(this.env>=1){this.env=1;this.stage=2}}
      else if(this.stage===2)this.env+=(d.sus-this.env)*this.kd;
      else if(this.stage===3)this.env+=(0-this.env)*this.kr;
      /* OSC 1 (+ FM from OSC 2 in modes FM 2->1 and FM both) */
      const f0=c.freq,ph=this.ph;let wrap=false;
      this.pm+=f0*fr/sr;if(this.pm>=1)this.pm-=1;
      ph[0]+=f0*(cn?cr[0]:1)/sr;if(ph[0]>=1){ph[0]-=1;wrap=true}if(!cn){ph[1]+=f0*r2/sr;if(ph[1]>=1)ph[1]-=1;ph[2]+=f0*r3/sr;if(ph[2]>=1)ph[2]-=1}
      const fmv=c.fm*.9*Math.sin(6.283185307*this.pm)+((xm===1||xm===2)?c.xamt*1.2*this.y2:0);
      let o1,l,r;
      if(cn){/* chord voices, panned across the stereo field */
        let sl=0,sr2=0;o1=0;const vg=this.vg,sc=this.sc;
        for(let k=0;k<cn;k++){if(k){ph[k]+=f0*cr[k]/sr;if(ph[k]>=1)ph[k]-=1}
          if(sc[k]>0){sc[k]--;vg[k]+=(0-vg[k])*.05}else if(vg[k]<1)vg[k]+=(1-vg[k])*.02;
          let a=ph[k]+fmv;a-=Math.floor(a);const v=this.v1(a,c,d,T1);if(!k)o1=v;const vv=v*vg[k];sl+=vv*PL[k];sr2+=vv*PR[k]}
        l=sl*cg*.42*c.o1lvl;r=sr2*cg*.42*c.o1lvl}
      else if(mon&&mtg===0){/* MITOSIS on Osc 1: the cells replace the Spread voices */
        o1=this.mcSum(this.MC.p1,f0/sr,q=>{let a=q+fmv;a-=Math.floor(a);return this.v1(a,c,d,T1)});
        l=this.mL*.42*1.3*c.o1lvl;r=this.mR*.42*1.3*c.o1lvl}
      else{let a0=ph[0]+fmv;a0-=Math.floor(a0);let a1=ph[1]+fmv;a1-=Math.floor(a1);let a2=ph[2]+fmv;a2-=Math.floor(a2);
        o1=this.v1(a0,c,d,T1);const o2=this.v1(a1,c,d,T1)*w2,o3=this.v1(a2,c,d,T1)*w2;
        l=(o1+o2+o3*.35)*.42*c.o1lvl;r=(o1+o3+o2*.35)*.42*c.o1lvl}
      /* OSC 2: cross-modulated with OSC 1 */
      let y2=0,y2L=0,y2R=0;
      if(c.o2lvl>.001||xm===1||xm===2){
        this.p2+=f0*t2*(xm===4?1+c.xamt*6:1)/sr;if(this.p2>=1)this.p2-=1;if(xm===4&&wrap)this.p2=0;
        let q2=this.p2+((xm===0||xm===2)?c.xamt*1.2*o1:0);q2-=Math.floor(q2);
        const am=xm===3?(1-c.xamt)+c.xamt*o1:xm===5?1-c.xamt*.5*(1-o1):1;
        if(mon&&mtg===1){/* MITOSIS on Osc 2: each cell has its own phase (sync resets them all) */
          const P2=this.MC.p2;if(xm===4&&wrap)P2.fill(0);const xo=(xm===0||xm===2)?c.xamt*1.2*o1:0;
          this.mcSum(P2,f0*t2*(xm===4?1+c.xamt*6:1)/sr,q=>{let qq=q+xo;qq-=Math.floor(qq);return (d.son>.5&&(d.stgt|0)===1)?this.spl(qq,z=>MutEngine.shapeX(z,c.o2wave,T2),1):MutEngine.shapeX(qq,c.o2wave,T2)});
          y2L=this.mL*am;y2R=this.mR*am;y2=(y2L+y2R)*.5}
        else{y2=(d.son>.5&&(d.stgt|0)===1)?this.spl(q2,q=>MutEngine.shapeX(q,c.o2wave,T2),1):MutEngine.shapeX(q2,c.o2wave,T2);y2*=am;y2L=y2R=y2}
        this.y2=y2;}
      /* OSC 3: CRAFT-style dual wave */
      let y3=0,y3L=0,y3R=0;
      if(c.o3lvl>.001){
        const f3=f0*t3;this.p3b+=f3*r3b/sr;let bw=false;if(this.p3b>=1){this.p3b-=1;bw=true}
        this.p3a+=f3*(sync3?(m3===7?1+c.o3amt*6:1+c.o3amt*7):1)/sr;if(this.p3a>=1)this.p3a-=Math.floor(this.p3a);if(sync3&&bw)this.p3a=0;
        if(mon&&mtg===2){/* MITOSIS on Osc 3: each cell runs its own carrier and modulator phases */
          const M=this.MC,PA=M.pa,PB=M.pb,ka=(sync3?(m3===7?1+c.o3amt*6:1+c.o3amt*7):1);
          this.mcSum(PB,f3*r3b/sr,(qb,k)=>{const sr_=Math.pow(2,M.det[k]/12);const prev=PA[k];PA[k]+=f3*sr_*ka/sr;PA[k]-=Math.floor(PA[k]);
            if(sync3&&qb<f3*sr_*r3b/sr)PA[k]=0;const qa=PA[k];return (d.son>.5&&(d.stgt|0)===2)?this.spl(qa,q=>MutEngine.osc3(q,qb,c,m3,T3,T3b),2):MutEngine.osc3(qa,qb,c,m3,T3,T3b)});
          y3L=this.mL;y3R=this.mR}
        else{y3=(d.son>.5&&(d.stgt|0)===2)?this.spl(this.p3a,q=>MutEngine.osc3(q,this.p3b,c,m3,T3,T3b),2):MutEngine.osc3(this.p3a,this.p3b,c,m3,T3,T3b);y3L=y3R=y3}}
      l+=(y2L*c.o2lvl+y3L*c.o3lvl)*.42;r+=(y2R*c.o2lvl+y3R*c.o3lvl)*.42;
      /* SUB */
      /* SUB, or the chord's BASS NOTE (Root/3rd/5th/7th, 1 or 2 octaves down) */
      const sm=d.bon?Math.pow(2,d.bsemi/12-(d.boct||1)):(d.subType|0)===1?.25:.5;this.ps+=f0*sm/sr;if(this.ps>=1)this.ps-=1;
      const st=d.subType|0,sv=(st===2?Math.tanh(5*Math.sin(6.283185307*this.ps)):st===3?(this.ps<.5?4*this.ps-1:3-4*this.ps):Math.sin(6.283185307*this.ps))*c.sub*.6;
      if(route===0){l+=sv;r+=sv}
      /* pre-filter drive (before both filters) */
      if(pdt&&c.pdrive>.001){l=preDrive(l,pdt,c.pdrive);r=preDrive(r,pdt,c.pdrive)}
      /* dual filter: coefficients every 8 samples; serial F1->F2 or parallel, MORPH crossfades F1 -> F2 */
      if((this.fcnt++&7)===0){
        const e1=Math.max(0,Math.min(1,c.cutoff+c.envFilt*this.env)),e2=Math.max(0,Math.min(1,c.cutoff2+c.env2*this.env));
        F1.setup(ft1,30*Math.pow(600,e1),c.res,sr);F2.setup(ft2,30*Math.pow(600,e2),c.res2,sr)}
      const m=c.fmorph;
      if(fser){const a1=F1.run(l,0),b1=F1.run(r,1);if(m>.001){l=a1+(F2.run(a1,0)-a1)*m;r=b1+(F2.run(b1,1)-b1)*m}else{l=a1;r=b1}}
      else{const a1=m<.999?F1.run(l,0):0,b1=m<.999?F1.run(r,1):0,a2=m>.001?F2.run(l,0):0,b2=m>.001?F2.run(r,1):0;l=a1*(1-m)+a2*m;r=b1*(1-m)+b2*m}
      if(route===1){l+=sv;r+=sv}
      /* insert FX: drive */
      const gd=1+c.drive*24,dt=d.dtype|0;
      /* drive 0 = clean: x2 linear gain (level-matches driven sounds), no saturation. A safety knee only above 3.0 (never reached by normal patches).
         Drive 0..0.05 crossfades clean -> drive so the knob has no jump. */
      let cl=0,cR=0;const cw=c.drive<.05?1-c.drive/.05:0;
      if(cw>0){cl=cleanKnee(l*2);cR=cleanKnee(r*2)}
      if(cw>=1){l=cl;r=cR}
      else if(dt===0){l=Math.tanh(l*gd);r=Math.tanh(r*gd)}
      else if(dt===1){l=Math.max(-1,Math.min(1,l*gd))*.85;r=Math.max(-1,Math.min(1,r*gd))*.85}
      else if(dt===2){l=Math.sin(l*gd*1.2);r=Math.sin(r*gd*1.2)}
      else{const b=.35*c.drive,tb=Math.tanh(b);l=Math.tanh(l*gd+b)-tb;r=Math.tanh(r*gd+b)-tb}
      if(cw>0&&cw<1){l=cl*cw+l*(1-cw);r=cR*cw+r*(1-cw)}
      /* insert FX: crush */
      if(c.crush>.002){const H=1+c.crush*30,q=Math.pow(2,16-c.crush*13);
        this.hc+=1;if(this.hc>=H){this.hc-=H;this.hl=Math.round(l*q)/q;this.hr=Math.round(r*q)/q}l=this.hl;r=this.hr;}
      /* SUB direct: clean, past filter and FX */
      if(route===2){l+=sv;r+=sv}
      /* VCA + DC blocker */
      const amp=(d.vca|0)===1?1:this.env,gn=amp*c.level*.32;l*=gn;r*=gn;
      const yl=l-this.dcx[0]+.995*this.dcy[0];this.dcx[0]=l;this.dcy[0]=yl;
      const yr=r-this.dcx[1]+.995*this.dcy[1];this.dcx[1]=r;this.dcy[1]=yr;
      if(yl===yl&&yr===yr){L[i]=yl;R[i]=yr}else{L[i]=R[i]=0;this.reset()}}
    /* send FX chain after the VCA, so tails ring on after the note */
    {const a=Math.min(1,.0015*n),fk=this.fxk;for(let j=0;j<fk.length;j++){const k=fk[j];c[k]+=(t[k]-c[k])*a}} /* FX settings: smoothed once per block */
    if(this.fx1)this.fx1.process(L,R,n,c,d);if(this.fx2)this.fx2.process(L,R,n,c,d)}
  /* recover from a blown-up filter or any bad state instead of going silent for good */
  reset(){this.F1.reset();this.F2.reset();if(this.fx1)this.fx1.clear();if(this.fx2)this.fx2.clear();this.dcx=[0,0];this.dcy=[0,0];this.y2=0;this.hl=this.hr=0;for(const k of this.keys)if(!(this.c[k]===this.c[k]))this.c[k]=this.t[k]}
}
